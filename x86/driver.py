# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        driver.py
Description: what a game's decompile.py is built from that is no game's: the decompiler's data flow over
             functions that call recompiled code, their summaries and signatures, the entries the
             recompiled code calls the decompiled C by
Version:     0.1.0
Created:     30-11-2026
Modified:    30-11-2026
Author:      Sebastian Toyos

A game's tools/decompile.py drives the decompiler (arcade-decomp, its tools/core) through this frontend:
which functions it lifts, in what order the analysis goes, the names and the files are the game's, and
stay there. What it uses that names no function, address or file of a game is here, as it was written
for the first one (Robotech: Battlecry, 26-10-2026 on): Analysis and Flow (decompiler/dataflow.py over
the functions decompiled, the ones that stay recompiled known by summaries of their own:
outside_summary, from recompiled.py's), outside_signatures, the stack slots that share bytes
(overlapping_slots), a function's calls (calls_of, targets_of, call_results), the typing's accesses
through a pointer to a structure (typed_accesses), NAME_entry (entry_text: the function as the
recompiled code calls it, on xboxrecomp's register globals), and what the tool itself runs on (deep,
with_jit).
"""
import os
import subprocess
import sys
import threading

from decompiler import cpu, dataflow, pointers, signatures, stack
from v60 import ir

from .emit import REGISTER_GLOBALS
from .profile import ARG0, ARGUMENTS, FLOAT0, FLOATS


class Analysis:
    """What the decompiler's data flow asks of the program's analysis: the code pointers the program stores
    (none: a call through a pointer is a call of its own, made as the recompiled code makes it)."""
    pointer_writes = ()
    table_writes = ()
    pointer_tables = {}
    symbols = {}
    table_targets = {}


def overlapping_slots(f):
    """Whether two of a function's stack slots share bytes without being the same slot (a byte of a word
    the code wrote whole): the decompiler takes each slot for a variable of its own, so the C would not see
    the one change the other. (Those of a guest frame are places in memory: arguments.guest_frame.)"""
    spans = set()
    low = getattr(f, "guest_frame", None)
    for block in f.blocks.values():
        for statement in block.statements + [block.end]:
            if isinstance(statement, ir.SetStack):
                spans.add((statement.offset, statement.bits // 8))
            for expression in ir.statement_expressions(statement):
                for node in ir.walk(expression):
                    if isinstance(node, ir.Stack):
                        spans.add((node.offset, node.bits // 8))
    if low is not None:
        top = 1 << 30 if getattr(f, "guest_args", False) else getattr(f, "guest_top", 0)   # (a frame with its arguments in it)
        spans = {(offset, size) for offset, size in spans if not low <= offset < top}
    ordered = sorted(spans)
    for (offset, size), (next_offset, next_size) in zip(ordered, ordered[1:]):
        if next_offset < offset + size:
            return True
    return False


def calls_of(f):
    """(the calls of a function, its tail calls): [(target, return address)], [target]."""
    calls = [(statement.target, statement.return_address) for block in f.blocks.values()
             for statement in block.statements if isinstance(statement, ir.Call) and statement.target is not None]
    tails = [block.end.target for block in f.blocks.values() if isinstance(block.end, ir.TailCall)]
    return calls, tails


def targets_of(f):
    """The functions a function calls or jumps to (a call's own target, SITES up, for one of a function
    that counts its arguments by its callers)."""
    calls, tails = calls_of(f)
    return {target for target, _ in calls} | set(tails)


def called_from_outside(program, entry, built):
    """Whether code that is not in 'built' calls or jumps to 'entry', or nothing does."""
    callers = program.callers.get(entry, ())
    return not callers or any(caller not in built for caller in callers)


class Flow(dataflow.Program):
    """The decompiler's data flow (tools/core/decompiler/dataflow.py) over the functions decompiled, with
    the ones they call that stay recompiled known by summaries of their own ('outside': entry ->
    dataflow.Summary, from recompiled.py), which the analysis never changes."""

    def __init__(self, functions, analysis, outside):
        super().__init__(functions, analysis, [], (stack.MEMORY_SP,))
        self.outside = outside
        self.float_results = set()  # the functions decompiled that hand back a float in st(0)

    def solve_function(self, entry):
        """The core's summary, the x87's registers as a caller sees them: where a function calls another
        its stack is empty or the callee's values go above the caller's, so the values a function keeps
        there are its own, but for the float one hands back, its caller's st(0) where the caller's stack
        was empty: FLOAT0 (function.py)."""
        summary = super().solve_function(entry)
        kept = (FLOAT0,) if entry in self.float_results else ()
        own = {("r", register, part) for register in FLOATS if register not in kept for part in range(3)}
        summary.writes = set(summary.writes) - own
        summary.always = set(summary.always) - own
        summary.always_when = {key: set(value) - own for key, value in summary.always_when.items()}
        return summary

    def summary_of(self, target):
        found = self.summaries.get(target)
        return found if found is not None else self.outside.get(target)

    def combine(self, targets):
        reads, writes = set(), set()
        always = None
        for target in targets:
            summary = self.summary_of(target)
            if summary is None:
                continue
            reads |= summary.reads
            writes |= summary.writes
            always = set(summary.always) if always is None else always & summary.always
        return reads, writes, always or set()

    def target_reads(self, targets, live_after):
        reads = set()
        for target in targets:
            summary = self.summary_of(target)
            if summary is None:
                continue
            reads |= summary.base
            for variable in live_after & summary.writes:
                found = summary.passes.get((variable[0], variable[1]))
                reads |= summary.reads if found is None else found
        return reads

    def outcome_kills(self, call, mask, zero):
        if call.slot is not None:
            return set()
        always = None
        for target in self.call_targets(call):
            summary = self.summary_of(target)
            if summary is None:
                continue
            outcome = summary.always_when.get((mask, zero))
            if outcome is None:
                outcome = summary.always
            always = set(outcome) if always is None else always & outcome
        return always or set()


def outside_summary(summary, count, float_result=False):
    """A function left recompiled as the data flow sees it: it reads its inputs and its arguments (ARG0
    up); a register it may leave as it was it reads only when the caller reads it afterwards (passes);
    it writes the flags on every way back (no caller reads them after a call: decompile.py checks). One
    that hands a float back in st(0) writes FLOAT0, its caller's st(0) where the stack was empty (the C
    pops it off the recompiled code's stack, emit.py)."""
    found = dataflow.Summary()
    base = {("r", register, part) for register, part in summary.inputs}
    base |= {("r", ARG0 + n, part) for n in range(count) for part in range(3)}
    found.base = base
    floats = {("r", FLOAT0, part) for part in range(3)} if float_result else set()
    found.writes = {("r", register, part) for register, part in summary.writes} | floats
    found.always = {("r", register, part) for register, part in summary.always} | set(dataflow.FLAGS) | floats
    found.reads = base | (found.writes - found.always)
    found.passes = {}
    for register, _ in summary.writes:
        key = ("r", register)
        kept = {("r", register, part) for part in range(3)} - found.always
        found.passes[key] = base | kept
    found.always_when = {}
    return found


