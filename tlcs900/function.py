# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        function.py
Description: the TLCS-900/H program's functions (tlcs900/analysis.py) as control-flow graphs of IR blocks, for
             the decompiler's passes (arcade-decomp's decompiler/)
Version:     0.2.0
Created:     29-11-2026
Modified:    10-12-2026
Author:      Sebastian Toyos

Every instruction lifted to IR: the data instructions by tlcs900/lift.py, the control here, as arcade-decomp's
z80/function.py does for the Z80. A block starts at a function's entry, at every target, after anything that
branches, jumps, calls or returns, and at a block instruction (LDIR and the like), which MAME's core runs an
item at a time: its block branches back to itself while it goes on. The program runs with frame timing
(ngp/frames.h): a frame wait's branch back goes through a block with Effect("frame_wait"), where the time
passes and the interrupts come; HALT is Effect("halt"), likewise. A conditional jump is a Branch on its
condition (tlcs900/lift.py's condition: tl_condition_true from the flags); DJNZ counts its register down; a
jump through a register is a ComputedJump to its effective address (a function the analysis made of every
target ngpref --jumps saw); a call is a Call, through a register with the targets it saw; SWI is
Effect("swi", n) (the runtime pushes the PC and the SR and runs the vector's handler), but a system call (the
BIOS's SWI 1), which is its handler's instructions, a call of its routine and the SR put back; RET a Return, RETI an InterruptReturn; an object's end (the SP set back to the object loop's) Effect("object_end"); the program's restart (the SP set back to the entry's, and a jump to the entry) Effect("restart").
A function that the host does (the console going off) is its Effect alone, and where the code goes on to what the
program leaves out, Effect("invalid_jump"), with which the runtime stops.
The LDIR that copies code of the program to the RAM is Effect("code_copied", to, length), which copies nothing, and what it leaves in the registers.
A PUSH SR or F that a POP of the same function takes back keeps each flag in a place of its own (split_saved_flags).
"""
import copy
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "core"))
from decompiler import stack  # noqa: E402
from decompiler.function import Block, Function  # noqa: E402
from v60 import ir  # noqa: E402

from tlcs900 import disassembler as dis  # noqa: E402
from tlcs900 import lift  # noqa: E402

MASK = 0xFFFFFF


def pc_bits(address):
	"""Where a jump or a call through a register goes: the 24 bits of the address the PC takes (a long read for
	one can hold more: 943E2B0A goes to 3E2B0A)."""
	return ir.op("and", [address, ir.const(MASK, 32)], 32)


def sr_writes(statements):
	"""The statements, with EI's and LDF's write of the SR: the IFF and the RFP are bits of SR_REST, which
	the data flow follows; EI's effect stays, for the runtime's check after the next instruction."""
	written = []
	for statement in statements:
		if isinstance(statement, ir.Effect) and statement.name in ("ei", "ldf"):
			value = statement.args[0].value & 7
			keep, shift = (0x8FFF, 12) if statement.name == "ei" else (0xF8FF, 8)
			written.append(ir.SetReg(lift.SR_REST, ir.op("or", [ir.op("and", [ir.Reg(lift.SR_REST, 16), ir.const(keep, 16)], 16),
			                                                     ir.const(value << shift, 16)], 16)))
			if statement.name == "ldf":
				continue       # (LDF is that write and nothing else)
		written.append(statement)
	return written


def saved_flags_place(function, pushes, pops):
	"""The lowest stack slot of the function where the POPs of SR or F at 'pops' all take back what the PUSHes at
	'pushes' saved, else None: they all reach one slot, at one width, nothing else reads or writes any part of it
	from a PUSH to its POP nor reads what it left after, no way to a POP goes around the PUSHes, and the function's
	stack can be slots. Worked out on a copy, with the stack's own analysis (decompiler/stack.py)."""
	slots = copy.deepcopy(function)
	try:
		stack.slots(slots)
	except stack.StackError:
		return None
	if stack.leftovers(slots):
		return None
	saves, restores, others, lowest = set(), set(), {}, 0
	for block in slots.blocks.values():
		for statement in block.statements + [block.end]:
			origin = getattr(statement, "origin", None)
			if isinstance(statement, ir.SetStack):
				lowest = min(lowest, statement.offset)
				place = (statement.offset, statement.bits)
				if origin in pushes:
					saves.add(place)
				else:
					others.setdefault(id(statement), []).append((place, True))
			for expression in ir.statement_expressions(statement):
				for node in ir.walk(expression):
					if isinstance(node, ir.Op) and node.name == "stack_address":
						return None
					if isinstance(node, ir.Stack):
						lowest = min(lowest, node.offset)
						if origin in pops:
							restores.add((node.offset, node.bits))
						else:
							others.setdefault(id(statement), []).append(((node.offset, node.bits), False))
	if len(saves) != 1 or saves != restores:
		return None
	offset, bits = saves.pop()
	if offset >= 0:
		return None
	# what the PUSH saved, followed on: to its POP nothing else touches the place, and after it nothing reads it
	# until another PUSH
	pending, seen = [], set()

	def follow(label, start, held):
		block = slots.blocks[label]
		for statement in (block.statements + [block.end])[start:]:
			origin = getattr(statement, "origin", None)
			if origin in pushes and isinstance(statement, ir.SetStack):
				return True
			for (other, width), write in others.get(id(statement), ()):
				if (held or not write) and other < offset + bits // 8 and offset < other + width // 8:
					return False
			held = held and origin not in pops
		pending.extend((successor, 0, held) for successor in block.successors())
		return True
	for label, block in slots.blocks.items():
		pending += [(label, index + 1, True) for index, statement in enumerate(block.statements)
		            if isinstance(statement, ir.SetStack) and getattr(statement, "origin", None) in pushes]
	while pending:
		step = pending.pop()
		if step not in seen:
			seen.add(step)
			if not follow(*step):
				return None
	# every way from the start meets a PUSH before a POP
	pending, seen = [function.entry], set()
	while pending:
		label = pending.pop()
		if label in seen:
			continue
		seen.add(label)
		block = function.blocks[label]
		for statement in block.statements:
			origin = getattr(statement, "origin", None)
			if origin in pops:
				return None
			if origin in pushes:
				break
		else:
			pending += block.successors()
	return lowest


