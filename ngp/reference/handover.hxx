/**
 *    Name:        handover.hxx
 *    Description: ngpref's --handover: what the program takes from what the BIOS left at the hand-over, and
 *                 --handover-state: the memories the BIOS left there
 *    Version:     0.1.0
 *    Created:     27-11-2026
 *    Modified:    27-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    Records, from the hand-over (the first instruction at the cartridge's entry) to the end of the run, the
 *    bytes the program read before writing them, the entries into the BIOS and their causes, and what the
 *    BIOS changed in the console's memories from power on to the hand-over: what a boot in place of the
 *    BIOS's must leave for the program, and which of the BIOS's routines the program goes on using.
 *
 *    --handover-state needs nothing recorded: it writes its file at the hand-over itself, with either timing.
 */

bool g_handover_record = false;

// --handover-state: the console's memories at the hand-over, for a program that starts there with no BIOS (a game's
// SDL build) to start from what the BIOS left and have this run's state hashes: the work RAM (004000-006FFF), the
// Z80's RAM (007000-007FFF), the I/O (000080-0000BF), the K2GE's 16 KB (008000-00BFFF), then the flash's writes so
// far (8 bytes, the lowest first): 32840 bytes, which are from the BIOS, as --dump's are
std::string g_handover_state_path;
bool g_handover_state_done = false;

