# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        emit.py
Description: writes a Neo Geo Pocket Color game's TLCS-900/H functions as C, through arcade-decomp's decompiler
             writer (decompiler/emit.py)
Version:     0.2.0
Created:     29-11-2026
Modified:    10-12-2026
Author:      Sebastian Toyos

The decompiler's FunctionWriter does the work; this gives it the console's memory and the TLCS-900/H's effects, as
arcade-decomp's z80/emit.py does for the Z80. MEMORY is the console's for decompiler/memory.py and
decompiler/pointers.py: the work RAM (004000-006FFF) holds the variables and the structures symbols.txt names,
read and written as lvalues over those bytes (RAM8 and the like, ngp/game.h); the cartridge (200000-3FFFFF) and
the BIOS (FF0000-FFFFFF) the data, which the game loads from its assets (ngp/data_assets.h): a table symbols.txt
names is read by its name, from the copy the runtime makes of its piece (the registry in table.c), and an address
the program works out or keeps is read through the index of the pieces (DATA8 and the like, data_at), never a dump;
the TMP95C061's own registers (000000-00007F), the board's
I/O (000080-0000BF), the Z80's RAM (007000-007FFF) and the K2GE (008000-00BFFF) are the board's, reached through its
bus (ngp_read8 and ngp_write8: their reads and writes do things) by the names symbols.txt gives them. A computed
address no structure explains goes over the bus too. The effects print as calls of the runtime (ngp/game.h): a
frame wait and HALT, where the time passes and the interrupts come; SWI; EI and a POP SR, after which the
interrupts are checked (the SR itself is a register of the C, sr_rest); an object's end; the program's restart; a call through a register no scenario
took; LDC's control registers.
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "core"))
from decompiler import cprint  # noqa: E402
from decompiler import emit  # noqa: E402
from decompiler import memory  # noqa: E402
from decompiler import pointers  # noqa: E402
from v60 import ir  # noqa: E402

from tlcs900 import emit_c  # noqa: E402

MADE_UP = re.compile(r"(?:byte|word|dword|unk|off)_[0-9A-Fa-f]+")    # (IDA's names for a place with none)
WORK_RAM = (0x004000, 0x007000)
ROM = ((0x200000, 0x400000), (0xFF0000, 0x1000000))
BIOS_CODE = (0xFF0000, 0x1000000)    # the BIOS's ROM: its code and its records
# the entries a restart's tail call goes to (function.Builder's restarts): Effect("restart") before it is the C's
# ngp_restart(), which never comes back, so the tail call writes nothing. The game sets it (the BIOS's hand-over)
RESTART_ENTRIES = frozenset()
# the console's registers a game's symbols.txt may not name, by their names in ngp/runtime/src/bios.c (what the boot
# writes) but where it says another source. The ports' own are Port1 and the like: P1 or PA would be a macro too
# short to be safe. One with no source has no row, and keeps the name made of its address
REGISTERS = {
	0x01: "Port1", 0x04: "P1CR", 0x06: "Port2", 0x09: "P2FC", 0x0D: "Port5", 0x10: "P5CR", 0x11: "P5FC",
	0x13: "Port7", 0x15: "P6FC", 0x16: "P7CR", 0x17: "P7FC", 0x18: "Port8", 0x1A: "P8CR", 0x1B: "P8FC",
	0x1E: "PortA", 0x1F: "PortB", 0x2C: "PACR", 0x2D: "PAFC", 0x2E: "PBCR", 0x2F: "PBFC",
	0x38: "T4MOD", 0x3C: "MSAR0", 0x3D: "MAMR0", 0x3E: "MSAR1", 0x3F: "MAMR1", 0x48: "T5MOD",
	0x50: "SC0BUF",                                     # tmp95c061.c's sc0buf_w
	0x51: "SC0CR", 0x52: "SC0MOD", 0x53: "BR0CR",
	0x5C: "MSAR2", 0x5D: "MAMR2", 0x5E: "MSAR3", 0x5F: "MAMR3",
	0x60: "ADREG0",                                     # tmp95c061.c's adreg_r, the first of its four
	0x68: "B0CS", 0x69: "B1CS", 0x6A: "B2CS", 0x6B: "B3CS", 0x6C: "BEXCS", 0x6D: "ADMOD",
	0x77: "INTES0", 0x7B: "IIMC",
	0x80: "ClockGearReg",                               # what the BIOS's CLOCKGEARSET call writes
	0x91: "RTC_Year", 0x92: "RTC_Month", 0x93: "RTC_Day", 0x94: "RTC_Hour", 0x95: "RTC_Minute",
	0x96: "RTC_Second",                                 # MAME's ngp.cpp
	0xB3: "PowerNMICtrl",                               # bit 2 lets the power button raise the NMI (ngp.cpp)
	0xB6: "PowerDownCtrl",                              # 50 as the system powers down, 5 as it starts (ngp.cpp)
	# the K2GE's, by the names in MAME's k1ge.cpp (SPPLT02: VDPSprPal0_2), in the form of Valley Bell's VDP names
	0x8102: "VDPSprPal0_2", 0x8103: "VDPSprPal0_3", 0x8105: "VDPSprPal1_1", 0x8106: "VDPSprPal1_2",
	0x8107: "VDPSprPal1_3", 0x810A: "VDPScr1Pal0_2", 0x810B: "VDPScr1Pal0_3", 0x8112: "VDPScr2Pal0_2",
	0x8113: "VDPScr2Pal0_3", 0x8400: "VDPLEDCtrl", 0x8402: "VDPLEDFreg", 0x87E0: "VDPReset", 0x87E2: "VDPMode",
	0x87F0: "VDPModeLock",                              # 87E2's write is lost while it is not AA (k1ge.cpp)
}
HARDWARE = [(0x000000, 0x000080, "TMP95C061"), (0x000080, 0x0000C0, "BOARD_IO"),
            (0x007000, 0x008000, "SOUND_RAM"), (0x008000, 0x00C000, "K2GE")]


