"""
Description: the constant a call reads in a register without naming it (an argument in a register, the register
global a call of the recompiled code takes it from) is written as the literal, and the assignment of a register
whose every reader is such a call goes.
Version: 1.0

tools/constant_webs.py puts the constant in every read of the IR (MEM32(p) = 0u, if (x == 1u)), and the core's
cleanup takes the assignments nothing reads any more. What a call reads it does not name in its expressions:
variables.py finds those reads (Variables.implicit), and the C writes them from the variable (g_edx = edx;
x86_call(D3DDevice_SetRenderState_Simple, ...), TextureStageBind(edx, 0u, 0u)), so "edx = 1u;" stayed for them. Here
such a read is the literal where every definition that reaches it is an assignment of the same constant, and the
call hands nothing back in the register (one it writes through its pointer, or returns into, is the variable it
goes in and out as). An assignment goes where the C reads its value nowhere else: no expression reads it (the IR's
reads of it are constants already) and every call that reads it writes the literal. One a return or the function's
results read stays, as does any whose value a call takes as a pointer to a structure (the variable, typed).
"""

from v60 import ir

from .profile import EAX, EBP, EBX, ECX, EDI, EDX, ESI

REGISTERS = (EAX, ECX, EDX, EBX, EBP, ESI, EDI)


def constant_set(writer, definition):
    """The assignment of a constant that is 'definition', a whole write of its register; None for any other."""
    statement = writer.set_by(definition)
    if statement is None or not isinstance(writer.whole(statement.value), ir.Const):
        return None
    return statement


def literal(writer, statement, index):
    """C's literal for what call 'statement' reads in register 'index', when every definition that reaches the
    read sets the same constant and the call hands nothing back in it; else None."""
    if not isinstance(statement, ir.Call) or index not in REGISTERS or index in writer.context:
        return None
    if (id(statement), index) in writer.vars.defined:
        return None    # (the call hands the register back: the variable goes in and comes out)
    if statement.target is not None and statement.target not in writer.emitter.recompiled:
        target = writer.emitter.resolve(statement.target & 0xFFFFFF)[0]
        if writer.emitter.param_structs.get(target, {}).get(index) is not None:
            return None    # (the callee takes a pointer to a structure: the variable, typed)
    reaching = writer.vars.implicit.get((id(statement), index))
    if not reaching:
        return None
    sets = [constant_set(writer, definition) for definition in reaching]
    if any(each is None for each in sets) \
            or len({writer.whole(each.value).value & 0xFFFFFFFF for each in sets}) != 1:
        return None
    first = min(sets, key=lambda each: writer.vars.first_position([("def", id(each), index)]))
    return writer.exact(writer.whole(first.value))


def readers(writer):
    """{definition: ([register read nodes' ids], [(id of the statement, register) of the reads no expression
    names])}, made once for the function."""
    found = getattr(writer, "_constant_readers", None)
    if found is None:
        found = writer._constant_readers = {}
        for key, definitions in writer.vars.uses.items():
            for definition in definitions:
                found.setdefault(definition, ([], []))[0].append(key)
        for key, definitions in writer.vars.implicit.items():
            for definition in definitions:
                found.setdefault(definition, ([], []))[1].append(key)
    return found


def gone(writer, statement):
    """True for an assignment of a constant to a register that only calls read, each as the literal."""
    if not isinstance(statement, ir.SetReg) or statement.index not in REGISTERS:
        return False
    definition = writer.vars.defined.get((id(statement), statement.index))
    if definition is None or constant_set(writer, definition) is not statement:
        return False
    named, unnamed = readers(writer).get(definition, ([], []))
    if named or not unnamed:
        return False
    for statement_id, index in unnamed:
        reader = writer.vars.statement_of(statement_id)
        saved, writer.current = writer.current, reader
        try:
            if literal(writer, reader, index) is None:
                return False
        finally:
            writer.current = saved
    return True