namespace
{

constexpr uint32_t kCartridgeBase = 0x200000;
constexpr uint32_t kBiosBase = 0xFF0000;
constexpr uint32_t kBiosEnd = 0x1000000;
constexpr uint32_t kInternalBase = 0x000000;
constexpr uint32_t kInternalEnd = 0x00C000;

// The console's memories at power on and at the hand-over
uint8_t g_power_io[0x40] = {};
uint8_t g_power_main_ram[0x3000] = {};
uint8_t g_power_sound_ram[0x1000] = {};
uint8_t g_power_k2ge[0x4000] = {};
uint8_t g_power_save[NGP_SAVE_SIZE] = {};
uint8_t g_handover_io[0x40] = {};
uint8_t g_handover_main_ram[0x3000] = {};
uint8_t g_handover_sound_ram[0x1000] = {};
uint8_t g_handover_k2ge[0x4000] = {};
uint8_t g_handover_save[NGP_SAVE_SIZE] = {};

bool g_handover_done = false;
uint64_t g_handover_frame = 0;
uint32_t g_handover_pc = 0;
uint32_t g_handover_entry = 0;

// The registers at the hand-over, in the order of the spec
uint32_t g_handover_registers[39] = {};

// The addresses the program has written since the hand-over (a bit each of the 24-bit space)
std::vector<uint8_t> g_written;

// The addresses the BIOS wrote from power on to the hand-over (a bit each), and for the registers (000000-0000FF,
// then 008000-0087FF, the K2GE's) the last byte it wrote to each and how many times
std::vector<uint8_t> g_bios_written;
constexpr uint32_t kRegisterSlots = 0x100 + 0x800;
uint8_t g_bios_last[kRegisterSlots] = {};
uint32_t g_bios_count[kRegisterSlots] = {};

// A register's slot in g_bios_last and g_bios_count, or -1 for an address that is not a register's
int register_slot(uint32_t address)
{
	if (address < 0x100)
		return int(address);
	if (address >= 0x8000 && address < 0x8800)
		return int(0x100 + address - 0x8000);
	return -1;
}

uint32_t register_address(uint32_t slot)
{
	return slot < 0x100 ? slot : 0x8000 + slot - 0x100;
}

// A byte the program read before writing it
struct handover_byte
{
	uint32_t address;
	bool fetch;
	bool set;                         // the BIOS wrote it from power on to the hand-over
	uint8_t power_on;
	uint8_t hand_over;
	uint8_t read;
	uint32_t pc;
	uint64_t frame;
	bool has_power_on;
	bool has_hand_over;
};
std::vector<handover_byte> g_handover_bytes;
std::vector<uint8_t> g_byte_recorded;

// An entry into the BIOS
struct handover_entry
{
	uint32_t entry;
	uint32_t from;
	std::string cause;
	uint64_t count;
};
std::unordered_map<uint64_t, size_t> g_entry_index;
std::vector<handover_entry> g_handover_entries;

uint32_t g_previous_pc = 0;
bool g_interrupt_pending = false;
bool g_first_instruction = true;
uint32_t g_handover_interrupt_vector = 0xFF;

void copy_memories(uint8_t *io, uint8_t *main_ram, uint8_t *sound_ram, uint8_t *k2ge, uint8_t *save)
{
	std::memcpy(io, ngp_board.io, sizeof(ngp_board.io));
	std::memcpy(main_ram, ngp_board.main_ram, sizeof(ngp_board.main_ram));
	std::memcpy(sound_ram, ngp_board.sound_ram, sizeof(ngp_board.sound_ram));
	std::memcpy(k2ge, nv_memory(), 0x4000);
	std::memcpy(save, ngp_board.save, NGP_SAVE_SIZE);
}

void copy_memories_to_power()
{
	copy_memories(g_power_io, g_power_main_ram, g_power_sound_ram, g_power_k2ge, g_power_save);
}

void copy_memories_to_handover()
{
	copy_memories(g_handover_io, g_handover_main_ram, g_handover_sound_ram, g_handover_k2ge, g_handover_save);
}

uint8_t power_on_byte(uint32_t address)
{
	const uint32_t save_start = kCartridgeBase + ngp_board.save_base;
	if (address >= save_start && address < save_start + NGP_SAVE_SIZE)
		return g_power_save[address - save_start];
	if (address < 0x80)
		return 0;
	if (address < 0xC0)
		return g_power_io[address - 0x80];
	if (address < 0x4000)
		return 0;
	if (address < 0x7000)
		return g_power_main_ram[address - 0x4000];
	if (address < 0x8000)
		return g_power_sound_ram[address - 0x7000];
	if (address < 0xC000)
		return g_power_k2ge[address - 0x8000];
	if (address < kBiosBase)
		return 0;
	if (address >= kBiosEnd)
		return 0;
	if (ngp_board.bios)
		return ngp_board.bios[address - kBiosBase];
	return 0;
}

uint8_t hand_over_byte(uint32_t address)
{
	const uint32_t save_start = kCartridgeBase + ngp_board.save_base;
	if (address >= save_start && address < save_start + NGP_SAVE_SIZE)
		return g_handover_save[address - save_start];
	if (address < 0x80)
		return 0;
	if (address < 0xC0)
		return g_handover_io[address - 0x80];
	if (address < 0x4000)
		return 0;
	if (address < 0x7000)
		return g_handover_main_ram[address - 0x4000];
	if (address < 0x8000)
		return g_handover_sound_ram[address - 0x7000];
	if (address < 0xC000)
		return g_handover_k2ge[address - 0x8000];
	if (address < kBiosBase)
		return 0;
	if (address >= kBiosEnd)
		return 0;
	if (ngp_board.bios)
		return ngp_board.bios[address - kBiosBase];
	return 0;
}

bool has_power_on(uint32_t address)
{
	const uint32_t save_start = kCartridgeBase + ngp_board.save_base;
	if (address >= save_start && address < save_start + NGP_SAVE_SIZE)
		return true;
	if (address < 0x80)
		return false;
	if (address < 0xC0)
		return true;
	if (address < 0x4000)
		return false;
	if (address < 0x7000)
		return true;
	if (address < 0x8000)
		return true;
	if (address < 0xC000)
		return true;
	if (address < kBiosBase)
		return false;
	if (address >= kBiosEnd)
		return false;
	return ngp_board.bios != nullptr;
}

bool has_hand_over(uint32_t address)
{
	const uint32_t save_start = kCartridgeBase + ngp_board.save_base;
	if (address >= save_start && address < save_start + NGP_SAVE_SIZE)
		return true;
	if (address < 0x80)
		return false;
	if (address < 0xC0)
		return true;
	if (address < 0x4000)
		return false;
	if (address < 0x7000)
		return true;
	if (address < 0x8000)
		return true;
	if (address < 0xC000)
		return true;
	if (address < kBiosBase)
		return false;
	if (address >= kBiosEnd)
		return false;
	return ngp_board.bios != nullptr;
}

bool save_area_changed(uint32_t address)
{
	const uint32_t save_address = address - (kCartridgeBase + ngp_board.save_base);
	if (save_address >= NGP_SAVE_SIZE)
		return false;
	return g_power_save[save_address] != g_handover_save[save_address];
}

bool in_recordable_range(uint32_t address, bool fetch)
{
	if (address < kInternalBase || address >= kInternalEnd)
	{
		if (address < kBiosBase || address >= kBiosEnd)
		{
			const uint32_t save_start = kCartridgeBase + ngp_board.save_base;
			if (address < save_start || address >= save_start + NGP_SAVE_SIZE)
				return false;
			return save_area_changed(address);
		}
		return !fetch;
	}
	return true;
}

void record_handover_byte(uint32_t address, bool fetch, uint8_t data)
{
	const uint32_t index = address & 0x00FFFFFF;
	if (g_byte_recorded[index >> 3] & (1u << (index & 7)))
		return;
	if (g_written[index >> 3] & (1u << (index & 7)))
		return;
	g_byte_recorded[index >> 3] |= uint8_t(1u << (index & 7));
	const bool power = has_power_on(address);
	const bool hand = has_hand_over(address);
	handover_byte byte;
	byte.address = address;
	byte.fetch = fetch;
	byte.set = (g_bios_written[index >> 3] & (1u << (index & 7))) != 0;
	byte.power_on = power ? power_on_byte(address) : 0;
	byte.hand_over = hand ? hand_over_byte(address) : 0;
	byte.read = data;
	byte.pc = g_instruction_pc;
	byte.frame = g_frame;
	byte.has_power_on = power;
	byte.has_hand_over = hand;
	g_handover_bytes.push_back(byte);
}

void record_entry(uint32_t entry, uint32_t from, const std::string &cause)
{
	const uint64_t key = uint64_t(entry) << 32 | uint64_t(from);
	const auto found = g_entry_index.find(key);
	if (found != g_entry_index.end())
	{
		g_handover_entries[found->second].count++;
		return;
	}
	handover_entry entry_record;
	entry_record.entry = entry;
	entry_record.from = from;
	entry_record.cause = cause;
	entry_record.count = 1;
	g_entry_index[key] = g_handover_entries.size();
	g_handover_entries.push_back(entry_record);
}

std::string bios_entry_cause(uint32_t previous_pc)
{
	if (g_interrupt_pending)
	{
		char text[16];
		std::snprintf(text, sizeof(text), "interrupt %02X", g_handover_interrupt_vector);
		return text;
	}
	g_machine.m_side_effects_disabled = true;
	const std::string text = g_cpu->disassemble(previous_pc, bus_r8);
	g_machine.m_side_effects_disabled = false;
	if (text.rfind("swi 1", 0) == 0)
	{
		char cause[32];
		const uint32_t w3 = g_cpu->state_value(TLCS900_XWA3);
		std::snprintf(cause, sizeof(cause), "swi 1 W3=%02X", (w3 >> 8) & 0xFF);
		return cause;
	}
	return text;
}

}