def use_objects(struct, register, handler, starts, spawners):
	"""Makes 'struct' the structure of the game's objects, after use_memory_map(): 'register' points at the one
	running in the functions 'starts' (the objects' routines) and, where its callers have one there, in the
	others; its routine is its field at 'handler'; 'spawners' ({function: (the register it
	takes the new object's routine in, the one it hands the object back in)}) make objects. The interrupts'
	handlers put 'register' back, and so does a function that keeps it (pointers.keeps)."""
	from decompiler import pointers
	pointers.OBJECT = struct
	pointers.CONTEXT_KINDS = {register: (struct, 0)}
	pointers.CONTEXT_STARTS = set(starts)
	pointers.KEPT_REGISTERS = (register,)
	pointers.OWN_REGISTERS = (register,)
	pointers.HANDLER_FIELD = (struct, handler)
	pointers.SPAWNERS = dict(spawners)
	pointers.NO_CALLER_OBJECTS = (BIOS_CODE,)    # (the BIOS's records are its own: what the game hands it is no object)
	emit.OWN_OBJECT = (register,)


def use_memory_map(names, arrays, records=None):
	"""Makes the console's memory the one decompiler/memory.py and decompiler/pointers.py work on: 'names'
	(disassemble.Names of symbols.txt) gives the structures, 'arrays' ({struct: (first, count)}) where they stand
	one after another, 'records' ({address: struct}) where one stands alone. All the work RAM is in page 0, with
	the hardware's registers: the low half of an address is a record's only where symbols.txt says it links one
	(pointers.TYPED_LINKS)."""
	from decompiler import memory
	from decompiler import pointers
	emit.REGIONS = []                  # (the System 32 board's memories: the console's are HARDWARE)
	emit.BOARD_MEMORIES = set()
	memory.WORK_RAM = WORK_RAM
	memory.ROM_AREAS = ROM
	memory.ADDRESS_MASK = 0xFFFFFF
	memory.ADDRESS_DIGITS = 6
	memory.RAM_MACRO, memory.ROM_MACRO = "RAM", "DATA"
	memory.RAM_FUNCTION, memory.ROM_FUNCTION = "ram_at", "data_at"
	memory.LOADED_TABLES = True
	memory.PAGED = False
	memory.PLAYER_FIELDS = None
	memory.CANONICAL = lambda address: address
	memory.ROM_NAMES_FROM = 0x200000
	memory.VARIABLES = None
	memory.HARDWARE = list(HARDWARE)
	memory.PLAIN_HARDWARE = ()
	memory.BUS_ONLY = [(start, end) for start, end, _ in HARDWARE]
	memory.BYTE_INDEXES = True
	memory.NAMED_BASES = {}
	memory.STATE, memory.STATE_BLOCKS = None, ()
	memory.NOTES = {
		"variables": ["/* the game's variables in the work RAM (004000-006FFF), by symbols.txt's names */"],
		"scoped": ["/* the work RAM's bytes some functions give their own names */"],
		"tables": ["/* the cartridge's and the BIOS's data the program reads by name */"],
		"hardware": ["/* the console's registers: the TMP95C061's own, the board's I/O, the Z80's RAM, the K2GE */"],
	}
	pointers.STRUCTS = dict(names.structs)
	pointers.PLAYERS = (0, 0, 0)
	pointers.VARIABLES = None
	pointers.OBJECT = "object"
	pointers.CONTEXT_KINDS = {}
	pointers.CONTEXT_STARTS = None
	pointers.KEPT_REGISTERS = ()
	pointers.SPAWNERS = {}
	pointers.NO_CALLER_OBJECTS = ()
	pointers.OBJECT_REGISTERS = ()
	pointers.HANDLER_FIELD = None
	pointers.WORK_RAM = WORK_RAM
	pointers.ADDRESS_MASK = 0xFFFFFF
	pointers.POINTER_BITS = 32
	pointers.PAGE_LINKS = True
	pointers.TYPED_LINKS = True
	pointers.ROM_DATA = ROM[0]
	pointers.ARRAYS = dict(arrays)
	pointers.INSTANCES = {}
	pointers.VARIABLE_BLOCKS = {}
	pointers.BASE_KINDS = {address: (struct, 0) for address, struct in (records or {}).items()}
	pointers.PAGE_LINK_KINDS = {}
	pointers.NESTED = {}
	pointers.BELOW = {}
	pointers.OWN_REGISTERS = ()
	pointers.STRUCT_FUNCTION = "ram_at"
	pointers.ROM_STRUCTS = set(names.rom_structs)
	pointers.RUNS = set(names.rom_structs)
	pointers.ELEMENTS = dict(names.arrays)
	pointers.UNALIGNED = set(names.unaligned or ())
	pointers.RECORD_TABLES = dict(names.record_tables)
	pointers.FIELD_ARRAYS = {key: (int(names.fields[key][1][1:]), count) for key, count in names.field_arrays.items()}
	pointers.SCOPED_ARRAYS = {(struct, family, offset): (int(names.scoped[(struct, family)][offset][1][1:]), count)
	                          for (struct, family, offset), count in names.scoped_arrays.items()}
	pointers.ROM_FUNCTION = "data_at"
	pointers.CONSTANTS = True
	pointers.PAGED = False


