"""
Name:        string_copies.py
Description: the x86 writer's joined copies: a run of word, half and byte stores that copy a string out of the
             XBE's read-only data, as MSVC inlines a strcpy or a memcpy of a size it knows, written as one copy
             of its bytes
Version:     0.1.0
Created:     17-12-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

MSVC copies a string it knows the length of a word at a time: `strcpy(action->name, "CyclopsDoors")` is

    mov eax, [text]       mov [esi], eax
    mov ecx, [text+4]     mov [esi+4], ecx  ...  mov dx, [text+12]  mov [esi+12], dx

and a longer one `rep movsd` and the last half and byte (`mov ecx, 6; rep movsd; movsb`). The C had one line for
each of those moves, `MEM32(Action_name_VA(action) + 0x4u) = MEM32(CyclopsDoorsActionNameText_VA + 0x4u)`; this
writes the run as the copy it is:

    x86_rep_movs8(Action_name_VA(action), CyclopsDoorsActionNameText_VA, 0xEu);

the byte copy x86.h already has, of exactly the bytes the moves copy: every byte of the source's words, the NUL
and what lies past it in the last word too. It is never a strcpy, which would stop at the NUL.

A run is joined where it is one copy for certain:

- its moves are one after another in a block, each a store whose value is the same width read at a constant
  address (MEMn(to + k) = MEMn(from + k)), the store of a register a move before it loaded so (eax =
  MEM32(from + k); MEM32(to + k) = eax, also through the low half or byte of a register: (eax & ~0xFFu) |
  MEM8(...)), or a REP MOVS of a constant count (x86_rep_movs32(to, from, 6u)), the first of the run;
- each picks up where the one before left off, at the destination and at the source alike; the destination is
  the same address (an expression of registers, no memory read) plus a constant, or after REP MOVS that address
  moved on by a constant (to += 0x14u, as edi is);
- the source is in .rdata, which the XBE's header makes read-only and nothing ever writes: the copy can go a byte
  at a time instead of a word at a time and read the same bytes, whatever the destination;
- the source is a string: inside one variable symbols.txt gives a char type, or inside none;
- two moves or more, or one that copies a whole variable of char (NewlineText, char[2], by one MEM16).

Between the moves the run lets by a register set to a value that reads no memory, and a load at a read-only
address; such a statement, a register the run loaded that the code reads after it, and the destination's move
on (to += 0x14u) where the code reads the register after it, are written as they were, after the copy. The
registers the run only loaded to store are not written. The copy goes where the run's first move was.

A run may also go out of order, as MSVC schedules a string's words among the other stores of a record it fills
in (vcVolumeObject_Register: the words at +0xC, +4 and +8 of its locals, then four fields, then the last three
bytes at +0x10): its moves to the same address plus a constant, none moved on, with the same distance between
destination and source, together every byte from the first to the last once; between them the stores at the
same address plus a constant whose value reads no memory and nothing the run loaded, none of them inside the
copy's bytes. Nothing between reads those bytes or writes them, so the copy at the first move writes what the
moves wrote by the last, the same bytes.
"""

import bisect
import functools
import json
import re

from v60 import ir

from . import disassembler

MASK = 0xFFFFFFFF
STRING_KINDS = ("char",)     # the types of symbols.txt's variables a copy is of a string from
WHOLE_ACCESS = re.compile(r"MEM8\((.*)\)")
NARROWING = ("trunc", "fits")    # the low byte or half of a register, as a store of it takes it
BEFORE_MOVES = (ir.SetReg, ir.SetTemp, ir.SetFlag, ir.Store, ir.Effect)   # what may stand between a load and the run


@functools.lru_cache(maxsize=1)
def read_only():
    """[(start, end)] of the XBE's .rdata, which its header leaves without the writable flag."""
    sections = json.load(open(disassembler.ANALYSIS_JSON))["sections"]
    return tuple((int(s["virtual_addr"], 16), int(s["virtual_addr"], 16) + s["virtual_size"])
                 for s in sections if s["name"] == ".rdata" and "W" not in s.get("flags", ""))


def in_read_only(start, end):
    return any(low <= start and end <= high for low, high in read_only())


def signed(value):
    value &= MASK
    return value - (1 << 32) if value & 0x80000000 else value


def parts(address):
    """(base, offset) of an address: an expression and the constant added to it; base None for a constant."""
    if isinstance(address, ir.Const):
        return None, address.value & MASK
    if isinstance(address, ir.Op) and len(address.args) == 2 and address.name in ("add", "sub"):
        left, right = address.args
        if isinstance(right, ir.Const):
            return left, signed(right.value if address.name == "add" else -right.value)
        if isinstance(left, ir.Const) and address.name == "add":
            return right, signed(left.value)
    return address, 0


