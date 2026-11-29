# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        port_ops.py
Description: MAME 0.289's TLCS-900 operations (tlcs900/mame/900tbl.hxx) in C: writes ngp/runtime/src/tlcs900.c,
             the operations the translated program calls, on the runtime's tlcs900_t (ngp/tlcs900.h)
Version:     0.1.0
Created:     28-11-2026
Modified:    28-11-2026
Author:      Sebastian Toyos

Usage: py tlcs900/port_ops.py [--check]   (from console-decomp's root; --check: the file written is the one there)

The C is the C++'s, statement for statement: every function of 900tbl.hxx before prepare_operands (the flags'
arithmetic, the register accessors, condition_true and the 392 op_ handlers) becomes a C function on the CPU
(tlcs900_t *c, its members MAME's without the m_), prefixed tl_; a call of one of them, of the bus (RDMEM,
WRMEM and their word and long forms, which the host's tlcs900_t gives as byte accesses, the lowest address
first, as MAME's 8-bit space splits them) or of a cycle count of the TLCS-900/H's (tlcs900h_device's overrides,
constants here) takes the CPU first. The decode (prepare_operands and the prefix handlers op_80 to op_F0) is not
here: tlcs900/translate.py works it out from each instruction's bytes (tlcs900/stage.py), and the operation it
calls finds its operands where MAME's decode leaves them (c->ea1, c->imm2, c->p1_reg8...). op_LDX, the one
operation that reads its own bytes, is the translator's too.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "tlcs900" / "mame" / "900tbl.hxx"
TARGET = ROOT / "ngp" / "runtime" / "src" / "tlcs900.c"
OPERATIONS = ROOT / "ngp" / "runtime" / "include" / "ngp" / "tlcs900_ops.h"

# tlcs900h_device's cycle counts (tlcs900.h)
CYCLES = {
	"tlcs900_gpr_cycles": "1", "tlcs900_mem_index_cycles": "1", "tlcs900_mem_absolute_8_cycles": "1",
	"tlcs900_mem_absolute_16_cycles": "2", "tlcs900_mem_absolute_24_cycles": "3",
	"tlcs900_mem_gpr_indirect_cycles": "1", "tlcs900_mem_gpr_index_cycles": "3",
	"tlcs900_mem_gpr_reg_index_cycles": "3", "tlcs900_mem_indirect_prepost_cycles": "1",
	"tlcs900_ldxx_repeat_cycles": "(-1)", "tlcs900_jp_true_cycles": "3", "tlcs900_call_true_cycles": "8",
	"tlcs900_djnz_true_cycles": "2",
}
BUS = ("RDMEM", "RDMEMW", "RDMEML", "WRMEM", "WRMEMW", "WRMEML", "RDOP")
DEFINITION = re.compile(r"^(\w[\w\s\*]*?)\s*\b(?:tlcs900_device|tlcs900h_device)::(\w+)\s*\((.*)\)\s*$")

HEADER = """/**
 *    Name:        tlcs900.c
 *    Description: the TLCS-900/H's operations in C, for the translated program (ngp/tlcs900.h)
 *    Author:      Sebastian Toyos (the port); Wilbert Pol (MAME's 900tbl.hxx)
 *
 *    license:BSD-3-Clause
 *    copyright-holders:Wilbert Pol
 *    Written by console-decomp's tlcs900/port_ops.py from MAME 0.289's tlcs900/900tbl.hxx: every function
 *    before its decode, statement for statement, on the host's tlcs900_t. Do not edit: change port_ops.py.
 */

#include <stdlib.h>
#include "ngp/tlcs900.h"

#define FLAG_CF 0x01
#define FLAG_NF 0x02
#define FLAG_VF 0x04
#define FLAG_HF 0x10
#define FLAG_ZF 0x40
#define FLAG_SF 0x80

#define tl_logerror(c, ...) ((void)(c))
#define tl_tlcs900_shift_cycles(c, n) ((n) / 4)
/* op_LDX reads its own bytes: the translator writes it, and never calls tl_op_LDX */
#define tl_RDOP(c) (abort(), 0)
"""


def port(text):
	"""900tbl.hxx's functions before prepare_operands, in C: (the C, the operations' names)."""
	lines = text.splitlines()
	end = next(i for i, line in enumerate(lines) if "::prepare_operands" in line)
	start = next(i for i, line in enumerate(lines) if "::condition_true" in line)
	body = lines[start:end]
	members = set()
	for line in body:
		match = DEFINITION.match(line)
		if match:
			members.add(match.group(2))
	names = members | set(CYCLES) | set(BUS) | {"tlcs900_shift_cycles", "logerror"}
	out, operations, prototypes = [], [], []
	call = re.compile(r"\b(" + "|".join(sorted(names, key=len, reverse=True)) + r")\s*\(\s*(\)?)")
	for line in body:
		match = DEFINITION.match(line)
		if match:
			kind, name, arguments = match.group(1).strip(), match.group(2), match.group(3).strip()
			kind = re.sub(r"\bPAIR\b", "tl_pair", kind)
			arguments = "tlcs900_t *c" + (", " + arguments if arguments and arguments != "void" else "")
			if name.startswith("op_"):
				operations.append(name)
				line = f"void tl_{name}({arguments})"
			else:
				line = f"{kind} tl_{name}({arguments})"
			prototypes.append(line + ";")
			out.append(line)
			continue
		for cycles, value in CYCLES.items():
			line = re.sub(r"\b" + cycles + r"\s*\(\s*\)", value, line)
		line = call.sub(lambda m: f"tl_{m.group(1)}(c)" if m.group(2) else f"tl_{m.group(1)}(c, ", line)
		line = re.sub(r"\bm_(\w+)", r"c->\1", line)
		line = line.replace("nullptr", "NULL")
		line = re.sub(r"\bPAIR\b", "tl_pair", line)
		out.append(line)
	return "\n".join(out) + "\n", operations, prototypes


def main():
	text, operations, prototypes = port(SOURCE.read_text(encoding="utf-8"))
	internal = [p for p in prototypes if not p.startswith("void tl_op_")]
	written = HEADER + "\n" + "\n".join(internal) + "\n\n" + text
	declared = ("/* The TLCS-900/H's operations (tlcs900.c): written by console-decomp's tlcs900/port_ops.py */\n"
		"#ifndef NGP_TLCS900_OPS_H\n#define NGP_TLCS900_OPS_H\n\n"
		+ "\n".join(f"void tl_{name}(tlcs900_t *c);" for name in operations) + "\n\n#endif\n")
	if "--check" in sys.argv:
		same = TARGET.read_text(encoding="utf-8") == written and OPERATIONS.read_text(encoding="utf-8") == declared
		print(f"{TARGET.name}, {OPERATIONS.name}: {'the same' if same else 'differ'} ({len(operations)} operations)")
		sys.exit(0 if same else 1)
	TARGET.write_text(written, encoding="utf-8", newline="\n")
	OPERATIONS.write_text(declared, encoding="utf-8", newline="\n")
	print(f"{TARGET}: {len(operations)} operations, {len(prototypes) - len(operations)} other functions")


if __name__ == "__main__":
	main()