def outside_signatures(flow, built, found):
    """The signatures of the functions called that stay recompiled, into 'found': what they read for
    themselves (their arguments too) are their parameters; what some caller reads after a call, of what
    they may write, their results (a register they may leave as it was goes in and out)."""
    results = {target: set() for target in flow.outside}
    for entry, f in built.items():
        for call, live in flow.live_after_calls(entry):
            if call.slot is None and call.target in flow.outside:
                results[call.target] |= signatures.scratch(live & flow.outside[call.target].writes)
        leaving = flow.exit_live.get(entry, frozenset())
        for block in f.blocks.values():
            if isinstance(block.end, ir.TailCall) and block.end.target in flow.outside:
                results[block.end.target] |= signatures.scratch(leaving & flow.outside[block.end.target].writes)
    for target, summary in flow.outside.items():
        signature = signatures.Signature()
        signature.params = signatures.scratch(summary.base)
        signature.results = results[target]
        found[target] = signature


def describe(values):
    out = []
    for value in sorted(values, key=str):
        if value[0] == "r":
            out.append(cpu.current.register_names.get(value[1], "r%d" % value[1]))
        else:
            out.append(value[1])
    return ",".join(out) or "-"


def typed_accesses(fields):
    """Takes out of the typing's notes (Typing.run's fields) the accesses through a pointer to a structure:
    {entry: {id: hit}}, which the x86 writer prints by the structure's fields (emit.X86Writer.struct_record),
    so that the core's writer, which would declare C pointers and name locals from them, sees none."""
    found = {}
    for entry, hits in fields.items():
        mine = {key: hit for key, hit in hits.items() if hit[0] in pointers.STRUCTS}
        for key in mine:
            del hits[key]
        if mine:
            found[entry] = mine
        for key, (before, after) in list(hits.moves.items()):
            hits.moves[key] = ({index: kind for index, kind in before.items() if kind[0] not in pointers.STRUCTS},
                               None if after is not None and after[0] in pointers.STRUCTS else after)
    return found


class NoNames:
    """symbols.txt as the decompiler's writer reads it (tools/core/disassemble.py's Names): nothing yet
    names the game's memory, its structures or its functions' parameters and locals."""
    def __init__(self):
        self.structs, self.variables, self.tables, self.hardware, self.ports = {}, {}, {}, {}, {}
        self.fields, self.param_structs, self.local_structs, self.targets = {}, {}, {}, {}
        self.comments, self.params, self.results, self.locals = {}, {}, {}, {}
        self.rom_structs, self.arrays, self.record_tables, self.field_arrays = set(), {}, {}, {}
        self.scoped, self.overlays, self.scoped_overlays = {}, {}, {}


