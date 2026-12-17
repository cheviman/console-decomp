"""
Name:        named_places.py
Description: the x86 writer's places symbols.txt names that the C still read and wrote by their address: a byte
             or a half of an integer variable or field, a byte of a char[] field, a double variable, and the
             two words MSVC stores a double constant in, written by their names
Version:     0.1.0
Created:     17-12-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

The writer names the place an access reaches where the access is as wide as what lies there: Level_flags(p) for
a 32-bit read of the field, NAME for one of a u32 variable. A narrower access or one of another kind was left at
its address, MEM8(Level_flags_VA(p)), a place without a field. This names those the bytes say for certain:

- a read of a byte or a half inside a wider integer (a variable, a field of a record at a constant address or of
  a table's record by its index, as typed_locals.narrow_read does through a typed pointer): the integer's value,
  shifted and cut (the guest is little-endian, the low byte first): ((uint8_t)Level_flags(Levels(i))),
  ((uint16_t)(BurstRecord_scene(SmokeLightEffectRecord_VA) >> 16)), ((uint8_t)VeritechLevelFlags);
- a byte of a char[] field or a char field (a constant address, a table's record, a typed pointer), or of a
  variable of char[]: the element, TextEntryScreen_text(p)[0] = 0u, VcMeshText(6); a read keeps MEM8's value,
  the byte unsigned: ((uint8_t)NAME(p)[0]);
- a double read or written whole at a variable of f64: NAME (a volatile double lvalue), not MEMD(NAME_VA);
- the two 32-bit stores of constants, one after the other, that write a double variable's two words: one store of
  the double they make, SavedGamesTaskStartTime = -1.0; (the same eight bytes: nothing runs between the two).

Anything else is left as the writer had it.
"""

from v60 import ir

MASK = 0xFFFFFFFF
DOUBLE = "f64"


def constant(node):
    """A Const's value as an address, else None."""
    return node.value & MASK if isinstance(node, ir.Const) else None


def double_text(bits):
    """C of the double whose bits are 'bits', or None for a NaN or an infinity."""
    from decompiler import floats
    return floats.double_literal(bits)


def record_of(writer, address, key):
    """(structure, C of the record, bytes into it) for an access at 'address': through a typed pointer (the
    writer's struct_record), at a constant address inside a record in place, or into a table's record by its
    index; else None."""
    guest = writer.emitter.guest
    found = writer.struct_record(key)
    if found is not None:
        return found
    start = constant(address)
    if start is not None:
        found = guest.containing(start)
        if found is None or found[2] not in guest.structs:
            return None
        begin, name, kind, count, size = found
        number, inner = divmod(start - begin, size)
        return kind, guest.record(name, count, number), inner
    table = guest.indexed(address)
    if table is None:
        return None
    name, kind, count, value, number, inner = table
    return kind, guest.record(name, count, guest.numbered(writer.exact(value), number)), inner


def char_element(guest, kind, record, inner):
    """C of the char at 'inner' bytes into the record of 'kind' at 'record' where a char[] field holds it
    (NAME(record)[k], an lvalue) or a char field is it (NAME(record)), else None."""
    found = guest.inside(kind, inner)
    depth = 0
    while found is not None and guest.embeds(found[3]) and depth < 8:
        struct_, offset, name, of, count, within = found
        number, rest = divmod(within, guest.unit(of))
        record = guest.embedded(struct_, name, record, count, number)
        found, depth = guest.inside(of, rest), depth + 1
    if found is None or found[3] != "char":
        return None
    struct_, offset, name, of, count, within = found
    if count is None:
        return f"{struct_}_{name}({record})"    # (a char field: symbols.h's volatile char)
    return f"{struct_}_{name}({record})[{within}]"


def variable_part(guest, start, bits, types):
    """(C, signed) of a read 'bits' wide inside a wider integer variable at the constant 'start', or None."""
    found = guest.containing(start)
    if found is None or found[2] not in types or types[found[2]][0] <= bits:
        return None
    begin, name, kind, count, size = found
    number, byte = divmod(start - begin, size)
    if byte + bits // 8 > size:
        return None
    whole = f"{name}({number})" if count else name
    shift = byte * 8
    return (f"((uint{bits}_t)({whole} >> {shift}))" if shift else f"((uint{bits}_t){whole})"), False


