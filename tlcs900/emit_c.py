# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        emit_c.py
Description: the TLCS-900/H's lifted IR (tlcs900/lift.py) written as C on the CPU's state (ngp/tlcs900.h)
Version:     0.1.0
Created:     29-11-2026
Modified:    29-11-2026
Author:      Sebastian Toyos

arcade-decomp's IR printer (v60/emit_c.py), with the TLCS-900/H's names: a register is its field of tlcs900_t
(c->xwa[bank].d, c->xix.d...; the SR's bits other than the flags are c->sr.w.l's), a flag its bit of the SR's low
byte (F; F' for the copies EX F,F' swaps), memory the core's bus (tl_RDMEM, tl_WRMEM: a word or a long a byte at a
time, the lowest address first), and the helpers the core's (ngp/tlcs900_lifted.h). The C does what the lifted IR
says, which is what MAME's operation does: tools/lift_check.py runs both on random states.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "core"))
from v60 import emit_c, ir  # noqa: E402

from tlcs900 import lift, stage  # noqa: E402

FIELDS = ("xwa", "xbc", "xde", "xhl")
READ = {8: "tl_RDMEM", 16: "tl_RDMEMW", 32: "tl_RDMEML"}
WRITE = {8: "tl_WRMEM", 16: "tl_WRMEMW", 32: "tl_WRMEML"}
SR_REST = 0xFFFF & ~lift.FLAG_MASK


def control_register(bits, number):
	"""The field of tlcs900_t an LDC's control register is (MAME's prepare_operands; its dummy for the others)."""
	table = {8: stage.CR8, 16: stage.CR16, 32: stage.CR32}[bits]
	return table.get(number, {8: "dummy.b.l", 16: "dummy.w.l", 32: "dummy.d"}[bits])


class Names(emit_c.Names):
	def register(self, index):
		if index < 16:
			return f"c->{FIELDS[index % 4]}[{index // 4}].d"
		if index in (lift.XIX, lift.XIY, lift.XIZ):
			return f"c->{lift.NAMES[index]}.d"
		if index == lift.XSP:
			return "c->xssp.d"
		if index == lift.SR_REST:
			return f"(c->sr.w.l & 0x{SR_REST:04X}u)"
		if index == lift.F_ALT_REST:
			return f"(c->f2.b.l & 0x{SR_REST & 0xFF:02X}u)"
		raise ValueError(f"register {index}")

	def flag(self, name):
		alt = name.endswith("_alt")
		bit = lift.FLAG_BITS[name[:-4] if alt else name].bit_length() - 1
		field = "c->f2.b.l" if alt else "c->sr.b.l"
		return f"(({field} >> {bit}) & 1u)"


class Printer(emit_c.Printer):
	def __init__(self):
		super().__init__(Names())

	def expr(self, node):
		if isinstance(node, ir.Load):
			return f"(uint32_t){READ[node.bits]}(c, {self.expr(node.address)})"
		return super().expr(node)

	def operator(self, node):
		if node.name in ("carry_add", "carry_sub", "overflow_add", "overflow_sub"):
			# (ngp/tlcs900_lifted.h's, as the decompiled C names them: the core's printer names them after the V60)
			values = ", ".join(self.expr(arg) for arg in node.args)
			return f"tlcs900_{node.name}{node.args[0].bits}({values})"
		return super().operator(node)

	def helper(self, name, args, bits):
		if name.startswith("ldc_read"):
			return f"(uint32_t)c->{control_register(bits, args[0].value)}"
		values = [self.expr(arg) for arg in args]
		return f"tl_lifted_{name}({', '.join(values)})"

	def statement(self, node):
		if isinstance(node, ir.SetReg):
			if node.index == lift.SR_REST:
				return (f"c->sr.w.l = (uint16_t)((c->sr.w.l & 0x{lift.FLAG_MASK:04X}u) | ({self.expr(node.value)} & "
				        f"0x{SR_REST:04X}u));")
			if node.index == lift.F_ALT_REST:
				return (f"c->f2.b.l = (uint8_t)((c->f2.b.l & 0x{lift.FLAG_MASK:02X}u) | ({self.expr(node.value)} & "
				        f"0x{SR_REST & 0xFF:02X}u));")
			return f"{self.names.register(node.index)} = {self.expr(node.value)};"
		if isinstance(node, ir.SetFlag):
			alt = node.name.endswith("_alt")
			mask = lift.FLAG_BITS[node.name[:-4] if alt else node.name]
			bit = mask.bit_length() - 1
			field = "c->f2.b.l" if alt else "c->sr.b.l"
			return (f"{field} = (uint8_t)(({field} & 0x{0xFF & ~mask:02X}u) | ((({self.expr(node.value)}) & 1u) << {bit}));")
		if isinstance(node, ir.Store):
			return f"{WRITE[node.bits]}(c, {self.expr(node.address)}, ({emit_c.UNSIGNED[node.bits]})({self.expr(node.value)}));"
		if isinstance(node, ir.Effect) and node.name.startswith("ldc_write"):
			bits = int(node.name[9:])
			return (f"c->{control_register(bits, node.args[0].value)} = "
			        f"({emit_c.UNSIGNED[bits]})({self.expr(node.args[1])});")
		if isinstance(node, ir.Effect):
			values = [self.expr(arg) for arg in node.args]
			return f"tl_lifted_{node.name}(c{''.join(', ' + value for value in values)});"
		return super().statement(node)


def lines(statements):
	"""The C of lifted statements, in a block of its own (the temporaries are its locals)."""
	printer = Printer()
	return ["{"] + [f"\t{printer.statement(statement)}" for statement in statements] + ["}"]
