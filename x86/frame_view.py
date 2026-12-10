# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        frame_view.py
Description: the typed view of what a function keeps of its stack in memory
Version:     0.1.0
Created:     09-12-2026
Modified:    09-12-2026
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
"""
import re

OFFSET = r"(?: \+ (0x[0-9A-Fa-f]+|\d+)u?)?"
ACCESS = re.compile(r"\b(MEM8|MEM16|MEM32|MEM64|MEMF|MEMD|FLOAT_AT)\(frame" + OFFSET + r"\)")
USE = re.compile(r"(?<![\w.>])frame\b(?: \+ (0x[0-9A-Fa-f]+|\d+)u?\b)?")
SETS = "\tframe = g_esp;\n"
WIDTHS = {"MEM8": 1, "MEM16": 2, "MEM32": 4, "MEM64": 8, "MEMF": 4, "MEMD": 8, "FLOAT_AT": 4}
SIZES = {"uint8_t": 1, "uint16_t": 2, "uint32_t": 4, "uint64_t": 8, "float": 4, "double": 8, "union": 4}
UNION = "union { uint32_t u; float f; }"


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


def members(types, taken):
    """[(offset, type, count)] in order of offset, for the offsets' types: consecutive offsets of one type
    together, but for one whose address the function takes ('taken'), which starts its own."""
    found = []
    for offset in sorted(types):
        if found:
            start, kind, count = found[-1]
            if kind == types[offset] and offset == start + count * SIZES[kind] and offset not in taken:
                found[-1] = (start, kind, count + 1)
                continue
        found.append((offset, types[offset], 1))
    return found


def typedef(name, layout):
    """The struct's declaration, gaps between its members written out."""
    lines, at = ["typedef volatile struct", "{"], 0
    for start, kind, count in layout:
        if start > at:
            lines.append("\tuint8_t gap_%X[%d];" % (at, start - at))
        lines.append("\t%s at_%X%s;" % (UNION if kind == "union" else kind, start, "[%d]" % count if count > 1 else ""))
        at = start + count * SIZES[kind]
    lines.append("} %s;" % name)
    if any(start % SIZES[kind] for start, kind, _ in layout):    # a member where its type would not be put
        lines = ["#pragma pack(push, 1)"] + lines + ["#pragma pack(pop)"]
    return "\n".join(lines) + "\n"


def typed(text):
    """'text', one function's C, with the constant accesses of its frame written as members of a struct."""
    head, brace, body = text.partition("\n{\n")
    if not brace or SETS not in body:
        return text
    definition = re.search(r"^[^\n]*?\b(\w+)\([^\n]*\)\Z", head, re.M)
    if not definition or re.search(r"(?<![\w.>])local\b", definition.group(0) + body):
        return text
    kinds = {}
    for found in ACCESS.finditer(body):
        kinds.setdefault(int(found.group(2) or "0", 0), set()).add(found.group(1))
    types = {offset: member_type(set(used)) for offset, used in kinds.items()}
    if not types or None in types.values():
        return text
    spans = sorted((offset, offset + SIZES[kind]) for offset, kind in types.items())
    if any(next_start < end for (_, end), (next_start, _) in zip(spans, spans[1:])):
        return text
    # the offsets whose address the function takes: its uses of 'frame' left once the accesses are out
    left = ACCESS.sub("M", body).replace(SETS, "")
    left = re.sub(r"(?m)^\tuint32_t [^\n]*;\n", "", left)    # (the declarations)
    taken = {int(found.group(1) or "0", 0) for found in USE.finditer(left)}
    layout = members(types, taken)
    place = {}
    for start, kind, count in layout:
        for index in range(count):
            place[start + index * SIZES[kind]] = "local->at_%X%s" % (start, "[%d]" % index if count > 1 else "")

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
    return typedef(name, layout) + "\n" + head + brace + body