def char_variable(guest, address):
    """C of the char of an array of char symbols.txt names at the constant 'address' (NAME(k), an lvalue: symbols.h's
    volatile char), else None."""
    start = constant(address)
    found = guest.containing(start) if start is not None else None
    if found is None or found[2] != "char" or not found[3]:
        return None
    return f"{found[1]}({start - found[0]})"


def double_variable(guest, address):
    """The name of the f64 variable 'address' starts (an lvalue: symbols.h's volatile double), else None."""
    start = constant(address)
    found = guest.containing(start) if start is not None else None
    if found is None or found[2] != DOUBLE or start != found[0] or found[3]:
        return None
    return found[1]


def read(writer, load):
    """(C, signed) of a load of a place symbols.txt names that the writer leaves at its address, or None."""
    guest = getattr(writer.emitter, "guest", None)
    if guest is None or load.bits not in (8, 16):
        return None
    from .emit import INTEGER_TYPES
    start = constant(load.address)
    if start is not None:
        part = variable_part(guest, start, load.bits, INTEGER_TYPES)
        if part is not None:
            return part
        element = char_variable(guest, load.address) if load.bits == 8 else None
        if element is not None:
            return f"((uint8_t){element})", False
    found = record_of(writer, load.address, id(load))
    if found is None:
        return None
    kind, record, inner = found
    if load.bits == 8:
        element = char_element(guest, kind, record, inner)
        if element is not None:
            return f"((uint8_t){element})", False
    import typed_locals
    return typed_locals.narrow_read(guest, kind, record, inner, load.bits, INTEGER_TYPES)


def double_read(printer, node):
    """The cprint.Value of a double variable read whole (f.from64 of its load: NAME, not MEMD(NAME_VA)), or
    None."""
    if not (isinstance(node, ir.Op) and node.name == "f.from64" and isinstance(node.args[0], ir.Load)
            and node.args[0].bits == 64):
        return None
    guest = getattr(printer.writer.emitter, "guest", None)
    name = double_variable(guest, node.args[0].address) if guest is not None else None
    if name is None:
        return None
    from decompiler import cprint
    return cprint.Value(name, cprint.PRIMARY, True, DOUBLE)


def statement(writer, statement_):
    """The lines of a store at a place symbols.txt names that the writer leaves at its address, or None: a byte
    of a char[] field, a double variable written whole, or the two words of a double constant (its first store
    one line, the second none)."""
    if not isinstance(statement_, ir.Store):
        return None
    guest = getattr(writer.emitter, "guest", None)
    if guest is None:
        return None
    value = statement_.value
    if isinstance(value, ir.Op) and value.name == "f.bits64" and statement_.bits == 64:
        name = double_variable(guest, statement_.address)
        return [f"{name} = {writer.expr(value.args[0])};"] if name is not None else None
    if statement_.bits == 32:
        return halves(writer).get(id(statement_))
    if statement_.bits == 8 and not (isinstance(value, ir.Op) and value.name.startswith("f.")):
        found = record_of(writer, statement_.address, id(statement_))
        element = char_element(guest, *found) if found is not None else char_variable(guest, statement_.address)
        if element is not None:
            return [f"{element} = {writer.stored(value, 8)};"]
    return None


def halves(writer):
    """{id of a store: its lines} for the pairs of 32-bit stores of constants, one right after the other in a
    block, that write the two words of a double variable: the first the double's store, the second nothing."""
    found = getattr(writer, "_named_halves", None)
    if found is not None:
        return found
    found = writer._named_halves = {}
    guest = writer.emitter.guest
    def word(s):
        return isinstance(s, ir.Store) and s.bits == 32 and constant(s.address) is not None \
            and isinstance(s.value, ir.Const)

    for block in writer.function.blocks.values():
        statements = list(block.statements)
        for first, second in zip(statements, statements[1:]):
            if not (word(first) and word(second)):
                continue
            low, high = sorted((first, second), key=lambda s: constant(s.address))
            name = double_variable(guest, low.address)
            if name is None or constant(high.address) != constant(low.address) + 4 or \
                    id(first) in found or id(second) in found:
                continue
            bits = (constant(high.value) << 32) | constant(low.value)
            text = double_text(bits)
            if text is None:
                continue
            found[id(first)] = [f"{name} = {text};"]
            found[id(second)] = []
    return found
