# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        carry_idioms.py
Description: MSVC's branch-free carry idioms lifted as the C expressions they stand for
Version:     0.1.0
Created:     17-12-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

MSVC makes "x != 0 ? K : L" and its kin without a branch, through the carry:

    neg x; sbb r, r             r = x != 0 ? -1 : 0     (neg sets CF where x is not 0)
    cmp a, b; sbb r, r          r = a < b ? -1 : 0
    ...; and r, K; add r, L     r = c ? K + L : L       (a select)
    ...; neg r                  r = c                   (a bool)
    ...; inc r                  r = c ? 0 : 1
    sbb r, r; sbb r, -1         r = c ? -1 : 1          (strcmp's result)

lift.py lifts "sbb r, r" as R - R - CF, which reads R, and the carry "neg" sets is no compare the core's
conditions.py reads (with FLAG_READS it reads a compare's), so the C had "carry = x != 0u; x = 0u - x;
x = (x - x - carry) & K". Here, in one block, as function.Builder lifts it (rewrite, after the statements
lift.py made for each instruction):

- "sbb r, r" does not read R: R - R is 0 whatever R holds, as lift.py's "xor r, r". R = 0 - CF, and the carry
  it leaves is the one it read (0 - 0 - c borrows exactly when c is 1), its overflow clear.
- The carry an instruction reads (adc, sbb) is what set it, where the last instruction of the block to set CF
  is a "neg" (CF: the value before it is not 0) or an "sbb r, r", with nothing in between that writes CF:
  any other instruction that sets it, anything that is no data instruction (a call), and the block's start
  end what is known. A compare's carry is left to the core (FLAG_READS); a carry from another block stays a
  flag.
- A register "sbb r, r" sets holds "c ? -1 : 0". An instruction that writes it back from what it reads of it,
  constants, values read once (a register, memory) and that carry (and, or, xor, add, sub, inc, dec, neg, not,
  "sbb r, -1") makes it "c ? A : B", each arm worked out with c taken as 1 or as 0; where both arms are
  constants or values read once, the register is written as that select: "c ? 7u : 1u", "c ? ecx : 0u",
  and "c ? 1 : 0" is c itself ("neg x; sbb r, r; neg r": r = x != 0u). The flags each instruction sets are
  still lift.py's, of the same value.
"""
from decompiler import expressions, structure
from v60 import ir

CY = ir.Flag("cy")
SELECT_OPS = ("and", "or", "xor", "add", "sub", "inc", "dec", "neg", "not", "sbb", "adc")


class Known:
    """What holds in the block so far, after the instructions lifted in it."""

    def __init__(self):
        self.carry = None      # CF, as a 1-bit expression of temporaries, where an idiom's (above); else None
        self.selects = {}      # a 32-bit register's index -> (c, yes, no): it holds "c ? yes : no"
        self.negations = {}    # an "sbb r, r"'s carry -> the opposite condition, as it held there

    def clear(self):
        self.carry = None
        self.selects = {}
        self.negations = {}


def same_register(instruction):
    ops = instruction.operands
    return len(ops) == 2 and ops[0].kind == "reg" and ops[1].kind == "reg" and ops[0].reg == ops[1].reg


def lift_sbb_self(lifter, instruction, known):
    """"sbb r, r" as 0 - CF: R is not read. Replaces what lift.py made for it."""
    op = instruction.operands[0]
    bits = op.bits
    lifter.statements = []
    value = known.carry if known.carry is not None else CY
    carry = lifter.temp(value, "carry_in")
    negation = structure.negate(value)
    if reads(negation):
        negation = lifter.temp(negation, "no_carry")    # (read where the carry is: the core's FLAG_READS reads it)
    known.negations[carry] = negation
    result = lifter.temp(ir.op("sub", (ir.const(0, bits), ir.zext(carry, bits)), bits), "result")
    lifter.emit(ir.SetFlag("cy", carry))
    lifter.emit(ir.SetFlag("ov", ir.const(0, 1)))
    lifter.set_sz(result)
    lifter.write(op, result)
    known.carry = carry
    index, low, width = lifter.register(op.reg)
    known.selects.pop(index, None)
    if width == 32:
        known.selects[index] = (carry, ir.const(0xFFFFFFFF), ir.const(0))


def reads(node):
    """Whether 'node' reads a register, memory or a flag (not only temporaries and constants)."""
    return any(isinstance(part, (ir.Reg, ir.Load, ir.Flag)) for part in ir.walk(node))


def written_as(c, yes, no, known):
    """The value "c ? yes : no" as C writes it best."""
    one, zero = ir.const(1), ir.const(0)
    if yes == one and no == zero:
        return ir.zext(c, 32)
    if yes == zero and no == one and c in known.negations:
        return ir.zext(known.negations[c], 32)
    if yes == ir.const(0xFFFFFFFF) and no == zero:
        return ir.op("sub", (zero, ir.zext(c, 32)), 32)
    if yes == zero and no == ir.const(0xFFFFFFFF):
        return ir.op("sub", (ir.zext(c, 32), one), 32)
    return ir.op("select", (c, yes, no), 32)


def simple(value):
    """A constant or a value read once (a temporary): what an arm of a select may be."""
    return isinstance(value, (ir.Const, ir.Temp))


COMMUTING = ("and", "or", "xor", "add", "mul")


def ordered(node):
    """A constant first in an operation that commutes goes second, where the core's simplify folds it."""
    if isinstance(node, ir.Op) and node.name in COMMUTING and isinstance(node.args[0], ir.Const) \
            and not isinstance(node.args[1], ir.Const):
        return ir.Op(node.name, (node.args[1], node.args[0]), node.bits)
    return None


def arms(statements, value, index, select):
    """(yes, no) of 'value', which the instruction's 'statements' work out, where register 'index' holds
    'select' before it; None where an arm is no simple value or the value does not come from the register."""
    c, yes, no = select
    defined = {statement.temp: statement.value for statement in statements if isinstance(statement, ir.SetTemp)}
    found = []

    def arm(node, held, carry):
        def change(current):
            if current == ir.Reg(index):
                found.append(True)
                return held
            if current == c:
                found.append(True)
                return ir.const(carry, 1)
            if isinstance(current, ir.Temp) and current in defined:
                inner = arm(defined[current], held, carry)
                # a register or memory the instruction reads (and ecx): the temporary that holds it
                return current if reads(inner) else inner
            return None
        return expressions.simplify(ir.rebuild(ir.rebuild(node, change), ordered))
    worked = (arm(value, yes, 1), arm(value, no, 0))
    if not found or not all(simple(part) and part.bits == 32 for part in worked):
        return None
    return worked


def rewrite(lifter, instruction, known):
    """The statements lift.py (or x87.py) made in 'lifter' for 'instruction', a data instruction, with the
    idioms above written as their C; 'known' then says what holds after it."""
    statements = lifter.statements
    if instruction.mnemonic == "sbb" and same_register(instruction):
        lift_sbb_self(lifter, instruction, known)
        return
    if known.carry is not None and instruction.mnemonic in ("adc", "sbb"):
        for statement in statements:
            if isinstance(statement, ir.SetTemp) and statement.value == CY:
                statement.value = known.carry     # the carry_in lift.py read
                break
    written = [statement for statement in statements if isinstance(statement, ir.SetReg)]
    for statement in written:
        select = known.selects.pop(statement.index, None)
        if select is None or instruction.mnemonic not in SELECT_OPS or len(written) != 1 \
                or not isinstance(statement.value, ir.Temp):
            continue
        result = next((each for each in statements if isinstance(each, ir.SetTemp) and each.temp == statement.value),
                      None)
        found = arms(statements, result.value, statement.index, select) if result is not None else None
        if found is None:
            continue
        yes, no = found
        result.value = written_as(select[0], yes, no, known)
        known.selects[statement.index] = (select[0], yes, no)
    # what the instruction left in CF
    sets = [statement for statement in statements if isinstance(statement, ir.SetFlag) and statement.name == "cy"]
    if sets:
        known.carry = sets[-1].value if instruction.mnemonic == "neg" else None

