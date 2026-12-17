"""
Description: names for the stack slots the writer's other rules leave named by their place (stack_N, saved_REG):
what each such slot holds and what the code does with it, and from that a name (X86Writer.slot_hint), or for
--hint-stats the reason it has none.
Version: 0.1
"""
import re
import threading

from decompiler import slot_webs
from decompiler.stack import MEMORY_SP
from v60 import ir

from .arguments import OWN_SLOTS
from .profile import ARG0, ARGUMENTS, FLOATS, FRAME

WRAPPERS = ("zext", "fits", "trunc", "sext")
PLACE = re.compile(r"(?:stack(?:_[0-9A-F]+)?|saved_(?:e[abcd]x|e[sd]i|e[bs]p|arg\d+|f[0-7]))(?:_\d+)?")
STATS_LOCK = threading.Lock()
# words the 32-bit MSVC the C is also built with keeps for itself, beyond C's own (the core's GLOBAL_WORDS):
# far_bits less its _bits is far, which it reads as a pointer's qualifier
MSVC_WORDS = frozenset({"far", "near", "huge", "cdecl", "pascal", "fortran", "interrupt", "asm"})


def save_word(name):
    """'name' with "save_" for a "saved_" it starts with: saved_x is how the core names a slot that keeps a
    register or a variable to put it back (saved_ebx), and faithful.py counts it as one; a name of the game's
    own that starts so (SavedGameSlot) says save_ (worked_out.WorkedOut.local's rule); saved_ and a register
    stay as they are."""
    if not name or not name.startswith("saved_") or PLACE.fullmatch(name):
        return name     # (saved_ebx is a register kept: symbols.txt names some so, MenuListScreenSetTexts')
    return "save_" + name.removeprefix("saved_")


def stripped(value):
    while isinstance(value, ir.Op) and value.name in WRAPPERS:
        value = value.args[0]
    return value


def own_argument(offset):
    """The number of the function's own argument whose slot 'offset' is (arguments.py's OWN_SLOTS), or None."""
    if OWN_SLOTS <= offset < OWN_SLOTS + 4 * ARGUMENTS and not (offset - OWN_SLOTS) % 4:
        return (offset - OWN_SLOTS) // 4
    return None


def store_kind(writer, offset, value):
    """What one store into the slot writes, as a word for --hint-stats."""
    if isinstance(value, ir.Op) and value.name in ("f.bits32", "f.bits64"):
        return "float"
    value = stripped(value)
    if isinstance(value, ir.Const):
        return "constant"
    if any(isinstance(node, ir.Stack) and node.offset == offset for node in ir.walk(value)):
        return "itself worked out"
    if any(isinstance(node, ir.Reg) and node.index in (FRAME, MEMORY_SP) for node in ir.walk(value)):
        return "frame address"
    if isinstance(value, ir.Reg):
        if value.index in FLOATS:
            return "x87 register"
        if ARG0 <= value.index < ARG0 + ARGUMENTS:
            return "argument"
        name = writer.register_read(value)[0] if value.bits == 32 else None
        return "unnamed register" if name is None or writer.held_name(name) is None else "named register"
    if isinstance(value, ir.Load):
        return "load"
    if isinstance(value, ir.Stack):
        return "another slot"
    if isinstance(value, ir.Temp):
        return "temporary"
    return "expression"


def read_kinds(writer, offset):
    """What the function does with the slot where it reads it, as words for --hint-stats."""
    kinds = set()
    for block in writer.function.blocks.values():
        statements = block.statements + ([block.end] if block.end is not None else [])
        for position, statement in enumerate(statements):
            found = [node for expression in ir.statement_expressions(statement) for node in ir.walk(expression)
                     if isinstance(node, ir.Stack) and node.offset == offset]
            if not found:
                continue
            whole = isinstance(statement, (ir.SetReg, ir.SetStack)) and isinstance(stripped(statement.value), ir.Stack) \
                and stripped(statement.value).offset == offset
            if whole and isinstance(statement, ir.SetReg) and ARG0 <= statement.index < ARG0 + ARGUMENTS:
                kinds.add("passed")
            elif whole and isinstance(statement, ir.SetReg) and statement.index in FLOATS:
                kinds.add("x87 load")
            elif whole and isinstance(statement, ir.SetReg):
                kinds.add("into a register")
            elif whole:
                kinds.add("into a slot")
            elif isinstance(statement, ir.Store) and stripped(statement.value) is found[0]:
                kinds.add("stored")
            else:
                kinds.add("in an expression")
    return kinds


