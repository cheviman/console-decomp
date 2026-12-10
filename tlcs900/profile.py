# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        profile.py
Description: the TLCS-900/H as arcade-decomp's decompiler passes see a processor (decompiler/cpu.py's Profile)
Version:     0.1.0
Created:     29-11-2026
Modified:    29-11-2026
Author:      Sebastian Toyos

The registers tlcs900/lift.py lifts to: the four banks' XWA, XBC, XDE, XHL (0-15), XIX, XIY, XIZ (16-18), the
stack pointer XSP (19, which the passes keep apart), the SR's bits other than the flags (20) and F's copy's bits 3
and 5 (21); the flags z, s, ov, cy, h, n and their copies for EX F,F'. A call pushes a 4-byte return address. The
effects where interrupts may run are the frame waits, HALT, SWI (its handler), EI and a POP SR (the core checks
the interrupts after them). The functions' C names of the registers are lift.NAMES'.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "core"))
from decompiler import cpu, stack  # noqa: E402

from tlcs900 import lift  # noqa: E402

# (and the passes' own two: SP where a function's stack stays in memory, and whether a call returned for its
# caller too: decompiler/stack.py)
REGISTERS = tuple(range(19)) + (lift.SR_REST, lift.F_ALT_REST, stack.MEMORY_SP, stack.LEFT_CALLER)
BITS = {**lift.REGISTER_BITS, stack.MEMORY_SP: 32, stack.LEFT_CALLER: 32}

TLCS900 = cpu.Profile(
	name="tlcs900",
	registers=REGISTERS,
	sp=lift.XSP,
	address_bits=32,
	flags=lift.FLAGS + lift.ALT_FLAGS,
	return_address_bytes=4,
	interrupt_effects=("frame_wait", "halt", "swi", "interrupt_check", "sr_written"),
	result_register=None,
	register_bits={index: BITS[index] for index in REGISTERS},
	register_names={**lift.NAMES, stack.LEFT_CALLER: "left_caller", stack.MEMORY_SP: "memory_sp"},
	flag_names={"z": "zero", "s": "negative", "ov": "overflow", "cy": "carry", "h": "half_carry", "n": "subtract",
	            "z_alt": "zero_alt", "s_alt": "negative_alt", "ov_alt": "overflow_alt", "cy_alt": "carry_alt",
	            "h_alt": "half_carry_alt", "n_alt": "subtract_alt"},
	variable_names={**{index: name for index, name in lift.NAMES.items() if index != lift.XSP},
	                stack.LEFT_CALLER: "left_caller", stack.MEMORY_SP: "memory_sp"},
	invalid_jump="ngp_invalid_jump",
)