def name_registers(named, names, accesses):
	"""Gives the hardware's places the code reaches ('named', a memory.Memory made from 'accesses') their names where
	what they have is made of their address (its own, or one like IDA's byte_50): the game's ('names', {address:
	name}), else the console's (REGISTERS). Below 100h each byte reached gets a place, also one inside a register
	the code reaches as a word more than as a byte (93h, in 92h): only bus_address prints those, never a plain
	number. Above, only what is named already changes its name, so no number becomes a register. Returns the
	addresses left with a name made of them."""
	for address, _ in accesses:
		value = address.value if isinstance(address, ir.Const) else 0x100
		if value < 0x100 and value not in named.hardware:
			item = memory.Item(value, f"{memory.hardware_area(value)}_{value:06X}", 8)
			item.unnamed = True
			named.hardware[value] = item
	# (a byte inside a register the code reaches as a word, which got no place of its own: 8035h, inside 8034h)
	for address, _ in accesses:
		if isinstance(address, ir.Const) and address.value not in named.hardware and address.value in names \
				and memory.hardware_area(address.value) is not None:
			named.hardware[address.value] = memory.Item(address.value, names[address.value], 8)
	left = []
	for address, item in sorted(named.hardware.items()):
		if not item.unnamed and not MADE_UP.fullmatch(item.name):
			continue
		name = names.get(address) or REGISTERS.get(address)
		if name is None:
			left.append(address)
		else:
			item.name, item.unnamed = name, False
	return left


