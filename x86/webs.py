# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        webs.py
Description: where one register web of the x86 writer holds values of different meanings: the calls the core's
             variables.py may split it at (its hook fresh_outputs), and the name of the part the function hands
             back, so that each part is a variable with a name of its own
Version:     0.1.0
Created:     17-12-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

variables.py makes a web of the definitions that reach a common read, and joins to it a call that takes a
register and hands it back (the same variable goes in and comes out). That is right where the C hands the value
back through the caller's own variable and the callee may leave it as it was. In the game's x86 code it joins
values the C does not need together, and the web holds unrelated things under the register's name (e-core: eax
is a handle, then EntityGetAI's result, then FlagsSetMask's, 432 uses):

- a call that takes the register by value and hands it back, as the value of its C function (eax =
  EntityGetAI(eax)) or through a pointer (GameObjectFromHandle(eax, &eax...)), where every function it may call
  writes all of it on every way back, does not start it at 0 and does not read it only to hand it back (the
  core's fresh_outputs' rule for a register it does not take, and passes_only): what comes back is a new value,
  whatever went in. The C passes the one by value and assigns the other (or the callee writes it through the
  pointer on every way out), so two variables mean the same as one (entity_ai = EntityGetAI(entity),
  GameObjectFromHandle(handle, &object...)). A callee that may hand the register back as it came (AIDeliverEvent,
  a chain of result = F(result...)) keeps one web: there the value that goes in may be the one that comes out.
  So does one whose value is no thing of its own the writer can name, the same thing changed by the call
  (last_point = PathNodeAddPoint(last_point...)): only a value the typing has as a structure's pointer or
  handle where the call makes it (entity_ai, object), or one a ret line names, starts a web of its own.
  Not for a call of a function that stays recompiled or is written by hand (the writer's recompiled_call may
  leave the variable that goes in as the one that comes out), nor for a tail call (what it returns is this
  function's result). A web taken apart so holds each value in its own variable: every read still reads the
  definitions that reach it, and a register's old value is dead where a new one is written, so the C does the
  same with the variables apart. The call that hands a register back that nothing reads afterwards then
  writes it in 'ignored'. The web that comes out takes the name a ret line gives it before the name of the
  parameter it went in as (named_back): category = EntityHandleGetCategory(handle), not handle_2.
- the web a return reads, in the register the C function returns, that none of the writer's rules names
  (returned_name): it is what the function hands back, and it takes the result's name (result), as the web
  that holds the value the function was entered with does where the two meet. The webs of one register never
  hold their values at the same time, so they share the variable as they shared the register: the C reads in
  each place what the register held there. Only for the integer registers, and not for a web that holds
  only constants.

Tried and left out (17-12-2026, t-webs: both made more lines of registers, not fewer): an assignment that works
its register out from itself into another kind of value (esi = esi * 8 + SoundVoices_VA) as a web of its own
(the core's new_kind): the parts it made had no rule to name them, and a count or a running sum (line_count++,
row += rows_added) cannot be told from it; and a copy of each small ending block for each way into it (the
core's structure.split_small_exits), so that each return reads only what its own way left: the copies made more
lines and the parts they split were named no better than the result they had been.
"""
from v60 import ir

from .profile import FLOATS


def targets(writer, statement):
    """The functions a call may go to (resolved), or None for a call through a slot."""
    if statement.slot is not None:
        return None
    found = [statement.target & 0xFFFFFF] if statement.target is not None else list(statement.choices)
    return [writer.emitter.resolve(target)[0] for target in found]


def handed_anew(writer, statement):
    """The registers call 'statement' takes as an argument and hands back as a new value (see the module's
    notes): each starts a web of its own in the caller (variables.Variables.new_values)."""
    if not isinstance(statement, ir.Call):
        return set()
    called = targets(writer, statement)
    if not called:
        return set()
    emitter = writer.emitter
    recompiled = getattr(emitter, "recompiled", ())
    found = None
    for target in called:
        signature = emitter.signatures.get(target)
        summary = emitter.flow.summaries.get(target)
        if signature is None or summary is None or target in recompiled or statement.target in recompiled:
            return set()
        taken = {value[1] for value in emitter.by_value(target) if value[0] == "r"}
        zeroed = emitter.flow.zeroed.get(target, set())
        returned = emitter.returned(target)
        handed = list(emitter.by_pointer(target)) + ([returned] if returned is not None else [])
        anew = {value[1] for value in handed
                if value[0] == "r" and value[1] in taken and value not in zeroed
                and all(("r", value[1], part) in summary.always for part in (0, 1, 2))}
        found = anew if found is None else found & anew
    return {index for index in found or ()
            if not writer.passes_only(statement, index) and own_name(writer, statement, index, called)}


def own_name(writer, statement, index, called):
    """Whether what call 'statement' hands back in register 'index' is a value the writer's rules name by itself:
    the typing has it as a pointer to the start of a structure or a handle of one where the call makes it
    (def_kinds: X86Writer.def_hint), or a ret line of every function it may call names it (value_names:
    result_hint)."""
    emitter = writer.emitter
    kind = getattr(emitter, "def_kinds", {}).get(writer.entry, {}).get(id(statement), {}).get(index)
    guest = getattr(emitter, "guest", None)
    if kind is not None and guest is not None and kind[1] in guest.structs and not kind[2]:
        return True
    named = getattr(emitter, "value_names", None) or {}
    return all(named.get((emitter.names.get(target), index)) for target in called)


def named_back(writer, variables, items):
    """Whether a web starts where a call takes the register and hands it back as a new value (handed_anew) and
    a ret line of what it calls names what comes back (result_hint): then that name, not the name of the
    parameter the register went in as (passed_name: EntityHandleGetCategory's handle), is the web's, for the
    web holds what comes out (category)."""
    for item in items:
        if item[0] != "def":
            continue
        statement = variables.statement_of(item[1])
        if isinstance(statement, ir.Call) and item[2] in variables.call_info(statement)[0] \
                and item[2] in variables.new_values(statement):
            return writer.result_hint(variables, items) is not None
    return False


def returned_name(writer, variables, items):
    """The name of the function's result for a web the function hands back (a return reads it) that no other
    rule named (see the module's notes): result, or what the function's result line calls it. Only for the
    register the C function returns, and where that is a parameter too only when symbols.txt calls the
    parameter a result (param AIChangeState eax result: the eax it is entered with, handed back where it does
    nothing); a parameter with a name of its own is what came in, not what goes back. The result line's name only
    for a web whose values are of one kind (mixed): EntityRequestMode's eax holds the object GameObjectFromHandle
    hands back before the answer its ret line names (answered), and a name true of only some of a web's values
    is none (the round's rule for mixed webs); such a web is the function's result, and is called so. Not for an x87 result
    (f0: its webs are the x87 names' own, and one may hold the parts it is worked out from, VectorDistance's
    dx then the distance), nor for a web that holds only constants (return 0 on every way it reaches)."""
    registers = {item[2] if item[0] == "def" else item[1] for item in items}
    if len(registers) != 1:
        return None
    register = registers.pop()
    returned = writer.returned
    if returned is None or returned[0] != "r" or returned[1] != register or register in FLOATS:
        return None
    parameter = ("r", register) in {tuple(value[:2]) for value in writer.params}
    if parameter:
        name = variables.entry_names.get(register)
        if not name or name != "result" and not name.startswith("result_"):
            return None
    else:
        # (what a result line calls what it hands back, where every value of the web is of one kind, else result)
        name = writer.emitter.result_names.get((writer.entry, register))
        if name is None or writer.emitter.local_name(name) is None or mixed(writer, variables, items):
            name = "result"
    if constants_only(writer, variables, items, parameter):
        return None    # (one that holds only constants: t-constants' fold writes them where they are read)
    mine = set(items)
    for (statement_id, index), definitions in variables.implicit.items():
        if index == register and not mine.isdisjoint(definitions) \
                and isinstance(variables.statement_of(statement_id), ir.Return):
            return name
    return None


def constants_only(writer, variables, items, parameter):
    """Whether every value of the web is a constant: a register set to one (the writer's constant_definition), or
    cleared by itself (xor eax, eax, which reads the register only to clear it: the core joins it to the value
    the function was entered with, which is no value of the web where the register is no parameter); a tail call's
    result, which goes back as it comes, is in no variable (AIGroupReset: eax = 0, return 0 or AIGroupClear's)."""
    for item in items:
        if item[0] == "entry":
            if parameter:
                return False
            continue
        if writer.constant_definition(variables, item):
            continue
        statement = variables.statement_of(item[1])
        if isinstance(statement, ir.TailCall):
            continue    # (what the function it goes on in hands back: return AIGroupClear(...), in no variable)
        value = statement.value if isinstance(statement, ir.SetReg) else None
        if not (isinstance(value, ir.Op) and value.name in ("xor", "sub") and len(value.args) == 2
                and all(isinstance(arg, ir.Reg) and arg.index == statement.index for arg in value.args)):
            return False
    return True


def mixed(writer, variables, items):
    """Whether the web's values are of more than one kind (the writer's definition_kinds), leaving out the
    constants (a return 0 on the way that fails) and a tail call's result (the callee's, handed straight back)."""
    kept = [item for item in items
            if not (item[0] == "def" and isinstance(variables.statement_of(item[1]), ir.TailCall))
            and not writer.constant_definition(variables, item)]
    return len(writer.definition_kinds(variables, kept)) > 1