def split_saved_flags(function, pushes, pops):
	"""The flags a PUSH SR or F saves and a POP takes back (saved_flags_place), each in a slot of its own below the
	function's, and the word pushed with the SR's other bits alone: the data flow takes a slot's byte as one, so one
	flag read after the POP, or the SR's IFF and RFP, read all six before the PUSH. Returns whether it did."""
	if not pushes or not pops:
		return False
	lowest = saved_flags_place(function, pushes, pops)
	if lowest is None:
		return False
	slots = {name: lowest - 4 * (number + 1) for number, name in enumerate(lift.FLAGS)}

	def no_flags(node):
		return ir.Const(0, 1) if isinstance(node, ir.Flag) else None
	for block in function.blocks.values():
		statements = []
		for statement in block.statements:
			origin = getattr(statement, "origin", None)
			if origin in pops and isinstance(statement, ir.SetFlag):
				statement.value = ir.Op("trunc", (ir.Stack(slots[statement.name], 8),), 1)
			elif origin in pops and isinstance(statement, ir.SetReg) and statement.index == lift.SR_REST:
				statement.value = ir.op("and", (statement.value, ir.const(0xFFFF & ~lift.FLAG_MASK, 16)), 16)
			elif origin in pushes and isinstance(statement, ir.SetTemp) 					and any(isinstance(node, ir.Flag) for node in ir.walk(statement.value)):
				for name in lift.FLAGS:
					save = ir.SetStack(slots[name], ir.Op("zext", (ir.Flag(name),), 8), 8)
					save.origin = origin
					statements.append(save)
				ir.map_statement(statement, no_flags)
			statements.append(statement)
		block.statements = statements
	return True


