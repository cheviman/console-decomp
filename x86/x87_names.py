# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        x87_names.py
Description: names for the x87's values that the register webs' rules leave by their depth (f0, f1...)
Version:     0.1.0
Created:     17-12-2026
Modified:    17-12-2026
Author:      Sebastian Toyos

The x87's values are register webs of the lifter's (x87.py: a register for each depth of its stack), named
by the rules every web goes through (emit.X86Writer.named_by): the field they are read from, the named place
they are stored in, what a call hands back. What none of those names keeps the register's name, f0 to f7.
These are the x87's own cases of the same rules (none gives a name that a local line of symbols.txt gives
another local of the function: free):

- the function's own result: a web the function hands back in st(0) (a "return f0;") takes the name
  symbols.txt gives that result ("ret VectorLength f0 =length"), as a call's result takes it in its callers
  (result_hint). The core's "passed" rule names a web by what the function hands it back as, from the
  function's param lines alone (names_at); a float's name is on its ret line.
- stored, through its steps: the variables' webs join a value worked out from the register itself to the
  register (variables.py: "f0 = x87_round(f0 * 5.0)" is the same variable, changed), so an x87 computation,
  "fld; fsub; fmul; fstp Entity.turn", is one web of a load, the steps and the result. The stored rule
  (stored_hint) wants every value of it stored in the place; here a value that only the web's own steps
  read is a step, and the web takes the name of the one named place its other values are stored whole in
  (turn). A value read anywhere else (compared, stored in memory with no name, handed on) and stored
  nowhere named leaves the web unnamed.
- read from a named place: a web whose every value is loaded whole from the same named float, a variable's or a
  field's of a record in place in a variable or in a table of them (vcPad_left_x(vcPads(3))), takes its name, as
  field_hint names one read through a pointer the typing knows (the places stored_place names, read).
- a copy: a web whose one value is a variable that holds a float's bits, made a double (x87_float(angle)),
  or another x87 register ("fld st(1)", "fxch"), takes that variable's name, as copy_hint names a copy of a
  32-bit register.
"""
import re

from v60 import ir

from .profile import FLOATS

CONVERSIONS = ("f.from32", "f.from64")


def names_at(writer, statement, register, found):
    """The core's names_at, with the name symbols.txt gives the function's own float result where a return
    hands back an x87 register and no param line names it."""
    if register not in FLOATS or not isinstance(statement, ir.Return) or found != {None}:
        return found
    named = getattr(writer.emitter, "value_names", None) or {}
    name = free(writer, named.get((writer.emitter.names.get(writer.entry), register)))
    return {name} if name else found


def free(writer, name):
    """'name', unless a local line of symbols.txt gives it to a local of the function: the hand's name goes
    to its own variable, which would be name_2 if a rule's took it first (names go register by register)."""
    return None if name is None or name in set(getattr(writer, "chosen", {}).values()) else name


def hint(writer, variables, root, items, depth):
    """A name for an x87 web by the rules above that read where its values come from, or None."""
    register = root[2] if root[0] == "def" else root[1]
    if register not in FLOATS or getattr(writer.emitter, "guest", None) is None:
        return None
    values = []
    for item in items:
        statement = variables.statement_of(item[1]) if item[0] == "def" else None
        if not isinstance(statement, ir.SetReg):
            return None
        values.append(statement.value)
    return free(writer, stored_name(writer, variables, root, items) or loaded_name(writer, values)
                or copied_name(writer, variables, root, values, depth))


def readers(writer, variables):
    """{definition: [the statement, or None for a read no statement's expression holds (a call's, a
    return's)]} for the function's register reads, made once."""
    if not hasattr(writer, "_x87_readers"):
        found = {}
        for block in writer.function.blocks.values():
            for statement in block.statements + [block.end]:
                for expression in ir.statement_expressions(statement):
                    for node in ir.walk(expression):
                        if isinstance(node, ir.Reg):
                            for definition in variables.uses.get(id(node), ()):
                                found.setdefault(definition, []).append(statement)
        for (_, index), definitions in variables.implicit.items():
            for definition in definitions:
                found.setdefault(definition, []).append(None)
        writer._x87_readers = found
    return writer._x87_readers


def stored_name(writer, variables, root, items):
    """The name of the one named place the web's values are stored in, its steps aside (above); None
    otherwise, or where nothing but constants is stored."""
    members = set(items)
    stores = writer.named_stores(variables)
    found = readers(writer, variables)
    names, stored_other = set(), False
    for item in items:
        if item[0] != "def":
            return None
        here = [name for _, name, _ in stores.get(item, ())]
        if here:
            names.update(here)
            stored_other = stored_other or not writer.constant_definition(variables, item)
            continue
        reads = found.get(item, [])
        if not reads or any(statement is None or not isinstance(statement, ir.SetReg)
                            or variables.defined.get((id(statement), statement.index)) not in members
                            for statement in reads):
            return None
    if len(names) != 1 or not stored_other:
        return None
    from .emit import snake_case     # (emit.py imports this module)
    return writer.typed_name(re.sub(r"_+", "_", snake_case(names.pop())))


def loaded_name(writer, values):
    """The name of the one named place every value is loaded whole from (a float or a double), or None."""
    names = set()
    for value in values:
        if not isinstance(value, ir.Op) or value.name not in CONVERSIONS or not isinstance(value.args[0], ir.Load):
            return None
        name = writer.stored_place(value.args[0])
        if name is None:
            return None
        names.add(name)
    if len(names) != 1:
        return None
    from .emit import snake_case     # (emit.py imports this module)
    return writer.typed_name(re.sub(r"_+", "_", snake_case(names.pop())))


def copied_name(writer, variables, root, values, depth):
    """The name of the one variable the web's one value is a copy of, made a double; None otherwise."""
    if depth > 3 or len(values) != 1:
        return None
    value = values[0]
    if isinstance(value, ir.Op) and value.name == "f.from32" and isinstance(value.args[0], ir.Reg) \
            and value.args[0].bits == 32:
        value = value.args[0]
    elif not isinstance(value, ir.Reg) or value.index not in FLOATS:
        return None     # (a copy of another x87 register: "fld st(1)", "fxch")
    sources = {variables.webs.find(definition) for definition in variables.uses.get(id(value), ())}
    if len(sources) != 1 or root in sources:
        return None
    source = sources.pop()
    theirs = writer.web_items(variables, source)
    register = source[2] if source[0] == "def" else source[1]
    if ("entry", register) in theirs and register in variables.entry_registers:
        return variables.entry_names.get(register)
    return variables.chosen_name(register, theirs) or writer.named_by(variables, source, theirs, depth + 1)[0]