def reasons(writer, offset):
    """The kinds of what a slot's stores write, as one key for --hint-stats."""
    if own_argument(slot_webs.real(writer.function, offset)) is not None:
        prefix = "own argument's slot: "
    else:
        prefix = ""
    kinds = set()
    for statement in writer.slot_stores(offset):
        writing = writer.current
        writer.current = statement
        try:
            kinds.add(store_kind(writer, offset, statement.value))
        finally:
            writer.current = writing
    reads = read_kinds(writer, offset)
    return prefix + (" + ".join(sorted(kinds)) if kinds else "never stored") + " -> " \
        + (" + ".join(sorted(reads)) if reads else "never read")


# ---- the rules ----

def uses(writer, offset):
    """[(block, position, statement, the slot's nodes it reads)] for every statement that reads the slot."""
    found = []
    for block in writer.function.blocks.values():
        statements = block.statements + ([block.end] if block.end is not None else [])
        for position, statement in enumerate(statements):
            nodes = [node for expression in ir.statement_expressions(statement) for node in ir.walk(expression)
                     if isinstance(node, ir.Stack) and node.offset == offset]
            if nodes:
                found.append((block, position, statement, nodes))
    return found


def webs(writer, offset):
    """The slot's webs, as the registers' are made: the stores that reach a read together are one, with the
    reads they reach. [(stores, [(block, position, statement, nodes) of its reads])]; a read no store reaches
    (the slot as the function found it) is a web of its own with no store."""
    blocks = writer.function.blocks
    labels = list(blocks)
    before = {label: [] for label in labels}
    for label in labels:
        for after in blocks[label].successors():
            before.setdefault(after, []).append(label)
    stores_of = {label: [statement for statement in blocks[label].statements
                         if isinstance(statement, ir.SetStack) and statement.offset == offset] for label in labels}
    out = {label: frozenset(id(one) for one in stores_of[label][-1:]) for label in labels}
    entry = labels[0]
    changed = True
    reach_in = {label: frozenset() for label in labels}
    while changed:
        changed = False
        for label in labels:
            came = frozenset().union(*(out[one] for one in before[label] if one in out)) if before[label] else frozenset()
            if label == entry:
                came |= {None}
            reach_in[label] = came
            new = frozenset(id(one) for one in stores_of[label][-1:]) or came
            if new != out[label]:
                out[label], changed = new, True
    parent = {}

    def find(item):
        while parent.setdefault(item, item) != item:
            item = parent[item]
        return item

    reached = []
    for block, position, statement, nodes in uses(writer, offset):
        label = next(label for label in labels if blocks[label] is block)
        current = reach_in[label]
        for one in block.statements[:position]:
            if isinstance(one, ir.SetStack) and one.offset == offset:
                current = frozenset({id(one)})
        reached.append((current, (block, position, statement, nodes)))
        items = sorted(current, key=lambda item: -1 if item is None else item)
        for item in items[1:]:
            parent[find(item)] = find(items[0])
    stores = {id(one): one for label in labels for one in stores_of[label]}
    found = {}
    for item in stores:
        found.setdefault(find(item), ([], []))[0].append(stores[item])
    for current, use in reached:
        root = find(next(iter(current))) if current else None
        found.setdefault(root, ([], []))[1].append(use)
    return list(found.values())


def float_value(value):
    """The x87 register a float store writes as it is (f.bits32 of it, rounded), or None."""
    if isinstance(value, ir.Op) and value.name in ("f.bits32", "f.bits64"):
        value = value.args[0]
        while isinstance(value, ir.Op) and value.name == "f.round32":
            value = value.args[0]
        return value if isinstance(value, ir.Reg) and value.index in FLOATS else None
    return None


def passed_as(writer, block, position, statement):
    """The name of the parameter a whole read of the slot into ARGk is, at the call it is set for: the next
    call of its block, with nothing setting ARGk again before it; None where there is none or it has no name."""
    statements = block.statements + ([block.end] if block.end is not None else [])
    for after in statements[position + 1:]:
        if isinstance(after, ir.SetReg) and after.index == statement.index:
            return None
        if isinstance(after, (ir.Call, ir.TailCall)):
            names = writer.names_at(after, statement.index)
            return names.pop() if len(names) == 1 else None
    return None


