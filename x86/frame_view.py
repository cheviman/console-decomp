# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        frame_view.py
Description: the typed view of what a function keeps of its stack in memory
Version:     0.3.0
Created:     09-12-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

A function that hands on the address of a local keeps its frame in the guest's memory (arguments.guest_frame):
the C passes 32-bit guest addresses, which a local of the host's cannot have. The slots of that frame it reads
and writes at offsets known here are written as members of a struct over the same memory:

    typedef volatile struct { float at_0[3]; uint32_t at_C; } NAME_Locals;
    ...
    local = (NAME_Locals *)XBOX_PTR(frame);
    local->at_0[1] = ...;              /* MEMF(frame + 4u) */
    Callee(frame + 0xCu);              /* addresses stay as they are */

Each member is typed by how the function accesses it (a float, a word, a union where it is both). Consecutive
members of one type are an array, which ends where the function takes an address: what is handed on starts a
member of its own. Only the text changes, as the last step of the function's writing: the same memory is read
and written, so no analysis, call or signature changes. A function whose accesses share bytes in two widths
keeps its MEM accesses. Accesses at a worked-out offset (frame + i * 4u) stay as they are.

A member is named after what the function stores in it where it can be (the names are the writer's:
emit.X86Writer.frame_member). facts() reads what that needs from the function's IR: what is stored at each
offset, what is loaded, the offsets whose address the function takes, and the offsets the function has
stored in before every load of them. One whose address it takes keeps its offset's name. A call handed an
address of the frame may write on past it, into the members after: what the function stored there is what
they hold, by its own reading of them (a callee that fills a structure fills it with what it is made of).
"""
import re

from v60 import ir

from .profile import FRAME

OFFSET = r"(?: \+ (0x[0-9A-Fa-f]+|\d+)u?)?"
ACCESS = re.compile(r"\b(MEM8|MEM16|MEM32|MEM64|MEMF|MEMD|FLOAT_AT)\(frame" + OFFSET + r"\)")
USE = re.compile(r"(?<![\w.>])frame\b(?: \+ (0x[0-9A-Fa-f]+|\d+)u?\b)?")
SETS = "\tframe = g_esp;\n"
WIDTHS = {"MEM8": 1, "MEM16": 2, "MEM32": 4, "MEM64": 8, "MEMF": 4, "MEMD": 8, "FLOAT_AT": 4}
SIZES = {"uint8_t": 1, "uint16_t": 2, "uint32_t": 4, "uint64_t": 8, "float": 4, "double": 8, "union": 4}
UNION = "union { uint32_t u; float f; }"


class Facts:
    """What facts() reads of a function's accesses to its frame: stores {offset: [statement]}, loads
    {offset: [the statements that set a register or temporary to a load of it]}, the offsets whose address it
    takes (taken) and the offsets it has stored in before every load of them, with no store of its own through
    a worked-out address between (owned)."""

    def __init__(self):
        self.stores, self.loads, self.taken, self.owned = {}, {}, set(), set()

    def private(self, offset):
        """True where the function reads at 'offset' what it stored and hands its address to nothing."""
        return offset in self.owned and offset not in self.taken


def over_frame(node, tainted=()):
    """(the constant, whether something else is added) of an address worked out from the frame's base
    ("frame", "frame + 0xCu", "frame + i * 4u + 0x10u"), else None. 'tainted': the registers and slots that
    hold such an address, ("r", index), ("s", offset) and ("t", name), which count as something added to
    it."""
    terms, constant = [], [0]

    def gather(part, sign):
        if isinstance(part, ir.Const):
            constant[0] += sign * part.value
        elif isinstance(part, ir.Op) and part.name == "add":
            for arg in part.args:
                gather(arg, sign)
        elif isinstance(part, ir.Op) and part.name == "sub" and isinstance(part.args[1], ir.Const):
            gather(part.args[0], sign)
            constant[0] -= sign * part.args[1].value
        else:
            terms.append(part)
    gather(node, 1)
    bases = [term for term in terms if isinstance(term, ir.Reg) and term.index == FRAME]
    held = [term for term in terms if isinstance(term, ir.Reg) and ("r", term.index) in tainted
            or isinstance(term, ir.Stack) and ("s", term.offset) in tainted
            or isinstance(term, ir.Temp) and ("t", term.name) in tainted]
    if not bases and not held:
        return None
    return constant[0] & 0xFFFFFFFF, len(terms) > 1 or bool(held)


def facts(function):
    """The Facts of 'function' (lifted, with a frame in memory), from its IR."""
    found = Facts()
    blocks = list(function.blocks.values())
    computed = []       # the constants of the addresses with a worked-out part
    widths = {}

    def look(node, address_of=None):
        """Notes the frame's addresses in 'node' that are no address of an access, and the members loaded."""
        if isinstance(node, ir.Load):
            where = over_frame(node.address)
            if where is not None and not where[1]:
                widths.setdefault(where[0], set()).add(node.bits)
                return
            if where is not None:
                computed.append(where[0])
            look(node.address)
            return
        where = over_frame(node) if isinstance(node, (ir.Reg, ir.Op)) else None
        if where is not None:
            (computed.append(where[0]) if where[1] else found.taken.add(where[0]))
            return
        if isinstance(node, ir.Op):
            for arg in node.args:
                look(arg)

    for block in blocks:
        for statement in block.statements + [block.end]:
            if statement is None or isinstance(statement, ir.SetReg) and statement.index == FRAME:
                continue
            expressions = list(ir.statement_expressions(statement))
            if isinstance(statement, ir.Store):
                where = over_frame(statement.address)
                if where is not None and not where[1]:
                    found.stores.setdefault(where[0], []).append(statement)
                    widths.setdefault(where[0], set()).add(statement.bits)
                    expressions = [one for one in expressions if one is not statement.address]
                else:
                    if where is not None:
                        computed.append(where[0])
                    expressions = [one for one in expressions if one is not statement.address]
                    look(statement.address)
            elif isinstance(statement, (ir.SetReg, ir.SetTemp)) and isinstance(statement.value, ir.Load):
                where = over_frame(statement.value.address)
                if where is not None and not where[1]:
                    found.loads.setdefault(where[0], []).append(statement)
            for expression in expressions:
                look(expression)

    # which loads may see what the function did not store: forward over the blocks, the offsets that hold such
    # a value ('foreign') and the registers and slots that hold a frame address
    offsets = frozenset(widths)
    low = min(found.taken | set(computed), default=None)
    reachable = frozenset(offset for offset in offsets if low is not None and offset >= low)
    spoiled, moved = set(), []

    def loaded(node, foreign):
        for part in ir.walk(node):
            if isinstance(part, ir.Load):
                where = over_frame(part.address)
                if where is not None and not where[1] and where[0] in foreign:
                    spoiled.add(where[0])

    def step(statement, foreign, tainted):
        for expression in ir.statement_expressions(statement):
            loaded(expression, foreign)
        if isinstance(statement, ir.Store):
            where = over_frame(statement.address, tainted)
            if where is None:
                return foreign, tainted
            if not where[1]:
                return foreign - {where[0]}, tainted
            return foreign | reachable, tainted
        if isinstance(statement, ir.Effect):
            # (a string instruction that writes over the frame, through a register that holds an address of it)
            addressed = tainted or any(over_frame(node) is not None for expression in
                                       ir.statement_expressions(statement) for node in ir.walk(expression)
                                       if isinstance(node, (ir.Reg, ir.Op)))
            return foreign | reachable if addressed else foreign, tainted
        if isinstance(statement, (ir.SetReg, ir.SetStack, ir.SetTemp)):
            target = ("r", statement.index) if isinstance(statement, ir.SetReg) else \
                ("s", statement.offset) if isinstance(statement, ir.SetStack) else ("t", statement.temp.name)
            if isinstance(statement, ir.SetReg) and statement.index == FRAME:
                return foreign, tainted
            where = over_frame(statement.value, tainted)
            if where is not None and where[1] and tainted and isinstance(statement.value, ir.Op):
                moved.append(statement)    # (a pointer into the frame moved on, or down: it may reach all of it)
            return foreign, tainted | {target} if where is not None else tainted - {target}
        return foreign, tainted

    def forward():
        start = {function.entry: (offsets, frozenset())}
        pending = [function.entry]
        while pending:
            label = pending.pop()
            foreign, tainted = start[label]
            block = function.blocks[label]
            for statement in block.statements:
                foreign, tainted = step(statement, foreign, tainted)
            if block.end is not None:
                for expression in ir.statement_expressions(block.end):
                    loaded(expression, foreign)
            for successor in block.successors():
                old = start.get(successor)
                new = (foreign, tainted) if old is None else (old[0] | foreign, old[1] | tainted)
                if new != old:
                    start[successor] = new
                    pending.append(successor)

    forward()
    if moved and reachable != offsets:
        reachable = offsets
        forward()
    found.owned = {offset for offset in offsets - spoiled if len(widths[offset]) == 1}
    return found


