# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        frame_records.py
Description: the guest frame's members whose address the function hands on, named by what takes them
Version:     0.1.0
Created:     17-12-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

frame_view.typed writes a function's guest frame as the members of a struct, and the writer names a member
by what the function stores in it (emit.X86Writer.frame_member) only where the function reads back what it
stored and hands its address to nothing. What is left keeps its offset, local->at_N: the members whose
address goes to a callee (a vector a helper fills, a record a callee reads), and what lies after them. This
names those, by what takes them, before typed() writes them:

  - a member whose address a call is handed takes the name of the parameter it is handed as (symbols.txt's
    param line of the callee), or the name the writer gave the variable the address is kept in, where all
    of them say one name (a generic one, out or buffer, gives way to a specific one; a callee's generic
    one, b or right, to the name of the STRUCT it points at: matrix4x4, and with no STRUCT one that only
    says where the value stands, to or first, is no name); the variable's name without what says it holds
    an address (closest_ptr holds the address of closest);
  - where the parameter points at a STRUCT (param F argN NAME STRUCT), the record's words are its fields:
    NAME_FIELD, an array field's elements NAME_FIELD[i] (local->ray_direction[1], local->sphere_radius;
    hit_object of a hit, not hit_hit_object);
  - where it has no type, the floats after it up to the next address taken, as frame_view lays them out,
    are its elements, NAME[i] (a vector, a matrix; words of another type side by side are no more one
    thing than any slots, and keep their offset); and the words the function only stores, and never reads, up to the
    next address taken, are the rest of the block it fills for the callee (a Startup's node records filled
    word by word and handed to ObjectSetNodeArray): NAME[i] over all of them, each a word of the block
    (gaps included), a union of the word and the float where it holds both;
  - a variable that only ever holds one address of the frame (forward = frame + 0x18u) is that member: its
    accesses (MEMF(forward + 4u)) are the member's (local->forward[1]);
  - a frame line of symbols.txt (frame FUNCTION OFFSET NAME [TYPE]) names a member by hand: TYPE a STRUCT
    gives its fields as above, TYPE u32[N] or f32[N] an array of N; it wins over the rules.