def call_results(function, found, flow):
    """For each call of 'function': the registers the C call hands back (through result pointers); as
    tools/core/decompile.py's."""
    results = {}
    for block in function.blocks.values():
        for statement in block.statements:
            if isinstance(statement, ir.Call):
                registers = set()
                if statement.slot is None:
                    for target in flow.call_targets(statement):
                        registers |= {value[1] for value in found[target].results if value[0] == "r"}
                results[id(statement)] = registers
    return results


def entry_text(emitter, entry, drops, keeps=False):
    """NAME_entry, the function as the recompiled code calls it: its arguments from the guest's stack
    (ARG32) and registers, its result into EAX (a float onto the x87's stack, where the original leaves
    it in st(0): x87_push), the return address (and, for one that drops its own arguments, those)
    popped. None when it takes or hands back a flag, which the recompiled code keeps in its own way. 'keeps': it calls recompiled code (itself or through the decompiled functions it
    calls), handing registers in the globals: EBX, EBP, ESI and EDI go back as they came, as the
    original's pops put them back, but for the ones it hands back."""
    values = []
    for value in emitter.by_value(entry):
        if value[0] != "r":
            return None
        index = value[1]
        if index in REGISTER_GLOBALS:
            values.append(REGISTER_GLOBALS[index])
        elif ARG0 <= index < ARG0 + ARGUMENTS:
            values.append("ARG32(%d)" % (index - ARG0))
        else:
            return None
    lines = ["void %s_entry(void)" % emitter.names[entry], "{"]
    copies = []
    handed = {value[1] for value in emitter.by_pointer(entry)}
    returned = emitter.returned(entry)
    if returned is not None:
        handed.add(returned[1])
    kept = [register for register in (3, 5, 6, 7) if register not in handed] if keeps else []
    if kept:
        lines.append("\tuint32_t " + ", ".join("%s_kept = %s" % (REGISTER_GLOBALS[register][2:], REGISTER_GLOBALS[register])
                                               for register in kept) + ";")
    for value in emitter.by_pointer(entry):
        if value[0] == "r" and value[1] == FLOAT0:
            lines.append("\tdouble f0_out;")
            values.append("&f0_out")
            copies.append("\tx87_push(f0_out);")
            continue
        if value[0] != "r" or value[1] not in REGISTER_GLOBALS:
            return None
        local = "%s_out" % REGISTER_GLOBALS[value[1]][2:]
        lines.append("\tuint32_t %s = %s;" % (local, REGISTER_GLOBALS[value[1]]))
        values.append("&" + local)
        copies.append("\t%s = %s;" % (REGISTER_GLOBALS[value[1]], local))
    call = "%s(%s);" % (emitter.names[entry], ", ".join(values))
    if returned is not None and returned[0] == "r" and returned[1] == FLOAT0:
        call = "x87_push(%s(%s));" % (emitter.names[entry], ", ".join(values))
    elif returned is not None:
        if returned[0] != "r" or returned[1] not in REGISTER_GLOBALS:
            return None
        call = "%s = %s" % (REGISTER_GLOBALS[returned[1]], call)
    lines.append("\t" + call)
    lines += ["\t%s = %s_kept;" % (REGISTER_GLOBALS[register], REGISTER_GLOBALS[register][2:]) for register in kept]
    lines += copies
    lines.append("\tg_esp += %du;" % (4 + drops))
    lines.append("}")
    return "\n".join(lines) + "\n"


def deep(work):
    """What 'work' hands back, run where a structure nested thousands deep can be gone through (a
    function's statements, in a file and out of it): a thread with a stack of 200 MB and no limit to speak
    of on the calls within calls."""
    result = {}

    def run():
        limit = sys.getrecursionlimit()
        sys.setrecursionlimit(1000000)
        try:
            result["value"] = work()
        except BaseException as problem:    # handed on to the caller
            result["problem"] = problem
        finally:
            sys.setrecursionlimit(limit)
    size = threading.stack_size(200 * 1024 * 1024)
    try:
        thread = threading.Thread(target=run)
        thread.start()
        thread.join()
    finally:
        threading.stack_size(size)
    if "problem" in result:
        raise result["problem"]
    return result["value"]


def classify(text):
    """What kind of thing did not lift: the mnemonic, or the kind of jump or call."""
    words = text.split()
    if text.startswith(("a call to", "a jump to", "a branch out", "returns that")):
        return " ".join(words[:3])
    if words and words[0] in ("call", "jmp"):
        return words[0] + " through a pointer"
    if words and words[0] in ("condition", "register", "segment"):
        return " ".join(words[:2])
    return words[0] if words else text


def with_jit():
    """Runs this again with Python's own compiler on (PYTHON_JIT=1) where the interpreter has one and it is
    off: the same C an eighth sooner (Python 3.14; the free-threaded build has none). Left as it is where
    PYTHON_JIT is set, whatever to."""
    jit = getattr(sys, "_jit", None)
    if jit is None or not jit.is_available() or jit.is_enabled() or "PYTHON_JIT" in os.environ:
        return
    sys.exit(subprocess.call([sys.executable] + sys.argv, env={**os.environ, "PYTHON_JIT": "1"}))