def member_type(kinds):
    """The type of the member the accesses of one offset ('kinds', the macros) make, or None."""
    if len({WIDTHS[kind] for kind in kinds}) != 1:
        return None
    if "MEM8" in kinds:
        return "uint8_t"
    if "MEM16" in kinds:
        return "uint16_t"
    if kinds & {"MEM64", "MEMD"}:
        return None if kinds >= {"MEM64", "MEMD"} else "uint64_t" if "MEM64" in kinds else "double"
    if "MEM32" in kinds:
        return "union" if "MEMF" in kinds else "uint32_t"
    return "float"


def members(types, taken, names={}):
    """[(offset, type, count)] in order of offset, for the offsets' types: consecutive offsets of one type
    together, but for one whose address the function takes ('taken'), which starts its own, and for named
    ones ('names': {offset: (name, element or None)}), which go together only as consecutive elements of one
    array."""
    found = []
    for offset in sorted(types):
        if found:
            start, kind, count = found[-1]
            if kind == types[offset] and offset == start + count * SIZES[kind] and offset not in taken:
                before, this = names.get(offset - SIZES[kind]), names.get(offset)
                if before is None and this is None or before is not None and this is not None \
                        and before[0] == this[0] and before[1] is not None and this[1] == before[1] + 1:
                    found[-1] = (start, kind, count + 1)
                    continue
        found.append((offset, types[offset], 1))
    return found