def code_copied(lifter, instruction):
	"""An LDIR that copies code to the RAM: where and how much, as the registers have it, and what the LDIR leaves
	in them and in the flags (S, Z and C stay)."""
	if instruction.mnemonic != "ldir":
		raise lift.Unsupported(f"{instruction.address:06X}: {instruction.text} (a copy of code is an LDIR)")
	code = (instruction.prefix or 0x83) & 0x07
	source, destination = lift.CODES32[code], lift.CODES32[code - 1]
	length = lifter.temp(ir.op("zext", [lifter.read_register("BC")], 32))
	to = lifter.temp(lifter.read_register(destination))
	lifter.emit(ir.Effect("code_copied", (to, length)))
	for name in (destination, source):
		lifter.write_register(name, ir.op("add", [lifter.read_register(name), length], 32))
	lifter.write_register("BC", ir.const(0, 16))
	for flag in ("h", "n", "ov"):
		lifter.flag(flag, 0)


def leaders(program):
	"""Where blocks start: the entries, every target, the instruction after anything that branches, jumps,
	returns or calls, and every block instruction (it branches back to itself)."""
	found = set(program.entries)
	for address, instruction in program.instructions.items():
		following = (address + instruction.length) & MASK
		for target in program.successors(instruction):
			if target != following:
				found.add(target)
		if instruction.flow in (dis.FLOW_BRANCH, dis.FLOW_JUMP, dis.FLOW_RETURN, dis.FLOW_CALL):
			found.add(following)
		if instruction.mnemonic in lift.REPEATING:
			found.add(address)
			found.add(following)
	return found & set(program.instructions)


