"""
Description: what a web of a function holds when the code works its values out: the loops the function has,
where each value of the web is made and read, and from them the class of the value (for --hint-stats) and,
for the classes whose name says what the value is, a name (X86Writer.named_by's rules).
Version: 1.0
"""

from decompiler import structure
from v60 import ir

# the operations a value is looked through for what makes it: a widening or a cut of it
WRAPPERS = ("zext", "fits", "trunc", "sext", "f.from32", "f.from64")
BIT_OPS = ("and", "or", "xor", "shl", "shr", "sar", "not")


def singular(name):
    """The snake_case 'name' of a table or an array, as one of its elements is called (game_object_families:
    game_object_family)."""
    if name.endswith("ies"):
        return name[:-3] + "y"
    if name.endswith(("sses", "xes", "ches", "shes")):
        return name[:-2]
    if name.endswith("s") and not name.endswith(("ss", "us", "is")):
        return name[:-1]
    return name


def stripped(value):
    while isinstance(value, ir.Op) and value.name in WRAPPERS:
        value = value.args[0]
    return value


class WorkedOut:
    """The facts of one function (an X86Writer's) the rules for worked-out values read, made once."""

    def __init__(self, writer, variables, snake_case):
        self.writer, self.variables, self.snake_case = writer, variables, snake_case
        self.blocks = writer.function.blocks
        self.find_loops()
        self.find_reads()

    def local(self, name):
        """'name' for a local, as X86Writer.typed_name, with "save_" for the start of a name of the saved game's
        (SavedGameGroupCounts): saved_... is how a register kept on the stack is named."""
        if name.startswith("saved_"):
            name = "save_" + name.removeprefix("saved_")
        return self.writer.typed_name(name)

    # ---- the function's loops ----

    def find_loops(self):
        """self.loops: {header: the labels of its natural loop}; self.where: {id(statement): its block}."""
        blocks = self.blocks
        self.entry_label = entry = next(iter(blocks))
        order = structure.reverse_postorder(blocks, entry)
        before = {label: [] for label in order}
        for label in order:
            for after in blocks[label].successors():
                before[after].append(label)
        idom = structure.dominators(order, before, entry)
        self.idom = idom
        self.loops, self.latches = {}, {}
        for label in order:
            for header in blocks[label].successors():
                point = label
                while point != header and point != entry:
                    point = idom[point]
                if point != header:
                    continue    # not a way back: the block it goes to does not dominate this one
                body = self.loops.setdefault(header, {header})
                self.latches.setdefault(header, []).append(label)
                pending = [label]
                while pending:
                    one = pending.pop()
                    if one not in body:
                        body.add(one)
                        pending += before[one]
        self.where = {}
        for label, block in blocks.items():
            for statement in block.statements:
                self.where[id(statement)] = label
            self.where[id(block.end)] = label

    def loops_of(self, statement):
        """The headers of the loops 'statement' is in, the widest first."""
        label = self.where.get(id(statement))
        found = [header for header, body in self.loops.items() if label in body]
        return sorted(found, key=lambda header: -len(self.loops[header]))

    def every_time(self, header, statement):
        """Whether 'statement' runs every time round the loop 'header': its block is on every way back."""
        label = self.where[id(statement)]
        for point in self.latches[header]:
            while point != label and point != self.entry_label:
                point = self.idom[point]
            if point != label:
                return False
        return True

    # ---- the reads of each web ----

    def find_reads(self):
        """self.reads: {web root: [(statement, the path from the expression read down to the node)]}."""
        self.reads = {}
        find = self.variables.webs.find
        for block in self.blocks.values():
            for statement in block.statements + [block.end]:
                for expression in ir.statement_expressions(statement):
                    address = isinstance(statement, ir.Store) and expression is statement.address
                    stack = [(expression, ())]
                    while stack:
                        node, path = stack.pop()
                        if isinstance(node, ir.Reg):
                            for root in {find(item) for item in self.variables.uses.get(id(node), ())}:
                                self.reads.setdefault(root, []).append((statement, path, address, node))
                            continue
                        stack.extend((child, path + (node,)) for child in ir.children(node))

    def address_use(self, path, address):
        """How a read whose way down from its expression is 'path' takes part in an address: "base" (added
        as it is), "index" (scaled), or None (no address)."""
        for position in range(len(path) - 1, -1, -1):
            if isinstance(path[position], ir.Load):
                within = path[position + 1:]
                break
        else:
            if not address:
                return None
            within = path
        names = {node.name for node in within if isinstance(node, ir.Op)}
        if names & {"mul", "shl"}:
            return "index"
        return "base" if names <= set(WRAPPERS) | {"add", "sub"} else None

    # ---- the values of a web ----

    def defs(self, items):
        """[(statement, value with its wrappers off)] for the web's values a SetReg makes."""
        found = []
        for item in items:
            statement = self.variables.statement_of(item[1]) if item[0] == "def" else None
            if isinstance(statement, ir.SetReg):
                found.append((statement, self.resolved(statement)))
        return found

    def resolved(self, statement):
        """The value a SetReg writes, through the temporary of its block that holds it, its wrappers off."""
        value = stripped(statement.value)
        if isinstance(value, ir.Temp):
            found = None
            for other in self.blocks[self.where[id(statement)]].statements:
                if other is statement:
                    break
                if isinstance(other, ir.SetTemp) and other.temp.name == value.name:
                    found = other
            if found is not None:
                value = stripped(found.value)
        return value

    def own_read(self, root, node):
        node = stripped(node)
        return isinstance(node, ir.Reg) and any(
            self.variables.webs.find(item) == root for item in self.variables.uses.get(id(node), ()))

    def step(self, root, value):
        """The constant 'value' adds to the web's own value (esi + 0x5C: 0x5C; ecx - 1: -1), or None."""
        if not isinstance(value, ir.Op) or value.name not in ("add", "sub") or len(value.args) != 2:
            return None
        left, right = value.args
        if value.name == "add" and isinstance(left, ir.Const):
            left, right = right, left
        if not isinstance(right, ir.Const) or not self.own_read(root, left):
            return None
        number = right.value & ((1 << right.bits) - 1)
        if number >= 1 << (right.bits - 1):
            number -= 1 << right.bits
        return -number if value.name == "sub" else number

    def tested_in_loop(self, root, header):
        """Whether a branch that leaves the loop 'header' tests the web: its condition reads it, or a flag or
        temporary of its block worked out from it."""
        body = self.loops[header]
        readers = {id(statement) for statement, _, _, _ in self.reads.get(root, ())}
        for label in body:
            end = self.blocks[label].end
            if not isinstance(end, ir.Branch) or end.target in body and end.otherwise in body:
                continue
            if id(end) in readers:
                return True
            wanted = self.set_names(end.condition)
            for statement in reversed(self.blocks[label].statements):
                made = ("Flag", statement.name) if isinstance(statement, ir.SetFlag) \
                    else ("Temp", statement.temp.name) if isinstance(statement, ir.SetTemp) else None
                if made in wanted:
                    if id(statement) in readers:
                        return True
                    wanted.remove(made)
                    wanted |= self.set_names(statement.value)
        return False

    @staticmethod
    def set_names(expression):
        """The flags and temporaries 'expression' reads."""
        return {(type(node).__name__, node.name) for node in ir.walk(expression)
                if isinstance(node, (ir.Flag, ir.Temp))}

    # ---- a loop's counter ----

    def web_items(self):
        if not hasattr(self, "_items"):
            self._items = {}
            for item in list(self.variables.webs.parent):
                self._items.setdefault(self.variables.webs.find(item), []).append(item)
        return self._items

    def made_values(self, items):
        """[(statement, value)] for every value of the web where all are what a SetReg makes (a call that only
        hands the register back makes none); None otherwise."""
        found = []
        for item in items:
            if item[0] != "def":
                return None
            statement = self.variables.statement_of(item[1])
            if isinstance(statement, ir.Call) and item[2] not in self.variables.new_values(statement) \
                    and self.variables.passes_only(statement, item[2]):
                continue
            if not isinstance(statement, ir.SetReg):
                return None
            found.append((statement, self.resolved(statement)))
        return found

    def counted_loop(self, root, items):
        """The header of the loop the web counts round: it is stepped by 1 every time round it, and its other
        values are where it starts (a constant, a copy, a value read); None for any other web."""
        values = self.made_values(items)
        found = None
        for statement, value in values or ():
            if isinstance(value, (ir.Const, ir.Reg, ir.Load, ir.Stack)):
                continue
            step = self.step(root, value)
            if step is None or abs(step) != 1:
                return None
            loops = self.loops_of(statement)
            if loops and self.every_time(loops[-1], statement):
                found = loops[-1]
        if found is None or "base" in {self.address_use(path, address)
                                       for _, path, address, _ in self.reads.get(root, ())}:
            return None
        return found

    def counters(self):
        """{web root: the loop it counts} for the webs that count a loop, tested by its exit or indexing."""
        if not hasattr(self, "_counters"):
            self._counters = {}
            for root, items in self.web_items().items():
                header = self.counted_loop(root, items)
                if header is not None and (self.index_name(root) or self.tested_in_loop(root, header)):
                    self._counters[root] = header
        return self._counters

    def counter_name(self, root, items):
        """i for the number a loop counts (j where it is inside a counted loop, k inside two), or NAME_index
        where it indexes a table or an array of NAMEs; None for any other web."""
        header = self.counters().get(root)
        if header is None:
            return None
        indexed = self.index_name(root)
        if indexed is not None:
            return indexed
        body = self.loops[header]
        outer = {other for other in self.counters().values() if body < self.loops[other]}
        return self.local("ijk"[min(len(outer), 2)])

    # ---- an index into a table or an array ----

    def index_name(self, root):
        """NAME_index where every table and typed array the web indexes is of NAMEs; None where it indexes
        none, or two."""
        if not hasattr(self, "_indexed"):
            self._indexed = {}
            guest = self.writer.emitter.guest
            if getattr(self.writer.emitter, "typed_indexed", False):
                # an array field of a typed record (record->weapons[web]: the typing's indexed_hits)
                for struct, at, _, index, size in getattr(self.writer.emitter, "indexed_hits", {}).get(
                        self.writer.entry, {}).values():
                    node = stripped(index)
                    if not isinstance(node, ir.Reg) or struct not in guest.structs:
                        continue
                    found = next((field for field in (guest.inside(struct, at), guest.inside(struct, at + size))
                                  if field is not None and field[4] is not None and guest.unit(field[3]) == size), None)
                    if found is not None:
                        for item in self.variables.uses.get(id(node), ()):
                            self._indexed.setdefault(self.variables.webs.find(item), set()).add(found[2])
        names = set(self._indexed.get(root, ()))
        for _, path, _, node in self.reads.get(root, ()):
            table = self.table_indexed(path, node)
            if table is not None:
                names.add(table)
        if any(self.product(value)[1] > 1 for _, value in self.defs(self.web_items().get(root, ()))):
            return None
        names = {singular(self.snake_case(name)) for name in names}
        return self.local(names.pop() + "_index") if len(names) == 1 else None

    def table_indexed(self, path, node):
        """The name of the table symbols.txt names that the read 'node' indexes: the web times the size of one
        of its elements, added to an address in it; None otherwise."""
        position, scale, child = len(path) - 1, 1, node
        while position >= 0 and isinstance(path[position], ir.Op):
            op = path[position]
            if op.name in WRAPPERS:
                pass
            elif op.name in ("mul", "shl") and scale == 1:
                other = op.args[1] if op.args[0] is child else op.args[0]
                if not isinstance(other, ir.Const) or op.name == "shl" and op.args[0] is not child:
                    return None
                scale = other.value if op.name == "mul" else 1 << other.value
            else:
                break
            child, position = op, position - 1
        found = self.table_added(path[:position + 1], child, scale)
        # (the web added as it is to an array of bytes: a char array is text, walked or offset into, no table)
        return found[1] if found is not None and (scale > 1 or found[2] != "char") else None

    def table_added(self, path, child, size):
        """(start, name, type, count, size) of the array of elements of 'size' bytes the sum 'child' is part of
        adds an address of to it, on the way up to the read; None otherwise."""
        position, bases = len(path) - 1, []
        while position >= 0 and isinstance(path[position], ir.Op) and path[position].name in ("add",) + WRAPPERS:
            bases += [arg.value for arg in path[position].args if arg is not child and isinstance(arg, ir.Const)]
            child, position = path[position], position - 1
        for base in bases:
            found = self.writer.emitter.guest.containing(base)
            if found is not None and found[3] is not None and found[4] == size:
                return found
        return None

    # ---- addresses, offsets and bits worked out ----

    @staticmethod
    def product(value):
        """(the operand, the constant it is multiplied by) of a product or a shift left by constants."""
        scale = 1
        while True:
            value = stripped(value)
            if not isinstance(value, ir.Op) or value.name not in ("mul", "shl") or len(value.args) != 2 \
                    or not isinstance(value.args[1], ir.Const):
                return value, scale
            number = value.args[1].value
            scale *= number if value.name == "mul" else 1 << (number & 31)
            value = value.args[0]

    def base_struct(self, root):
        """The structure the web points at the start of: what is read through it says, else every one of its
        values' typing (def_kinds); None otherwise."""
        found = self.through(root)
        if found is not None:
            return found
        kinds = getattr(self.writer.emitter, "def_kinds", {}).get(self.writer.entry, {})
        structs = set()
        for item in self.web_items().get(root, ()):
            kind = kinds.get(item[1], {}).get(item[2]) if item[0] == "def" else None
            if kind is None or kind[0] == "handle" or kind[2] or kind[1] not in self.writer.emitter.guest.structs:
                return None
            structs.add(kind[1])
        return self.writer.one_structure(structs) if structs else None

    def field_address_name(self, root, items):
        """For the address of a field of a record (entity + 0x5C): the field's name where it is a record or an
        array in place, else NAME_ptr; None for any other web."""
        guest = self.writer.emitter.guest
        names = set()
        for _, value in self.made_values(items) or ():
            if not (isinstance(value, ir.Op) and value.name == "add" and len(value.args) == 2
                    and isinstance(value.args[1], ir.Const)):
                return None
            base = stripped(value.args[0])
            roots = {self.variables.webs.find(item) for item in self.variables.uses.get(id(base), ())} \
                if isinstance(base, ir.Reg) else set()
            if len(roots) != 1 or root in roots:
                return None
            struct = self.base_struct(roots.pop())
            found = guest.inside(struct, value.args[1].value) if struct is not None else None
            if found is None or found[5]:
                return None
            _, _, name, kind, count, _ = found
            names.add(name if guest.embeds(kind) or count is not None else name + "_ptr")
        return self.local(names.pop()) if len(names) == 1 else None

    def element_address_name(self, root, items):
        """For the address of an element of a table worked out from its number (i * 12 + the table): the
        element's structure, else NAME_entry; None for any other web."""
        guest = self.writer.emitter.guest
        names = set()
        for _, value in self.made_values(items) or ():
            if not (isinstance(value, ir.Op) and value.name == "add" and len(value.args) == 2
                    and isinstance(value.args[1], ir.Const)):
                return None
            _, size = self.product(value.args[0])
            found = guest.containing(value.args[1].value) if size > 1 else None
            if found is None or found[3] is None or found[4] != size or (value.args[1].value - found[0]) % size:
                return None
            names.add(self.snake_case(found[2]) if found[2] in guest.structs
                      else singular(self.snake_case(found[1])) + "_entry")
        return self.local(names.pop()) if len(names) == 1 else None

    def element_offset_name(self, root, items):
        """For the bytes from the start of a table to an element of it (i * 12, added to the table where it is
        read): NAME_offset; None for any other web."""
        sizes = {self.product(value)[1] for _, value in self.made_values(items) or ()}
        if len(sizes) != 1 or sizes == {1}:
            return None
        size = sizes.pop()
        names = set()
        for _, path, address, node in self.reads.get(root, ()):
            found = self.table_added(path, node, size) if self.address_use(path, address) == "base" else None
            if found is not None:
                names.add(found[1])
        if len(names) != 1:
            return None
        name = singular(self.snake_case(names.pop()))
        return self.local(name + ("_in_bytes" if name.endswith("_offset") else "_offset"))

    def field_bits_name(self, root, items):
        """For some bits of a field or a variable (flags & 0x10, packed >> 8): NAME_bits; for its value with a
        few bits cleared or set (flags & ~0x40, flags | 1): NAME; None for any other web."""
        names = set()
        for _, value in self.made_values(items) or ():
            some, changed = False, False
            while isinstance(value, ir.Op) and value.name in ("and", "or", "xor", "shr", "sar") \
                    and len(value.args) == 2:
                other = value.args[1]
                if value.name in ("or", "xor") and isinstance(other, (ir.Const, ir.Reg)):
                    changed = True
                elif not isinstance(other, ir.Const):
                    return None
                elif value.name == "and" and bin(other.value & 0xFFFFFFFF).count("1") >= 16:
                    changed = True
                else:
                    some = True
                value = stripped(value.args[0])
            if not (some or changed) or not isinstance(value, ir.Load):
                return None
            name = self.loaded_name(value)
            if name is None:
                return None
            names.add(name + "_bits" if some else name)
        return self.local(names.pop()) if len(names) == 1 else None

    def loaded_name(self, load):
        """The name of the field of a typed record, or of the variable, 'load' reads whole or in part from its
        start; None otherwise."""
        guest = self.writer.emitter.guest
        hit = self.writer.typed_hit(id(load))
        if hit is not None:
            found = guest.inside(hit[0], hit[1])
            return found[2] if found is not None and not found[5] and found[4] is None else None
        if not isinstance(load.address, ir.Const):
            return None
        found = guest.containing(load.address.value)
        if found is None or found[3] is not None or found[0] != load.address.value or found[2] in guest.structs:
            return None
        return self.snake_case(found[1])

    # ---- a pointer that walks records ----

    def through(self, root):
        """The structure the accesses through the web's values are of, as structure_hint reads them."""
        if not hasattr(self, "_through"):
            self._through = {}
            emitter = self.writer.emitter
            hits = [hit for hit in getattr(emitter, "struct_hits", {}).get(self.writer.entry, {}).values()
                    if len(hit) == 5 and not hit[3]]
            if getattr(emitter, "typed_indexed", False):
                hits += getattr(emitter, "indexed_hits", {}).get(self.writer.entry, {}).values()
            for hit in hits:
                if isinstance(hit[2], ir.Reg) and hit[0] in emitter.guest.structs:
                    for definition in self.variables.uses.get(id(hit[2]), ()):
                        self._through.setdefault(self.variables.webs.find(definition), set()).add(hit[0])
        return self.writer.one_structure(self._through.get(root, set()))

    def walker_name(self, root, items):
        """For a pointer a loop moves on by one element of an array each time: the element's structure where
        its accesses or its start say one of that size (weapon_spec), or NAME_entry where it starts in the
        table NAME of elements that size (NAME_FIELD_ptr where it starts at a field of the first: that field of
        each); None for any other web."""
        defs = self.defs(items)
        steps, starts = set(), []
        looped = False
        for statement, value in defs:
            if isinstance(value, ir.Op) and self.writer.updates(self.variables, root, value):
                step = self.step(root, value)
                steps.add(step)
                looped = looped or bool(self.loops_of(statement))
            else:
                starts.append(value)
        if not looped or len(steps) != 1 or None in steps or "base" not in {
                self.address_use(path, address) for _, path, address, _ in self.reads.get(root, ())}:
            return None
        size = abs(steps.pop())
        guest = self.writer.emitter.guest
        struct = self.through(root)
        if struct is not None:
            return self.local(self.snake_case(struct)) if guest.structs[struct][0] == size else None
        tables = set()
        for value in starts:
            found = guest.containing(value.value) if isinstance(value, ir.Const) else None
            if found is None or found[3] is None or found[4] != size or found[2] == "char":
                return None
            tables.add((found[1], found[2], (value.value - found[0]) % size))
        if len(tables) != 1:
            return None
        name, kind, within = tables.pop()
        element = self.snake_case(kind) if kind in guest.structs else singular(self.snake_case(name)) + "_entry"
        if within:    # (it starts at a field of the first element: the walk is that field of each)
            field = guest.inside(kind, within) if kind in guest.structs else None
            if field is None or field[5]:
                return None
            element = f"{element}_{field[2]}_ptr"
        return self.local(element)

    def kind(self, root, items):
        """The class of a web with a value the code works out, for --hint-stats."""
        defs = self.defs(items)
        reads = self.reads.get(root, [])
        uses = {self.address_use(path, address) for _, path, address, _ in reads}
        worked = [(statement, value) for statement, value in defs if isinstance(value, ir.Op)]
        if not worked and any(isinstance(value, ir.Stack) for _, value in defs):
            return "read back from a stack slot, not worked out"
        if any(value.name.startswith("f.") for _, value in worked):
            return "float arithmetic"
        own = [(statement, value) for statement, value in worked if self.writer.updates(self.variables, root, value)]
        steps = [(statement, self.step(root, value)) for statement, value in own]
        looped = [(statement, step) for statement, step in steps if step is not None and self.loops_of(statement)]
        if looped:
            if "base" in uses:
                return "pointer stepped by a constant in a loop"
            if {abs(step) for _, step in looped} == {1}:
                tested = self.tested_in_loop(root, self.loops_of(looped[0][0])[-1])
                return "counter by 1 in a loop, " + ("tested by its exit" if tested else "not tested")
            return "number stepped by a constant in a loop"
        if own:
            return "updated from itself otherwise (sums, shifts)"
        if "index" in uses:
            return "index scaled in an address"
        if any(isinstance(node, ir.Load) for statement, path, _, _ in reads if isinstance(statement, ir.Branch)
               for parent in path for node in ir.children(parent)):
            return "compared with a value read from memory"
        if worked and all(value.name in BIT_OPS for _, value in worked):
            return "mask, shift or bit test"
        if "base" in uses:
            return "address or pointer worked out"
        if worked and all(value.name in ("add", "sub") and any(isinstance(arg, ir.Const) for arg in value.args)
                          for _, value in worked):
            return "a value and a constant (offset)"
        return "other arithmetic: " + "/".join(sorted({value.name for _, value in worked}) or ["no operation"])