def named_members(types, taken, names, kept=frozenset()):
    """({offset: the member's name}, [(offset, type, count)]) of 'names' (the writer's, {offset: (name,
    element or None)}): one whose address the function takes keeps its offset's name (but those of 'kept',
    named by what takes them: frame_records), and a name more than one member would have takes _2, _3..."""
    names = {offset: name for offset, name in names.items()
             if offset in types and (offset not in taken or offset in kept)}
    layout = members(types, taken, names)
    used, found = set(), {}
    for start, _, _ in layout:
        if start in names:
            base = name = names[start][0]
            number = 1
            while name in used:
                number += 1
                name = "%s_%d" % (base, number)
            used.add(name)
            found[start] = name
    return found, layout


def typedef(name, layout, names={}, notes={}):
    """The struct's declaration, gaps between its members written out. 'names' {offset: name} for the ones
    that have one (the others are at_OFFSET), 'notes' {offset: what it holds, for a comment}."""
    lines, at = ["typedef volatile struct", "{"], 0
    for start, kind, count in layout:
        if start > at:
            lines.append("\tuint8_t gap_%X[%d];" % (at, start - at))
        lines.append("\t%s %s%s;%s" % (UNION if kind == "union" else kind, names.get(start, "at_%X" % start),
                                       "[%d]" % count if count > 1 else "",
                                       "    /* %s */" % notes[start] if start in notes else ""))
        at = start + count * SIZES[kind]
    lines.append("} %s;" % name)
    if any(start % SIZES[kind] for start, kind, _ in layout):    # a member where its type would not be put
        lines = ["#pragma pack(push, 1)"] + lines + ["#pragma pack(pop)"]
    return "\n".join(lines) + "\n"


def typed(text, names={}, notes={}, kinds={}, kept=frozenset()):
    """'text', one function's C, with the constant accesses of its frame written as members of a struct.
    'names' {offset: (name, element or None)}: what the writer calls what is kept at an offset; 'notes'
    {offset: what it holds}; 'kinds' {offset: type} and 'kept' (frame_records): the words of a block laid
    out as one array, and the offsets named though their address is taken."""
    head, brace, body = text.partition("\n{\n")
    if not brace or SETS not in body:
        return text
    definition = re.search(r"^[^\n]*?\b(\w+)\([^\n]*\)\Z", head, re.M)
    if not definition or re.search(r"(?<![\w.>])local\b", definition.group(0) + body):
        return text
    retyped, kinds = kinds, {}
    for found in ACCESS.finditer(body):
        kinds.setdefault(int(found.group(2) or "0", 0), set()).add(found.group(1))
    types = {offset: member_type(set(used)) for offset, used in kinds.items()}
    if not types or None in types.values():
        return text
    types.update(retyped)
    spans = sorted((offset, offset + SIZES[kind]) for offset, kind in types.items())
    if any(next_start < end for (_, end), (next_start, _) in zip(spans, spans[1:])):
        return text
    # the offsets whose address the function takes: its uses of 'frame' left once the accesses are out
    left = ACCESS.sub("M", body).replace(SETS, "")
    left = re.sub(r"(?m)^\tuint32_t [^\n]*;\n", "", left)    # (the declarations)
    taken = {int(found.group(1) or "0", 0) for found in USE.finditer(left)}
    # (an element named by what takes the block, past its first, goes on the array though its address is taken
    # to index it: text_rows, frame + 8u + (row_index << 4))
    named, layout = named_members(types, taken - {offset for offset in kept if names.get(offset, (0, 0))[1]},
                                  names, kept)
    place = {}
    for start, kind, count in layout:
        for index in range(count):
            place[start + index * SIZES[kind]] = "local->%s%s" % (named.get(start, "at_%X" % start),
                                                                  "[%d]" % index if count > 1 else "")

    def member(found):
        macro, offset = found.group(1), int(found.group(2) or "0", 0)
        written, kind = place[offset], types[offset]
        if kind == "union":
            written += ".f" if macro == "MEMF" else ".u"
        if macro != "FLOAT_AT":
            return written
        # FLD of a float: the conversion to double quiets a signaling NaN, as x87_float does
        return "(double)" + written if kind == "float" else "x87_float(%s)" % written

    name = definition.group(1) + "_Locals"
    body = ACCESS.sub(member, body)
    body = body.replace(SETS, SETS + "\tlocal = (%s *)XBOX_PTR(frame);\n" % name, 1)
    body = "\t%s *local = NULL;\n" % name + body
    return typedef(name, layout, named, {start: notes[start] for start, _, _ in layout if start in notes}) \
        + "\n" + head + brace + body
