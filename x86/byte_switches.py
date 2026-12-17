"""
Description: a switch through two of the XBE's tables (MSVC's sparse switch: "cmp REG, N; ja past; movzx IDX,
byte [REG + bytes]; jmp [IDX*4 + table]"), written on the index the original bounds, its cases the index's
numbers, the ones that reach one case under one label; no table of the original's is read for it.
Version: 0.1

The core writes a switch on the index a jump table is read with (emit.switch_index), from the words of the
table the x86 writer opens (X86Emitter.open_table, of disassembler.Program.index_tables). A sparse switch's
jump table is read by a byte of a table of its own, so index_tables leaves it out, and the C had the case
labels' addresses: jump_target = MEM32(MEM8(x + bytes) * 4u + table), case 0x10FA58u. Here each number N of
the index the compare lets through (0 to N) goes where its byte's entry of the jump table goes. The compare
stays the if around the switch, as for the core's switches on an index: the switch has no default, as the
index never gets past the compare (with emit.CHECKED_JUMPS, the checks' build, it has the core's).

Where the byte was read into a register of its own (an output, or a variable whose address is handed to a
call), the switch goes on the index as long as nothing between the read and the switch sets a register the
index is made of or writes anything; where the read is the one that changes the index (eax = MEM8(eax +
bytes)), it goes on the byte, with the jump table's numbers, and the byte's read stays.
"""

from decompiler import emit
from v60 import ir

WRAPPERS = ("zext", "fits", "trunc")
# what may come between the byte's read and the switch, as emit's index_switch_across has it: a statement of
# these kinds writes no memory
QUIET = (ir.SetReg, ir.SetTemp, ir.SetFlag, ir.SetStack)


def stripped(node):
    while isinstance(node, ir.Op) and node.name in WRAPPERS:
        node = node.args[0]
    return node


def compared(before, jump):
    """How many numbers the compare before a sparse switch's 'jump' lets through to its byte table: N + 1 for
    "cmp REG, N", REG the register the byte is read by ("movzx IDX, byte [REG + bytes]", the last instruction
    before the jump but a push); None where there is none. As disassembler.Program.jump_table finds them,
    from the instructions as the writer has them ('before': the ones before the jump)."""
    index = jump.operands[0].index
    load = next((instruction for instruction in reversed(before) if instruction.mnemonic != "push"), None)
    if load is None or load.mnemonic != "movzx" or len(load.operands) != 2:
        return None
    target, source = load.operands
    if target.kind != "reg" or target.reg != index or source.kind != "mem" or source.bits != 8 \
            or source.base is None or source.index is not None or source.segment \
            or source.disp != jump.byte_table:
        return None
    for instruction in reversed(before):
        if instruction.mnemonic == "cmp" and len(instruction.operands) == 2 \
                and instruction.operands[0].kind == "reg" and instruction.operands[0].reg == source.base \
                and instruction.operands[1].kind == "imm":
            return instruction.operands[1].imm + 1
    return None


def tables(program, functions):
    """{a jump table's address: (its byte table's address, the byte table's numbers, the jump table's
    entries)} of the sparse switches of 'functions' (entry -> the function as lifted, those with a switch):
    as many numbers as the compare lets through, each an entry of the jump table, and the entries as many as
    the numbers' largest says (a table the compare does not bound, D3D_LazySetTextureTransform's, is left
    out). A table two jumps read differently is left out too."""
    found, twice = {}, set()
    for entry, function in functions.items():
        if not any(isinstance(block.end, ir.Switch) for block in function.blocks.values()):
            continue
        decoded = program.function(entry)
        order = sorted(decoded.instructions)
        for position, address in enumerate(order):
            jump = decoded.instructions[address]
            if jump.table is None or jump.byte_table is None:
                continue
            count = compared([decoded.instructions[at] for at in order[max(0, position - 6):position]], jump)
            numbers = program.read(jump.byte_table, count) if count is not None and count <= 1024 else None
            if not numbers or max(numbers) + 1 != len(jump.targets):
                continue
            sparse = (jump.byte_table, tuple(numbers), tuple(jump.targets))
            if found.setdefault(jump.table, sparse) != sparse:
                twice.add(jump.table)
    return {table: sparse for table, sparse in found.items() if table not in twice}


def byte_read(node, byte_table):
    """The index of 'node' where it is a read of 'byte_table' by an index (MEM8(index + bytes)), else None."""
    node = stripped(node)
    if isinstance(node, ir.Load) and node.bits == 8 and isinstance(node.address, ir.Op) \
            and node.address.name == "add":
        left, right = node.address.args
        base, index = (left, right) if isinstance(left, ir.Const) else (right, left)
        if isinstance(base, ir.Const) and base.value & 0xFFFFFFFF == byte_table and not isinstance(index, ir.Const):
            return index
    return None


