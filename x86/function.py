# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        function.py
Description: the game's x86 functions as control-flow graphs of IR blocks
Version:     0.4.1
Created:     26-10-2026
Modified:    08-12-2026
Author:      Sebastian Toyos

Takes the functions disassembler.py decodes and lifts every instruction to IR (lift.py for data, here
for control). A block starts at the function's entry, at every target of a branch, a jump or a jump table,
and after anything that branches, jumps or returns. A call is a statement: SP stays where it was across
it, as the decompiler expects (tools/core/decompiler/stack.py), but for a callee that drops its own
arguments ("ret N", stdcall), after which SP is N bytes up. A jump to another function is a tail call;
a jump through a table, a switch over the table's entries.

The x87's stack is a register for each depth (x87.py): a function whose depth is known at every
instruction, which takes nothing from it and leaves nothing on it or one float, and whose calls take and
leave nothing either (but for _ftol2, lifted as the conversion it is) or hand back a float where the
stack is empty, has its floating-point code lifted; the float a function hands back is its st(0) where
it returns, FLOAT0 (decompile.py). The compare idiom "fcom; fnstsw ax; test ah, mask; j(n)e/j(n)p"
becomes a branch on the compare's outcome. Where the compiler joined the ends of two compares (a "fnstsw"
or a "jp" that more than one block reaches), each of those blocks does the shared instruction itself, with
what its own compare left (joins_of, go). A "test ah, mask" whose compare is in another block reads AH, and
the "jp" after it the parity of AH's bits under the mask.