def votes(writer, stores, reads):
    """The names what the slot holds and where it goes say it is, one for each store and each read that says
    one (None or "" for one that says none): what a store copies into it (the variable, the field: value_word;
    the float variable it rounds), the parameter of the call a read hands it to, the variable a read copies it
    into, the named place a read stores it in whole. A constant, and a read in an expression of the function's
    own, say nothing."""
    from .emit import snake_case    # (emit.py imports this module)
    found = []
    for statement in stores:
        writing = writer.current
        writer.current = statement
        try:
            register = float_value(statement.value)
            if register is not None:
                found.append(writer.held_name(writer.register_read(register)[0]))
            elif isinstance(stripped(statement.value), ir.Const):
                found.append("")       # (a constant: no word of its own)
            else:
                found.append(writer.value_word(statement, statement.value))
        finally:
            writer.current = writing
    for block, position, statement, nodes in reads:
        value = stripped(statement.value) if isinstance(statement, (ir.SetReg, ir.SetStack, ir.Store)) else None
        whole = len(nodes) == 1 and value is nodes[0]
        writing = writer.current
        writer.current = statement
        try:
            if whole and isinstance(statement, ir.SetReg) and ARG0 <= statement.index < ARG0 + ARGUMENTS:
                found.append(writer.held_name(passed_as(writer, block, position, statement)))
            elif whole and isinstance(statement, ir.SetReg):
                found.append(writer.held_name(writer.vars.def_name(statement, statement.index)))
            elif whole and isinstance(statement, ir.Store):
                place = writer.stored_place(statement)
                found.append(writer.held_name(re.sub(r"_+", "_", snake_case(place))) if place else None)
            else:
                found.append("")
        finally:
            writer.current = writing
    return found


def own_update(writer, offset, statement):
    """Whether a store writes the slot's own value worked out (stack_C + 1u, through its block's register too):
    the same thing, a new value of it."""
    value = stripped(statement.value)
    if any(isinstance(node, ir.Stack) and node.offset == offset for node in ir.walk(value)):
        return True
    block = next((block for block in writer.function.blocks.values()
                  if any(one is statement for one in block.statements)), None)
    return block is not None and step_of(writer, offset, block, statement) is not None


def voted_name(writer, offset):
    """The one name the slot's votes give, where none of them says another and at least one says it (a store
    or a read that says nothing, None or "", says no other), in each of its webs: a slot used again for another
    value (an argument's slot that later holds a float the code works out) takes no name from the first. A web
    whose votes say no name blocks it, unless all its stores are constants (a start, a default) or nothing
    reads it. What a web's stores say it holds goes before where its reads take it (the variable a slot keeps,
    not the parameter of the call it is handed to); a web that one store names and another stores something
    else in (no constant, no step of its own value) has no name. A web whose stores all say nothing takes
    the name of where its reads take it (an argument pushed in two branches for one call)."""
    found = set()
    for stores, reads in webs(writer, offset):
        said = votes(writer, stores, [])
        held = {name for name in said if name}
        if held and any(name is None and not own_update(writer, offset, statement)
                        for name, statement in zip(said, stores)):
            return None     # (a value with a name and another with none, one web: LightListComputeColor's slot
                            # of lights, which a float of the loop's takes over, and the read finds either)
        names = held or {name for name in votes(writer, [], reads) if name}
        if not names and reads and not all(isinstance(stripped(statement.value), ir.Const) for statement in stores):
            return None
        found |= names
    if len(found) != 1:
        return None
    name = found.pop()
    if name.endswith("_bits") and all(isinstance(statement.value, ir.Op) and statement.value.name in ("f.bits32", "f.bits64")
                                      for statement in writer.slot_stores(offset)):
        # (a slot the code stores floats in is a float in the C: impact_strength, which a word variable holds
        # the bits of as impact_strength_bits)
        shorter = writer.held_name(name.removesuffix("_bits"))
        name = shorter if shorter and shorter not in MSVC_WORDS else name
    return name if name not in MSVC_WORDS else None


