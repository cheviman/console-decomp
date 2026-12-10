# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        analysis.py
Description: the TLCS-900/H program split into functions, for the translator's function form and the decompiler
Version:     0.1.0
Created:     28-11-2026
Modified:    28-11-2026
Author:      Sebastian Toyos

The caller gives every instruction (a game's listing, the BIOS's code the program runs, the code it copies into
RAM) and the functions' entries it knows (the hand-over, the vectors' handlers, the system calls, the routines
with a name), and where the jumps and calls through a register went (ngpref --jumps). Every call's target is a
function too, as is every target of a jump through a register (a tail call). A function's body is the code
reachable from its entry without going through another function's entry (running into one is a tail call), as
tools/core/z80/analysis.py splits the Z80's; code that two functions both run into becomes a function of its
own, which both reach with a tail call, and code no function reaches (only through a jump nothing recorded) gets
an entry of its own, as tools/core/recompile.py does for the V60's. A successor that is not an instruction is
kept in 'missing' for the caller to report.

Program has: instructions ({address: dis.Instruction}), entries ({address: name or None}), bodies ({entry:
{address: instruction}}), names, callers ({entry: [the calls and jumps that reach it]}), orphans (the entries
given to code nothing reached), missing ({from: to}), successors().
"""
from . import disassembler as dis

MASK = 0xFFFFFF
SHARED_MINIMUM = 8    # instructions: shared code shorter than this stays in every function that runs it


class Program:
	"""The analysed TLCS-900/H program, split into functions."""

	def __init__(self, read_byte, instructions, entries, computed, names=None):
		self.computed = {address: list(dict.fromkeys(targets)) for address, targets in computed.items()}
		self.inlined = set()
		self.missing = {}
		image = bytearray(MASK + 1)
		for address, length in instructions.items():
			for offset in range(length):
				image[(address + offset) & MASK] = read_byte((address + offset) & MASK)
		self.mem = dis.FlatMemory(bytes(image), MASK)
		self.instructions = {}
		for address in sorted(instructions):
			instruction = dis.decode(self.mem, address)
			if instruction.flow == dis.FLOW_INVALID or instruction.length != instructions[address]:
				raise SystemExit(f"{address:06X}: decodes to {instruction.length} bytes ({instruction.flow}), "
				                 f"the caller's {instructions[address]}")
			self.instructions[address] = instruction

		self.entries = dict(entries)
		for address, instruction in self.instructions.items():
			for target in self.targets_of(instruction):
				self.entries.setdefault(target, None)
		self.entries = {address: name for address, name in self.entries.items() if address in self.instructions}

		self.bodies = {entry: self.walk(entry) for entry in sorted(self.entries)}
		self.orphans = []
		while True:
			covered = set().union(*self.bodies.values())
			starts = [address for address in sorted(self.instructions) if address not in covered]
			if not starts:
				break
			self.orphans.append(starts[0])
			self.entries[starts[0]] = None
			self.bodies[starts[0]] = self.walk(starts[0])
		self.split_shared_code()
		# functions still in a circle (the states of an object's routine, each falling into the next, every one a
		# target of the object loop's call): each runs the others' code as its own, so that none is a tail call
		self.inlined = set()
		cycles = self.tail_call_cycles()
		if cycles:
			self.inlined = {entry for component in cycles for entry in component}
			self.bodies = {entry: self.walk(entry) for entry in sorted(self.entries)}
		names = names or {}
		self.names = {entry: self.entries[entry] or names.get(entry) or f"sub_{entry:06X}" for entry in sorted(self.entries)}
		self.callers = {entry: [] for entry in self.entries}
		for entry, body in self.bodies.items():
			for address, instruction in body.items():
				reached = list(self.targets_of(instruction))
				reached += [successor for successor in self.successors(instruction)
				            if successor in self.entries and successor != entry]
				for target in dict.fromkeys(reached):
					if target in self.callers:
						self.callers[target].append(address)

	def targets_of(self, instruction):
		"""The functions an instruction calls or jumps to through a register: a call's fixed target, and the
		recorded targets of a call or a jump through a register."""
		if instruction.flow == dis.FLOW_CALL and instruction.target is not None:
			return [instruction.target & MASK]
		if instruction.flow in (dis.FLOW_CALL, dis.FLOW_JUMP) and instruction.target is None:
			return [target & MASK for target in self.computed.get(instruction.address, [])]
		return []

	def successors(self, instruction):
		"""Addresses execution can continue at inside the same function (a computed jump's targets are functions,
		reached with a tail call)."""
		flow = instruction.flow
		after = (instruction.address + instruction.length) & MASK
		following = []
		if flow in (dis.FLOW_NORMAL, dis.FLOW_CALL, dis.FLOW_BRANCH):
			following.append(after)
		if flow in (dis.FLOW_BRANCH, dis.FLOW_JUMP) and instruction.target is not None:
			following.append(instruction.target & MASK)
		return following

	def walk(self, entry):
		body = {}
		stack = [entry]
		while stack:
			address = stack.pop()
			if address in body or (address != entry and address in self.entries and address not in self.inlined):
				continue
			instruction = self.instructions.get(address)
			if instruction is None:
				continue
			body[address] = instruction
			for successor in self.successors(instruction):
				if successor not in self.instructions:
					self.missing[address] = successor
				else:
					stack.append(successor)
		return body

	def split_shared_code(self):
		"""Code two functions both run into (one jumps into the middle of the other, or both end in it) becomes
		a function of its own, which both reach with a tail call: it is written once, as tools/core/recompile.py
		splits the V60's. A shared ending shorter than SHARED_MINIMUM instructions stays copied; and where the
		shared code runs back into the code that led to it (a jump into the middle of a loop), the split would
		make the loop a circle of functions that never return (the decompiler's data flow never settles on
		them), so those functions keep their own copies."""
		original = set(self.entries)
		rejected = set()
		while True:
			owners = {}
			for entry, body in self.bodies.items():
				for address in body:
					owners.setdefault(address, set()).add(entry)
			starts = {successor for body in self.bodies.values() for address, instruction in body.items()
			          for successor in self.successors(instruction)
			          if successor in body and len(owners[successor]) > 1 and owners[successor] != owners[address]}
			starts -= rejected
			small = {start for start in starts if len(self.walk(start)) < SHARED_MINIMUM}
			rejected |= small
			starts -= small
			if not starts:
				return
			for start in starts:
				self.entries[start] = None
			self.bodies = {entry: self.walk(entry) for entry in sorted(self.entries)}
			looping = {entry for component in self.tail_call_cycles() for entry in component} - original
			if looping:
				rejected |= looping
				for entry in looping:
					del self.entries[entry]
				self.bodies = {entry: self.walk(entry) for entry in sorted(self.entries)}

	def tail_call_cycles(self):
		"""Groups of functions that run into each other in a circle without returning (Tarjan's)."""
		edges = {}
		for entry, body in self.bodies.items():
			for instruction in body.values():
				for successor in self.successors(instruction):
					if successor in self.entries and successor != entry:
						edges.setdefault(entry, set()).add(successor)
		index, low, on_stack, stack, found = {}, {}, set(), [], []
		counter = 0
		for root in sorted(self.entries):
			if root in index:
				continue
			work = [(root, iter(sorted(edges.get(root, ()))))]
			index[root] = low[root] = counter
			counter += 1
			stack.append(root)
			on_stack.add(root)
			while work:
				node, children = work[-1]
				advanced = False
				for child in children:
					if child not in index:
						index[child] = low[child] = counter
						counter += 1
						stack.append(child)
						on_stack.add(child)
						work.append((child, iter(sorted(edges.get(child, ())))))
						advanced = True
						break
					if child in on_stack:
						low[node] = min(low[node], index[child])
				if advanced:
					continue
				work.pop()
				if work:
					parent = work[-1][0]
					low[parent] = min(low[parent], low[node])
				if low[node] == index[node]:
					component = []
					while True:
						member = stack.pop()
						on_stack.discard(member)
						component.append(member)
						if member == node:
							break
					if len(component) > 1:
						found.append(component)
		return found

	def summary(self):
		"""The numbers: functions, instructions in their bodies (each once, and as written), orphans, missing."""
		covered = set().union(*self.bodies.values())
		written = sum(len(body) for body in self.bodies.values())
		return (f"functions: {len(self.entries)}, instructions: {len(covered)} of {len(self.instructions)} "
		        f"({written} written), orphan starts: {len(self.orphans)}, missing successors: {len(self.missing)}")