A call through a pointer is a call of the code at the address its operand holds, where what it drops is
certain (recompiled.py, Summaries.icalls); a jump through a pointer that is no table's, where that is certain,
is that call with this function's arguments, and the function returns after it (lift_ijump). What is not
translated yet raises lift.Unsupported: an SSE instruction, an x87 one past those, a call through a pointer
whose drop is a guess, a jump through a pointer whose drop is not certain, a branch on PF other than after a
"test ah, mask".
"""
from decompiler.function import Block, Function
from v60 import ir

from . import carry_idioms
from . import disassembler as dis
from . import flag_joins
from . import lift
from . import x87
from .profile import ECX, ESP

CALL_FRAME = "x86_call_frame"
TAIL_FRAME = "x86_tail_frame"


class Builder:
    """Lifts the functions of a disassembler.Program."""

    def __init__(self, program, icalls=None):
        self.program = program
        self.icalls = icalls or {}  # a call through a pointer's address -> (drops, registers read, words): recompiled.py
        self.dropped = {}
        self.x87 = x87.Depths(program)
        self.ftol = next((entry for entry, (end, name, section) in program.functions.items()
                          if name == x87.FTOL), None)
        x87.READ_ONLY = self.read_only

    def read_only(self, address, bits):
        """The bits of the finite float (32) or double (64) at 'address' in the XBE's .rdata, which its
        header marks read-only (nothing ever writes a constant there); None elsewhere, or for a NaN or an
        infinity."""
        for name, base, size, raw_at, raw_size in self.program.sections:
            if name == ".rdata" and base <= address and address + bits // 8 <= base + size:
                data = self.program.read(address, bits // 8)
                value = int.from_bytes(data, "little")
                exponent = (value >> 23) & 0xFF if bits == 32 else (value >> 52) & 0x7FF
                return None if exponent == (0xFF if bits == 32 else 0x7FF) else value
        return None

    def drops(self, entry):
        """The bytes of arguments a function drops when it returns (its "ret N"); None for no function, and
        where its returns do not say. Where they disagree, the ones its own flow reaches do: a filter of
        structured exception handling sits among a function's code and returns to the dispatcher with a bare
        "ret", and nothing of the function goes into it."""
        if entry not in self.program.functions:
            return None
        if entry not in self.dropped:
            function = self.program.function(entry)
            found = self.amounts(function.instructions.values())
            if len(found) > 1:
                reached = self.amounts(self.reached(function))
                if len(reached) == 1:
                    found = reached
            if not found:
                # no return of its own: a thunk that jumps to the function that returns for it (XAPI's
                # "jmp XInitDevices"), which drops what that one does
                self.dropped[entry] = None
                found = {self.drops(target) for target in self.thunk_targets(function)}
                if None in found:
                    found = {None, None}
            self.dropped[entry] = found.pop() if len(found) == 1 else (0 if not found else None)
        return self.dropped[entry]

    def thunk_targets(self, function):
        """The functions a function with no return of its own jumps to (by a plain jump out of it)."""
        return {instruction.targets[0] for instruction in function.instructions.values()
                if instruction.flow == dis.FLOW_JUMP and instruction.targets[0] not in function.instructions
                and instruction.targets[0] in self.program.functions and instruction.targets[0] != function.entry}

    def amounts(self, instructions):
        """What each return among the instructions drops."""
        return {instruction.operands[0].imm if instruction.operands else 0 for instruction in instructions
                if instruction.flow == dis.FLOW_RETURN}

    def reached(self, function):
        """The instructions a function's flow reaches from its entry (a call is gone past); none of them where
        a jump it reaches has no table to say where it goes."""
        found, left = {}, [function.entry]
        while left:
            instruction = function.instructions.get(left.pop())
            if instruction is None or instruction.address in found:
                continue
            found[instruction.address] = instruction
            if instruction.flow == dis.FLOW_COMPUTED and instruction.table is None:
                return []
            if instruction.flow in (dis.FLOW_BRANCH, dis.FLOW_JUMP, dis.FLOW_COMPUTED):
                left.extend(instruction.targets)
            if instruction.flow in (dis.FLOW_NONE, dis.FLOW_CALL, dis.FLOW_BRANCH):
                left.append(instruction.next)
        return found.values()

    def leaders(self, function):
        found = {function.entry}
        for instruction in function.instructions.values():
            for target in instruction.targets:
                if instruction.flow != dis.FLOW_CALL and function.entry <= target < function.end:
                    found.add(target)
            if instruction.flow in (dis.FLOW_BRANCH, dis.FLOW_JUMP, dis.FLOW_COMPUTED, dis.FLOW_RETURN,
                                    dis.FLOW_STOP):
                found.add(instruction.next)
        return found & set(function.instructions)

    def joins_of(self, decoded, leaders):
        """The leaders that start with a "fnstsw", or are a "jp" or "jnp", that every block before them can do
        itself (go): {address: instruction}. They read what a compare left, which a block cannot be handed,
        so each way in has to be a jump to it or running on from an instruction that does not branch."""
        found = {address: decoded.instructions[address] for address in leaders
                 if (decoded.instructions[address].mnemonic in ("fnstsw", "jp", "jnp")
                     or flag_joins.shared(decoded.instructions[address])) and address != decoded.entry}
        for other in decoded.instructions.values():
            if other.flow in (dis.FLOW_BRANCH, dis.FLOW_COMPUTED):
                for target in other.targets:
                    found.pop(target, None)
            if other.flow == dis.FLOW_BRANCH:
                found.pop(other.next, None)
        return found

    def go(self, decoded, block, target):
        """The end of a block that goes to 'target', by a jump or by running on into it: leave()'s, but for
        one of joins_of's, whose instruction the block does here with what its own compare left."""
        shared = self.joins.get(target)
        if shared is None:
            return self.leave(decoded, target)
        if shared.mnemonic == "fnstsw":
            lifter = lift.Lifter(prefix=f"t{block.addresses[-1]:X}_{target:X}_")
            try:
                x87.lift(lifter, shared, self.depth(shared), self.state)
            except x87.Unsupported as problem:
                raise lift.Unsupported(f"x87: {problem}")
            for statement in lifter.statements:
                statement.origin = target
            block.statements.extend(lifter.statements)
            return ir.Goto(target)
        condition = x87.branch_condition(shared.mnemonic[1:], self.state)
        if condition is None and flag_joins.shared(shared):
            condition = lift.condition(shared.mnemonic[1:])     # (flag_joins.py: the block's own flags)
        if condition is None:
            raise lift.Unsupported(f"condition {shared.mnemonic[1:]}")
        if shared.targets[0] not in decoded.instructions:
            raise lift.Unsupported(f"a branch out of the function, to {shared.targets[0]:08X}")
        end = ir.Branch(condition, shared.targets[0], shared.next)
        end.origin = target
        return end

    def build(self, entry):
        decoded = self.program.function(entry)
        function = Function(entry, decoded.name)
        function.drops = self.drops(entry)
        if function.drops is None:
            raise lift.Unsupported("returns that drop different amounts")
        leaders = self.leaders(decoded)
        self.joins = self.joins_of(decoded, leaders)
        order = list(decoded.instructions)
        self.depths = None
        if any(x87.is_x87(instruction.mnemonic) or self.leaves_floats(decoded, instruction)
               for instruction in decoded.instructions.values()):
            self.depths = self.x87.at(entry)
            if self.depths is None or self.x87.effect(entry) not in ((0, 0), (0, 1)):
                raise lift.Unsupported("x87: its stack's depth not known, or values taken or left but one float")
        current = None
        for position, address in enumerate(order):
            instruction = decoded.instructions[address]
            if current is not None and address in leaders:
                if current.end is None:
                    current.end = self.go(decoded, current, address)
                current = None
            if address in self.joins and self.joins[address].flow == dis.FLOW_BRANCH:
                continue        # a "jp" or "jnp" that every block before it made its own end
            if current is None:
                current = Block(address)
                function.blocks[address] = current
                self.state = x87.State()
                self.carry = carry_idioms.Known()
            current.addresses.append(address)
            before = len(current.statements)
            if address not in self.joins:      # (a "fnstsw" of joins_of's is done before it gets here)
                self.lift(decoded, current, instruction, position)
            # where each statement comes from: symbols.txt names a local by the instruction that writes it
            for statement in current.statements[before:]:
                statement.origin = address
            if current.end is not None and not hasattr(current.end, "origin"):
                current.end.origin = address
            following = instruction.next
            if current.end is None and (position + 1 >= len(order) or order[position + 1] != following):
                if self.depths is not None and following not in decoded.instructions \
                        and self.x87.effect(following) != (0, 0):
                    raise lift.Unsupported(f"x87: runs on into {following:08X}, which takes or leaves its values")
                current.end = self.go(decoded, current, following)
        # where SP stands at a tail call: the callee's arguments are the slots above it (arguments.py)
        for block in function.blocks.values():
            if isinstance(block.end, ir.TailCall):
                block.statements.append(ir.Effect(TAIL_FRAME, (ir.Load(ir.Reg(ESP), 32),)))
        return function

    def lift_icall(self, block, instruction):
        """A call through a pointer, where what it drops is certain (recompiled.py): a call of the code at the
        address the operand holds, which the C makes as the recompiled code does (decompile.py, x86_icall);
        its arguments and SP after it as the call of a function would have them."""
        site = self.icalls.get(instruction.address)
        if site is None:
            raise lift.Unsupported(f"call {instruction.op_str}")
        drops = site[0]
        lifter = lift.Lifter(prefix=f"t{instruction.address:X}_")
        address = lifter.read(instruction.operands[0], "callee")
        block.statements.extend(lifter.statements)
        block.statements.append(ir.Effect(CALL_FRAME, (ir.Load(ir.Reg(ESP), 32),)))
        block.statements.append(ir.Call(address=address, return_address=instruction.next))
        if drops:
            block.statements.append(ir.SetReg(ESP, ir.op("add", (ir.Reg(ESP), ir.const(drops)), 32)))

    def lift_ijump(self, block, instruction):
        """A jump through a pointer that is no table's, where what it drops is certain (recompiled.py, Summaries.icalls:
        every call of the function drops its arguments right after it): code the compiler cannot see that returns for
        this function, with this function's own arguments (AIAnswerStateRequest's "jmp eax"). It is a call of the code
        at the address the operand holds, with the arguments from above the return address, and the function returns
        where the call does."""
        site = self.icalls.get(instruction.address)
        if site is None:
            raise lift.Unsupported(f"jmp {instruction.op_str}")
        lifter = lift.Lifter(prefix=f"t{instruction.address:X}_")
        address = lifter.read(instruction.operands[0], "callee")
        block.statements.extend(lifter.statements)
        # the frame the jump leaves is the call's with its return address's slot taken off: SP goes up over
        # it for the call, which pushes the return address in its place (x86_icall), and back down after,
        # so that the arguments are at SP + 4 for the code it reaches as they were for this function
        block.statements.append(ir.SetReg(ESP, ir.op("add", (ir.Reg(ESP), ir.const(4)), 32)))
        block.statements.append(ir.Effect(CALL_FRAME, (ir.Load(ir.Reg(ESP), 32),)))
        block.statements.append(ir.Call(address=address, return_address=instruction.next))
        block.statements.append(ir.SetReg(ESP, ir.op("sub", (ir.Reg(ESP), ir.const(4)), 32)))
        block.end = ir.Return()

    def constant(self, block, register):
        """The constant the block's last write of 'register' gave it; None where that was not one, a call
        came after it or the block has not written it."""
        for statement in reversed(block.statements):
            if isinstance(statement, ir.Call):
                return None
            if isinstance(statement, ir.SetReg) and statement.index == register:
                return statement.value.value if isinstance(statement.value, ir.Const) else None
        return None

    def leaves_floats(self, decoded, instruction):
        """Whether an instruction calls or jumps to a function that takes values from the x87's stack or
        leaves them on it: one without x87 code of its own that does has its depths worked out too
        (a float handed on from a call, or a call to _ftol2 of a float a call handed back)."""
        if instruction.flow not in (dis.FLOW_CALL, dis.FLOW_JUMP) or not instruction.targets:
            return False
        target = instruction.targets[0]
        if target in decoded.instructions:
            return False
        effect = self.x87.effect(target)
        return effect is not None and effect != (0, 0)

    def leave(self, decoded, target):
        """The end of a block that goes to 'target': a jump within the function, or a tail call."""
        if target in decoded.instructions:
            return ir.Goto(target)
        if target in self.program.functions:
            return ir.TailCall(target)
        raise lift.Unsupported(f"a jump to {target:08X}, in no function")

    def depth(self, instruction):
        if self.depths is None or instruction.address not in self.depths:
            raise lift.Unsupported(f"x87: {instruction.mnemonic} where its stack's depth is not known")
        return self.depths[instruction.address]

    def lift(self, decoded, block, instruction, position):
        flow = instruction.flow
        if flow == dis.FLOW_NONE:
            lifter = lift.Lifter(prefix=f"t{instruction.address:X}_", ecx=self.constant(block, ECX))
            state = self.state
            try:
                if x87.is_x87(instruction.mnemonic):
                    x87.lift(lifter, instruction, self.depth(instruction), state)
                    handled = True
                elif x87.lift_test(lifter, instruction, state):
                    handled = True
                else:
                    handled = lift.lift_data(lifter, instruction)
                    # what the instruction changed of what a compare left: the flags, AH
                    if any(isinstance(statement, ir.SetFlag) for statement in lifter.statements):
                        state.test = None
                        state.parity = x87.tested_bits(lifter, instruction)
                    if any(isinstance(statement, ir.SetReg) and statement.index == 0
                           for statement in lifter.statements):
                        state.status = None
            except x87.Unsupported as problem:
                raise lift.Unsupported(f"x87: {problem}")
            except (IndexError, KeyError) as problem:
                raise lift.Unsupported(f"{instruction.mnemonic} {instruction.op_str}: {problem}")
            if not handled:
                raise lift.Unsupported(f"{instruction.mnemonic} {instruction.op_str}")
            carry_idioms.rewrite(lifter, instruction, self.carry)     # MSVC's carry idioms (carry_idioms.py)
            block.statements.extend(lifter.statements)
            return
        self.carry.clear()
        if flow == dis.FLOW_BRANCH:
            code = instruction.mnemonic[1:]
            target = instruction.targets[0]
            if target not in decoded.instructions:
                raise lift.Unsupported(f"a branch out of the function, to {target:08X}")
            condition = x87.branch_condition(code, self.state)
            block.end = ir.Branch(condition if condition is not None else lift.condition(code), target,
                                  instruction.next)
            return
        if flow == dis.FLOW_JUMP:
            target = instruction.targets[0]
            if self.depths is not None and target not in decoded.instructions:
                if target == self.ftol:
                    # "jmp _ftol2": the conversion, and _ftol2's return is this function's
                    lifter = lift.Lifter(prefix=f"t{instruction.address:X}_")
                    x87.lift_ftol(lifter, self.depth(instruction))
                    block.statements.extend(lifter.statements)
                    block.end = ir.Return()
                    return
                # (one that hands back a float hands it back for this function, from an empty stack)
                if self.x87.effect(target) not in ((0, 0), (0, 1)) or self.depth(instruction) != 0:
                    raise lift.Unsupported(f"x87: a jump to {target:08X}, which takes or leaves its values")
            block.end = self.go(decoded, block, target)
            return
        if flow == dis.FLOW_COMPUTED:
            if instruction.table is None:
                self.lift_ijump(block, instruction)
                return
            lifter = lift.Lifter(prefix=f"t{instruction.address:X}_")
            address = lifter.read(instruction.operands[0], "case")
            block.statements.extend(lifter.statements)
            block.end = ir.Switch(address, {target: target for target in instruction.targets})
            return
        if flow == dis.FLOW_CALL:
            if not instruction.targets:
                self.lift_icall(block, instruction)
                return
            target = instruction.targets[0]
            if target in self.program.functions and self.program.functions[target][1] == "crt_chkstk":
                # _chkstk: SP down by what EAX holds, which the compiler sets right before it
                size = next((before.operands[1].imm for before in decoded.instructions.values()
                             if before.next == instruction.address and before.mnemonic == "mov"
                             and before.operands[0].kind == "reg" and before.operands[0].reg == "eax"
                             and before.operands[1].kind == "imm"), None)
                if size is None:
                    raise lift.Unsupported("_chkstk with a size not known")
                block.statements.append(ir.SetReg(ESP, ir.op("sub", (ir.Reg(ESP), ir.const(size)), 32)))
                return
            if self.depths is not None:
                if target == self.ftol:
                    lifter = lift.Lifter(prefix=f"t{instruction.address:X}_")
                    x87.lift_ftol(lifter, self.depth(instruction))
                    block.statements.extend(lifter.statements)
                    self.state.status = self.state.test = self.state.parity = None
                    return
                name = self.program.functions[target][1] if target in self.program.functions else None
                if name in x87.CRT_HELPERS:
                    # _CIacos and its kin: their values from the top of the stack, their result in st(0)
                    lifter = lift.Lifter(prefix=f"t{instruction.address:X}_")
                    x87.lift_crt(lifter, name, self.x87.effect(target)[0], self.depth(instruction), instruction.next)
                    block.statements.extend(lifter.statements)
                    self.state.status = self.state.test = self.state.parity = None
                    return
                effect = self.x87.effect(target)
                if effect == (0, 1) and self.depth(instruction) != 0:
                    raise lift.Unsupported(f"x87: a call to {target:08X}, which hands back a float, with the stack not empty")
                if effect not in ((0, 0), (0, 1)):
                    raise lift.Unsupported(f"x87: a call to {target:08X}, which takes or leaves its values")
            drops = self.drops(target)
            if drops is None:
                raise lift.Unsupported(f"a call to {target:08X}, which drops different amounts or is no function")
            # where SP stands at the call, which the stack's analysis turns into the slot it points at: the
            # first argument (arguments.py reads it and takes the marker away)
            block.statements.append(ir.Effect(CALL_FRAME, (ir.Load(ir.Reg(ESP), 32),)))
            block.statements.append(ir.Call(target=target, return_address=instruction.next))
            if drops:
                block.statements.append(ir.SetReg(ESP, ir.op("add", (ir.Reg(ESP), ir.const(drops)), 32)))
            return
        if flow == dis.FLOW_RETURN:
            block.end = ir.Return()
            return
        if flow == dis.FLOW_STOP:
            block.end = ir.Return()
            return
        raise lift.Unsupported(instruction.mnemonic)