def reads_memory(node):
    if isinstance(node, ir.Load):
        return True
    return isinstance(node, ir.Op) and any(reads_memory(arg) for arg in node.args)


def reads_register(node, index):
    if isinstance(node, ir.Reg):
        return node.index == index
    if isinstance(node, ir.Load):
        return reads_register(node.address, index)
    return isinstance(node, ir.Op) and any(reads_register(arg, index) for arg in node.args)


def registers_read(node):
    """The registers an expression reads."""
    if isinstance(node, ir.Reg):
        return {node.index}
    if isinstance(node, ir.Load):
        return registers_read(node.address)
    return set().union(*(registers_read(arg) for arg in node.args)) if isinstance(node, ir.Op) else set()


def constant_load(node):
    """(address, bits) of a read at a constant address, or None."""
    if isinstance(node, ir.Load) and isinstance(node.address, ir.Const):
        return node.address.value & MASK, node.bits
    return None


def loaded(statement):
    """(address, bits) of the memory the low bits of the value a SetReg gives its register are, read at a
    constant address: MEM32(a), MEMn(a) widened with zeros, or (reg & ~0xFF..u) | MEMn(a) (the register's low
    byte or half replaced); None for any other."""
    value = statement.value
    found = constant_load(value)
    if found is not None:
        return found if found[1] == 32 else None
    if isinstance(value, ir.Op) and value.name == "zext":
        return constant_load(value.args[0])
    if isinstance(value, ir.Op) and value.name == "or" and len(value.args) == 2:
        for kept, new in (value.args, value.args[::-1]):
            if not (isinstance(new, ir.Op) and new.name == "zext"):
                continue
            found = constant_load(new.args[0])
            if found is None or not (isinstance(kept, ir.Op) and kept.name == "and" and len(kept.args) == 2):
                continue
            mask = next((arg.value for arg in kept.args if isinstance(arg, ir.Const)), None)
            register = next((arg for arg in kept.args if isinstance(arg, ir.Reg)), None)
            if mask is not None and register is not None and register.index == statement.index \
                    and mask & ((1 << found[1]) - 1) == 0:
                return found
    return None


def stored_from(statement, held):
    """The constant address the bytes a store writes are read from: a read of its width there, or a register of
    'held' ({register: (address, bits)}) loaded from there, whole or its low byte or half. None for any other."""
    value, bits = statement.value, statement.bits
    found = constant_load(value)
    if found is not None:
        return found[0] if found[1] == bits else None
    if isinstance(value, ir.Op) and value.name in NARROWING and value.bits == bits:
        value = value.args[0]
    elif bits != 32:
        return None
    found = held.get(value.index) if isinstance(value, ir.Reg) else None
    return found[0] if found is not None and found[1] >= bits else None


class Run:
    """A run of moves that copy bytes from 'source' on to 'base' + 'start' on, one after another."""

    def __init__(self):
        self.base = self.start = self.end = self.source = None
        self.shift = 0          # what the destination's register has moved on by since the run started
        self.moves = []         # (a statement that stores: a Store or the REP MOVS, its offset from the start)
        self.loads = {}         # id of a SetReg the run loads a register with, to store it -> its register
        self.passed = set()     # ids of the statements let by, written as they were
        self.advances = {}      # id of a SetReg that moves the destination's register on -> its register
        self.statements = []

    def fits(self, base, offset, source):
        return base == self.base and offset + self.shift == self.end and source - self.end == self.source - self.start

    def lies(self, base, offset, source, size, pieces):
        """Whether a move out of order is the same copy's: the same destination, not moved on, the same distance
        to the source, and none of its bytes copied yet ('pieces': [(offset, bytes)] of the moves so far)."""
        return base == self.base and base is not None and not self.shift \
            and source - offset == self.source - self.start \
            and not any(start < offset + size and offset < start + count for start, count in pieces)


def move(statement, held):
    """((base, offset), source, bytes) of a statement that copies bytes from a constant address: a REP MOVS of a
    constant count, a store of a read there or of a register 'held' loaded from there; None for any other."""
    if isinstance(statement, ir.Effect) and statement.name.startswith("x86_rep_movs") and len(statement.args) == 3:
        to, source, count = statement.args
        if isinstance(source, ir.Const) and isinstance(count, ir.Const):
            unit = int(statement.name[len("x86_rep_movs"):]) // 8
            return parts(to), source.value & MASK, unit * (count.value & MASK)
        return None
    if isinstance(statement, ir.Store) and statement.bits in (8, 16, 32):
        source = stored_from(statement, held)
        if source is not None:
            return parts(statement.address), source, statement.bits // 8
    return None