class Names(emit.Names):
	def memory(self, load):
		found = super().memory(load)
		if found is not None:
			return found
		# a computed address, or the board's: over the console's bus
		return f"ngp_read{load.bits}({self.writer.bus_address(load.address)})", False


class Printer(emit.Printer):
	def __init__(self, writer):
		super().__init__(writer)
		self.names = Names(writer)

	def emit(self, node):
		if isinstance(node, ir.Const) and node.bits == 32 and node.value >= 0x100 \
				and memory.hardware_area(node.value) is not None \
				and node.value not in self.writer.hardware_addresses():
			# (a number that happens to be a register's address: Boss4_Shot's 8000h and 8020h, before its 40h)
			return cprint.Value(cprint.literal(node.value, 32), cprint.PRIMARY, True, "u32")
		return super().emit(node)

	def helper(self, name, args, bits):
		"""The core's helpers (ngp/tlcs900_lifted.h): MAME's own functions, and LDC's control registers."""
		if name.startswith("ldc_read"):
			return cprint.Value(f"ngp_control_read{bits}(0x{args[0].value:02X}u)", cprint.PRIMARY, True, "uint32_t")
		values = ", ".join(self.any(arg).text for arg in args)
		return cprint.Value(f"tl_lifted_{name}({values})", cprint.PRIMARY, True, "uint32_t")


