# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        flag_joins.py
Description: a conditional jump that several blocks reach, each with the flags it set itself, done by each of
             them
Version:     0.1.0
Created:     17-12-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

The compiler joins the ends of two tests that branch the same way: "test ecx, ecx; jmp L" in one block,
"test eax, eax" running on into L in another, and at L the "je" both share. The flags at L are then two
blocks' (the core's conditions.recover reads them from a block's own statements or from its one way in),
so the C kept them as a variable: "zero = ecx == 0u; ... zero = MEM32(p) == 0u; ... if (zero == 0u)".
Where every way into such a jump is a jump to it or running on into it from an instruction that does not
branch, each of those blocks does the jump itself (function.Builder.go), as the x87's "jp" is done
(joins_of), and its condition is its own test's: the C is "if (ecx != 0u)" and "if (MEM32(p) != 0u)",
which the structuring joins as C's "||" or "&&". The jump itself is no block any more; nothing else
changes: the flags each block sets are the ones the shared jump read on that way.

The flags that statements read, not branches, are the core's to fold (conditions.py), with the option
decompile.py turns on for the x86, FLAG_READS: a flag an instruction reads is read as the compare its block
made ("cmp a, b; sbb eax, eax" is eax - eax - (a < b), not "carry = a < b" and then "- carry"; "setg"'s
negative ^ overflow is a > b). Not DIRECT_FLAGS (a flag no compare explains read as what set it): tried on
17-12-2026, it made "neg ecx"'s carry a temporary of its own (t1 = ecx; ... (t1 != 0u)), put an sbb's own
carry helper into the sum after it, and took 5 local lines of symbols.txt out of the C.
"""
from . import disassembler as dis
from .lift import CONDITIONS


def shared(instruction):
    """Whether 'instruction' is a conditional jump on the integer flags (lift.CONDITIONS: not "jp" and "jnp",
    which the x87's joins have, nor "jecxz" and "loop") that the blocks before it can do themselves."""
    return instruction.flow == dis.FLOW_BRANCH and instruction.mnemonic[1:] in CONDITIONS