class Builder:
	"""Lifts the functions of a tlcs900/analysis.Program, each instruction in its register bank (banks)."""

	def __init__(self, program, banks, waits=(), slots=None, redirects=None, system_calls=None, object_ends=(),
	             system_call_code=(), pushed_returns=None, code_copies=(), copied_handlers=None,
	             host_functions=None, stops=(), operand_labels=None, restarts=None):
		self.program = program
		# {an instruction's address: {its operand's position: (label, the label's address, offset)}}: the data labels
		# the listing names in the instructions' operands, whose constants the lift marks (ir.Mark: the data's
		# addresses by name). None (the default, and every program without a listing) marks none
		self.operand_labels = operand_labels
		# the named operands whose value is not their label's address plus its offset (lift.Lifter.constant): left
		# unmarked, (instruction, position, label, offset, value, bits) each
		self.unmatched = []
		# {a function's address: the effect it is}: what the host does in its place (its code is not lifted)
		self.host_functions = dict(host_functions or {})
		# where code starts that the program leaves out, reached by a jump or run into in code it keeps
		self.stops = {address & MASK for address in stops}
		# the LDIRs that copy code of the program to the RAM, where it runs: the C has that code as functions, so
		# no byte of it is copied, and the runtime is told where it would be
		self.code_copies = {address & MASK for address in code_copies}
		# {address of a RET: (the long it goes through, its targets, the two PUSHWs before it)}: the BIOS's
		# handlers go to the game's vectors by pushing one (PUSHW (A+2), PUSHW (A)) and returning into it: the
		# RET is a jump through the long at A to its targets, and the pushes are not written
		self.pushed_returns = dict(pushed_returns or {})
		# {where a handler runs from, in its copy in the RAM: the function it is a copy of}
		self.copied_handlers = dict(copied_handlers or {})
		self.vector_pushes = {push for _, _, pushes in self.pushed_returns.values() for push in pushes}
		# the BIOS's SWI 1 handler's instructions before it pushes the way back and returns into the routine
		self.system_call_code = list(system_call_code)
		# the instructions that end the object running by setting the SP back to where the object loop's call
		# started (Sonic Pocket Adventure's LD XSP,(4016), whose JRL goes to that call's return address): the
		# load as it is, then Effect("object_end"), with which the runtime comes back out of that call from
		# however deep the object's routine is
		self.object_ends = {address & MASK for address in object_ends}
		# the instructions that set the SP back to where the entry left it (Sonic Pocket Adventure's LD XSP,(4002),
		# whose JRL goes to the entry): the load as it is, then Effect("restart"), with which the runtime runs the
		# entry again from out of every function the program is in. The jump after it stays the tail call it is, for
		# the data flow (the entry never comes back); the C writes ngp_restart() alone (emit.RESTART_ENTRIES)
		self.restarts = {address & MASK for address in restarts or ()}
		# {address of a SWI: the system call it makes}: the BIOS's SWI 1 handler calls its table's routine for
		# the RW3 the caller set (FFFE00 + 4 * RW3), with the interrupts masked and in bank 3, and its RETI puts
		# the SR back after it: the handler's instructions, the call, and the SR and the flags put back
		self.system_calls = system_calls or {}
		# {address of a call: the function it reaches instead of its target}: a call into code the program copies
		# into RAM goes to the copy's source (the C runs the same code, not from where the CPU fetched it)
		self.redirects = redirects or {}
		# {address of a call through a register: the slot it reads its target from}: a call the decompiler takes as
		# a handler's (decompiler/dataflow.py: the object's routine, which shares the context registers only)
		self.slots = slots or {}
		self.banks = banks
		self.waits = {address & MASK for address in waits}
		self.entries = program.entries
		self.leaders = leaders(program)

	def build(self, entry):
		body = self.program.bodies[entry]
		function = Function(entry, self.program.names[entry])
		if entry in self.host_functions:
			block = function.blocks[entry] = Block(entry, [ir.Effect(self.host_functions[entry])], ir.Return())
			block.addresses.append(entry)
			block.statements[0].origin = block.end.origin = entry
			return function
		self.extra_blocks = []
		order = sorted(body)
		current = None
		shadowed = None        # an EI's or a RETI's: the instruction after it, after which MAME's core checks
		for position, address in enumerate(order):
			instruction = body[address]
			if current is not None and address in self.leaders:
				if current.end is None:
					current.end = self.transfer(entry, address)
				current = None
			if current is None:
				current = Block(address)
				function.blocks[address] = current
			current.addresses.append(address)
			if address in self.stops:
				stop = ir.Effect("invalid_jump", (ir.const(address, 32), ir.const(address, 32)))
				current.end = ir.Return()
				stop.origin = current.end.origin = address
				current.statements.append(stop)
				current = None
				continue
			before = len(current.statements)
			self.lift(function, current, instruction)
			for statement in current.statements[before:]:
				statement.origin = address
			following = (address + instruction.length) & MASK
			if address == shadowed:
				# the check after the instruction an EI lets run first: after what it does, before where it goes
				# (before a call: the callee's first instruction comes after the check)
				check = ir.Effect("interrupt_check")
				check.origin = address
				calls = [index for index in range(before, len(current.statements))
				         if isinstance(current.statements[index], ir.Call)]
				current.statements.insert(calls[0] if calls else len(current.statements), check)
				shadowed = None
			if any(isinstance(statement, ir.Effect) and statement.name in ("ei", "reti")
			       for statement in current.statements[before:]):
				if position + 1 < len(order) and order[position + 1] == following:
					shadowed = following
				else:
					# (the next instruction is another function's: the check goes before the way there)
					check = ir.Effect("interrupt_check")
					check.origin = address
					current.statements.append(check)
			if current.end is None and (position + 1 >= len(order) or order[position + 1] != following
			                            or following in self.entries):
				current.end = self.transfer(entry, following)
			if current.end is not None:
				if not hasattr(current.end, "origin"):
					current.end.origin = address
				current = None
		for block in self.extra_blocks:
			function.blocks[block.label] = block
		self.close_transfers(function)
		saved = {name: {address for address, instruction in body.items() if instruction.mnemonic == name
		                and (instruction.operands[0].reg or instruction.operands[0].text) in ("SR", "F")}
		         for name in ("push", "pop")}
		split_saved_flags(function, saved["push"], saved["pop"])
		return function

	def transfer(self, entry, target):
		"""How execution gets to 'target': a jump in this function, or into another one."""
		target &= MASK
		if target != entry and target in self.entries and target not in self.program.bodies[entry]:
			return ir.TailCall(target)
		return ir.Goto(target)

	def close_transfers(self, function):
		"""Branch targets in other functions get a block of their own with the tail call."""
		def resolve(target, origin):
			if target in function.blocks:
				return target
			if target in self.entries:
				label = ("tail", target)
				if label not in function.blocks:
					function.blocks[label] = Block(label, end=ir.TailCall(target))
					function.blocks[label].end.origin = origin
				return label
			raise lift.Unsupported(f"function {function.entry:06X}: no code at {target:06X}")

		for block in list(function.blocks.values()):
			end = block.end
			origin = block.addresses[-1] if block.addresses else None
			if isinstance(end, ir.Goto):
				end.target = resolve(end.target, origin)
			elif isinstance(end, ir.Branch):
				end.target = resolve(end.target, origin)
				end.otherwise = resolve(end.otherwise, origin)
			elif isinstance(end, ir.Switch):
				end.cases = {case: resolve(target, origin) for case, target in end.cases.items()}

	def extra(self, label, statements, end):
		block = Block(label, list(statements), end)
		self.extra_blocks.append(block)
		return label

	def lift(self, function, block, instruction):
		address = instruction.address
		mnemonic = instruction.mnemonic
		following = (address + instruction.length) & MASK
		bank = self.banks.get(address, 0)
		lifter = lift.Lifter(bank)
		lifter.count = len(block.statements)
		if self.operand_labels and address in self.operand_labels:
			lifter.label_operands(instruction, self.operand_labels[address], self.unmatched)
		if address in self.vector_pushes:
			return
		if address in self.pushed_returns:
			pointer, targets, _ = self.pushed_returns[address]
			lifter.prefix = f"t{address:06X}_"
			where = pc_bits(lifter.temp(ir.Load(ir.const(pointer, 32), 32)))
			block.statements += lifter.statements
			if targets:
				# (a handler that runs from its copy in RAM is the function it was copied from)
				block.end = ir.Switch(where, {target: self.copied_handlers.get(target, target) for target in targets})
			else:
				block.statements.append(ir.Effect("invalid_jump", (where, ir.const(address, 32))))
				block.end = ir.Return()
			return
		if address in self.object_ends:
			lifter.prefix = f"t{address:06X}_"
			if not lift.lift_data(lifter, instruction):
				raise lift.Unsupported(f"{address:06X}: {instruction.text} (an object's end)")
			block.statements += lifter.statements + [ir.Effect("object_end")]
			block.end = ir.Return()
			return
		if address in self.restarts:
			lifter.prefix = f"t{address:06X}_"
			if not lift.lift_data(lifter, instruction):
				raise lift.Unsupported(f"{address:06X}: {instruction.text} (the program's restart)")
			block.statements += lifter.statements + [ir.Effect("restart")]
			return
		lifter.prefix = f"t{address:06X}_"
		if address in self.code_copies:
			code_copied(lifter, instruction)
			block.statements += lifter.statements
			return
		if lift.lift_data(lifter, instruction):
			block.statements += sr_writes(lifter.statements)
			if lifter.repeat is not None:
				block.end = ir.Branch(lifter.repeat, address, following)
			return

		target = None if instruction.target is None else instruction.target & MASK
		operands = instruction.operands
		number = next((operand.value for operand in operands if operand.mode == "condition"), None)
		if mnemonic in ("jp", "jr", "jrl") and target is not None:
			if number is None or number == 8:
				block.end = self.transfer(function.entry, target)
				return
			taken = target
			if address in self.waits:
				taken = self.extra(("wait", address), [ir.Effect("frame_wait")], ir.Goto(target))
			block.end = ir.Branch(lift.condition(number), taken, following)
			return
		if mnemonic == "jp":
			where, _ = lifter.address(operands[-1])
			where = pc_bits(where)
			block.statements += lifter.statements
			if number is not None and number != 8:
				raise lift.Unsupported(f"{address:06X}: {instruction.text}")
			targets = [target & MASK for target in self.program.computed.get(address, ())]
			if targets:
				# the functions ngpref --jumps saw it go to, each a tail call (an address the scenarios never gave
				# goes to the profile's invalid_jump)
				block.end = ir.Switch(where, {target: target for target in dict.fromkeys(targets)})
			else:
				# no scenario took it (CheckPauseBtn's table by an index never given, the BIOS's power off):
				# the runtime's, which stops the program
				block.statements.append(ir.Effect("invalid_jump", (where, ir.const(address, 32))))
				block.end = ir.Return()
			return
		if mnemonic == "djnz":
			counter = operands[0].reg or operands[0].text
			lifter.write_register(counter, lift.op("sub", lifter.read_register(counter),
			                                       ir.const(1, lifter.read_register(counter).bits),
			                                       bits=lifter.read_register(counter).bits))
			block.statements += lifter.statements
			value = lifter.read_register(counter)
			taken = target
			if address in self.waits:
				taken = self.extra(("wait", address), [ir.Effect("frame_wait")], ir.Goto(target))
			block.end = ir.Branch(lift.op("ne", value, ir.const(0, value.bits), bits=1), taken, following)
			return
		if mnemonic in ("call", "calr"):
			if target is not None:
				call = ir.Call(target=self.redirects.get(address, target), return_address=following)
			else:
				where, _ = lifter.address(operands[-1])
				block.statements += lifter.statements
				choices = tuple(self.program.computed.get(address, ()))
				if address in self.slots:
					call = ir.Call(address=where, return_address=following, slot=self.slots[address])
				elif choices:
					call = ir.Call(address=pc_bits(where), choices=choices, return_address=following)
				else:
					# a call through a register to code no scenario reached (VBlankInt's VBlankCallback, which only
					# 0 is ever stored in): the runtime's, which stops the program (ngp_unknown_call)
					call = ir.Effect("unknown_call", (where, ir.const(address, 32)))
			if number is None or number == 8:
				block.statements.append(call)
				block.end = ir.Goto(following)
			else:
				taken = self.extra(("call", address), [call], ir.Goto(following))
				block.end = ir.Branch(lift.condition(number), taken, following)
			return
		if mnemonic == "swi" and address in self.system_calls:
			# the SWI pushes the SR; the BIOS's handler's own instructions up to its pushes of the way back (DI,
			# LDF 3, W times 4, the routine's address at 6C49) in their banks; the routine, called; then the RETI
			# it returns to, which puts the SR back, the flags with it
			saver = lift.Lifter(bank)
			saver.prefix = f"t{address:06X}_saved_"
			saved_sr = saver.temp(ir.Reg(lift.SR_REST, 16))
			saved_flags = [saver.temp(ir.Flag(name)) for name in lift.FLAGS]
			block.statements += saver.statements
			handler_bank = bank
			for number, inner in enumerate(self.system_call_code):
				inner_lifter = lift.Lifter(handler_bank)
				inner_lifter.prefix = f"t{address:06X}_{number}_"
				if not lift.lift_data(inner_lifter, inner):
					raise lift.Unsupported(f"{inner.address:06X}: {inner.text} (the BIOS's SWI 1 handler)")
				block.statements += sr_writes(inner_lifter.statements)
				if inner.mnemonic == "ldf":
					handler_bank = inner.operands[0].value & 3
			block.statements.append(ir.Call(target=self.system_calls[address], return_address=following))
			restorer = lift.Lifter(bank)
			restorer.prefix = f"t{address:06X}_back_"
			for name, value in zip(lift.FLAGS, saved_flags):
				restorer.flag(name, value)
			restorer.emit(ir.SetReg(lift.SR_REST, saved_sr))
			restorer.emit(ir.Effect("reti"))
			block.statements += restorer.statements
			block.end = ir.Goto(following)
			return
		if mnemonic == "swi":
			block.statements.append(ir.Effect("swi", (ir.const(operands[0].value, 8),
			                                          ir.const(following, 32))))
			block.end = ir.Goto(following)
			return
		if mnemonic == "ret" and number is not None and number != 8:
			taken = self.extra(("return", address), [], ir.Return())
			block.end = ir.Branch(lift.condition(number), taken, following)
			return
		if mnemonic == "ret":
			block.end = ir.Return()
			return
		if mnemonic == "reti":
			block.end = ir.InterruptReturn(ir.const(0, 32))
			return
		raise lift.Unsupported(f"{address:06X}: {instruction.text}")
