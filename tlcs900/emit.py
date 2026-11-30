# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        emit.py
Description: writes a Neo Geo Pocket Color game's TLCS-900/H functions as C, through arcade-decomp's decompiler
             writer (decompiler/emit.py)
Version:     0.1.0
Created:     29-11-2026
Modified:    29-11-2026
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
interrupts are checked (the SR itself is a register of the C, sr_rest); an object's end; a call through a register no scenario
took; LDC's control registers.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "core"))
from decompiler import cprint  # noqa: E402
from decompiler import emit  # noqa: E402
from v60 import ir  # noqa: E402

from tlcs900 import emit_c  # noqa: E402

WORK_RAM = (0x004000, 0x007000)
ROM = ((0x200000, 0x400000), (0xFF0000, 0x1000000))
HARDWARE = [(0x000000, 0x000080, "TMP95C061"), (0x000080, 0x0000C0, "BOARD_IO"),
            (0x007000, 0x008000, "SOUND_RAM"), (0x008000, 0x00C000, "K2GE")]


def use_memory_map(names, arrays):
	"""Makes the console's memory the one decompiler/memory.py and decompiler/pointers.py work on: 'names'
	(disassemble.Names of symbols.txt) gives the structures, 'arrays' ({struct: (first, count)}) where they stand
	one after another."""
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
	pointers.CONTEXT_KINDS = {}
	pointers.OBJECT_REGISTERS = ()
	pointers.HANDLER_FIELD = None
	pointers.WORK_RAM = WORK_RAM
	pointers.ADDRESS_MASK = 0xFFFFFF
	pointers.POINTER_BITS = 32
	pointers.PAGE_LINKS = False
	pointers.ROM_DATA = ROM[0]
	pointers.ARRAYS = dict(arrays)
	pointers.INSTANCES = {}
	pointers.VARIABLE_BLOCKS = {}
	pointers.BASE_KINDS = {}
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
	pointers.ROM_FUNCTION = "data_at"
	pointers.CONSTANTS = True
	pointers.PAGED = False


class Names(emit.Names):
	def memory(self, load):
		found = super().memory(load)
		if found is not None:
			return found
		# a computed address, or the board's: over the console's bus
		return f"ngp_read{load.bits}({self.writer.exact(load.address)})", False


class Printer(emit.Printer):
	def __init__(self, writer):
		super().__init__(writer)
		self.names = Names(writer)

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
				return [self.assignment(target[0], statement, target[1])]
			if target is not None:
				raise emit.EmitError(f"{self.function.name}: writes the cartridge")
			return [f"ngp_write{statement.bits}({self.exact(statement.address)}, "
			        f"{self.stored(statement.value, statement.bits)});"]
		return super().statement(statement)

	def ending(self, end):
		if isinstance(end, ir.ComputedJump):
			# a jump through a register to code no scenario reached: the runtime's, which stops the program
			return [f"ngp_invalid_jump({self.exact(end.address)});", self.return_text()]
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


class Emitter(emit.Emitter):
	"""emit.Emitter with nothing of the V60 program's: no context registers; the game's structures
	(pointers.Layouts)."""

	def __init__(self, functions, signatures, names, memory_, always, layouts, context=()):
		super().__init__(functions, signatures, names, tuple(context), set(), memory_, always, lambda address: 0)
		self.layouts = layouts
		self.saved_locals = True
		self.reroll = True
		self.flow = None

	def restores_current(self, entry):
		return None, None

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