class Writer(emit.FunctionWriter):
	def __init__(self, *args, **kwargs):
		super().__init__(*args, **kwargs)
		self.printer = Printer(self)

	def statement(self, statement):
		if isinstance(statement, ir.Store):
			target = self.memory(statement.address, statement.bits, id(statement))
			if target is not None and target[2]:
				# (a constant stored over several whole fields or variables of the plain work RAM: each one's part
				# of it, the first one's first, as the bus takes them, noted in emitter.split_stores; any other
				# store stays the original's one, AS16(x) = y where no name has its width)
				if (target[0].startswith(("AS", "AT")) or self.family_splits(statement)) \
						and self.stores_constant(statement) and self.plain_ram(statement):
					split = self.split_store(statement)
					if split is not None:
						key = (self.function.entry, getattr(statement, "origin", None) or 0, repr(statement.address))
						self.emitter.split_stores[key] = (statement.bits, len(split))
						return split
				return [self.assignment(target[0], statement, target[1])]
			if target is not None:
				raise emit.EmitError(f"{self.function.name}: writes the cartridge")
			return [f"ngp_write{statement.bits}({self.bus_address(statement.address)}, "
			        f"{self.stored(statement.value, statement.bits)});"]
		return super().statement(statement)

	def hardware_addresses(self):
		"""The constants the function uses as addresses: the ones an access is at or works its address out from,
		the ones it sets a register to that it reaches memory through (itself, or a temporary that takes it: LD
		(XIX+),A), and the ones it sets a register to for a call of a function that only uses it as an address
		(Emitter.address_params), in the same block with no other call in between. Any other constant is a number,
		also where it is a register's address."""
		if not hasattr(self, "_hardware_addresses"):
			found, pointing, assigned, temps, held = set(), set(), [], set(), []
			for block in self.function.blocks.values():
				set_to = {}
				for statement in block.statements + [block.end]:
					if isinstance(statement, (ir.Call, ir.TailCall)):
						if statement.target is not None:
							passed = self.emitter.address_params(statement.target & 0xFFFFFF)
							found |= {value for index, value in set_to.items() if index in passed}
						set_to = {}
					elif isinstance(statement, ir.Effect):
						set_to = {}
					elif isinstance(statement, ir.SetReg):
						set_to.pop(statement.index, None)
						if isinstance(statement.value, ir.Const):
							set_to[statement.index] = statement.value.value
					elif isinstance(statement, ir.SetTemp) and isinstance(statement.value, ir.Reg):
						held.append((statement.temp.name, statement.value.index))
					addresses = [statement.address] if isinstance(statement, ir.Store) else []
					for expression in ir.statement_expressions(statement):
						addresses += [node.address for node in ir.walk(expression) if isinstance(node, ir.Load)]
					for address in addresses:
						for node in ir.walk(address):
							if isinstance(node, ir.Const):
								found.add(node.value)
							elif isinstance(node, ir.Reg):
								pointing.add(node.index)
							elif isinstance(node, ir.Temp):
								temps.add(node.name)
					if isinstance(statement, ir.SetReg) and isinstance(statement.value, ir.Const):
						assigned.append((statement.index, statement.value.value))
			pointing |= {index for name, index in held if name in temps}
			self._hardware_addresses = found | {value for index, value in assigned if index in pointing}
		return self._hardware_addresses

	def bus_address(self, address):
		"""C for the address of an access over the bus: the register's name where it is one below 100h (where
		address_text leaves a constant as a number), the address as any other."""
		item = self.emitter.memory.hardware.get(address.value) \
			if isinstance(address, ir.Const) and address.value < 0x100 else None
		return item.name if item is not None else self.exact(address)

	def composed_read(self, address, bits, key):
		"""None: a read of several fields or variables at once stays the original's one (AS16(x), which the
		noise meter counts), not their values shifted together."""
		return None

	def all_zero(self, node):
		"""None: likewise, for a test of several of them against 0."""
		return None

	@staticmethod
	def stores_constant(statement):
		value = statement.value
		while isinstance(value, ir.Op) and value.name in ("trunc", "fits") and value.bits == statement.bits:
			value = value.args[0]
		return isinstance(value, ir.Const)

	def plain_ram(self, statement):
		"""True for a store that is all in the work RAM's plain bytes, where an access does nothing else: at an
		address that is a constant, or through a pointer to a record of the work RAM (which the C reaches
		through ram_at, never the bus). False where the address is worked out any other way."""
		field = self.fields.get(id(statement))
		if field is not None and field[0] in pointers.STRUCTS:
			return field[0] not in pointers.ROM_STRUCTS and field[0] not in pointers.BOARD_STRUCTS
		if field is not None and field[0] != "global":
			return False
		start = memory.constant_address(field[1] if field is not None else statement.address)
		return start is not None and WORK_RAM[0] <= start and start + statement.bits // 8 <= WORK_RAM[1]

	def whole_bits(self, address, bits, key, constant, fill):
		"""The core's: a change or a test of some bits with another width than the original's, on the whole
		variable that holds them (a byte's OR as word |= 0x8000u), as the same bits of the plain RAM. Each is
		noted in emitter.whole_bits, for the C's text cannot tell it from the program's own."""
		found = super().whole_bits(address, bits, key, constant, fill)
		if found is not None:
			place = repr(address)
			constant &= ir.MASKS[bits]
			for site in self.bit_sites().get((place, bits, constant), [(0, 0)]):
				self.emitter.whole_bits[(self.function.entry, site, place, constant)] = (bits, found[2])
		return found

	def bit_sites(self):
		"""{(the address, the bits, the constant): [(the instruction, a number where that is not known)]} of the
		changes (AND, OR, XOR) and the tests against 0 of memory with a constant that whole_bits() may write. The
		code the writer copies has the same operation, so it adds none."""
		if not hasattr(self, "_bit_sites"):
			self._bit_sites = {}
			for block in self.function.blocks.values():
				for statement in block.statements + [block.end]:
					found = set()
					if isinstance(statement, ir.Store):
						value = statement.value
						while isinstance(value, ir.Op) and value.name in ("trunc", "fits") and value.bits == statement.bits:
							value = value.args[0]
						if isinstance(value, ir.Op) and value.name in ("and", "or", "xor"):
							for load, other in (value.args, tuple(reversed(value.args))):
								if isinstance(load, ir.Load) and isinstance(other, ir.Const) \
										and load.address == statement.address and load.bits == statement.bits:
									found.add((repr(load.address), load.bits, other.value & ir.MASKS[load.bits]))
					for expression in ir.statement_expressions(statement):
						for node in ir.walk(expression):
							if not (isinstance(node, ir.Op) and node.name in ("eq", "ne")
							        and node.args[1] == ir.Const(0, node.args[1].bits)):
								continue
							test = node.args[0]
							if not (isinstance(test, ir.Op) and test.name == "and"):
								continue
							for load, other in (test.args, tuple(reversed(test.args))):
								while isinstance(load, ir.Op) and load.name in ("zext", "fits", "trunc"):
									load = load.args[0]
								if isinstance(load, ir.Load) and isinstance(other, ir.Const):
									found.add((repr(load.address), load.bits, other.value & ir.MASKS[load.bits]))
					origin = getattr(statement, "origin", None) or 0
					for key in found:
						sites = self._bit_sites.setdefault(key, [])
						if not origin:
							sites.append((0, len(sites)))
						elif (origin, 0) not in sites:
							sites.append((origin, 0))
		return self._bit_sites

	def ending(self, end):
		if isinstance(end, ir.ComputedJump):
			# a jump through a register to code no scenario reached: the runtime's, which stops the program
			return [f"ngp_invalid_jump({self.exact(end.address)});", self.return_text()]
		if isinstance(end, ir.TailCall) and end.target in RESTART_ENTRIES:
			return []
		return super().ending(end)

	def rom_address_name(self, node):
		"""The core's, in parentheses where it is a sum (address_text's places inside a label's data): the core takes
		it for one name, and casts it as one, "(int32_t)NAME"."""
		name = super().rom_address_name(node)
		return f"({name})" if name is not None and " + " in name else name

	def effect(self, statement):
		name = statement.name
		args = statement.args
		if name == "frame_wait":
			return ["ngp_frame_wait();"]
		if name == "halt":
			return ["ngp_halt();"]
		if name == "swi":
			return [f"ngp_swi({args[0].value}, 0x{args[1].value:06X}u);"]
		if name == "ei":
			return [f"ngp_ei({args[0].value});"]
		if name == "sr_written":
			return ["ngp_sr_written();"]
		if name == "interrupt_check":
			return ["ngp_check();"]
		if name == "reti":
			return ["ngp_reti();"]
		if name == "object_end":
			return ["ngp_object_end();"]
		if name == "restart":
			return ["ngp_restart();"]
		if name == "power_off":
			return ["ngp_power_off();"]
		if name == "code_copied":
			return [f"ngp_code_copied({self.exact(args[0])}, {self.exact(args[1])});"]
		if name == "invalid_jump":
			return [f"ngp_invalid_jump({self.exact(args[0])});"]
		if name == "unknown_call":
			return [f"ngp_unknown_call({self.exact(args[0])}, 0x{args[1].value:06X}u);"]
		if name.startswith("ldc_write"):
			bits = int(name[9:])
			return [f"ngp_control_write{bits}(0x{args[0].value:02X}u, {self.exact(args[1])});"]
		raise emit.EmitError(f"{self.function.name}: effect {name}")