def scan(statements, at, scattered=False):
    """The run that starts at statements[at] (a load or a move), or None. Before its first move it takes any
    statement but a call (written as it was, before the copy), and the registers loaded from a constant address
    that nothing but a move reads; between its moves only loads at a read-only address, the destination's
    register moved on by a constant, and registers or temporaries set to a value that reads no memory and nothing
    the run loaded. 'scattered': its moves may go out of order, with stores beside the copy between them (None
    where they do not make one copy)."""
    first = statements[at]
    if move(first, {}) is None and not (isinstance(first, ir.SetReg) and loaded(first) is not None):
        return None
    run, held, items = Run(), {}, []     # held: a register loaded -> (address, bits, its item's number)
    pieces, beside = [], []     # (offset, bytes) of each move; (offset, bytes, item's number) of the stores let by

    def unhold(register):
        # (something else reads the register: its load is written as it was, and no move takes it)
        number = held.pop(register)[2]
        items[number] = (items[number][0], "passed")
    while at < len(statements):
        statement = statements[at]
        found = move(statement, {r: value[:2] for r, value in held.items()})
        if found is not None:
            (base, offset), source, size = found
            if base is not None and (reads_memory(base) or any(reads_register(base, r) for r in held)):
                break
            if isinstance(statement, ir.Effect) and run.moves:
                break       # (a REP MOVS only starts a run)
            if not run.moves:
                run.base, run.start, run.end, run.source = base, offset, offset, source
            elif run.fits(base, offset, source):
                pass
            elif not (scattered and run.lies(base, offset, source, size, pieces)):
                break
            if offset + run.shift == run.end:
                run.moves.append((statement, run.end))
                pieces.append((run.end, size))
                run.end += size
            else:
                run.moves.append((statement, offset))
                pieces.append((offset, size))
            items.append((statement, "move"))
            at += 1
            continue
        guarded = isinstance(statement, ir.SetReg) and run.base is not None \
            and reads_register(run.base, statement.index)
        if isinstance(statement, ir.SetReg) and loaded(statement) is not None and not guarded:
            address, bits = loaded(statement)
            if run.moves and not in_read_only(address, address + bits // 8):
                break       # (between the moves, a read of nothing the copy could write)
            held[statement.index] = loaded(statement) + (len(items),)
            items.append((statement, "load"))
        elif run.moves:
            if isinstance(statement, ir.SetReg) and isinstance(run.base, ir.Reg) \
                    and statement.index == run.base.index:
                step = parts(statement.value)
                if step[0] != run.base:
                    break
                run.shift += step[1]
                items.append((statement, "advance"))
            elif isinstance(statement, (ir.SetReg, ir.SetTemp)) and not reads_memory(statement.value) \
                    and not any(reads_register(statement.value, r) for r in held) and not guarded:
                if isinstance(statement, ir.SetReg):
                    held.pop(statement.index, None)     # (its load is the run's no more: a store of it is no move)
                items.append((statement, "passed"))
            elif scattered and isinstance(statement, ir.Store) and not run.shift \
                    and parts(statement.address)[0] == run.base and run.base is not None \
                    and not reads_memory(statement.value) \
                    and not any(reads_register(statement.value, r) for r in held):
                beside.append((parts(statement.address)[1], statement.bits // 8, len(items)))
                items.append((statement, "passed"))
            else:
                break
        elif isinstance(statement, BEFORE_MOVES):
            for register in [r for r in held if any(reads_register(expression, r) for expression in
                                                    ir.statement_expressions(statement))]:
                unhold(register)
            if isinstance(statement, ir.SetReg) and statement.index in held:
                unhold(statement.index)
            items.append((statement, "passed"))
        else:
            break
        at += 1
    while items and items[-1][1] != "move":
        items.pop()     # (what follows the last move is the code's after it)
    if not run.moves:
        return None
    if scattered:
        distance = run.source - run.start     # (the source's address less the destination's, of every move)
        pieces.sort()
        run.start, run.end = pieces[0][0], pieces[-1][0] + pieces[-1][1]
        if any(start + count != after for (start, count), (after, _) in zip(pieces, pieces[1:])) or \
                any(number < len(items) and offset < run.end and run.start < offset + count
                    for offset, count, number in beside):
            return None     # (not every byte once, or a store between into the copy's bytes)
        run.source = run.start + distance
    run.moves = [(statement, offset - run.start) for statement, offset in run.moves]
    for statement, how in items:
        run.statements.append(statement)
        if how == "load":
            run.loads[id(statement)] = statement.index
        elif how == "advance":
            run.advances[id(statement)] = statement.index
        elif how == "passed":
            run.passed.add(id(statement))
    return run


def runs_of(statements):
    """The runs of a block's statements (any length: Plan picks the ones it joins)."""
    found, at = [], 0
    while at < len(statements):
        run = scan(statements, at, scattered=True) or scan(statements, at)
        if run is None:
            at += 1
            continue
        found.append(run)
        at += len(run.statements)
    return found


def string_source(guest, start, end):
    """Whether bytes [start, end) are a string's: inside one variable symbols.txt gives a char type, or
    inside none. (the variable, whether the bytes are all of it)."""
    if guest is None:
        return False, False
    found = guest.containing(start)
    if found is not None:
        first, name, kind, count, size = found
        last = first + size * (count or 1)
        return kind in STRING_KINDS and end <= last, kind in STRING_KINDS and start == first and end == last
    position = bisect.bisect_left(guest.starts, start)
    return position == len(guest.starts) or guest.starts[position] >= end, False


class Plan:
    """The joined copies of one function (an X86Writer's): what each statement of a run writes."""

    def __init__(self, writer):
        self.writer = writer
        self.lines = {}     # id of the statement the copy is written at -> the run
        self.silent = set()     # ids of the statements the copy stands for
        guest = getattr(writer.emitter, "guest", None)
        for block in writer.function.blocks.values():
            for run in runs_of(block.statements):
                if self.joined(run, guest):
                    self.plan(run)

    @staticmethod
    def joined(run, guest):
        """Whether the run is one copy of a string out of read-only data, to be written as one."""
        size = run.end - run.start
        if not in_read_only(run.source, run.source + size):
            return False
        string, whole = string_source(guest, run.source, run.source + size)
        stores = sum(1 for move in run.moves if isinstance(move[0], ir.Store))
        if not string or not stores or len(run.moves) < 2 and not whole:
            return False
        # (a constant destination: anywhere but in the source's section)
        return run.base is not None or not any(low < run.start + size and run.start < high
                                               for low, high in read_only())

    def plan(self, run):
        live = self.writer.after.get(id(run.statements[-1]))
        if live is None:    # (not known: every register the run sets is read after it)
            needed = set(run.loads.values()) | set(run.advances.values())
        else:
            needed = {variable[1] for variable in live if variable[0] == "r"}
        # a load or a move on is written where the code reads its register after the run: the last that sets
        # it, and the one before where that one keeps some of it ((edx & ~0xFFu) | MEM8(...), to += 0x14u)
        kept = set()
        for statement in reversed(run.statements):
            if isinstance(statement, ir.SetReg) and statement.index in needed:
                kept.add(id(statement))
                if not reads_register(statement.value, statement.index):
                    needed.discard(statement.index)
            if id(statement) in run.passed or id(statement) in kept:
                # (what a statement written as it was reads: t1 = edi after to += 0x14u)
                for expression in ir.statement_expressions(statement):
                    needed |= registers_read(expression)
        for statement in run.statements:
            key = id(statement)
            if key in run.passed or key in kept and (key in run.loads or key in run.advances):
                continue
            self.silent.add(key)
        self.lines[id(run.moves[0][0])] = run

    def printed(self, statement):
        run = self.lines.get(id(statement))
        if run is not None:
            return [self.text(run, statement)]
        return [] if id(statement) in self.silent else None

    def text(self, run, first):
        """x86_rep_movs8(to, from, count); with the destination by its field where the typing knows one."""
        writer = self.writer
        writer.current = first
        size = run.end - run.start
        to = None
        guest = getattr(writer.emitter, "guest", None)
        advanced = False
        for statement in run.statements:
            if id(statement) in run.advances:
                advanced = True     # (past the destination's move on, the typing's record is the moved register)
            if advanced or guest is None or not isinstance(statement, ir.Store):
                continue
            move = next((move for move in run.moves if move[0] is statement), None)
            found = writer.struct_record(id(statement)) if move is not None else None
            if found is not None and found[2] - move[1] >= 0:
                place = WHOLE_ACCESS.fullmatch(guest.field(found[0], found[1], found[2] - move[1], 8)[0])
                if place is not None:
                    to = place.group(1)
                    break
        if to is None:
            if run.base is None:
                node = ir.const(run.start & MASK)
            elif run.start:
                node = ir.op("add", (run.base, ir.const(run.start & MASK)), 32)
            else:
                node = run.base
            to = writer.exact(node)
        source = writer.exact(ir.const(run.source))
        count = f"{size}u" if size < 10 else f"0x{size:X}u"
        return f"x86_rep_movs8({to}, {source}, {count});"


def printed(writer, statement):
    """The lines of 'statement' where it is in a joined copy: the copy at its first move, [] for the others
    the copy stands for; None for a statement written as it is."""
    plan = writer.__dict__.get("_string_copies")
    if plan is None:
        plan = writer._string_copies = Plan(writer)
    return plan.printed(statement)
