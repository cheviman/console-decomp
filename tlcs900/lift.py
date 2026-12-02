# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        lift.py
Description: the TLCS-900/H's instructions lifted to the decompiler's IR (arcade-decomp's v60/ir.py): what each
             does to the registers, the flags and the memory, as MAME's core does it
Version:     0.1.0
Created:     29-11-2026
Modified:    01-12-2026
Author:      Sebastian Toyos

An instruction (tlcs900/disassembler.py's, with its operands decoded) becomes IR statements, statement for
statement what MAME 0.289's 900tbl.hxx does (in C: ngp/runtime/src/tlcs900.c): the reads of memory in the core's
order, each bound to a temporary; the flags each operation sets, by the core's own formulas (its half carry from
bit 4 at every width but 32, its V a parity for the logic operations, the carry of SBC when the borrow and the
operand meet); the writes. Control flow (jumps, calls, returns) is the function builder's: lift_data lifts the
rest and says whether it did.

The registers are the IR's: the four banks' XWA, XBC, XDE and XHL (bank * 4 + 0-3), XIX, XIY, XIZ and XSP (16-19),
and the status register's other bits (20: the IFF, the RFP, the system mode and the flags byte's bits 3 and 5,
which the core never changes but where the program writes the whole SR). The flags are z, s, ov (V), cy (C), h
and n, and F's copy for EX F,F' (the same with "_alt", 21 for its bits 3 and 5). A register a name gives in the
current bank is the bank's the caller says the instruction runs in (the SR's RFP there: ngpref --banks).
"""
import re

from tlcs900 import disassembler as dis

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "core"))
from v60 import ir  # noqa: E402  (arcade-decomp's IR, which the decompiler's passes work on)

XIX, XIY, XIZ, XSP, SR_REST, F_ALT_REST = 16, 17, 18, 19, 20, 21
FLAGS = ("z", "s", "ov", "cy", "h", "n")
ALT_FLAGS = tuple(f"{flag}_alt" for flag in FLAGS)
# The flags' bits in the SR's low byte (F)
FLAG_BITS = {"s": 0x80, "z": 0x40, "h": 0x10, "ov": 0x04, "n": 0x02, "cy": 0x01}
FLAG_MASK = 0xD7

NAMES = {XIX: "xix", XIY: "xiy", XIZ: "xiz", XSP: "xsp", SR_REST: "sr_rest", F_ALT_REST: "f_alt_rest"}
for _bank in range(4):
	for _number, _name in enumerate(("xwa", "xbc", "xde", "xhl")):
		NAMES[_bank * 4 + _number] = f"{_name}{_bank}"
REGISTER_BITS = {index: 32 for index in range(20)}
REGISTER_BITS.update({SR_REST: 16, F_ALT_REST: 8})

PAIRS = ("WA", "BC", "DE", "HL")


def op(name, *args, bits):
	"""An IR operator over 'args', its result 'bits' wide."""
	return ir.Op(name, tuple(args), bits)


class Unsupported(Exception):
	"""An instruction the lift does not do (the caller falls back to MAME's operation)."""


def register(name, bank):
	"""A register's name as MAME's disassembler writes it: (the IR register, the shift of its low bit, its
	width), for the bank 'bank' where the name is the current bank's."""
	name = name.upper()
	match = re.fullmatch(r"X(WA|BC|DE|HL)([0-3])?", name)
	if match:
		return (int(match.group(2)) if match.group(2) else bank) * 4 + PAIRS.index(match.group(1)), 0, 32
	match = re.fullmatch(r"(Q|R)?(WA|BC|DE|HL)([0-3])?", name)
	if match and (match.group(1) != "R" or match.group(3)):
		index = (int(match.group(3)) if match.group(3) else bank) * 4 + PAIRS.index(match.group(2))
		return index, 16 if match.group(1) == "Q" else 0, 16
	match = re.fullmatch(r"(Q|R)?([WABCDEHL])([0-3])?", name)
	if match and (match.group(1) != "R" or match.group(3)):
		letter = match.group(2)
		pair = next(number for number, pair in enumerate(PAIRS) if letter in pair)
		index = (int(match.group(3)) if match.group(3) else bank) * 4 + pair
		high = PAIRS[pair][0] == letter                    # W, B, D, H: bits 8-15
		return index, (16 if match.group(1) == "Q" else 0) + (8 if high else 0), 8
	match = re.fullmatch(r"X(IX|IY|IZ|SP)", name)
	if match:
		return (XIX, XIY, XIZ, XSP)[("IX", "IY", "IZ", "SP").index(match.group(1))], 0, 32
	match = re.fullmatch(r"(Q)?(IX|IY|IZ|SP)(L|H)?", name)
	if match:
		index = (XIX, XIY, XIZ, XSP)[("IX", "IY", "IZ", "SP").index(match.group(2))]
		shift = 16 if match.group(1) else 0
		if match.group(3):
			return index, shift + (8 if match.group(3) == "H" else 0), 8
		return index, shift, 16
	raise Unsupported(f"the register {name}")


class Lifter:
	"""The IR statements of instructions, one after another (the temporaries numbered across them)."""

	def __init__(self, bank):
		self.bank = bank
		self.statements = []
		self.count = 0
		self.prefix = "t"                  # the temporaries' names: prefix and number (unique in a function)
		self.repeat = None                 # a block instruction's condition to run again (LDIR...): None when it does not
		# the data labels the listing names in the instruction's operands (label_operands): None when none is given,
		# and then no constant is marked
		self.instruction = None
		self.named = None
		self.unmatched = None

	def label_operands(self, instruction, named, unmatched):
		"""The instruction to lift names data labels in its operands: 'named' is {its operand's position:
		(label, the label's address, offset)}, from the listing by the instruction's address. The operand's
		constant is marked (ir.Mark) where its value is that address plus the offset (the whole of it at 32 bits,
		its low word at 16); one that is not goes to 'unmatched' (a list), unmarked."""
		self.instruction, self.named, self.unmatched = instruction, named or None, unmatched

	def constant(self, operand, value, bits):
		"""ir.const(value, bits) of 'operand' (an immediate's value, an absolute address), marked where the
		listing names a data label in it: matched by the instruction and the operand's position, never by the
		value, which only has to agree."""
		if not self.named:
			return ir.const(value, bits)
		position = next((number for number, other in enumerate(self.instruction.operands) if other is operand), None)
		if position not in self.named:
			return ir.const(value, bits)
		label, address, offset = self.named[position]
		target = (address + offset) & ir.MASKS[32]
		part = "whole" if bits == 32 and value == target else "low" if bits == 16 and value == target & 0xFFFF else None
		if part is None:
			self.unmatched.append((self.instruction.address, position, label, offset, value, bits))
			return ir.const(value, bits)
		return ir.marked(value, bits, ir.Mark(label, address, offset, part, self.instruction.address))

	def emit(self, statement):
		self.statements.append(statement)

	def temp(self, value, bits=None):
		bits = bits or value.bits
		temp = ir.Temp(f"{self.prefix}{self.count}", bits)
		self.count += 1
		self.emit(ir.SetTemp(temp, value))
		return temp

	# ---- registers ----

	def read_register(self, name):
		index, shift, bits = register(name, self.bank)
		value = ir.Reg(index, REGISTER_BITS[index])
		if shift:
			value = op("shr", value, ir.const(shift, value.bits), bits=value.bits)
		return value if bits == value.bits else op("trunc", value, bits=bits)

	def write_register(self, name, value):
		index, shift, bits = register(name, self.bank)
		whole = REGISTER_BITS[index]
		value = value if value.bits == bits else op("trunc", value, bits=bits)
		if bits == whole:
			self.emit(ir.SetReg(index, value))
			return
		mask = ((1 << bits) - 1) << shift
		kept = op("and", ir.Reg(index, whole), ir.const(~mask & ir.MASKS[whole], whole), bits=whole)
		moved = op("zext", value, bits=whole)
		if shift:
			moved = op("shl", moved, ir.const(shift, whole), bits=whole)
		self.emit(ir.SetReg(index, op("or", kept, moved, bits=whole)))

	# ---- memory ----

	def address(self, operand):
		"""The address a memory operand names, as MAME's decode works it out before the operation runs: a
		predecrement's register moved first, a postincrement's moved after its value is taken (the second of
		the pair is always None: kept for the callers' shape)."""
		form = operand.form
		if form == "absolute":
			return self.constant(operand, operand.value, 32), None
		if form == "pc_disp":
			return self.constant(operand, operand.value, 32), None
		base = self.read_register(operand.reg)
		if form == "register":
			return base, None
		if form == "register_disp":
			return op("add", base, ir.const(operand.disp, 32), bits=32), None
		if form == "register_register":
			index = self.read_register(operand.index)
			return op("add", base, op("sext", index, ir.const(index.bits, 8), bits=32), bits=32), None
		if form == "predecrement":
			self.write_register(operand.reg, op("sub", base, ir.const(operand.disp, 32), bits=32))
			return self.read_register(operand.reg), None
		if form == "postincrement":
			address = self.temp(base)
			self.write_register(operand.reg, op("add", self.read_register(operand.reg), ir.const(operand.disp, 32), bits=32))
			return address, None
		raise Unsupported(f"the memory form {form}")

	def finish(self, after):
		if after:
			name, step = after
			self.write_register(name, op("add", self.read_register(name), ir.const(step, 32), bits=32))

	def load(self, address, bits):
		return self.temp(ir.Load(address, bits), bits)

	def store(self, address, value, bits):
		value = value if value.bits == bits else op("trunc", value, bits=bits)
		self.emit(ir.Store(address, value, bits))

	# ---- flags ----

	def flag(self, name, value):
		if isinstance(value, int):
			value = ir.const(value, 1)
		self.emit(ir.SetFlag(name, value))


def bit(value, number):
	return op("trunc", op("shr", value, ir.const(number, value.bits), bits=value.bits) if number else value, bits=1)


def is_zero(value):
	return op("eq", value, ir.const(0, value.bits), bits=1)


def parity_even(value):
	"""V after the logic operations at 8 and 16 bits, and after the shifts at any width: 1 when the result has an
	even number of bits set."""
	return op(f"helper:parity_even{value.bits}", value, bits=1)


# ---- the arithmetic, MAME's helpers (tlcs900.c: tl_add8 ... tl_xor32) ----

def add_flags(lifter, a, b, result, carry_in=None, carry=True):
	"""tl_add / tl_adc: S Z H V N C (H from bit 4 of a ^ b ^ result, none at 32 bits: cleared); C stays as it was
	without 'carry' (INC). MAME's C, result < a (or equal, with a carry in), is the sum's carry out, which with no
	carry in is result < b too: b still holds where the sum went over a."""
	bits = result.bits
	lifter.flag("s", bit(result, bits - 1))
	lifter.flag("z", is_zero(result))
	lifter.flag("h", bit(op("xor", op("xor", a, b, bits=bits), result, bits=bits), 4) if bits != 32 else 0)
	lifter.flag("ov", op("overflow_add", a, b, carry_in or ir.const(0, 1), bits=1))
	lifter.flag("n", 0)
	if carry:
		lifter.flag("cy", op("ult", result, b, bits=1) if carry_in is None else op("carry_add", a, b, carry_in, bits=1))


def sub_flags(lifter, a, b, result, carry_in=None, carry=True):
	"""tl_sub / tl_sbc: S Z H V N=1 C; C stays as it was without 'carry' (DEC). MAME's C, result > a (or for SBC a
	borrow with b all ones), is the borrow: a < b."""
	bits = result.bits
	lifter.flag("s", bit(result, bits - 1))
	lifter.flag("z", is_zero(result))
	lifter.flag("h", bit(op("xor", op("xor", a, b, bits=bits), result, bits=bits), 4) if bits != 32 else 0)
	lifter.flag("ov", op("overflow_sub", a, b, carry_in or ir.const(0, 1), bits=1))
	lifter.flag("n", 1)
	if carry:
		lifter.flag("cy", op("carry_sub", a, b, carry_in or ir.const(0, 1), bits=1))


def logic_flags(lifter, result, half):
	"""tl_and / tl_or / tl_xor: S Z, H (1 for AND), V the parity at 8 and 16 bits (cleared at 32), N=0 C=0."""
	bits = result.bits
	lifter.flag("s", bit(result, bits - 1))
	lifter.flag("z", is_zero(result))
	lifter.flag("h", half)
	lifter.flag("ov", parity_even(result) if bits != 32 else 0)
	lifter.flag("n", 0)
	lifter.flag("cy", 0)


def same_register(a, b):
	"""True where both values are one read of a register (SUB WA,WA): each load from memory is a temporary of its
	own, so two of those never are."""
	return a == b and not isinstance(a, (ir.Const, ir.Temp))


def cleared(lifter, operation, bits):
	"""SUB, CP and XOR of a register with itself, which is how the program clears one: 0 whatever it held, so it
	reads nothing (the data flow would take it as an input of the function, and of its callers), with its flags."""
	values = {"s": 0, "z": 1, "h": 0, "ov": 0, "n": 1, "cy": 0}
	if operation == "xor":
		values.update(n=0, ov=1 if bits != 32 else 0)     # (0 has an even number of bits set)
	for name, value in values.items():
		lifter.flag(name, value)
	return ir.const(0, bits)


def arithmetic(lifter, operation, a, b, carry=True):
	"""The result of ADD, ADC, SUB, SBC, CP, AND, OR, XOR of a and b, with their flags set (CP's is SUB's); C left
	as it was without 'carry' (INC, DEC). The two values are bound first: the flags still say what they come
	from after the result goes over a register (conditions.py compares values that cannot have changed since)."""
	bits = a.bits
	if same_register(a, b):
		if operation in ("sub", "cp", "xor"):
			return cleared(lifter, operation, bits)
		if operation == "sbc":
			a = b = ir.const(0, bits)                     # (the borrow alone: nothing of the register comes in)
		if operation in ("and", "or"):
			result = lifter.temp(a)                       # (the register as it was, tested)
			logic_flags(lifter, result, 1 if operation == "and" else 0)
			return result
	a, b = (value if isinstance(value, (ir.Const, ir.Temp)) else lifter.temp(value) for value in (a, b))
	if operation == "add":
		result = lifter.temp(op("add", a, b, bits=bits))
		add_flags(lifter, a, b, result, carry=carry)
	elif operation == "adc":
		carry_in = lifter.temp(ir.Flag("cy"))
		result = lifter.temp(op("add", op("add", a, b, bits=bits), op("zext", carry_in, bits=bits), bits=bits))
		add_flags(lifter, a, b, result, carry_in)
	elif operation in ("sub", "cp"):
		result = lifter.temp(op("sub", a, b, bits=bits))
		sub_flags(lifter, a, b, result, carry=carry)
	elif operation == "sbc":
		carry_in = lifter.temp(ir.Flag("cy"))
		result = lifter.temp(op("sub", op("sub", a, b, bits=bits), op("zext", carry_in, bits=bits), bits=bits))
		sub_flags(lifter, a, b, result, carry_in)
	elif operation in ("and", "or", "xor"):
		result = lifter.temp(op(operation, a, b, bits=bits))
		logic_flags(lifter, result, 1 if operation == "and" else 0)
	else:
		raise Unsupported(operation)
	return result


# ---- the shifts, MAME's helpers (tlcs900.c: tl_rl8 ... tl_srl32) ----

def shifted(name, value, count, carry):
	"""(the result, the last bit out) of a shift or a rotation of 'value' by a constant: 1 to 16 places (a count's
	low 4 bits, 0 being 16), which can be more than the value has. Only RL and RR take C in ('carry')."""
	bits = value.bits
	places = (count & 0x0F) or 16

	def left(distance):
		return op("shl", value, ir.const(distance, bits), bits=bits)

	def right(distance):
		return op("shr", value, ir.const(distance, bits), bits=bits)
	if name == "sla":
		if places > bits:
			return ir.const(0, bits), ir.const(0, 1)
		return ir.const(0, bits) if places == bits else left(places), bit(value, bits - places)
	if name == "srl":
		if places > bits:
			return ir.const(0, bits), ir.const(0, 1)
		return ir.const(0, bits) if places == bits else right(places), bit(value, places - 1)
	if name == "sra":
		last = min(places, bits) - 1
		return op("sar", value, ir.const(min(places, bits - 1), bits), bits=bits), bit(value, last)
	if name in ("rlc", "rrc"):
		distance = (places if name == "rlc" else -places) % bits
		result = value if not distance else op("or", left(distance), right(bits - distance), bits=bits)
		return result, bit(result, 0 if name == "rlc" else bits - 1)
	# RL and RR: a rotation of the value and C together, bits + 1 of them
	distance = places % (bits + 1)
	if not distance:
		return value, carry
	parts = []
	if name == "rl":
		if distance < bits:
			parts.append(left(distance))
		moved = distance - 1
		if distance > 1:
			parts.append(right(bits + 1 - distance))
		out = bit(value, bits - distance)
	else:
		if distance < bits:
			parts.append(right(distance))
		moved = bits - distance
		if distance > 1:
			parts.append(left(bits + 1 - distance))
		out = bit(value, distance - 1)
	carried = op("zext", carry, bits=bits)
	parts.append(op("shl", carried, ir.const(moved, bits), bits=bits) if moved else carried)
	result = parts[0]
	for part in parts[1:]:
		result = op("or", result, part, bits=bits)
	return result, out


def shift(lifter, name, value, count):
	"""The result of a shift or a rotation, with its flags set: S, Z and V (the parity) of the result, H and N
	clear, C the last bit out. No flag but RL's and RR's C is an input: MAME shifts at least once."""
	bits = value.bits
	if not isinstance(value, ir.Temp):
		value = lifter.temp(value)
	carry = lifter.temp(ir.Flag("cy")) if name in ("rl", "rr") else None
	if isinstance(count, ir.Const):
		result, out = shifted(name, value, count.value, carry)
		result = lifter.temp(result)
	else:
		count = lifter.temp(count)
		inputs = (value, count) if carry is None else (value, count, op("zext", carry, bits=8))
		result = lifter.temp(op(f"helper:{name}{bits}", *inputs, bits=bits))
		out = op(f"helper:{name}{bits}_carry", *inputs, bits=1)
	lifter.flag("s", bit(result, bits - 1))
	lifter.flag("z", is_zero(result))
	lifter.flag("h", 0)
	lifter.flag("ov", parity_even(result))
	lifter.flag("n", 0)
	lifter.flag("cy", out)
	return result


# ---- the instructions ----

def width(instruction):
	"""The width an instruction works at: its prefix's, else its first register's, else its immediate's."""
	if instruction.size:
		return instruction.size
	for operand in instruction.operands:
		if operand.mode == "register" and operand.size:
			return operand.size
	for operand in instruction.operands:
		if operand.mode == "immediate" and operand.size in (8, 16, 32):
			return operand.size
	# (a memory operand's size is its address's: the data's width is the mnemonic's, a word's ending in w)
	return 16 if instruction.mnemonic.endswith("w") else 8


class Access:
	"""An operand read and written: a register, an immediate, or memory at an address computed once."""

	def __init__(self, lifter, operand, bits):
		self.lifter = lifter
		self.operand = operand
		self.bits = bits
		self.after = None
		if operand.mode == "memory":
			self.address, self.after = lifter.address(operand)

	def read(self):
		operand = self.operand
		if operand.mode == "register":
			value = self.lifter.read_register(operand.reg or operand.text)
			return value if value.bits == self.bits else op("trunc", value, bits=self.bits)
		if operand.mode == "immediate":
			return self.lifter.constant(operand, operand.value, self.bits)
		if operand.mode == "memory":
			return self.lifter.load(self.address, self.bits)
		raise Unsupported(f"read of {operand.mode} {operand.text}")

	def write(self, value):
		operand = self.operand
		if operand.mode == "register":
			self.lifter.write_register(operand.reg or operand.text, value)
		elif operand.mode == "memory":
			self.lifter.store(self.address, value, self.bits)
		else:
			raise Unsupported(f"write of {operand.mode} {operand.text}")

	def done(self):
		self.lifter.finish(self.after)


def push(lifter, value, bits):
	sp = ir.Reg(XSP, 32)
	lifter.emit(ir.SetReg(XSP, op("sub", sp, ir.const(bits // 8, 32), bits=32)))
	lifter.store(ir.Reg(XSP, 32), value, bits)


def pop(lifter, bits):
	value = lifter.load(ir.Reg(XSP, 32), bits)
	lifter.emit(ir.SetReg(XSP, op("add", ir.Reg(XSP, 32), ir.const(bits // 8, 32), bits=32)))
	return value


ARITHMETIC = ("add", "adc", "sub", "sbc", "cp", "and", "or", "xor")


def lift_data(lifter, instruction):
	"""The IR of a data instruction into 'lifter'; False for one whose flow is the builder's (a jump, a call, a
	return, DJNZ); Unsupported for one the lift does not do."""
	mnemonic = instruction.mnemonic
	operands = instruction.operands
	if instruction.flow != dis.FLOW_NORMAL:
		return False
	if mnemonic == "nop":
		return True
	if mnemonic in ("ld", "ldw") and len(operands) == 2 and operands[0].mode in ("register", "memory"):
		bits = 16 if mnemonic == "ldw" else width(instruction)
		destination, source = Access(lifter, operands[0], bits), Access(lifter, operands[1], bits)
		value = source.read()
		source.done()
		destination.write(value)
		destination.done()
		return True
	if mnemonic == "lda":
		address, after = lifter.address(operands[1])
		if after:
			return lift_more(lifter, instruction)
		lifter.write_register(operands[0].reg or operands[0].text, address)
		return True
	if mnemonic in ARITHMETIC and len(operands) == 2:
		bits = width(instruction)
		destination, source = Access(lifter, operands[0], bits), Access(lifter, operands[1], bits)
		a = destination.read()
		b = source.read()
		result = arithmetic(lifter, mnemonic, a, b)
		if mnemonic != "cp" and not (mnemonic in ("and", "or") and same_register(a, b)):
			destination.write(result)
		source.done()
		destination.done()
		return True
	if mnemonic in ("push", "pushw") and len(operands) == 1 and operands[0].mode in ("register", "memory", "immediate"):
		if operands[0].mode == "register" and operands[0].reg in ("SR", "F"):
			return lift_more(lifter, instruction)
		bits = 16 if mnemonic == "pushw" else width(instruction)
		source = Access(lifter, operands[0], bits)
		value = lifter.temp(source.read())
		source.done()
		push(lifter, value, bits)
		return True
	if mnemonic in ("pop", "popw") and len(operands) == 1 and operands[0].mode in ("register", "memory"):
		if operands[0].mode == "register" and operands[0].reg in ("SR", "F"):
			return lift_more(lifter, instruction)
		bits = 16 if mnemonic == "popw" else width(instruction)
		destination = Access(lifter, operands[0], bits)
		value = pop(lifter, bits)
		destination.write(value)
		destination.done()
		return True
	return lift_more(lifter, instruction)


# ---- the rest of the instructions ----

def condition(number):
	"""tlcs900.c's tl_condition_true: a condition code 0-15 as the flags give it."""
	s, z, ov, cy = ir.Flag("s"), ir.Flag("z"), ir.Flag("ov"), ir.Flag("cy")
	less = op("xor", s, ov, bits=1)
	# (the negations as conditions.py writes them: x == 0)
	table = {
		0x0: ir.const(0, 1), 0x8: ir.const(1, 1),
		0x1: less, 0x2: op("or", less, z, bits=1), 0x3: op("or", z, cy, bits=1), 0x4: ov, 0x5: s, 0x6: z, 0x7: cy,
	}
	number &= 0x0F
	if number in table:
		return table[number]
	return op("eq", table[number - 8], ir.const(0, 1), bits=1)


def flags_byte():
	"""F as a byte: the six flags in their bits, and bits 3 and 5 from the SR."""
	value = op("and", op("trunc", ir.Reg(SR_REST, 16), bits=8), ir.const(0xFF & ~FLAG_MASK, 8), bits=8)
	for name, mask in FLAG_BITS.items():
		moved = op("zext", ir.Flag(name), bits=8)
		if mask > 1:
			moved = op("shl", moved, ir.const(mask.bit_length() - 1, 8), bits=8)
		value = op("or", value, moved, bits=8)
	return value


def set_flags_from(lifter, byte, names=FLAGS):
	"""The flags 'names' from their bits of the F byte 'byte'."""
	for name in names:
		lifter.flag(name, bit(byte, FLAG_BITS[name].bit_length() - 1))


SHIFTS = {"rl": "rl", "rr": "rr", "rlc": "rlc", "rrc": "rrc", "sla": "sla", "sra": "sra", "sll": "sla", "srl": "srl",
          "rlw": "rl", "rrw": "rr", "rlcw": "rlc", "rrcw": "rrc", "slaw": "sla", "sraw": "sra", "sllw": "sla", "srlw": "srl"}
REPEATING = {"ldir": ("ldi", 8), "lddr": ("ldd", 8), "ldirw": ("ldi", 16), "lddrw": ("ldd", 16),
             "ldi": ("ldi", 8), "ldd": ("ldd", 8), "ldiw": ("ldi", 16), "lddw": ("ldd", 16),
             "cpir": ("cpi", 8), "cpdr": ("cpd", 8), "cpirw": ("cpi", 16), "cpdrw": ("cpd", 16),
             "cpi": ("cpi", 8), "cpd": ("cpd", 8), "cpiw": ("cpi", 16), "cpdw": ("cpd", 16)}


CODES8 = "WABCDEHL"
CODES16 = ("WA", "BC", "DE", "HL", "IX", "IY", "IZ", "SP")
CODES32 = ("XWA", "XBC", "XDE", "XHL", "XIX", "XIY", "XIZ", "XSP")


class Renamed:
	"""An operand with another register's name (the rest as the original's)."""

	def __init__(self, operand, name, size):
		self.mode, self.form, self.reg, self.text, self.size = "register", "", name, name, size
		self.index, self.disp, self.value = "", 0, 0


def widened(operand, bits):
	"""MUL's and DIV's destination: the register twice the source's width that holds the one MAME's disassembler
	names at the source's width (MUL A,n multiplies into WA, DIV L,n divides HL)."""
	if operand.mode != "register" or operand.size == bits * 2:
		return operand
	name = (operand.reg or operand.text).upper()
	if bits == 8:
		match = re.fullmatch(r"(Q|R)?([WABCDEHL])([0-3])?", name)
		if match:
			pair = next(pair for pair in PAIRS if match.group(2) in pair)
			return Renamed(operand, (match.group(1) or "") + pair + (match.group(3) or ""), 16)
		match = re.fullmatch(r"(Q)?(IX|IY|IZ|SP)[LH]", name)
		if match:
			return Renamed(operand, (match.group(1) or "") + match.group(2), 16)
	if bits == 16:
		match = re.fullmatch(r"(WA|BC|DE|HL|IX|IY|IZ|SP)", name)
		if match:
			return Renamed(operand, "X" + name, 32)
		match = re.fullmatch(r"R(WA|BC|DE|HL)([0-3])", name)
		if match:
			return Renamed(operand, "X" + match.group(1) + match.group(2), 32)
	raise Unsupported(f"the destination {name} at {bits} bits")


def lift_more(lifter, instruction):
	mnemonic = instruction.mnemonic
	operands = instruction.operands

	if mnemonic in ("inc", "dec", "incw", "decw"):
		# INC/DEC #3,dst: the count (0 is 8); a byte or memory sets the flags of ADD/SUB but keeps C; a word or a
		# long register sets none
		bits = 16 if mnemonic.endswith("w") else width(instruction)
		count = operands[0].value or 8
		destination = Access(lifter, operands[1], bits)
		a = destination.read()
		b = ir.const(count, bits)
		operation = "add" if mnemonic.startswith("inc") else "sub"
		if destination.operand.mode == "register" and bits != 8:
			result = op(operation, a, b, bits=bits)
		else:
			result = arithmetic(lifter, operation, a, b, carry=False)
		destination.write(result)
		return True
	if mnemonic == "neg":
		bits = width(instruction)
		destination = Access(lifter, operands[0], bits)
		destination.write(arithmetic(lifter, "sub", ir.const(0, bits), destination.read()))
		return True
	if mnemonic == "cpl":
		bits = width(instruction)
		destination = Access(lifter, operands[0], bits)
		destination.write(op("xor", destination.read(), ir.const(ir.MASKS[bits], bits), bits=bits))
		lifter.flag("h", 1)
		lifter.flag("n", 1)
		return True
	if mnemonic in ("extz", "exts"):
		bits = width(instruction)
		destination = Access(lifter, operands[0], bits)
		half = op("trunc", destination.read(), bits=bits // 2)
		if mnemonic == "extz":
			destination.write(op("zext", half, bits=bits))
		else:
			destination.write(op("sext", half, ir.const(bits // 2, 8), bits=bits))
		return True
	if mnemonic == "scc":
		bits = width(instruction)
		destination = Access(lifter, operands[1], bits)
		destination.write(op("zext", condition(operands[0].value), bits=bits))
		return True
	if mnemonic in ("bit", "set", "res", "chg"):
		bits = width(instruction)
		destination = Access(lifter, operands[1], bits)
		value = destination.read()
		number = operands[0].value & (7 if bits == 8 else 15)
		mask = ir.const(1 << number, bits)
		if mnemonic == "bit":
			value = value if isinstance(value, ir.Temp) else lifter.temp(value)
			lifter.flag("z", is_zero(op("and", value, mask, bits=bits)))
			lifter.flag("h", 1)
			lifter.flag("n", 0)
		elif mnemonic == "set":
			destination.write(op("or", value, mask, bits=bits))
		elif mnemonic == "res":
			destination.write(op("and", value, ir.const(~(1 << number) & ir.MASKS[bits], bits), bits=bits))
		else:
			destination.write(op("xor", value, mask, bits=bits))
		return True
	if mnemonic in ("ldcf", "stcf", "andcf", "orcf", "xorcf"):
		bits = width(instruction) if operands[1].mode == "register" else 8
		mask_bits = 7 if bits == 8 else 15
		target = Access(lifter, operands[1], bits)
		value = target.read()
		if operands[0].mode == "immediate":
			number = ir.const(operands[0].value & mask_bits, bits)
		else:
			number = op("zext", op("and", lifter.read_register(operands[0].reg or operands[0].text),
			                       ir.const(mask_bits, 8), bits=8), bits=bits)
		chosen = op("trunc", op("shr", value, number, bits=bits), bits=1)
		carry = ir.Flag("cy")
		if mnemonic == "ldcf":
			lifter.flag("cy", chosen)
		elif mnemonic == "andcf":
			lifter.flag("cy", op("and", chosen, carry, bits=1))
		elif mnemonic == "orcf":
			lifter.flag("cy", op("or", chosen, carry, bits=1))
		elif mnemonic == "xorcf":
			lifter.flag("cy", op("xor", chosen, carry, bits=1))
		else:
			mask = op("shl", ir.const(1, bits), number, bits=bits)
			cleared = op("and", value, op("xor", mask, ir.const(ir.MASKS[bits], bits), bits=bits), bits=bits)
			placed = op("shl", op("zext", carry, bits=bits), number, bits=bits)
			target.write(op("or", cleared, placed, bits=bits))
		return True
	if mnemonic == "rcf":
		lifter.flag("h", 0)
		lifter.flag("n", 0)
		lifter.flag("cy", 0)
		return True
	if mnemonic == "scf":
		lifter.flag("h", 0)
		lifter.flag("n", 0)
		lifter.flag("cy", 1)
		return True
	if mnemonic == "ccf":
		lifter.flag("n", 0)
		lifter.flag("cy", op("xor", ir.Flag("cy"), ir.const(1, 1), bits=1))
		return True
	if mnemonic == "zcf":
		lifter.flag("n", 0)
		lifter.flag("cy", op("xor", ir.Flag("z"), ir.const(1, 1), bits=1))
		return True
	if mnemonic == "ex" and len(operands) == 2 and operands[0].mode == "register" and operands[0].reg == "F":
		old = [lifter.temp(ir.Flag(name)) for name in FLAGS]
		alt = [lifter.temp(ir.Flag(name)) for name in ALT_FLAGS]
		rest = lifter.temp(op("and", op("trunc", ir.Reg(SR_REST, 16), bits=8), ir.const(0xFF & ~FLAG_MASK, 8), bits=8))
		alt_rest = lifter.temp(ir.Reg(F_ALT_REST, 8))
		for name, value in zip(FLAGS, alt):
			lifter.flag(name, value)
		for name, value in zip(ALT_FLAGS, old):
			lifter.flag(name, value)
		lifter.emit(ir.SetReg(SR_REST, op("or", op("and", ir.Reg(SR_REST, 16), ir.const(0xFF00, 16), bits=16),
		                                  op("zext", alt_rest, bits=16), bits=16)))
		lifter.emit(ir.SetReg(F_ALT_REST, rest))
		return True
	if mnemonic == "ex" and len(operands) == 2:
		bits = width(instruction)
		first, second = Access(lifter, operands[0], bits), Access(lifter, operands[1], bits)
		a = lifter.temp(first.read())
		b = lifter.temp(second.read())
		first.write(b)
		second.write(a)
		return True
	if mnemonic in ("mul", "muls"):
		# MUL RR,src: the low half of RR times the source (signed for MULS), the product all of RR
		bits = instruction.size or width(instruction)
		destination = Access(lifter, widened(operands[0], bits), bits * 2)
		source = Access(lifter, operands[1], bits)
		low = op("trunc", destination.read(), bits=bits)
		factor = source.read()
		if mnemonic == "mul":
			product = op("mul", op("zext", low, bits=bits * 2), op("zext", factor, bits=bits * 2), bits=bits * 2)
		else:
			product = op("mul", op("sext", low, ir.const(bits, 8), bits=bits * 2),
			             op("sext", factor, ir.const(bits, 8), bits=bits * 2), bits=bits * 2)
		destination.write(product)
		return True
	if mnemonic in SHIFTS:
		bits = 16 if mnemonic.endswith("w") else width(instruction)
		if len(operands) == 1:
			count, target = ir.const(1, 8), Access(lifter, operands[0], bits)
		elif operands[0].mode == "immediate":
			count, target = ir.const(operands[0].value, 8), Access(lifter, operands[1], bits)
		else:
			count = lifter.read_register(operands[0].reg or operands[0].text)
			target = Access(lifter, operands[1], bits)
		target.write(shift(lifter, SHIFTS[mnemonic], target.read(), count))
		return True
	if mnemonic in ("div", "divs"):
		bits = instruction.size or width(instruction)
		destination = Access(lifter, widened(operands[0], bits), bits * 2)
		source = Access(lifter, operands[1], bits)
		# (V is the only flag it changes: the quotient does not fit, or the divisor is 0)
		dividend, divisor = lifter.temp(destination.read()), lifter.temp(source.read())
		name = f"{mnemonic}{bits}"
		result = lifter.temp(op(f"helper:{name}", dividend, divisor, bits=bits * 2))
		lifter.flag("ov", op(f"helper:{name}_overflow", dividend, divisor, bits=1))
		destination.write(result)
		return True
	if mnemonic == "daa":
		destination = Access(lifter, operands[0], 8)
		# C, H and N say what was added or taken away before it: the digits' correction, and the new C and H; N
		# stays
		inputs = [lifter.temp(destination.read())] + [lifter.temp(ir.Flag(name)) for name in ("cy", "h", "n")]
		result = lifter.temp(op("helper:daa", *inputs, bits=8))
		lifter.flag("s", bit(result, 7))
		lifter.flag("z", is_zero(result))
		lifter.flag("h", op("helper:daa_half_carry", *inputs, bits=1))
		lifter.flag("ov", parity_even(result))
		lifter.flag("cy", op("helper:daa_carry", *inputs, bits=1))
		destination.write(result)
		return True
	if mnemonic in REPEATING:
		kind, bits = REPEATING[mnemonic]
		step = ir.const(bits // 8, 32)
		forward = kind in ("ldi", "cpi")
		# the pointers: the register the prefix names the source, the one before it the destination (83: XHL to XDE)
		code = (instruction.prefix or 0x83) & 0x07
		source_name, destination_name = CODES32[code], CODES32[code - 1]
		bc = lifter.temp(op("sub", lifter.read_register("BC"), ir.const(1, 16), bits=16))
		repeats = mnemonic.endswith(("r", "rw"))
		if kind in ("ldi", "ldd"):
			value = lifter.load(lifter.read_register(source_name), bits)
			lifter.store(lifter.read_register(destination_name), value, bits)
			change = "add" if forward else "sub"
			lifter.write_register(destination_name, op(change, lifter.read_register(destination_name), step, bits=32))
			lifter.write_register(source_name, op(change, lifter.read_register(source_name), step, bits=32))
			lifter.write_register("BC", bc)
			lifter.flag("h", 0)
			lifter.flag("n", 0)
			lifter.flag("ov", op("ne", bc, ir.const(0, 16), bits=1))
			lifter.repeat = op("ne", bc, ir.const(0, 16), bits=1) if repeats else None
		else:
			a = lifter.read_register("A" if bits == 8 else "WA")
			value = lifter.load(lifter.read_register(source_name), bits)
			result = lifter.temp(op("sub", a, value, bits=bits))
			lifter.write_register(source_name, op("add" if forward else "sub", lifter.read_register(source_name), step, bits=32))
			lifter.write_register("BC", bc)
			lifter.flag("s", bit(result, bits - 1))
			lifter.flag("z", is_zero(result))
			lifter.flag("h", 0)
			lifter.flag("ov", op("ne", bc, ir.const(0, 16), bits=1))
			lifter.flag("n", 1)
			if repeats:
				lifter.repeat = op("and", op("ne", bc, ir.const(0, 16), bits=1),
				                   op("ne", result, ir.const(0, bits), bits=1), bits=1)
		return True
	if mnemonic in ("push", "pop") and len(operands) == 1 and operands[0].mode == "register" and 			(operands[0].reg or operands[0].text) in ("SR", "F"):
		name = operands[0].reg or operands[0].text
		if mnemonic == "push" and name == "F":
			push(lifter, lifter.temp(flags_byte()), 8)
		elif mnemonic == "push":
			high = op("and", ir.Reg(SR_REST, 16), ir.const(0xFF00, 16), bits=16)
			push(lifter, lifter.temp(op("or", high, op("zext", flags_byte(), bits=16), bits=16)), 16)
		else:
			# POP SR: the flags and the rest of the SR, the register bank its RFP's, and the interrupts checked
			# again (tl_op_POPWSR); POP F: the flags and F's bits 3 and 5
			bits = 16 if name == "SR" else 8
			value = pop(lifter, bits)
			set_flags_from(lifter, op("trunc", value, bits=8) if bits == 16 else value)
			if bits == 16:
				lifter.emit(ir.SetReg(SR_REST, value))
				lifter.emit(ir.Effect("sr_written"))
			else:
				lifter.emit(ir.SetReg(SR_REST, op("or", op("and", ir.Reg(SR_REST, 16), ir.const(0xFF00, 16), bits=16),
				                                  op("zext", value, bits=16), bits=16)))
		return True
	if mnemonic == "ldc":
		bits = width(instruction)
		if operands[0].mode == "control_register":
			value = lifter.read_register(operands[1].reg or operands[1].text)
			lifter.emit(ir.Effect(f"ldc_write{bits}", (ir.const(operands[0].value, 8), value)))
		else:
			lifter.write_register(operands[0].reg or operands[0].text,
			                      op(f"helper:ldc_read{bits}", ir.const(operands[1].value, 8), bits=bits))
		return True
	if mnemonic == "ei":
		lifter.emit(ir.Effect("ei", (ir.const(operands[0].value & 7, 8),)))
		return True
	if mnemonic == "ldf":
		lifter.emit(ir.Effect("ldf", (ir.const(operands[0].value & 7, 8),)))
		return True
	if mnemonic == "halt":
		lifter.emit(ir.Effect("halt"))
		return True
	if mnemonic == "normal":
		# 01 is NORMAL on the TLCS-900/L; the TLCS-900/H's core has none there (MAME's op_DB): nothing happens
		return True
	raise Unsupported(instruction.text)