def only_address(statements, index):
	"""True where 'statements' (a function's, with no call) use the register 'index' only as address_params says."""
	taken = {statement.temp.name for statement in statements
	         if isinstance(statement, ir.SetTemp) and statement.value == ir.Reg(index, 32)}
	if any(isinstance(statement, ir.SetTemp) and statement.temp.name in taken and statement.value != ir.Reg(index, 32)
	       for statement in statements):
		return False    # (a temporary that holds something else too)
	names = {("r", index)} | {("t", name) for name in taken}
	reached = False
	for statement in statements:
		if isinstance(statement, ir.SetReg) and statement.index == index:
			if not moved_register(statement.value, index):
				return False    # (another value there: what follows may be about that one)
			continue
		if isinstance(statement, ir.SetTemp) and statement.temp.name in taken:
			continue
		addresses = [statement.address] if isinstance(statement, ir.Store) else []
		for expression in ir.statement_expressions(statement):
			if not (isinstance(statement, ir.Store) and expression is statement.address) \
					and used_as_number(expression, names):
				return False
			addresses += [node.address for node in ir.walk(expression) if isinstance(node, ir.Load)]
		for address in addresses:
			base = address
			while isinstance(base, ir.Op) and base.name in ("add", "sub") and isinstance(base.args[1], ir.Const):
				base = base.args[0]
			if base == ir.Reg(index, 32) or isinstance(base, ir.Temp) and base.name in taken:
				reached = True
			elif used_as_number(address, names):
				return False    # (an index, or worked out some other way)
	return reached