void handover_instruction(uint32_t pc)
{
	if (!g_handover_record)
		return;
	if (g_first_instruction)
	{
		g_first_instruction = false;
		g_handover_entry = (game_program[0x1C] | (game_program[0x1D] << 8) | (game_program[0x1E] << 16)
			| (uint32_t(game_program[0x1F]) << 24)) & 0x00FFFFFF;
		copy_memories_to_power();
		g_bios_written.assign(size_t(1) << 21, 0);
	}
	if (!g_handover_done && pc == g_handover_entry)
	{
		g_handover_done = true;
		g_handover_frame = g_frame;
		g_handover_pc = pc;
		copy_memories_to_handover();
		static const int indices[39] =
		{
			TLCS900_PC, STATE_GENFLAGS,
			TLCS900_XWA0, TLCS900_XBC0, TLCS900_XDE0, TLCS900_XHL0,
			TLCS900_XWA1, TLCS900_XBC1, TLCS900_XDE1, TLCS900_XHL1,
			TLCS900_XWA2, TLCS900_XBC2, TLCS900_XDE2, TLCS900_XHL2,
			TLCS900_XWA3, TLCS900_XBC3, TLCS900_XDE3, TLCS900_XHL3,
			TLCS900_XIX, TLCS900_XIY, TLCS900_XIZ, TLCS900_XNSP, TLCS900_XSSP,
			TLCS900_DMAS0, TLCS900_DMAS1, TLCS900_DMAS2, TLCS900_DMAS3,
			TLCS900_DMAD0, TLCS900_DMAD1, TLCS900_DMAD2, TLCS900_DMAD3,
			TLCS900_DMAC0, TLCS900_DMAC1, TLCS900_DMAC2, TLCS900_DMAC3,
			TLCS900_DMAM0, TLCS900_DMAM1, TLCS900_DMAM2, TLCS900_DMAM3
		};
		for (uint32_t index = 0; index < 39; index++)
			g_handover_registers[index] = g_cpu->state_value(indices[index]);
		g_written.assign(size_t(1) << 21, 0);
		g_byte_recorded.assign(size_t(1) << 21, 0);
	}
	if (g_handover_done)
	{
		if (pc >= kBiosBase && pc < kBiosEnd)
		{
			const bool previous_outside = g_previous_pc < kBiosBase || g_previous_pc >= kBiosEnd;
			if (previous_outside || g_interrupt_pending)
				record_entry(pc, g_previous_pc, bios_entry_cause(g_previous_pc));
		}
	}
	g_previous_pc = pc;
	g_interrupt_pending = false;
}