def step_of(writer, offset, block, statement):
    """The constant a store adds to the slot's own value (stack_C + 1u, or through the register its block
    worked it out in: ecx = stack_94 + 1u; stack_94 = ecx), or None."""
    value = stripped(statement.value)
    if isinstance(value, ir.Reg):
        made = None
        for other in block.statements:
            if other is statement:
                break
            if isinstance(other, ir.SetReg) and other.index == value.index:
                made = other
        if made is None:
            return None
        value = stripped(made.value)
    if not isinstance(value, ir.Op) or value.name not in ("add", "sub") or len(value.args) != 2:
        return None
    left, right = value.args
    if value.name == "add" and isinstance(left, ir.Const):
        left, right = right, left
    if not isinstance(right, ir.Const) or not (isinstance(stripped(left), ir.Stack) and stripped(left).offset == offset):
        return None
    number = right.value & ((1 << right.bits) - 1)
    if number >= 1 << (right.bits - 1):
        number -= 1 << right.bits
    return -number if value.name == "sub" else number


def counter_name(writer, offset):
    """i for a slot that counts a loop round (j inside a loop another counter counts, k inside two): its stores
    are where it starts (a constant) and a step of 1 made every time round the loop, which a branch out of the
    loop tests; None for any other slot, and for one that is part of an address."""
    worked = writer.worked(writer.vars)
    where = {id(statement): label for label, block in writer.function.blocks.items()
             for statement in block.statements}
    header = None
    for statement in writer.slot_stores(offset):
        if isinstance(stripped(statement.value), ir.Const):
            continue
        block = writer.function.blocks[where[id(statement)]]
        step = step_of(writer, offset, block, statement)
        if step is None or abs(step) != 1:
            return None
        loops = worked.loops_of(statement)
        if not loops or not worked.every_time(loops[-1], statement):
            return None
        if header is not None and header != loops[-1]:
            return None
        header = loops[-1]
    if header is None:
        return None
    body, tested = worked.loops[header], False
    for block, position, statement, nodes in uses(writer, offset):
        for expression in ir.statement_expressions(statement):
            stack = [(expression, False)]
            while stack:
                node, in_load = stack.pop()
                if isinstance(node, ir.Stack) and node.offset == offset and in_load:
                    return None     # (part of an address: a walk, not a count)
                stack.extend((child, in_load or isinstance(node, ir.Load)) for child in ir.children(node))
        label = where.get(id(statement)) if statement is not block.end else next(
            label for label, one in writer.function.blocks.items() if one is block)
        end = writer.function.blocks[label].end
        if label in body and isinstance(end, ir.Branch) and not (end.target in body and end.otherwise in body) \
                and (statement is end or isinstance(statement, (ir.SetFlag, ir.SetTemp))):
            tested = True
    if not tested:
        return None
    outer = {other for other in worked.counters().values() if body < worked.loops[other]}
    return worked.local("ijk"[min(len(outer), 2)])


def place_named(name):
    """True for a name that says only where the value is (stack_N, saved_REG), as faithful.py counts them."""
    return name is None or bool(PLACE.fullmatch(name))


def mentions(writer, offset):
    """How many times the function's statements write or read the slot."""
    found = 0
    for block in writer.function.blocks.values():
        for statement in block.statements + ([block.end] if block.end is not None else []):
            if isinstance(statement, ir.SetStack) and statement.offset == offset:
                found += 1
            found += sum(1 for expression in ir.statement_expressions(statement) for node in ir.walk(expression)
                         if isinstance(node, ir.Stack) and node.offset == offset)
    return found


def named(writer, offset, found):
    """The slot's name: 'found' (the writer's other rules) unless it says only where the value is, else the one
    its votes give (voted_name); for --hint-stats, why a slot keeps a name of its place."""
    if place_named(found) and getattr(writer.emitter, "typed_local_names", False) \
            and getattr(writer.emitter, "slot_rules", False):
        held = voted_name(writer, offset) or counter_name(writer, offset)
        if held is not None:
            found = writer.slot_name_of(held)
    stats = getattr(writer.emitter, "hint_stats", None)
    if stats is not None and place_named(found):
        key = "slot: " + ("saved register: " if found else "") + reasons(writer, offset)
        with STATS_LOCK:
            seen = writer.emitter.__dict__.setdefault("_slot_stats_seen", set())
            if (writer.entry, offset) not in seen:
                seen.add((writer.entry, offset))
                stats[key, "webs"] += 1
                stats[key, "mentions"] += mentions(writer, offset)
    return found