def moved_register(node, index):
	"""True for the register 'index', or it plus or minus constants (also in its low half alone: INC 1,IX)."""
	if isinstance(node, ir.Reg):
		return node.index == index
	if not isinstance(node, ir.Op):
		return False
	if node.name in ("add", "sub"):
		return isinstance(node.args[1], ir.Const) and moved_register(node.args[0], index)
	if node.name in ("zext", "fits", "trunc"):
		return min(node.bits, node.args[0].bits) == 16 and moved_register(node.args[0], index)
	if node.name == "or":
		kept, low = node.args
		return isinstance(kept, ir.Op) and kept.name == "and" and kept.args[1] == ir.Const(0xFFFF0000, 32) \
			and moved_register(kept.args[0], index) and isinstance(low, ir.Op) and low.name in ("zext", "fits") \
			and low.args[0].bits == 16 and moved_register(low, index)
	return False


def used_as_number(node, names):
	"""True where the expression uses one of 'names' (("r", index), ("t", name)) other than in an access's address."""
	if isinstance(node, ir.Load):
		return False    # (its address is checked apart)
	if isinstance(node, ir.Reg):
		return ("r", node.index) in names
	if isinstance(node, ir.Temp):
		return ("t", node.name) in names
	return isinstance(node, ir.Op) and any(used_as_number(arg, names) for arg in node.args)


class Emitter(emit.Emitter):
	"""emit.Emitter with nothing of the V60 program's: no context registers; the game's structures
	(pointers.Layouts)."""

	def __init__(self, functions, signatures, names, memory_, always, layouts, context=()):
		super().__init__(functions, signatures, names, tuple(context), set(), memory_, always, lambda address: 0)
		self.layouts = layouts
		self.saved_locals = True
		self.reroll = True
		self.flow = None
		self.split_stores = {}    # (entry, the instruction, the address) -> (bits, how many stores the C has for it)
		self._address_params = {}
		self.whole_bits = {}      # (entry, the instruction, the address, the constant) -> (its bits, the C's)

	def restores_current(self, entry):
		return None, None

	def address_params(self, entry):
		"""The registers a function takes and uses only as addresses: at least one access at the register, alone or
		plus constants; no other use of it, but to move it by constants or to take it in a temporary used the same
		way; and no call it could go on to. So what a caller sets one to is an address."""
		if entry not in self._address_params:
			self._address_params[entry] = frozenset()    # (a function that calls itself: not known)
			function, signature = self.functions.get(entry), self.signatures.get(entry)
			if function is not None and signature is not None:
				statements = [statement for block in function.blocks.values()
				              for statement in block.statements + [block.end]]
				if not any(isinstance(statement, (ir.Call, ir.TailCall, ir.ComputedJump)) for statement in statements):
					self._address_params[entry] = frozenset(
						value[1] for value in signature.params if value[0] == "r" and only_address(statements, value[1]))
		return self._address_params[entry]

	def address_text(self, value):
		"""A constant as an address's name; below 100h a number (the TMP95C061's registers and the board's I/O
		share their addresses with every small offset and count: their accesses are named as accesses)."""
		if (value & 0xFFFFFF) < 0x100:
			return None
		# (one read inside a label's data, memory.py's within: the label's address and the bytes into it)
		place = self.memory.place_within(value)
		if place is not None:
			return f"{place[0].name}_ADDRESS + 0x{place[1]:X}u", cprint.ADD
		return super().address_text(value)


# (the per-instruction C of the lift, for the function form's checks: tlcs900/emit_c.py)
LIFTED = emit_c
