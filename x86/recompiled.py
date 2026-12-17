# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        recompiled.py
Description: what a function left recompiled reads, writes and takes, as the decompiled C that calls it sees it
Version:     0.5.0
Created:     27-10-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

The decompiled C calls the functions that stay recompiled (the x87's, the ones that call through a
pointer, the XDK's...) through the guest's stack and the register globals, as the recompiled code calls
them (decompile.py). For the decompiler's data flow such a call needs what it works out for its own
functions: the parts of the registers the function reads before writing them, the ones it may write and
the ones it writes on every way back, and how many arguments it takes from the stack. The game passes
values in registers of the compiler's choosing between its own functions (ESI, EDI, EBX), so none of that
is assumed: it is read from the function's machine code, followed an instruction at a time with ESP, EBP
as a frame, and the registers it saves and puts back.

Each part of a register (bits 0-7, 8-15, 16-31, as the data flow's variables) is as the caller left it
(ORIG), written (NEW), or either, by the way taken (MAYBE). A part read while it may hold the caller's
value is an input. "push esi" with ESI as the caller left it saves it, and "pop esi" from that slot gives
it back: a function that saves and restores a register does not write it. ESP is an offset from where it
stood at the function's start, or from where an "and esp, -16" left it (a frame aligned for the x87's
doubles, left by "mov esp, ebp"). A stack access from offset 4 on, through ESP or the frame EBP holds,
reads an argument; one that takes the address of an argument (a variable argument list, a structure
passed whole) leaves the count to the caller (escapes): the words the caller frees for the call, which
may be several calls on ("add esp, N" for the arguments of all the calls since the last one), less the
ones the calls before it took (Scan.call_words); where the code does not say them, nothing does, and the
decompiled C does not make the call with its arguments as values (decompile.py).

A call takes its callee's summary. A call through a pointer takes the compiler's convention for code it
cannot see (EAX, ECX and EDX written; ECX and EDX in from the XDK's C++, "this" and a fastcall's
second argument, nothing from the game's C and the C runtime's, whose callbacks are cdecl) and, the
game's C being C, drops nothing: its caller
drops the arguments when it likes ("add esp, 8" or "pop ecx", a few instructions on). When the function
does not come out even that way, it is followed again with each such call dropping what was pushed for it
(stdcall, as the kernel's functions are). A jump into another function's code that is not a call of it
(the tail of memmove, the x87 control word put back) is followed as this function's own.

Where what a call through a pointer drops is certain (the functions a run saw it reach agree, it is the
kernel's, its caller drops the arguments right after it, or nothing was pushed for it), the decompiled C
makes it as the recompiled code does (decompile.py): the site's drop, the registers it reads and the words
it is handed are kept by the call's address (Summaries.icalls); the words, where it drops nothing itself,
are the ones its caller frees for it too (Summaries.icall_guessed has the calls whose words the code does
not say).

The C runtime's x87 helpers (_CIacos and its kin) are known by their contract (CONTRACTS); a jump through
the kernel's table returns for the function that makes it, as a jump to another function does, and so
does a jump through any other pointer where every call of the function drops its arguments right after
it (cdecl, so the code it jumps to drops none), the arguments as many as each call hands it (the kernel's
DbgPrint, which takes as many as its format asks for). A frame set below the locals ("lea ebp, [esp - N]") is
followed back up by "add ebp, N" to the "mov esp, ebp" that ends the function.

A function is not known, and the decompiled code does not call it, when ESP cannot be followed (it moves
by a value, as _chkstk's does), when it reads its return address, when it jumps through a pointer and
what that drops is not certain, or when it calls a function not known.
"""
import bisect
import os
import re

from . import disassembler as dis
from .profile import EAX, EBP, ECX, EDX, ESP

ORIG, NEW, MAYBE = 0, 1, 2
FULL_NAMES = ("eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi")
PARTS_OF = {}       # Capstone's register name -> (register, its parts)
for _index, _name in enumerate(FULL_NAMES):
    PARTS_OF[_name] = (_index, (0, 1, 2))
    PARTS_OF[_name[1:]] = (_index, (0, 1))
    if _index < 4:
        PARTS_OF[_name[1] + "l"] = (_index, (0,))
        PARTS_OF[_name[1] + "h"] = (_index, (1,))
ALL_PARTS = frozenset((register, part) for register in range(8) if register != ESP for part in range(3))
UNSEEN_CALLS_READ = frozenset((register, part) for register in (ECX, EDX) for part in range(3))
UNSEEN_CALLS_WRITE = frozenset((register, part) for register in (EAX, ECX, EDX) for part in range(3))
# The C runtime's x87 helpers (MSVC's intrinsics, x87.HELPERS), by their contract: their values on the
# x87's stack, none on the guest's, EAX, ECX and EDX theirs to change. Inside, they run on through their
# return address and jump about in code they share, which the scan does not follow.
CONTRACTS = {name: (frozenset(), UNSEEN_CALLS_WRITE, frozenset(), 0, 0)
             for name in ("crt_CIacos", "crt_CIasin", "crt_CIpow", "crt_CIpow_default", "crt_CIfmod")}
# the bytes of arguments each of the kernel's functions drops, by its ordinal: xboxrecomp's
# stdcall_args_for_ordinal, which its kernel bridges keep the stack even by (the XBE's table of the
# kernel's functions is the program's: disassembler.Program.kernel_thunks)
KERNEL_BRIDGE = os.path.join(dis.REPO, "..", "xboxrecomp", "src", "kernel", "kernel_bridge.c")


def kernel_drops():
    if not os.path.exists(KERNEL_BRIDGE):
        return {}
    text = open(KERNEL_BRIDGE, encoding="utf-8", errors="replace").read()
    start = text.find("static int stdcall_args_for_ordinal")
    body = text[start:text.find("\n}", start)] if start >= 0 else ""
    return {int(ordinal): int(count) for ordinal, count in re.findall(r"case\s+(\d+):\s*return\s+(\d+);", body)}
# the ways a function is followed, in turn, until it comes out even: what a call through a pointer drops
# (by the call: nothing when an "add esp" or a "pop" follows before the next jump, else what was pushed
# for it; nothing; the arguments pushed for it; those and the registers pushed since the last call, which
# may be arguments too), and a call of the kernel's not in xboxrecomp's table (the arguments pushed; with
# the registers)
MODES = (("site", "pushed"), ("cdecl", "pushed"), ("pushed", "pushed_all"), ("pushed_all", "pushed_all"))
PUSHED = -1     # a slot of the saved ones that holds something this function pushed, not a register
SAVED_BY_CALLEE = (3, 5, 6, 7)      # EBX, EBP, ESI, EDI: the registers a function puts back as it found them
# the instructions whose first operand, in memory, is read and not written (Scan.stack_touches)
STACK_READS = frozenset((
    "cmp", "test", "push", "call", "jmp", "bt", "fld", "fild", "fadd", "fsub", "fsubr", "fmul", "fdiv", "fdivr",
    "fcom", "fcomp", "ficom", "ficomp", "fiadd", "fisub", "fisubr", "fimul", "fidiv", "fidivr", "fldcw", "fldenv",
    "frstor", "mul", "imul", "div", "idiv"))


class NotKnown(Exception):
    pass

FREED_LATER = -1      # icall_site: the words are the ones what comes after the call frees (Summaries.scan)


class Summary:
    def __init__(self, inputs=frozenset(), writes=frozenset(), always=ALL_PARTS, arguments=0, drops=0,
                 escapes=False, known=True, why=""):
        self.inputs = frozenset(inputs)     # (register, part) read while it may hold the caller's value
        self.writes = frozenset(writes)     # written on some way back
        self.always = frozenset(always)     # written on every way back
        self.arguments = arguments          # the words of arguments it reads from the stack itself
        self.drops = drops                  # the bytes of them it drops when it returns ("ret N")
        self.escapes = escapes              # takes the address of its arguments: its callers say how many
        self.addressed = 0                  # the words up to the highest argument whose address it takes
        self.known = known
        self.why = why

    def key(self):
        return (self.inputs, self.writes, self.always, self.arguments, self.drops, self.escapes, self.known)


class State:
    """ESP as (base, offset): base 0 the function's start, another the address of the "and esp" that
    aligned it (None: not known); the frame EBP holds, the same way; each register part's state; the
    slots holding a register as the caller left it {(base, offset): register}; the bytes pushed since the
    last call, without the registers saved and with them (what a call through a pointer may drop:
    MODES); the constants pushed and the one EAX holds ({slot or "eax": value}: what _chkstk and
    __SEH_prolog are handed). A slot EBP was pushed to while it held the frame has that frame among the
    constants, for the pop that gives it back: a function that aligns its stack ("and esp, -8") keeps its
    frame so while it uses EBP for something else, and ends in "pop ebp; mov esp, ebp"."""
    __slots__ = ("esp", "frame", "status", "saved", "pushed", "pushed_all", "constants")

    def __init__(self, esp, frame, status, saved, pushed, pushed_all, constants):
        self.esp, self.frame, self.status, self.saved = esp, frame, status, saved
        self.pushed, self.pushed_all, self.constants = pushed, pushed_all, constants

    def copy(self):
        return State(self.esp, self.frame, list(self.status), dict(self.saved), self.pushed, self.pushed_all,
                     dict(self.constants))

    def merged(self, other):
        status = [a if a == b else MAYBE for a, b in zip(self.status, other.status)]
        saved = {slot: register for slot, register in self.saved.items() if other.saved.get(slot) == register}
        constants = {key: value for key, value in self.constants.items() if other.constants.get(key) == value}
        return State(self.esp if self.esp == other.esp else None, self.frame if self.frame == other.frame else None,
                     status, saved, self.pushed if self.pushed == other.pushed else None,
                     self.pushed_all if self.pushed_all == other.pushed_all else None, constants)

    def same(self, other):
        return (self.esp, self.frame, self.status, self.saved, self.pushed, self.pushed_all, self.constants) == \
            (other.esp, other.frame, other.status, other.saved, other.pushed, other.pushed_all, other.constants)

    def forget(self, base, low, high):
        """The slots from 'low' up to 'high' of 'base' were written."""
        for slot in [slot for slot in self.saved if slot[0] == base and low < slot[1] + 4 and slot[1] < high]:
            del self.saved[slot]
        for slot in [slot for slot in self.constants if slot != "eax" and slot[0] == base
                     and low < slot[1] + 4 and slot[1] < high]:
            del self.constants[slot]


def signed(value):
    return value - (1 << 32) if value & 0x80000000 else value


def restored(held, register):
    """The state of a register popped from a slot that holds 'held': as the caller left it if it saved
    it there, written if this function pushed something else, either when the slot is not known (it
    may be put back from a place this does not follow: the decompiled caller then hands its value in)."""
    if held == register:
        return ORIG
    return NEW if held is not None else MAYBE


def moved(position, amount):
    return None if position is None else (position[0], position[1] + amount)


class Summaries:
    """The summaries of a program's functions (disassembler.Program), worked out together until none
    changes: a function's depends on its callees'. 'targets': {call site: functions a run saw it reach}
    (analysis/icall_sites.json), which say what a call through a pointer drops."""

    def __init__(self, program, targets=None, cxx=None):
        self.program = program
        self.targets = targets or {}
        # whether a function is C++ (the XDK's Direct3D and DirectSound), whose calls through a pointer
        # pass "this" in ECX; the game's and the C runtime's are C, whose callbacks read no register
        self.cxx = cxx or (lambda entry: True)
        self.found = {}
        self.callees = {}
        self.entries = sorted(program.functions)
        self.fragments = {}
        self.kernel = kernel_drops()
        self.icalls = {}        # a call through a pointer's address -> (what it drops, the registers it reads, its words)
        self.icall_guessed = set()      # the ones of icalls whose words the code does not say (Scan.call_words)
        self.site_words = {}    # a function followed -> {a call's return address: the words it hands, None if not said}
        self.site_scans = {}    # a call's return address -> the functions followed through it
        self.answered = {}      # a library's entry the port answers by hand -> its Summary by its convention,
                                # where its machine code is not known (answered.py)

    def fragment(self, address):
        """Code no function's bounds hold (memmove's tails, past where the disassembler ends it), decoded
        from 'address' up to the next function."""
        if address not in self.fragments:
            position = bisect.bisect_right(self.entries, address)
            end = self.entries[position] if position < len(self.entries) else address + 0x1000
            listed = list(self.program.md.disasm(self.program.read(address, end - address) or b"", address))
            code = dis.Function(address, end, "fragment")
            for n, insn in enumerate(listed):
                instruction = self.program.convert(insn)
                if instruction.flow == dis.FLOW_COMPUTED and instruction.operands[0].kind == "mem":
                    self.program.jump_table(instruction, listed[:n], code)
                code.instructions[instruction.address] = instruction
            self.fragments[address] = code
        return self.fragments[address]

    def containing(self, address):
        """The function whose code holds 'address' (not at its start), or None."""
        position = bisect.bisect_right(self.entries, address) - 1
        if position < 0:
            return None
        entry = self.entries[position]
        end = self.program.functions[entry][0]
        if entry < address < end and address in self.program.function(entry).instructions:
            return entry
        return None

    def compute(self, entries):
        """Summaries of 'entries' and everything they call, in self.found."""
        needed, pending = set(), list(entries)
        owners = {}
        while pending:
            entry = pending.pop()
            if entry in needed or entry not in self.program.functions:
                continue
            needed.add(entry)
            self.callees[entry], owners[entry] = self.called(entry)
            pending.extend(self.callees[entry] | owners[entry])
        # a function that runs another's code as its own depends on what that code calls
        changed = True
        while changed:
            changed = False
            for entry in needed:
                for owner in owners[entry]:
                    more = (self.callees.get(owner, set()) | {owner}) - self.callees[entry] - {entry}
                    if more:
                        self.callees[entry] |= more
                        changed = True
        callers = {entry: set() for entry in needed}
        for entry in needed:
            for callee in self.callees[entry]:
                if callee in callers:
                    callers[callee].add(entry)
        for entry in needed:
            self.found.setdefault(entry, Summary(drops=self.ret_drops(entry)))
        work = sorted(needed)
        queued = set(work)
        while work:
            entry = work.pop()
            queued.discard(entry)
            new = self.scan(entry)
            if new.key() != self.found[entry].key():
                self.found[entry] = new
                for caller in callers[entry]:
                    if caller not in queued:
                        queued.add(caller)
                        work.append(caller)
        return {entry: self.found[entry] for entry in entries if entry in self.found}

    def called(self, entry):
        """The functions a function calls or jumps to, and the ones whose code it may run as its own."""
        if self.program.functions[entry][1] in CONTRACTS:
            return set(), set()
        decoded = self.program.function(entry)
        found, owners = set(), set()
        for instruction in decoded.instructions.values():
            if instruction.flow == dis.FLOW_CALL and not instruction.targets:
                # what a run saw a call through a pointer reach says what it drops and reads
                found |= {target for target in self.targets.get(instruction.address, ())
                          if target in self.program.functions}
            places = list(instruction.targets)
            if instruction.flow in (dis.FLOW_NONE, dis.FLOW_CALL, dis.FLOW_BRANCH):
                places.append(instruction.next)
            for place in places:
                if place in decoded.instructions and instruction.flow != dis.FLOW_CALL:
                    continue
                if place in self.program.functions:
                    found.add(place)
                    if instruction.flow != dis.FLOW_CALL:
                        owners.add(place)       # a jump to it, which may run it as this one's own code
                else:
                    owner = self.containing(place)
                    if owner is not None and owner != entry:
                        owners.add(owner)
                    elif owner is None and instruction.flow != dis.FLOW_CALL:
                        for inner in self.fragment(place).instructions.values():
                            found |= {target for target in inner.targets if target in self.program.functions}
        return found, owners

    def ret_drops(self, entry):
        drops = {instruction.operands[0].imm if instruction.operands else 0
                 for instruction in self.program.function(entry).instructions.values()
                 if instruction.flow == dis.FLOW_RETURN}
        return drops.pop() if len(drops) == 1 else 0

    def scan(self, entry):
        contract = CONTRACTS.get(self.program.functions[entry][1])
        if contract is not None:
            return Summary(*contract)
        problem = None
        for mode in MODES:
            try:
                scan = Scan(self, entry, mode)
                found = scan.run()
                # a jump through a pointer is a call of the code it reaches, with the words this function reads
                # from its own arguments (function.py, lift_ijump)
                for address, reads in scan.jumps.items():
                    scan.icalls[address] = (0, reads, found.arguments)
                self.site_words[entry] = scan.words
                for return_address in scan.words:
                    self.site_scans.setdefault(return_address, set()).add(entry)
                for address, site in scan.icalls.items():
                    # a call through a pointer that drops nothing itself: its words as the code says them,
                    # or the ones icall_site took, which the decompiled C does not go by
                    # (decompile.calls_problem)
                    if site is not None and not site[0]:
                        words = self.words_at(scan.instructions[address].next)
                        if words is not None and words < scan.callee_reads(scan.instructions[address]):
                            words = None
                        if words is None and site[2] == FREED_LATER:
                            # no run saw where it goes, and nothing after it frees what it was handed
                            scan.icalls[address] = None
                        elif words is None:
                            self.icall_guessed.add(address)
                        else:
                            self.icall_guessed.discard(address)
                            scan.icalls[address] = (site[0], site[1], words)
                self.icalls.update(scan.icalls)
                return found
            except NotKnown as found:
                problem = problem or found
                if not getattr(found, "uneven", False):
                    break
        self.site_words.pop(entry, None)
        if entry in self.answered:
            return self.answered[entry]
        return Summary(known=False, why=str(problem))

    def words_at(self, return_address):
        """The words of arguments the call that returns to 'return_address' hands (Scan.call_words), as
        every function followed through it has them: its own, and the ones that run its code as theirs
        (a piece the disassembler took for a function, reached by another's jump). None where one of
        them does not say, or they differ."""
        found = {self.site_words[entry][return_address] for entry in self.site_scans.get(return_address, ())
                 if return_address in self.site_words.get(entry, ())}
        return found.pop() if len(found) == 1 else None


def cleaned_words(instructions, instruction):
    """The words a caller drops right after a call: "pop ecx" one at a time, or the first "add esp, N"
    before the next jump or call; None when it drops none there. 'instructions': the caller's, by address."""
    following = instructions.get(instruction.next)
    words = 0
    while following is not None and following.mnemonic == "pop" and following.operands[0].kind == "reg" \
            and following.operands[0].reg == "ecx":
        words += 1
        following = instructions.get(following.next)
    if words:
        return words
    at = instruction.next
    for _ in range(12):
        following = instructions.get(at)
        if following is None or following.flow != dis.FLOW_NONE:
            return None
        if following.mnemonic == "add" and following.operands[0].kind == "reg" \
                and following.operands[0].reg == "esp" and following.operands[1].kind == "imm":
            return following.operands[1].imm // 4
        at = following.next
    return None


def dropped_at_once(instructions, instruction):
    """cleaned_words for a call of a function no Scan could follow (its summary is not known, so
    Scan.call_words has nothing for it): the words it drops right after the call; None when it drops
    none there, or goes on, before it moves ESP again, to write the word then at the top or take its
    address (Scan.reused, by the instructions alone: an "add esp" that frees and makes room at once
    stops short of the call's last word)."""
    words = cleaned_words(instructions, instruction)
    if words is None:
        return None
    following = instructions.get(instruction.next)
    if following.mnemonic == "pop":
        while following is not None and following.mnemonic == "pop" and following.operands[0].kind == "reg" \
                and following.operands[0].reg == "ecx":
            following = instructions.get(following.next)
    else:
        while not (following.mnemonic == "add" and following.operands[0].kind == "reg"
                   and following.operands[0].reg == "esp"):
            following = instructions.get(following.next)
        following = instructions.get(following.next)
    for _ in range(16):
        if following is None or following.flow != dis.FLOW_NONE:
            break
        operands = following.operands
        if operands and operands[0].kind == "reg" and operands[0].reg in ("esp", "ebp"):
            break
        if following.mnemonic == "mov" and len(operands) == 2 and operands[1].kind == "reg" and operands[1].reg == "esp":
            return None
        for position, operand in enumerate(operands):
            if operand.kind == "mem" and operand.base == "esp" and operand.index is None and operand.disp == 0 \
                    and (following.mnemonic == "lea" or (position == 0 and following.mnemonic not in STACK_READS)):
                return None
        if following.mnemonic in ("push", "pop", "pushfd", "popfd"):
            break
        following = instructions.get(following.next)
    return words


def uneven(text):
    """A NotKnown that a call through a pointer dropping other than assumed may cause."""
    problem = NotKnown(text)
    problem.uneven = True
    return problem


class Scan:
    """One function followed from its start; calls through a pointer taken as 'mode' says."""

    def __init__(self, summaries, entry, mode):
        self.summaries = summaries
        self.program = summaries.program
        self.mode = mode
        self.decoded = self.program.function(entry)
        self.instructions = dict(self.decoded.instructions)
        self.inputs = set()
        self.arguments = 0
        self.escapes = False
        self.addressed = 0
        self.exits = []
        self.drops = set()
        self.icalls = {}
        self.jumps = {}         # a jump through a pointer (pointer_jump) -> the registers its code reads
        self.words = {}

    def run(self):
        start = State((0, 0), None, [ORIG] * 24, {}, 0, 0, {})
        states = {self.decoded.entry: start}
        work = [self.decoded.entry]
        edges = {}
        while work:
            address = work.pop()
            state = states[address].copy()
            edges[address] = following = list(self.step(self.instructions[address], state))
            for successor in following:
                old = states.get(successor)
                new = state.copy() if old is None else old.merged(state)
                if old is None or not old.same(new):
                    states[successor] = new
                    work.append(successor)
        if len(self.drops) > 1:
            raise uneven("returns dropping different amounts")
        self.words = self.call_words(states, edges)
        writes, always = set(), set(ALL_PARTS) if self.exits else set()
        for status in self.exits:
            for register, part in ALL_PARTS:
                value = status[register * 3 + part]
                if value != ORIG:
                    writes.add((register, part))
                if value != NEW:
                    always.discard((register, part))
        found = Summary(self.inputs, writes, always, self.arguments, self.drops.pop() if self.drops else 0,
                        self.escapes)
        found.addressed = self.addressed
        return found

    # ---- the parts of registers ----

    def read(self, state, name):
        found = PARTS_OF.get(name)
        if found is None or found[0] == ESP:
            return
        register, parts = found
        for part in parts:
            if state.status[register * 3 + part] != NEW:
                self.inputs.add((register, part))

    def read_whole(self, state, register):
        for part in range(3):
            if state.status[register * 3 + part] != NEW:
                self.inputs.add((register, part))

    def write(self, state, name):
        found = PARTS_OF.get(name)
        if found is None or found[0] == ESP:
            return
        register, parts = found
        for part in parts:
            state.status[register * 3 + part] = NEW
        if register == EBP:
            state.frame = None

    def as_caller_left(self, state, register):
        return all(state.status[register * 3 + part] == ORIG for part in range(3))

    # ---- the stack ----

    def position(self, state, operand):
        """Where on the stack a memory operand reaches, as (base, offset); None when it is not the stack."""
        if operand.kind != "mem" or operand.segment == "fs":
            return None
        if operand.base == "esp":
            if state.esp is None:
                raise uneven("a stack access where ESP is not known")
            where = moved(state.esp, signed(operand.disp))
        elif operand.base == "ebp" and state.frame is not None:
            where = moved(state.frame, signed(operand.disp))
        else:
            return None
        if operand.index is not None and where[0] == 0 and where[1] >= 0:
            self.escapes = True     # an argument by an index: as many as the caller passes
            return None
        return where

    def touch(self, state, operand, writes, address_only=False):
        where = self.position(state, operand)
        if where is None:
            return
        size = max(operand.bits // 8, 1)
        base, offset = where
        if base == 0 and offset < 4 and offset + (1 if address_only else size) > 0:
            raise NotKnown("reads its return address")
        if address_only:
            if base == 0 and offset >= 4:
                self.escapes = True
                self.addressed = max(self.addressed, (offset - 4) // 4 + 1)
            return
        if base == 0 and offset >= 4:
            self.arguments = max(self.arguments, (offset + size - 1 - 4) // 4 + 1)
        held = state.saved.get(where)
        if writes:
            state.forget(base, offset, offset + size)
        elif held not in (None, PUSHED):
            self.read_whole(state, held)

    def moved_up(self, state):
        if state.esp is not None:
            base, offset = state.esp
            state.forget(base, -(1 << 31), offset)

    # ---- one instruction ----

    def step(self, instruction, state):
        """Changes 'state' to the one after 'instruction'; the addresses that may run next."""
        m = instruction.mnemonic
        operands = instruction.operands
        if m in ("pushal", "popal", "pushad", "popad", "enter", "into", "iretd", "retf"):
            raise NotKnown(m)
        if instruction.flow == dis.FLOW_CALL:
            return self.call(instruction, state)
        if instruction.flow == dis.FLOW_RETURN:
            if state.esp != (0, 0):
                raise uneven("returns with ESP at %s" % (state.esp,))
            self.drops.add(operands[0].imm if operands else 0)
            self.exits.append(list(state.status))
            return []
        if instruction.flow == dis.FLOW_STOP:
            return []
        if m == "push":
            self.push(instruction, state)
        elif m == "pop":
            self.pop(instruction, state)
        elif m in ("pushfd", "popfd"):
            if state.esp is None:
                raise uneven("a push where ESP is not known")
            state.esp = moved(state.esp, -4 if m == "pushfd" else 4)
            self.moved_up(state)
        elif m == "leave":
            if state.frame is None:
                raise uneven("leave without a frame")
            state.esp = state.frame
            self.moved_up(state)
            held = state.saved.get(state.esp)
            for part in range(3):
                state.status[EBP * 3 + part] = restored(held, EBP)
            state.esp = moved(state.esp, 4)
            state.frame = None
            self.moved_up(state)
        elif m == "int":
            # the kernel's debug services (int 2Dh: OutputDebugString): what they read, and the
            # registers they may change; the kernel goes on past the int3 that follows
            for name in ("eax", "ecx", "edx"):
                self.read(state, name)
                self.write(state, name)
            following = self.instructions.get(instruction.next)
            if following is not None and following.mnemonic == "int3":
                return self.go(following.next, state)
        else:
            self.data(instruction, state)
        return self.successors(instruction, state)

    def data(self, instruction, state):
        m = instruction.mnemonic
        operands = instruction.operands
        if m == "lea" and operands[0].kind == "reg" and operands[1].base == operands[0].reg \
                and operands[1].index is None and operands[1].disp == 0:
            return      # "lea esp, [esp]": the compiler's fill before a loop, which does nothing
        same = len(operands) == 2 and operands[0].kind == "reg" and operands[1].kind == "reg" \
            and operands[0].reg == operands[1].reg
        # what does not depend on the register's value: xor eax, eax; sbb eax, eax; or eax, -1; and eax, 0
        unread = None
        if same and m in ("xor", "sub", "sbb"):
            unread = operands[0].reg
        elif len(operands) == 2 and operands[0].kind == "reg" and operands[1].kind == "imm" and \
                ((m == "or" and operands[1].imm == (1 << operands[0].bits) - 1) or (m == "and" and operands[1].imm == 0)):
            unread = operands[0].reg
        for position, operand in enumerate(operands):
            if operand.kind == "mem":
                written = position == 0 and m.startswith(("mov", "set", "fst", "fist", "fbstp", "fnst")) \
                    and not m.startswith("movs")
                self.touch(state, operand, written, address_only=(m == "lea"))
        if "esp" in instruction.writes:
            self.moves_esp(instruction, state)
        for name in instruction.reads:
            if name != unread:
                self.read(state, name)
        frame = None
        if m == "mov" and operands[0].kind == "reg" and operands[0].reg == "ebp" and operands[1].kind == "reg" \
                and operands[1].reg == "esp":
            frame = state.esp
        elif m == "lea" and operands[0].kind == "reg" and operands[0].reg == "ebp" and operands[1].base == "esp" \
                and operands[1].index is None:
            frame = moved(state.esp, signed(operands[1].disp))
        elif m in ("add", "sub") and operands[0].kind == "reg" and operands[0].reg == "ebp" \
                and operands[1].kind == "imm" and state.frame is not None:
            # a frame set below its locals ("lea ebp, [esp - 0x54]") put back before "mov esp, ebp"
            amount = signed(operands[1].imm)
            frame = moved(state.frame, amount if m == "add" else -amount)
        for name in instruction.writes:
            self.write(state, name)
            if name in PARTS_OF:
                state.constants.pop(("thunk", PARTS_OF[name][0]), None)
        if any(PARTS_OF.get(name, (None,))[0] == EAX for name in instruction.writes):
            state.constants.pop("eax", None)
            if m == "mov" and operands[0].kind == "reg" and operands[0].reg == "eax" and operands[1].kind == "imm":
                state.constants["eax"] = operands[1].imm
        if m == "mov" and operands[0].kind == "reg" and operands[0].bits == 32 and operands[1].kind == "mem" \
                and operands[1].base is None and operands[1].index is None \
                and self.program.kernel_thunks[0] <= operands[1].disp < self.program.kernel_thunks[1]:
            state.constants[("thunk", PARTS_OF[operands[0].reg][0])] = self.program.word(operands[1].disp)
        if frame is not None:
            state.frame = frame

    def moves_esp(self, instruction, state):
        m = instruction.mnemonic
        operands = instruction.operands
        if m in ("add", "sub") and operands[0].kind == "reg" and operands[0].reg == "esp" and operands[1].kind == "imm":
            if state.esp is None:
                raise uneven("moves ESP where it is not known")
            amount = signed(operands[1].imm)
            state.esp = moved(state.esp, amount if m == "add" else -amount)
        elif m == "lea" and operands[0].reg == "esp" and operands[1].base == "esp" and operands[1].index is None:
            if state.esp is None:
                raise uneven("moves ESP where it is not known")
            state.esp = moved(state.esp, signed(operands[1].disp))
        elif m == "mov" and operands[0].kind == "reg" and operands[0].reg == "esp" and operands[1].kind == "reg" \
                and operands[1].reg == "ebp" and state.frame is not None:
            state.esp = state.frame
        elif m == "and" and operands[0].kind == "reg" and operands[0].reg == "esp" and operands[1].kind == "imm" \
                and state.frame is not None:
            state.esp = (instruction.address, 0)     # aligned: a place of its own, below the frame
        else:
            raise NotKnown("moves ESP by a value (%s %s)" % (m, instruction.op_str))
        self.moved_up(state)

    def push(self, instruction, state):
        if state.esp is None:
            raise uneven("a push where ESP is not known")
        operand = instruction.operands[0]
        size = operand.bits // 8 if operand.kind != "imm" else 4
        if operand.kind == "mem":
            self.touch(state, operand, False)
        state.esp = moved(state.esp, -size)
        base, offset = state.esp
        state.forget(base, offset, offset + size)
        if operand.kind == "imm":
            state.constants[state.esp] = operand.imm
        elif operand.kind == "reg" and operand.reg == "ebp" and state.frame is not None:
            state.constants[state.esp] = state.frame
        if state.pushed_all is not None:
            state.pushed_all += size
        if operand.kind == "reg" and operand.bits == 32 and operand.reg in PARTS_OF:
            register = PARTS_OF[operand.reg][0]
            if self.as_caller_left(state, register):
                state.saved[state.esp] = register      # a register saved, or an argument: the pop says
                return
        state.saved[state.esp] = PUSHED
        if state.pushed is not None:
            state.pushed += size
        for name in instruction.reads:
            self.read(state, name)

    def pop(self, instruction, state):
        if state.esp is None:
            raise uneven("a pop where ESP is not known")
        operand = instruction.operands[0]
        held = state.saved.get(state.esp)
        kept = state.constants.get(state.esp)
        if operand.kind == "reg" and operand.bits == 32 and operand.reg in PARTS_OF:
            register = PARTS_OF[operand.reg][0]
            if held is not None and held not in (register, PUSHED):
                self.read_whole(state, held)
            for part in range(3):
                state.status[register * 3 + part] = restored(held, register)
            if register == EBP:
                state.frame = kept if isinstance(kept, tuple) else None
        elif operand.kind == "mem":
            if held not in (None, PUSHED):
                self.read_whole(state, held)
            state.esp = moved(state.esp, 4)
            self.touch(state, operand, True)
            state.esp = moved(state.esp, -4)
        state.esp = moved(state.esp, operand.bits // 8 if operand.kind != "imm" else 4)
        if state.pushed is not None and held not in range(8):
            state.pushed = max(state.pushed - 4, 0)
        if state.pushed_all is not None:
            state.pushed_all = max(state.pushed_all - 4, 0)
        self.moved_up(state)

    # ---- calls and the ways out ----

    def callee(self, target):
        summary = self.summaries.found.get(target)
        if summary is None:
            raise NotKnown("calls %08X, no function" % target)
        if not summary.known:
            raise NotKnown("calls %s, not known" % self.program.functions[target][1])
        return summary

    def take(self, state, summary, first):
        """What a call reads and writes, its arguments from offset 'first' (where ESP stands at a call; 4
        above it at a jump to another function)."""
        if state.esp is None:
            raise uneven("a call where ESP is not known")
        base, offset = state.esp
        for n in range(summary.arguments):
            where = (base, offset + first + 4 * n)
            if base == 0 and 0 <= where[1] < 4:
                raise NotKnown("hands its return address on")
            if base == 0 and where[1] >= 4:
                self.arguments = max(self.arguments, (where[1] - 4) // 4 + 1)
            held = state.saved.get(where)
            if held not in (None, PUSHED):
                self.read_whole(state, held)
        if summary.escapes and base == 0 and offset + first >= 4:
            self.escapes = True     # the arguments of this function go on to one that counts them by its callers
        for register, part in summary.inputs:
            if state.status[register * 3 + part] != NEW:
                self.inputs.add((register, part))
        for register, part in summary.writes:
            k = register * 3 + part
            if (register, part) in summary.always:
                state.status[k] = NEW
            elif state.status[k] == ORIG:
                state.status[k] = MAYBE
        if any(register == EBP for register, _ in summary.writes):
            state.frame = None

    def unseen_drops(self, instruction, state):
        """What a call through a pointer drops: what the functions a run saw it reach drop, if they agree;
        else nothing (cdecl) or, followed the other way, what was pushed for it (stdcall); a call of the
        kernel's, what was pushed."""
        operand = instruction.operands[0]
        ordinal = None
        if operand.kind == "mem" and operand.base is None and operand.index is None \
                and self.program.kernel_thunks[0] <= operand.disp < self.program.kernel_thunks[1]:
            ordinal = self.program.word(operand.disp)
        elif operand.kind == "reg" and operand.reg in PARTS_OF:
            ordinal = state.constants.get(("thunk", PARTS_OF[operand.reg][0]))   # mov edi, [thunk]; call edi
        kernel = ordinal is not None
        if kernel and ordinal & 0x80000000 and (ordinal & 0xFFFF) in self.summaries.kernel:
            return self.summaries.kernel[ordinal & 0xFFFF]
        seen = {self.summaries.found[target].drops for target in self.summaries.targets.get(instruction.address, ())
                if target in self.summaries.found}
        if len(seen) == 1 and not kernel:
            return seen.pop()
        way = self.mode[1] if kernel else self.mode[0]
        if way == "site":
            if self.cleaned_after(instruction):
                return 0
            way = "pushed"
        if way == "cdecl":
            return 0
        pushed = getattr(state, way)
        if pushed is None:
            raise uneven("a call through a pointer whose arguments are not known")
        return pushed

    def icall_site(self, instruction, state, drops, reads):
        """A call through a pointer as the decompiled C makes it: (what it drops, the registers it reads, the
        words of arguments it is handed), when both are certain; else None. What it drops is certain for a
        function of the kernel's, where the functions a run saw it reach agree, or where its caller drops
        the arguments itself right after it; a guess (stdcall because the function comes out even that
        way) would put the C's frame where the original may not have it after the call. Its words: what it
        drops, when it drops them; else the words call_words says, which Summaries.scan puts in the
        place of these: what its caller drops right after it ("add esp, N", "pop ecx"), else what was
        pushed for it, with the registers the caller saved when the functions seen read more, nothing
        when nothing was pushed (a count the decompiled C does not go by: Summaries.icall_guessed)."""
        seen = [self.summaries.found[target] for target in self.summaries.targets.get(instruction.address, ())
                if target in self.summaries.found and self.summaries.found[target].known]
        operand = instruction.operands[0]
        ordinal = None
        if operand.kind == "mem" and operand.base is None and operand.index is None \
                and self.program.kernel_thunks[0] <= operand.disp < self.program.kernel_thunks[1]:
            ordinal = self.program.word(operand.disp)
        elif operand.kind == "reg" and operand.reg in PARTS_OF:
            ordinal = state.constants.get(("thunk", PARTS_OF[operand.reg][0]))   # mov edi, [thunk]; call edi
        cleaned = self.cleaned_words(instruction)
        if ordinal is not None:
            if not (ordinal & 0x80000000 and (ordinal & 0xFFFF) in self.summaries.kernel):
                return None
        elif seen:
            if {summary.drops for summary in seen} != {drops}:
                return None
        elif drops:
            return None
        elif cleaned is None and state.pushed_all != 0:
            return drops, reads, FREED_LATER
        if drops:
            words = drops // 4
        elif cleaned is not None:
            words = cleaned
        elif state.pushed_all == 0:
            words = 0
        elif not seen:
            return None
        else:
            needed = max(summary.arguments for summary in seen)
            words = next((pushed // 4 for pushed in (state.pushed, state.pushed_all)
                          if pushed is not None and pushed // 4 >= needed), None)
            if words is None:
                # what was pushed is not known here (a loop's head, where the ways in push different words:
                # GameObjectChangeState's two calls of a state function, freed together by the "add esp"
                # that ends the loop): the words are the ones what comes after the call frees, or none
                return drops, reads, FREED_LATER
        return drops, reads, words

    def cleaned_words(self, instruction):
        return cleaned_words(self.instructions, instruction)

    # ---- the words a call is handed, by what frees them ----

    def call_words(self, states, edges):
        """{a call's return address: the words of arguments it is handed, None where the code does not say
        them}, for the calls of the function followed ('states': the state before each instruction;
        'edges': the ones that may run after it). A call's words lie from where ESP stands at it up; the
        function it calls may read any number of them (a variable argument list), so the count is the
        caller's to say, and it says it where it frees them: the callee's own drop, or the first "add
        esp, N" or "pop" after the call that takes ESP above the call's first word, whatever calls come
        in between (freed_after: "push n; ...; call GetText; add esp, 8; push format; push buffer; call
        sprintf; push 1; call SetSize; add esp, 0x10" frees sprintf's three with SetSize's one). Of the
        words freed there the call's own are the ones below the first a call before it took (a call's
        arguments lie together, and are its callee's to change: no later call is handed one, nor
        anything above it; "push x; call f; push format; push buffer; call sprintf; add esp, 0xC" hands
        sprintf two), and below the locals the function's start made room for (an "add esp" at the
        function's end frees those with the arguments). The words a call took, for this: the ones its
        callee reads itself (those of a variable list above them may be a later call's, pushed early,
        when the callee reads none: both readings stand, and each call is handed the most it may be,
        a word more than a callee reads being one it never looks at). A word written or its address
        taken is no longer the call's that took it. None where ESP is not known at the call, the ways
        on from it free different amounts, something other than an "add esp" or a "pop" frees its first
        word (a frame put back), or the words left are used again (reused)."""
        entry = self.decoded.entry
        level, spare = self.locals_level(states, edges)
        freed = {}
        for address in states:
            if self.instructions[address].flow == dis.FLOW_CALL:
                freed[address] = self.freed_after(address, states, edges, level, spare)
        found = {}
        taken = {entry: frozenset()}
        work = [entry]
        while work:
            address = work.pop()
            held = taken[address]
            instruction = self.instructions[address]
            state = states[address]
            if instruction.flow == dis.FLOW_CALL and state.esp is None:
                found[instruction.next] = None
            elif instruction.flow == dis.FLOW_CALL:
                base, offset = state.esp
                words = freed.get(address)
                if words is not None:
                    limit = words
                    if base == 0:
                        limit = min(limit, max(-offset // 4, 0))
                    if level is not None and level[0] == base and level[1] >= offset:
                        limit = min(limit, (level[1] - offset) // 4)
                    words = next((n for n in range(limit) if (base, offset + 4 * n) in held), limit)
                found[instruction.next] = words
                reads = self.callee_reads(instruction)
                if reads:
                    held = held | {(base, offset + 4 * n) for n in range(reads)}
            elif held:
                for place, size, how in self.stack_touches(instruction, state):
                    held = frozenset(word for word in held if word[0] != place[0] or word[1] + 4 <= place[1]
                                     or (how == "write" and word[1] >= place[1] + size))
            for successor in edges.get(address, ()):
                after = states[successor].esp
                left = frozenset(word for word in held if after is not None and word[0] == after[0]
                                 and word[1] >= after[1]) if held else held
                old = taken.get(successor)
                new = left if old is None else old & left
                if old is None or new != old:
                    taken[successor] = new
                    work.append(successor)
        return found

    def callee_reads(self, instruction):
        """The words of arguments the function a call reaches reads itself: its summary's; for a call
        through a pointer, the most of the functions a run saw it reach, none when they are not known."""
        if instruction.targets:
            summary = self.summaries.found.get(instruction.targets[0])
            return summary.arguments if summary is not None and summary.known else 0
        seen = [self.summaries.found.get(target) for target in self.summaries.targets.get(instruction.address, ())]
        if seen and all(summary is not None and summary.known for summary in seen):
            return max(summary.arguments for summary in seen)
        return 0

    def stack_place(self, state, operand):
        """Where on the stack a memory operand lies, as (base, offset): through ESP, or through EBP as a
        frame. None for any other, and for one with an index (an array among the locals)."""
        if operand.kind != "mem" or operand.segment == "fs" or operand.index is not None:
            return None
        if operand.base == "esp":
            return moved(state.esp, signed(operand.disp))
        if operand.base == "ebp" and state.frame is not None:
            return moved(state.frame, signed(operand.disp))
        return None

    def stack_touches(self, instruction, state):
        """The places on the stack an instruction writes or takes the address of: [(place, bytes,
        "write" or "address")]. "mov ecx, esp" and "lea edi, [esp + 8]" take an address, through which
        any of the words from it up may be written."""
        m, operands = instruction.mnemonic, instruction.operands
        if not operands:
            return []
        if operands[0].kind == "reg" and operands[0].reg in ("esp", "ebp"):
            return []       # ESP moved, or a frame set up: what goes through the frame is followed as such
        if m == "lea":
            place = self.stack_place(state, operands[1])
            return [(place, 0, "address")] if place is not None else []
        if m == "mov" and len(operands) == 2 and operands[1].kind == "reg" and operands[1].reg == "esp":
            return [(state.esp, 0, "address")] if state.esp is not None else []
        if operands[0].kind == "mem" and m not in STACK_READS:
            place = self.stack_place(state, operands[0])
            return [(place, max(operands[0].bits // 8, 1), "write")] if place is not None else []
        return []

    def locals_level(self, states, edges):
        """(where ESP stands once the function's start has made room for its locals, the words "push
        ecx" made at its start). The first: after the first "sub esp, N" (or _chkstk's and
        __SEH_prolog's doing), with nothing before it but pushes, the frame's setting up and registers
        loaded, and nothing taking ESP above it again but what leaves the function (frees_at_end: room
        made at the start for an argument filled in place is freed before the function goes on); the
        words from there up are no call's arguments. None where the function starts otherwise. The
        second may be locals too (a word's room made by pushing ECX) or arguments pushed early: no
        count goes by them."""
        at = self.decoded.entry
        spare = set()
        level = None
        for _ in range(24):
            instruction = self.instructions.get(at)
            if instruction is None or at not in states:
                break
            m, operands = instruction.mnemonic, instruction.operands
            following = states.get(instruction.next)
            if m == "sub" and operands[0].kind == "reg" and operands[0].reg == "esp" and operands[1].kind == "imm":
                level = following.esp if following is not None else None
                break
            if instruction.flow == dis.FLOW_CALL:
                helper = instruction.targets and instruction.targets[0] in self.program.functions and \
                    self.program.functions[instruction.targets[0]][1] in ("crt_chkstk", "crt_SEH_prolog")
                level = following.esp if helper and following is not None else None
                break
            if instruction.flow != dis.FLOW_NONE:
                break
            starts = m == "push" or (m in ("mov", "movzx", "movsx", "xor", "lea") and operands[0].kind == "reg") \
                or (m == "and" and operands[0].kind == "reg" and operands[0].reg == "esp") \
                or (m == "mov" and any(operand.kind == "mem" and operand.segment == "fs" for operand in operands))
            if not starts:
                break
            if m == "push" and operands[0].kind == "reg" and operands[0].reg == "ecx" \
                    and following is not None and following.esp is not None:
                spare.add(following.esp)
            at = instruction.next
        if level is not None and not self.frees_at_end(level, states, edges):
            level = None
        return level, spare

    def frees_at_end(self, level, states, edges):
        """Whether ESP goes above 'level' only where the function leaves: after the instruction that
        takes it there, nothing but registers popped or set, ESP moved up, and the return or the jump
        out. False too where ESP is lost."""
        for address, state in states.items():
            if state.esp is None:
                return False
            if state.esp[0] != level[0] or state.esp[1] > level[1]:
                continue
            for successor in edges.get(address, ()):
                after = states[successor].esp
                if after is None:
                    return False
                if after[0] != level[0] or after[1] <= level[1]:
                    continue
                at = successor
                for _ in range(12):
                    instruction = self.instructions[at]
                    following = edges.get(at, ())
                    if not following and instruction.flow in (dis.FLOW_RETURN, dis.FLOW_JUMP):
                        break
                    operands = instruction.operands
                    leaves = instruction.flow == dis.FLOW_NONE and len(following) == 1 and operands \
                        and operands[0].kind == "reg" and instruction.mnemonic in ("pop", "add", "mov", "xor", "lea")
                    if not leaves:
                        return False
                    at = following[0]
                else:
                    return False
        return True

    def freed_after(self, call, states, edges, level, spare):
        """The words from where ESP stands at 'call' up that the instruction which frees the first of
        them frees with it, on every way on from the call: the callee itself (what it drops), an "add
        esp, N", or "pop" (as many as are popped in a row into the one register, "pop ecx; pop ecx";
        none when it puts back a register this function saved there, EBX, EBP, ESI or EDI: a saved
        register lay at the top, so the call was handed no word). None when the ways differ, ESP is lost
        on one, anything else frees it, or the word left at the top is then used again (reused)."""
        start = states[call].esp
        if start is None:
            return None
        found = set()
        seen = {call}
        work = [call]
        while work:
            address = work.pop()
            for successor in edges.get(address, ()):
                after = states[successor].esp
                if after is None or after[0] != start[0]:
                    return None
                if after[1] <= start[1]:
                    if successor not in seen:
                        seen.add(successor)
                        work.append(successor)
                    continue
                instruction = self.instructions[address]
                if address == call:
                    found.add((after[1] - start[1]) // 4)
                    continue
                if instruction.mnemonic == "add" and instruction.operands[0].kind == "reg" \
                        and instruction.operands[0].reg == "esp" and instruction.operands[1].kind == "imm":
                    words = (after[1] - start[1]) // 4
                elif instruction.mnemonic == "pop" and instruction.operands[0].kind == "reg" \
                        and instruction.operands[0].bits == 32 and instruction.operands[0].reg in PARTS_OF:
                    register = PARTS_OF[instruction.operands[0].reg][0]
                    if register in SAVED_BY_CALLEE and states[address].saved.get(start) == register:
                        found.add(0)
                        continue
                    words = 1
                    following = self.instructions.get(instruction.next)
                    while following is not None and following.mnemonic == "pop" \
                            and following.operands[0].kind == "reg" \
                            and following.operands[0].reg == instruction.operands[0].reg \
                            and edges.get(following.address) == [following.next] and register not in SAVED_BY_CALLEE:
                        words += 1
                        successor = following.next
                        following = self.instructions.get(following.next)
                else:
                    return None
                if self.reused((start[0], start[1] + 4 * words), successor, states, edges, level, spare):
                    return None
                found.add(words)
        return found.pop() if len(found) == 1 else None

    def reused(self, word, address, states, edges, level, spare):
        """Whether the code from 'address' on, up to the next call on each way, writes 'word' of the stack
        or takes its address: the word left at the top by the instruction that freed a call's words.
        The compiler makes one "add esp" of the freeing of the words pushed and the making of room for
        an argument it then fills in place (a structure handed whole, a double): "add esp, 0x20" for
        0x30 freed and 0x10 made, then "mov ecx, esp; mov [ecx], edx..."; the words it frees then stop
        short of the call's last. Not asked of a local (from the function's level up, or a word its
        start made by pushing ECX), which the code writes as it likes."""
        if word in spare or (level is not None and level[0] == word[0] and word[1] >= level[1]) \
                or (word[0] == 0 and word[1] >= 0):
            return False
        seen = {address}
        work = [address]
        while work:
            at = work.pop()
            state = states[at]
            if state.esp is None:
                return True
            if state.esp[0] != word[0] or state.esp[1] > word[1]:
                continue
            instruction = self.instructions[at]
            if instruction.flow == dis.FLOW_CALL:
                continue
            for place, size, how in self.stack_touches(instruction, state):
                if place[0] == word[0] and place[1] <= word[1] and (how == "address" or word[1] < place[1] + size):
                    return True
            for successor in edges.get(at, ()):
                if successor not in seen:
                    seen.add(successor)
                    work.append(successor)
        return False

    def pointer_jump(self, instruction, state):
        """A jump through a pointer that is not a table's (krnl_DbgPrint: the kernel's DbgPrint, which takes
        as many arguments as its format asks for and is in no table of xboxrecomp's): code the compiler
        cannot see, which returns for this function, with this function's arguments. What it drops is
        certain where a call of this function drops its arguments right after it (cdecl, the convention
        of every call of a function: the others drop them later, with another call's, as sub_0001FC10's of
        sub_0001EAD0, an object's callback): nothing. How many it takes is each call's to say, as for a
        function that takes the address of its arguments (escapes): what a caller drops after one call
        may be the arguments of several (DbgPrint's 70 words, "add esp, 0x118"). None where no call drops
        them right after, a jump reaches the function, or nothing calls it."""
        if state.esp != (0, 0):
            return None
        entry = self.decoded.entry
        dropped = False
        for caller in self.summaries.program.callers.get(entry, ()):
            if caller not in self.program.functions:
                return None
            code = self.program.function(caller).instructions
            for call in code.values():
                if call.flow == dis.FLOW_CALL and call.targets == (entry,):
                    dropped = dropped or cleaned_words(code, call) is not None
                elif call.flow == dis.FLOW_JUMP and call.targets == (entry,):
                    return None
        if not dropped:
            return None
        exit_state = state.copy()
        reads = self.unseen_reads(instruction, state)
        self.take(exit_state, Summary(reads, UNSEEN_CALLS_WRITE, UNSEEN_CALLS_WRITE, 0, 0, escapes=True), 4)
        self.jumps[instruction.address] = reads
        self.drops.add(0)
        self.exits.append(list(exit_state.status))
        return []

    def unseen_reads(self, instruction, state):
        """The registers a call through a pointer reads: none for a function of the kernel's that takes
        its arguments on the stack; of ECX and EDX, the ones the functions a run saw it reach read; else
        both."""
        operand = instruction.operands[0]
        ordinal = None
        if operand.kind == "mem" and operand.base is None and operand.index is None \
                and self.program.kernel_thunks[0] <= operand.disp < self.program.kernel_thunks[1]:
            ordinal = self.program.word(operand.disp)
        elif operand.kind == "reg" and operand.reg in PARTS_OF:
            ordinal = state.constants.get(("thunk", PARTS_OF[operand.reg][0]))
        if ordinal is not None and ordinal & 0x80000000 and self.summaries.kernel.get(ordinal & 0xFFFF):
            return frozenset()
        seen = [self.summaries.found.get(target) for target in self.summaries.targets.get(instruction.address, ())]
        if seen and all(summary is not None and summary.known for summary in seen):
            return frozenset().union(*[summary.inputs for summary in seen]) & UNSEEN_CALLS_READ
        return UNSEEN_CALLS_READ if self.summaries.cxx(self.decoded.entry) else frozenset()

    def cleaned_after(self, instruction):
        """Whether the caller drops the arguments itself after a call: an "add esp" or a "pop" among the
        instructions before the next jump or call."""
        at = instruction.next
        for _ in range(12):
            following = self.instructions.get(at)
            if following is None or following.flow != dis.FLOW_NONE:
                return False
            if following.mnemonic == "pop" or (following.mnemonic == "add" and following.operands[0].kind == "reg"
                                               and following.operands[0].reg == "esp"):
                return True
            at = following.next
        return False

    def frame_helper(self, instruction, state):
        """The C runtime's functions that make or undo their caller's frame, as they do it; False for a
        call of any other. _chkstk: ESP down by EAX. __SEH_prolog, handed the size of the locals and the
        scope table: EBP saved in the size's slot and the frame there, the locals below the two words it
        pushes, EBX, ESI and EDI saved under them. __SEH_epilog: EDI, ESI and EBX back, then "leave"."""
        if not instruction.targets or instruction.targets[0] not in self.program.functions:
            return False
        name = self.program.functions[instruction.targets[0]][1]
        if name not in ("crt_chkstk", "crt_SEH_prolog", "crt_SEH_epilog"):
            return False
        if state.esp is None and name != "crt_SEH_epilog":
            raise uneven("a call where ESP is not known")
        base, offset = state.esp or (None, None)
        if name == "crt_chkstk":
            size = state.constants.get("eax")
            if size is None:
                raise NotKnown("_chkstk with a size not known")
            state.esp = (base, offset - size)
            for part in range(3):
                state.status[EAX * 3 + part] = NEW
        elif name == "crt_SEH_prolog":
            size = state.constants.get((base, offset + 4))
            if size is None:
                raise NotKnown("__SEH_prolog with a size not known")
            state.forget(base, offset + 4, offset + 8)
            if self.as_caller_left(state, EBP):
                state.saved[(base, offset + 4)] = EBP
            low = offset - 12 - size
            for n, register in enumerate((3, 6, 7)):      # EBX, ESI, EDI
                slot = (base, low - 4 * (n + 1))
                state.forget(base, slot[1], slot[1] + 4)
                if self.as_caller_left(state, register):
                    state.saved[slot] = register
            for part in range(3):
                state.status[EAX * 3 + part] = NEW
                state.status[EBP * 3 + part] = NEW
            state.frame = (base, offset + 4)
            state.esp = (base, low - 12)
        else:
            if state.frame is None:
                raise uneven("__SEH_epilog without a frame")
            for n, register in enumerate((7, 6, 3)):      # EDI, ESI, EBX
                held = state.saved.get((base, offset + 4 * n)) if state.esp is not None else None
                for part in range(3):
                    state.status[register * 3 + part] = restored(held, register)
            held = state.saved.get(state.frame)
            for part in range(3):
                state.status[EBP * 3 + part] = restored(held, EBP)
                state.status[ECX * 3 + part] = NEW
            state.esp = moved(state.frame, 4)
            state.frame = None
        state.constants.pop("eax", None)
        state.pushed = state.pushed_all = 0
        self.moved_up(state)
        return True

    def call(self, instruction, state):
        if self.frame_helper(instruction, state):
            return self.successors(instruction, state)
        if instruction.targets:
            summary = self.callee(instruction.targets[0])
            self.take(state, summary, 0)
            drops = summary.drops
        else:
            operand = instruction.operands[0]
            if operand.kind == "mem":
                self.touch(state, operand, False)
            for name in instruction.reads:
                self.read(state, name)
            drops = self.unseen_drops(instruction, state)
            reads = self.unseen_reads(instruction, state)
            self.icalls[instruction.address] = self.icall_site(instruction, state, drops, reads)
            self.take(state, Summary(reads, UNSEEN_CALLS_WRITE, UNSEEN_CALLS_WRITE), 0)
        state.esp = moved(state.esp, drops)
        state.pushed = state.pushed_all = 0
        self.moved_up(state)
        return self.successors(instruction, state)

    def leave_to(self, target, state):
        """A jump to another function that returns for this one; one where ESP is not where this function
        started runs the other's code as this one's."""
        if state.esp != (0, 0):
            return self.run_as_own(target)
        summary = self.callee(target)
        exit_state = state.copy()
        self.take(exit_state, summary, 4)
        self.drops.add(summary.drops)
        self.exits.append(list(exit_state.status))
        return []

    def run_as_own(self, address):
        owner = address if address in self.program.functions else self.summaries.containing(address)
        code = self.program.function(owner) if owner is not None else self.summaries.fragment(address)
        for at, instruction in code.instructions.items():
            self.instructions.setdefault(at, instruction)
        if address not in self.instructions:
            raise NotKnown("goes to %08X, which does not decode" % address)
        return [address]

    def go(self, address, state):
        """The addresses a jump or a fall to 'address' leads to: in this function, or out of it."""
        if address in self.instructions:
            return [address]
        if address in self.program.functions:
            return self.leave_to(address, state)
        return self.run_as_own(address)

    def table(self, instruction):
        """The entries of a jump table the disassembler did not take (memmove's, whose entries lie past
        where it ends the function): as many as the compare or the mask before it allows."""
        if instruction.table is not None:
            return list(instruction.targets)
        operand = instruction.operands[0]
        if operand.kind != "mem" or operand.base is not None or operand.index is None or operand.scale != 4:
            return None
        before = [at for at in sorted(self.instructions) if at < instruction.address][-6:]
        for at in before:
            # "sub reg, N; jb" to it: the index from -N to -1 (memmove's last bytes, from the end of the table
            # its aligned copy takes)
            guard, following = self.instructions[at], self.instructions.get(self.instructions[at].next)
            if guard.mnemonic == "sub" and len(guard.operands) == 2 and guard.operands[0].kind == "reg" \
                    and guard.operands[0].reg == operand.index and guard.operands[1].kind == "imm" \
                    and 0 < guard.operands[1].imm <= 16 and following is not None and following.mnemonic == "jb" \
                    and following.targets == (instruction.address,):
                entries = [self.program.word(operand.disp + 4 * k) for k in range(-guard.operands[1].imm, 0)]
                return entries if all(entry is not None for entry in entries) else None
        for at in reversed(before):
            guard = self.instructions[at]
            if len(guard.operands) == 2 and guard.operands[0].kind == "reg" and guard.operands[0].reg == operand.index \
                    and guard.operands[1].kind == "imm" and guard.mnemonic in ("cmp", "and"):
                count = guard.operands[1].imm + 1
                if count > 256:
                    return None
                entries = [self.program.word(operand.disp + 4 * k) for k in range(count)]
                # the ones in the code between the function's start and the next function: an entry that
                # is not code is one the index never takes (memmove's first, when the copy is aligned)
                position = bisect.bisect_right(self.summaries.entries, instruction.address)
                low = self.summaries.entries[position - 1] if position else 0
                high = self.summaries.entries[position] if position < len(self.summaries.entries) else low + 0x10000
                found = [entry for entry in entries if entry is not None and low <= entry < high]
                return found if len(found) >= max(1, count - 1) else None
        return None

    def kernel_jump(self, instruction, state):
        """A jump through the kernel's table (DirectSound's PoolFree: "jmp [ExFreePool]"): the kernel's
        function, with the arguments this function's caller handed it, returns for this function, dropping
        what xboxrecomp's bridges drop for it. None for a jump through any other pointer, or to a function
        of the kernel's whose drop that does not know."""
        operand = instruction.operands[0]
        if operand.kind != "mem" or operand.base is not None or operand.index is not None \
                or not self.program.kernel_thunks[0] <= operand.disp < self.program.kernel_thunks[1]:
            return None
        ordinal = self.program.word(operand.disp)
        if not ordinal & 0x80000000 or (ordinal & 0xFFFF) not in self.summaries.kernel:
            return None
        if state.esp != (0, 0):
            raise uneven("a jump to the kernel with ESP at %s" % (state.esp,))
        drops = self.summaries.kernel[ordinal & 0xFFFF]
        exit_state = state.copy()
        self.take(exit_state, Summary(frozenset(), UNSEEN_CALLS_WRITE, UNSEEN_CALLS_WRITE, drops // 4, drops), 4)
        self.drops.add(drops)
        self.exits.append(list(exit_state.status))
        return []

    def successors(self, instruction, state):
        flow = instruction.flow
        if flow == dis.FLOW_COMPUTED:
            kernel = self.kernel_jump(instruction, state)
            if kernel is not None:
                return kernel
            targets = self.table(instruction)
            if targets is None:
                jumped = self.pointer_jump(instruction, state)
                if jumped is not None:
                    return jumped
                raise NotKnown("jumps through a pointer")
            found = []
            for target in targets:
                found += self.go(target, state.copy())
            return found
        found = []
        if flow in (dis.FLOW_BRANCH, dis.FLOW_JUMP):
            found += self.go(instruction.targets[0], state.copy())
            if flow == dis.FLOW_JUMP:
                return found
        return found + self.go(instruction.next, state)
