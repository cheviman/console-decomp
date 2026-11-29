// license:BSD-3-Clause
// copyright-holders:Sebastian Toyos
/*
 * translated.hxx: ngpref --check-translated, the game's program translated to C (ngp/tlcs900.h: what the game's
 * tools/recompile.py writes with console-decomp's tlcs900/translate.py) run beside MAME's TMP95C061, an
 * instruction at a time. ngpref_translated is ngpref built with NGP_TRANSLATED and linked with the game's
 * translation, which gives ngp_translated_step: the C of the instruction at c->pc.d, run on c (0 when that
 * address has none).
 *
 * At each instruction of the cartridge (200000-3FFFFF) MAME starts, its state is copied into a tlcs900_t (its
 * registers, every bank, the status register, the control registers, the cycles it has counted so far: an
 * interrupt it took before the instruction counts there), and the bytes MAME's instruction reads and writes are
 * kept (not its fetches); when it has run (MAME's execute_run, at tlcs900_handle_ad, before the A/D, the timers
 * and the micro DMA), the translation runs on the copy, its reads given MAME's bytes in their order, and its state
 * and writes are compared with MAME's: every register, the cycles, the flags that hold the interrupts and the
 * register bank, and every byte read and written, with its address, in order. Each difference is a line of the
 * file --check-translated names (the first 500), and the run ends saying how many instructions were run beside
 * MAME's, how many differed and how many had no translation.
 */

#ifdef NGP_TRANSLATED
#include "ngp/tlcs900.h"

extern "C" int ngp_translated_step(tlcs900_t *c);

struct tl_access
{
	char kind;          // R or W
	uint32_t address;
	uint8_t data;
};

std::ofstream g_tl_out;
bool g_tl_check = false, g_tl_recording = false;
std::vector<tl_access> g_tl_mame_bus, g_tl_bus;
size_t g_tl_replayed = 0;
bool g_tl_bus_unlike = false;
tlcs900_t g_tl;
uint32_t g_tl_pc = 0;
uint64_t g_tl_checked = 0, g_tl_unlike = 0, g_tl_untranslated = 0, g_tl_lines = 0;
std::set<uint32_t> g_tl_addresses, g_tl_unlike_addresses, g_tl_untranslated_addresses;

void tl_record(char kind, uint32_t address, uint8_t data)
{
	if (g_tl_recording && !g_machine.m_side_effects_disabled && !g_cpu->fetching())
		g_tl_mame_bus.push_back({ kind, address & 0xffffff, data });    // (the space's 24 bits: an address register may hold more)
}

uint8_t tl_read(void *, uint32_t address)
{
	if (g_tl_replayed < g_tl_mame_bus.size() && g_tl_mame_bus[g_tl_replayed].kind == 'R'
		&& g_tl_mame_bus[g_tl_replayed].address == address)
	{
		g_tl_bus.push_back(g_tl_mame_bus[g_tl_replayed]);
		return g_tl_mame_bus[g_tl_replayed++].data;
	}
	g_tl_bus_unlike = true;
	g_tl_bus.push_back({ 'R', address, 0 });
	return 0;
}

void tl_write(void *, uint32_t address, uint8_t data)
{
	if (g_tl_replayed < g_tl_mame_bus.size() && g_tl_mame_bus[g_tl_replayed].kind == 'W')
		g_tl_replayed++;
	g_tl_bus.push_back({ 'W', address, data });
}

void tl_report(const std::string &text)
{
	if (g_tl_lines++ < 500)
		g_tl_out << g_frame << ' ' << std::hex << std::uppercase << g_tl_pc << std::dec << ' ' << text << '\n';
}

// At the start of an instruction: MAME's state into g_tl, and its bus kept
void tl_begin(uint32_t pc)
{
	if (!g_tl_check || pc < 0x200000 || pc > 0x3fffff)
		return;
	g_tl_pc = pc;
	g_cpu->tl_state(&g_tl);
	g_tl.host = nullptr;
	g_tl.read8 = tl_read;
	g_tl.write8 = tl_write;
	g_tl_mame_bus.clear();
	g_tl_recording = true;
}

// When MAME's instruction has run: the translation on g_tl, against MAME's
void tl_end()
{
	if (!g_tl_recording)
		return;
	g_tl_recording = false;
	g_tl_bus.clear();
	g_tl_replayed = 0;
	g_tl_bus_unlike = false;
	if (!ngp_translated_step(&g_tl))
	{
		g_tl_untranslated++;
		if (g_tl_untranslated_addresses.insert(g_tl_pc).second)
			tl_report("no translation");
		return;
	}
	g_tl_checked++;
	g_tl_addresses.insert(g_tl_pc);
	tlcs900_t mame;
	g_cpu->tl_state(&mame);
	// A write of the TMP95C061's own registers (000000-00007F: an interrupt register, a serial buffer...) sets
	// check_irqs in the device (MAME's inte_w and the others, the runtime's tmp95c061.c the same), and one of the
	// board's I/O (000080-0000FF: the Z80's interrupt at BA, A2...) through the input line it raises: the host's
	// part, which the translation's bus does not reach
	for (const tl_access &access : g_tl_mame_bus)
		if (access.kind == 'W' && access.address < 0x100 && mame.check_irqs)
			g_tl.check_irqs = mame.check_irqs;
	std::string unlike = g_cpu->tl_unlike(g_tl, mame);
	bool bus_same = !g_tl_bus_unlike && g_tl_bus.size() == g_tl_mame_bus.size();
	for (size_t index = 0; bus_same && index < g_tl_bus.size(); index++)
		bus_same = g_tl_bus[index].kind == g_tl_mame_bus[index].kind
			&& g_tl_bus[index].address == g_tl_mame_bus[index].address
			&& g_tl_bus[index].data == g_tl_mame_bus[index].data;
	if (!bus_same)
	{
		char text[64];
		unlike += " bus:";
		for (const tl_access &access : g_tl_mame_bus)
		{
			std::snprintf(text, sizeof(text), " %c%06X=%02X", access.kind, access.address, access.data);
			unlike += text;
		}
		unlike += " translated:";
		for (const tl_access &access : g_tl_bus)
		{
			std::snprintf(text, sizeof(text), " %c%06X=%02X", access.kind, access.address, access.data);
			unlike += text;
		}
	}
	if (!unlike.empty())
	{
		g_tl_unlike++;
		g_tl_unlike_addresses.insert(g_tl_pc);
		tl_report(g_cpu->disassemble(g_tl_pc, bus_r8) + ":" + unlike);
	}
}

void tl_summary()
{
	if (!g_tl_check)
		return;
	std::cout << "translated beside MAME's: " << g_tl_checked << " instructions (" << g_tl_addresses.size()
		<< " addresses), " << g_tl_unlike << " unlike (" << g_tl_unlike_addresses.size() << " addresses), "
		<< g_tl_untranslated << " with no translation (" << g_tl_untranslated_addresses.size() << " addresses)\n";
}
#else
void tl_record(char, uint32_t, uint8_t) {}
void tl_begin(uint32_t) {}
void tl_end() {}
void tl_summary() {}
#endif