def held_index(writer, byte, value, byte_table):
    """The index of the byte table where 'byte' is a register whose one definition that reaches the switch on
    'value' is the byte's read, MEM8(index + bytes), in the switch's block or the one before it, its only way
    in, and nothing from the read to the switch writes memory or a register the index is made of (the read
    itself included): the index is still what it was there. None otherwise."""
    uses = writer.vars.uses.get(id(byte), ())
    definitions = [definition for definition in uses if definition[0] == "def"]
    if len(definitions) != 1 or len(uses) != 1:
        return None
    setting = writer.vars.statement_of(definitions[0][1])
    if not isinstance(setting, ir.SetReg) or setting.index != byte.index:
        return None
    index = byte_read(setting.value, byte_table)
    if index is None:
        return None
    registers = {inner.index for inner in ir.walk(index) if isinstance(inner, ir.Reg)}
    if setting.index in registers:
        return None     # (the read sets the index's register: the byte is in it from there on)
    blocks = list(writer.function.blocks.values())
    setting_block = next((block for block in blocks if setting in block.statements), None)
    using_block = next((block for block in blocks
                        if isinstance(block.end, ir.Switch) and block.end.address is value), None)
    if setting_block is None or using_block is None:
        return None
    if setting_block is using_block:
        between = using_block.statements[using_block.statements.index(setting) + 1:]
    else:
        label = next(label for label, block in writer.function.blocks.items() if block is using_block)
        if [block for block in blocks if label in block.successors()] != [setting_block] \
                or not isinstance(setting_block.end, (ir.Branch, ir.Goto)):
            return None
        between = setting_block.statements[setting_block.statements.index(setting) + 1:] + using_block.statements
    for statement in between:
        if not isinstance(statement, QUIET) or isinstance(statement, ir.SetReg) and statement.index in registers:
            return None
    return index


def index(writer, value, keys):
    """(the index to write the switch on 'value' with, {case address: [its numbers]}, (the jump table, the
    byte table or None, how many numbers)) for a sparse switch among the code addresses 'keys': the numbers
    of the index the byte table is read by (inline in 'value', or held_index), each of the compare's; or,
    where the index is no longer there, the byte's, each of the jump table's (the byte table None). None for
    any other switch, or where a number would go to no case of 'keys'."""
    sparse = getattr(writer.emitter, "byte_tables", {})
    address = value.address if isinstance(value, ir.Load) and value.bits == 32 else None
    if not isinstance(address, ir.Op) or address.name != "add":
        return None
    left, right = address.args
    table, offset = (left, right) if isinstance(left, ir.Const) else (right, left)
    if not isinstance(table, ir.Const) or table.value & 0xFFFFFFFF not in sparse:
        return None
    byte_table, numbers, entries = sparse[table.value & 0xFFFFFFFF]
    found = emit.stride_of(offset)
    if found is None or found[1] != 4:
        return None
    byte = stripped(found[0])
    at = byte_read(byte, byte_table)
    if at is None and isinstance(byte, ir.Reg):
        at = held_index(writer, byte, value, byte_table)
    if at is None:
        at, byte_table, targets = found[0], None, entries      # (on the byte)
    else:
        targets = [entries[number] for number in numbers]
    cases = {key: [] for key in keys}
    for number, target in enumerate(targets):
        if target not in cases:
            return None
        cases[target].append(number)
    if not all(cases.values()):
        return None
    return at, cases, (table.value & 0xFFFFFFFF, byte_table, len(targets))


def written(writer, node, depth):
    """The lines of the switch 'node' of the tree where its value is a sparse switch's (index), as the core
    writes a switch on an index; None for any other."""
    found = index(writer, node.value, [value for values, _ in node.cases for value in values])
    if found is None:
        return None
    at, numbers, _ = found
    pad = "\t" * depth
    lines = [pad + f"switch ({writer.exact(at)})", pad + "{"]
    for values, body in node.cases:
        lines += [pad + f"case {number}:" for number in sorted(n for value in values for n in numbers[value])]
        lines += writer.nodes(body, depth + 1)
    covered = {n for each in numbers.values() for n in each}
    largest = emit.largest_value(at)
    if largest is None or largest >= len(covered) or not all(n in covered for n in range(largest + 1)):
        lines += emit.checked_default(pad, writer.expr(node.value))
    return lines + [pad + "}"]