// Before the cartridge's first instruction runs: the file of --handover-state, once
void handover_state()
{
	if (g_handover_state_done || g_handover_state_path.empty())
		return;
	g_handover_state_done = true;
	std::ofstream file(g_handover_state_path, std::ios::binary);
	const auto put = [&file](const void *data, size_t size) {
		file.write(static_cast<const char *>(data), std::streamsize(size));
	};
	uint8_t writes[8];
	for (int index = 0; index < 8; index++)
		writes[index] = uint8_t(ngp_board.flash_writes >> (8 * index));
	put(ngp_board.main_ram, sizeof(ngp_board.main_ram));
	put(ngp_board.sound_ram, sizeof(ngp_board.sound_ram));
	put(ngp_board.io, sizeof(ngp_board.io));
	put(nv_memory(), 0x4000);
	put(writes, sizeof(writes));
	file.close();
	if (!file)
		throw std::runtime_error("the hand-over's state cannot be written to " + g_handover_state_path);
}

void handover_interrupt(uint32_t vector)
{
	if (!g_handover_record)
		return;
	g_handover_interrupt_vector = vector;
	g_interrupt_pending = true;
}

void handover_read(uint32_t address, uint8_t data)
{
	if (!g_handover_record || !g_handover_done)
		return;
	if (g_machine.m_side_effects_disabled || g_hdma_recording)
		return;
	address &= 0x00FFFFFF;
	const bool fetch = g_cpu->fetching();
	if (!in_recordable_range(address, fetch))
		return;
	record_handover_byte(address, fetch, data);
}

void handover_write(uint32_t address, uint8_t data)
{
	if (!g_handover_record || g_first_instruction)
		return;
	const uint32_t index = address & 0x00FFFFFF;
	if (!g_handover_done)
	{
		g_bios_written[index >> 3] |= uint8_t(1u << (index & 7));
		const int slot = register_slot(index);
		if (slot >= 0)
		{
			g_bios_last[slot] = data;
			g_bios_count[slot]++;
		}
		return;
	}
	g_written[index >> 3] |= uint8_t(1u << (index & 7));
}