Only names and the struct's declaration change: the same memory is read and written.
"""
import re

from v60 import ir

from . import frame_view
from .profile import ARGS

GENERIC = {"out", "buffer", "vector", "data", "dest", "destination", "src", "source", "value", "result", "p",
           "ptr", "pointer", "a", "b", "c", "record", "block", "arg", "args", "in", "input", "output", "list",
           "left", "right", "first", "second", "other", "to", "from", "dst", "lhs", "rhs"}
# (the generic names that say only where a value stands among the callee's, not what it is)
POSITIONAL = {"to", "from", "a", "b", "c", "p", "ptr", "pointer", "left", "right", "first", "second", "other",
              "lhs", "rhs", "in", "arg", "args"}
WORD_TYPES = ("uint32_t", "float", "union")
HAND_TYPE = re.compile(r"^(u8|s8|u16|s16|u32|s32|f32|f64)(?:\[(\d+)\])?$")
HAND_BYTES = {"u8": 1, "s8": 1, "u16": 2, "s16": 2, "u32": 4, "s32": 4, "f32": 4, "f64": 8}
SUFFIX = re.compile(r"_\d+$")
POINTER = re.compile(r"^p_(?=[a-z])|_(?:ptr|pointer|address)$")    # (what holds the address of a member)


def handed(writer, variables):
    """({offset: [(the parameter's name or None, the STRUCT it points at or None)]}, {offset: {names of the
    variables that hold only that address}}) of the frame's addresses the function's calls are handed."""
    emitter, function = writer.emitter, writer.function
    structs = getattr(emitter, "frame_param_structs", {})
    calls, held = {}, {}
    for block in function.blocks.values():
        for statement in block.statements + [block.end]:
            if not isinstance(statement, (ir.Call, ir.TailCall)) or statement.target is None \
                    or isinstance(statement, ir.Call) and statement.slot is not None:
                continue
            target = emitter.resolve(statement.target, getattr(statement, "entry", None))[0]
            for index in ARGS:
                reaching = variables.implicit.get((id(statement), index))
                if not reaching:
                    continue
                offsets = set()
                for item in reaching:
                    definition = variables.statement_of(item[1]) if item[0] == "def" else None
                    where = frame_view.over_frame(definition.value) \
                        if isinstance(definition, ir.SetReg) and definition.index == item[2] else None
                    offsets.add(where[0] if where is not None and not where[1] else None)
                if len(offsets) == 1 and None not in offsets:
                    calls.setdefault(offsets.pop(), []).append(
                        (emitter.param_names.get((target, index)), structs.get((target, index))))
    for root, name in getattr(variables, "names", {}).items():
        items = writer.web_items(variables, root)
        offsets = set()
        for item in items:
            definition = variables.statement_of(item[1]) if item[0] == "def" else None
            where = frame_view.over_frame(definition.value) if isinstance(definition, ir.SetReg) else None
            offsets.add(where[0] if where is not None and not where[1] else None)
        if len(offsets) == 1 and None not in offsets:
            held.setdefault(offsets.pop(), set()).add(name)
    return calls, held


def chosen(writer, calls, held):
    """(name, STRUCT or None) for a member from what takes its address, or None: the variables' name where
    they say one (their names without the _N the writer numbers them by, and without what says they hold
    an address: closest_ptr holds the address of closest), else the parameters' that point at a STRUCT,
    else all the parameters'; a generic one, the variables' or the parameters' (a callee's b, right), the
    STRUCT's (matrix4x4), or where it points at none and only says where the value stands (to, b, first:
    nothing of what is kept there) no name, though one that says a role (buffer, data, result) stays;
    a generic name gives way to a specific one, and two specific ones are no name."""
    def pick(names):
        names = {name for name in names if name and not frame_view_place(name)}
        specific = {name for name in names if name not in GENERIC}
        found = specific or names
        return next(iter(found)) if len(found) == 1 else None
    structs = {struct for _, struct in calls if struct}
    struct = next(iter(structs)) if len(structs) == 1 else None
    name = pick({POINTER.sub("", SUFFIX.sub("", name)) for name in held})
    if name is None:
        name = pick({name for name, struct_ in calls if struct_}) or pick({name for name, _ in calls})
    # (the variables are named after the parameter they go to as well: the same for theirs)
    if name in GENERIC and struct is not None:    # (a callee's b, right, vector: the type says more)
        from .emit import snake_case
        name = snake_case(struct)
    elif name in POSITIONAL:    # (and with no type it says nothing of what is kept there: to, b, first)
        return None
    if name is None:
        return None
    name = writer.typed_name(name)
    return (name, struct) if name is not None else None


def frame_view_place(name):
    """Whether 'name' says a place and nothing else (a register's, a slot's, a global's)."""
    from .emit import PLACE_NAME
    return bool(PLACE_NAME.match(name)) or name.startswith("g_")


def aliases(body, holders):
    """{variable: offset} of the variables whose every assignment in 'body' (a function's C) is the same
    address of the frame, and that are read only as values or as the address of an access: their accesses
    are the member's. Only those whose every definition in the IR is that address too ('holders', {offset:
    names}: handed)."""
    found = {}
    declared = set()
    for line in re.findall(r"(?m)^\tuint32_t ([^\n]*);\n", body):
        declared |= {part.split(" = ")[0].strip() for part in line.split(", ")}
    for name, offset in re.findall(r"(?m)^\t(\w+) = frame(?: \+ (0x[0-9A-F]+|\d+)u)?;$", body):
        if name in ("frame", "local") or name not in declared:
            continue
        found.setdefault(name, set()).add(int(offset or "0", 0))
    result = {}
    for name, offsets in found.items():
        if len(offsets) != 1:
            continue
        uses = re.findall(r"(?<![\w.>])(&?)%s\b([^\n]{0,4})" % re.escape(name), body)
        assignments = len(re.findall(r"(?m)^\t%s = frame(?: \+ (?:0x[0-9A-F]+|\d+)u)?;$" % re.escape(name), body))
        writes = sum(1 for amp, after in uses if amp or re.match(r"\s*(?:[-+*/|&^]?=(?!=)|\+\+|--)", after))
        offset = offsets.pop()
        if writes == assignments + 1 and name in holders.get(offset, ()):     # (and its declaration's = 0)
            result[name] = offset
    return result


def through_aliases(body, held):
    """'body' with the accesses through a variable of 'held' ({variable: offset}) written from the frame."""
    if not held:
        return body
    pattern = re.compile(r"\b(MEM8|MEM16|MEM32|MEM64|MEMF|MEMD|FLOAT_AT)\((%s)(?: \+ (0x[0-9A-Fa-f]+|\d+)u?)?\)"
                         % "|".join(map(re.escape, held)))

    def frame(found):
        offset = held[found.group(2)] + int(found.group(3) or "0", 0)
        return "%s(frame%s)" % (found.group(1), " + 0x%Xu" % offset if offset else "")
    return pattern.sub(frame, body)


def stored_only(body):
    """The offsets of the frame 'body' only ever stores to (each access the left side of an assignment)."""
    every, stores = {}, {}
    for found in frame_view.ACCESS.finditer(body):
        offset = int(found.group(2) or "0", 0)
        every[offset] = every.get(offset, 0) + 1
        start = body.rfind("\n", 0, found.start()) + 1
        if body[start:found.start()].strip() == "" and re.match(r" = (?!=)", body[found.end():found.end() + 4]):
            stores[offset] = stores.get(offset, 0) + 1
    return {offset for offset, count in every.items() if stores.get(offset) == count}


def record_names(writer, struct, name, start, types, taken, named=frozenset()):
    """({offset: (name, element or None)}, {offset: type}) of the words of a record of 'struct' at 'start'
    the function accesses: NAME_FIELD, an array field's element NAME_FIELD with its number. An array field
    whose elements are not all there from the first, side by side, gives none of them; where they are
    words read both as words and as floats, each is the union of the two. A field a word of which the
    writer has named already by what is stored in it ('named': direction_y) keeps those names."""
    guest = writer.emitter.guest
    size = guest.structs.get(struct, (0,))[0]
    found, fields, retyped = {}, {}, {}
    for offset in sorted(types):
        if not start <= offset < start + size or offset != start and offset in taken:
            continue
        inside = guest.inside(struct, offset - start)
        if inside is not None and any(start + inside[1] <= other < start + inside[1] + max(1, inside[4] or 1)
                                      * (guest.unit(inside[3]) or 1) for other in named):
            continue
        if inside is None:
            continue
        _, _, field, kind, count, within = inside
        width = frame_view.SIZES[types[offset]]
        if guest.embeds(kind) or within % width:
            continue
        # (the field's name alone where it starts with the record's: hit_object of a hit, not hit_hit_object)
        key = writer.typed_name(field if field == name or field.startswith(name + "_") else "%s_%s" % (name, field))
        if key is None:
            continue
        if count is None:
            if within == 0:
                found[offset] = (key, None)
            continue
        fields.setdefault(key, []).append((offset, within // width, types[offset]))
    for key, elements in fields.items():
        numbers = [number for _, number, _ in elements]
        kinds = {kind for _, _, kind in elements}
        if len(kinds) > 1 and not kinds <= set(WORD_TYPES) \
                or numbers != list(range(len(numbers))) \
                or any(b[0] - a[0] != frame_view.SIZES[a[2]] for a, b in zip(elements, elements[1:])):
            continue
        for offset, number, _ in elements:
            found[offset] = (key, number)
            if len(kinds) > 1:
                retyped[offset] = "union"
    return found, retyped


def layable(body):
    """{offset: type} of the frame's members in 'body' where frame_view.typed lays them out (each offset of
    one type, none sharing bytes), else None."""
    kinds = {}
    for found in frame_view.ACCESS.finditer(body):
        kinds.setdefault(int(found.group(2) or "0", 0), set()).add(found.group(1))
    types = {offset: frame_view.member_type(set(used)) for offset, used in kinds.items()}
    if not types or None in types.values():
        return None
    spans = sorted((offset, offset + frame_view.SIZES[kind]) for offset, kind in types.items())
    if any(next_start < end for (_, end), (next_start, _) in zip(spans, spans[1:])):
        return None
    return types


def names(writer, text, names):
    """(text, names, kinds, kept) for frame_view.typed: the function's C with the accesses through a variable that
    holds an address of the frame written from it; the writer's names ({offset: (name, element or None)})
    with the members whose address is handed on named as the module says; {offset: type} for the words of
    a block filled for a callee, which typed() lays out as one array; the offsets named here, whose names
    stay though their address is taken."""
    head, brace, body = text.partition("\n{\n")
    if not brace or frame_view.SETS not in body:
        return text, names, {}, set()
    variables = writer.vars
    calls, holders = handed(writer, variables)
    # (through the variables only where the frame is still laid out with them: else they stay as they were)
    rewritten = through_aliases(body, aliases(body, holders))
    types = layable(rewritten)
    if types is not None:
        body = rewritten
        text = head + brace + body
    else:
        types = layable(body)
    if types is None:
        return text, names, {}, set()
    left = frame_view.ACCESS.sub("M", body).replace(frame_view.SETS, "")
    left = re.sub(r"(?m)^\tuint32_t [^\n]*;\n", "", left)
    taken = {int(found.group(1) or "0", 0) for found in frame_view.USE.finditer(left)}
    hand = getattr(writer.emitter, "frame_hand", {})
    guest = writer.emitter.guest
    only = stored_only(body)
    named = set(names)
    names = dict(names)
    retyped, kept = {}, set()
    by_hand = {offset for (entry, offset) in hand if entry == writer.entry}
    # (the ones named by hand last: they win over what the rules gave the words they cover)
    starts = sorted((set(calls) | set(holders)) - by_hand) + sorted(by_hand)
    for start in starts:
        if start not in types:
            continue
        given = hand.get((writer.entry, start))
        if given is not None:
            name, kind = given
            struct, count, width = None, 1, None
            match = HAND_TYPE.match(kind) if kind else None
            if kind and match is None:
                struct = kind
            elif match is not None:
                count, width = int(match.group(2) or "1"), HAND_BYTES[match.group(1)]
        else:
            picked = chosen(writer, calls.get(start, ()), holders.get(start, ()))
            if picked is None:
                continue
            (name, struct), count, width = picked, None, None
        if struct is not None and struct in guest.structs:
            fields, words = record_names(writer, struct, name, start, types, taken,
                                         named if given is None else frozenset())
            names.update(fields)
            kept.update(fields)
            retyped.update(words)
            continue
        # no type: the run of floats frame_view would lay out from it (a vector, a matrix: words of another
        # type side by side are no more one thing than any slots), then the words only stored up to the next
        # address taken
        kind = types[start]
        following = [offset for offset in sorted(types) if offset > start]
        end = start + frame_view.SIZES[kind]
        run = [start]
        for offset in following:
            if count is None and kind != "float" or count is not None and len(run) >= count \
                    or offset != end or offset in taken \
                    or types[offset] != kind or offset in names and offset not in only:
                break
            run.append(offset)
            end = offset + frame_view.SIZES[kind]
        limit = min([offset for offset in taken if offset > start] + [1 << 32])
        rest = [offset for offset in following if offset >= end and offset < limit]
        block = count is None and kind in WORD_TYPES and rest and all(
            offset in only and types[offset] in WORD_TYPES and offset % 4 == start % 4 for offset in rest)
        if count is not None and count > len(run) and kind in WORD_TYPES and width == 4:
            rest = [offset for offset in following if offset < start + 4 * count]
            block = all(types[offset] in WORD_TYPES and offset % 4 == start % 4 for offset in rest)
        if not block:
            for number, offset in enumerate(run):
                names[offset] = (name, number if len(run) > 1 else None)
                kept.add(offset)
            continue
        last = max(rest + run) + 4 if count is None else start + 4 * count
        words = {types[offset] for offset in run + rest}
        word = next(iter(words)) if len(words) == 1 else "union"
        for number, offset in enumerate(range(start, last, 4)):
            names[offset] = (name, number)
            retyped[offset] = word
            kept.add(offset)
    return text, names, retyped, kept