bool handover_write_file(const std::string &path)
{
	if (!g_handover_record)
		return false;
	std::ofstream file(path);
	if (!file)
		return false;
	file << "# What the program takes from what the BIOS left, by ngpref's --handover: from the hand-over, the first instruction at the cartridge's entry, to the end of the run\n";
	if (!g_handover_done)
	{
		file << "handover none\n";
	}
	else
	{
		char line[128];
		std::snprintf(line, sizeof(line), "handover frame %" PRIu64 " pc %06X\n", g_handover_frame, g_handover_pc);
		file << line;
		static const char *names[39] =
		{
			"PC", "SR",
			"XWA0", "XBC0", "XDE0", "XHL0",
			"XWA1", "XBC1", "XDE1", "XHL1",
			"XWA2", "XBC2", "XDE2", "XHL2",
			"XWA3", "XBC3", "XDE3", "XHL3",
			"XIX", "XIY", "XIZ", "XNSP", "XSSP",
			"DMAS0", "DMAS1", "DMAS2", "DMAS3",
			"DMAD0", "DMAD1", "DMAD2", "DMAD3",
			"DMAC0", "DMAC1", "DMAC2", "DMAC3",
			"DMAM0", "DMAM1", "DMAM2", "DMAM3"
		};
		std::string registers = "registers ";
		for (uint32_t index = 0; index < 39; index++)
		{
			char value[16];
			std::snprintf(value, sizeof(value), "%s=%08X", names[index], g_handover_registers[index]);
			registers += value;
			if (index < 38)
				registers += ' ';
		}
		registers += '\n';
		file << registers;
	}
	if (g_handover_done)
	{
		file << "# Bytes the program read before writing them: ADDRESS KIND BIOS POWER_ON HAND_OVER READ PC FRAME (BIOS: set\n"
			"# when the BIOS wrote it from power on to the hand-over, kept when it never did)\n";
		std::sort(g_handover_bytes.begin(), g_handover_bytes.end(),
		  [](const handover_byte &a, const handover_byte &b) { return a.address < b.address; });
		for (const handover_byte &byte : g_handover_bytes)
		{
			char line[128];
			const char *kind = byte.fetch ? "fetch" : "data";
			char power[3];
			char hand[3];
			if (byte.has_power_on)
				std::snprintf(power, sizeof(power), "%02X", byte.power_on);
			else
				std::snprintf(power, sizeof(power), "--");
			if (byte.has_hand_over)
				std::snprintf(hand, sizeof(hand), "%02X", byte.hand_over);
			else
				std::snprintf(hand, sizeof(hand), "--");
			std::snprintf(line, sizeof(line), "byte %06X %s %s %s %s %02X %06X %" PRIu64 "\n",
			  byte.address, kind, byte.set ? "set" : "kept", power, hand, byte.read, byte.pc, byte.frame);
			file << line;
		}
		file << "# The BIOS entered from outside it, or by an interrupt: ENTRY FROM CAUSE COUNT\n";
		std::sort(g_handover_entries.begin(), g_handover_entries.end(),
		  [](const handover_entry &a, const handover_entry &b)
		  {
			  if (a.entry != b.entry)
				  return a.entry < b.entry;
			  if (a.from != b.from)
				  return a.from < b.from;
			  return a.cause < b.cause;
		  });
		for (const handover_entry &entry : g_handover_entries)
		{
			char line[128];
			std::snprintf(line, sizeof(line), "entry %06X %06X %s %" PRIu64 "\n",
			  entry.entry, entry.from, entry.cause.c_str(), entry.count);
			file << line;
		}
		file << "# The registers the BIOS wrote from power on to the hand-over (the TMP95C061's, the I/O, the K2GE's):"
			" ADDRESS LAST COUNT\n";
		for (uint32_t slot = 0; slot < kRegisterSlots; slot++)
			if (g_bios_count[slot])
			{
				char line[64];
				std::snprintf(line, sizeof(line), "set %06X %02X %u\n", register_address(slot), g_bios_last[slot],
					unsigned(g_bios_count[slot]));
				file << line;
			}
	}
	// With no hand-over there is nothing to compare the power-on copies with
	if (!g_handover_done)
		return bool(file);
	file << "# What the BIOS changed from power on to the hand-over: AREA FIRST-LAST CHANGED READ_CHANGED READ_UNCHANGED"
		" WRITTEN (the bytes it wrote, changed or not)\n";
	auto area_line = [&file](const char *name, uint32_t first, uint32_t last,
	  const uint8_t *power, const uint8_t *hand, size_t size)
	{
		uint64_t changed = 0;
		uint64_t read_changed = 0;
		uint64_t read_unchanged = 0;
		for (size_t index = 0; index < size; index++)
		{
			if (power[index] != hand[index])
				changed++;
		}
		for (const handover_byte &byte : g_handover_bytes)
		{
			if (byte.address < first || byte.address > last)
				continue;
			const size_t index = byte.address - first;
			if (byte.has_power_on && byte.has_hand_over)
			{
				if (power[index] != hand[index])
					read_changed++;
				else
					read_unchanged++;
			}
		}
		uint64_t written = 0;
		if (!g_bios_written.empty())
			for (uint32_t address = first; address <= last; address++)
				if (g_bios_written[address >> 3] & (1u << (address & 7)))
					written++;
		char line[128];
		std::snprintf(line, sizeof(line), "area %s %06X-%06X %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 "\n",
		  name, first, last, changed, read_changed, read_unchanged, written);
		file << line;
	};
	area_line("io", 0x000080, 0x0000BF, g_power_io, g_handover_io, 0x40);
	area_line("ram", 0x004000, 0x006FFF, g_power_main_ram, g_handover_main_ram, 0x3000);
	area_line("z80", 0x007000, 0x007FFF, g_power_sound_ram, g_handover_sound_ram, 0x1000);
	area_line("k2ge", 0x008000, 0x00BFFF, g_power_k2ge, g_handover_k2ge, 0x4000);
	const uint32_t save_first = kCartridgeBase + ngp_board.save_base;
	const uint32_t save_last = save_first + NGP_SAVE_SIZE - 1;
	area_line("save", save_first, save_last, g_power_save, g_handover_save, NGP_SAVE_SIZE);
	return bool(file);
}
