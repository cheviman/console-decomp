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
 *
 * --run-translated (below) runs the translation alone as the CPU from the hand-over on, on the runtime's chip, for
 * the run's hashes to be compared with ngpref's.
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
extern bool g_tr_run, g_tr_reached;

void tl_begin(uint32_t pc)
{
	if (g_tr_run && pc >= 0x200000 && pc <= 0x3fffff)
		g_tr_reached = true;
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

// ---- --run-translated: the translated program alone, from the hand-over on ----
//
// MAME's core runs the BIOS up to the hand-over. The first time a slice starts after the cartridge's first
// instruction has begun, the core's state is copied into g_tr (tl_state: an instruction's boundary, where MAME's
// execute_run would start its loop) and from then on the translated program is the TMP95C061's core: each slice
// is tr_execute_run, MAME's tlcs900_device::execute_run with MAME's core and its device replaced by the
// translation (ngp_translated_step) and the runtime's chip (ngp/tmp95c061.h, which ran beside MAME's device
// from power on and is in its state there), in the order that header gives. The translation's bus is ngpref's
// (bus_r8, bus_w8), its internal registers the runtime chip's alone (internal_read, internal_write), and the
// lines the board raises reach only the runtime chip (reference_cpu::execute_set_input). Everything else, the
// time, the K2GE, the sound side, the board, the hashes, is ngpref's as it is with MAME's core, so that the
// hashes of a run are compared with ngpref's own. An instruction with no translation stops the run with its PC.

bool g_tr_run = false;                 // --run-translated
bool g_tr_reached = false;             // the cartridge's first instruction has begun (under MAME's core)
uint64_t g_tr_frame = 0, g_tr_steps = 0, g_tr_interrupts = 0;

extern ngp_tmp95c061 g_runtime_cpu;
void on_instruction(offs_t pc);
void bus_w8(offs_t address, uint8_t data);

uint8_t tr_read(void *, uint32_t address)
{
	return bus_r8(address);
}

void tr_write(void *, uint32_t address, uint8_t data)
{
	bus_w8(address, data);
}

// The translation of code in RAM runs only where the RAM holds the bytes it was translated from (translate.py's
// overlays): the bytes as the program left them, read with no side effect
extern "C" uint8_t ngp_translated_peek(uint32_t address)
{
	address &= 0xffffff;
	if (address >= 0x4000 && address < 0x7000)
		return ngp_board.main_ram[address - 0x4000];
	if (address >= 0x7000 && address < 0x8000)
		return ngp_board.sound_ram[address - 0x7000];
	return 0;
}

// The value of MAME's state entry 'index' (the state hash's), from the translated program's CPU
uint32_t tr_state_value(int index)
{
	const tlcs900_t &c = g_tr;
	switch (index)
	{
	case TLCS900_PC: return c.pc.d;
	case STATE_GENFLAGS: return c.sr.w.l;
	case TLCS900_XWA0: return c.xwa[0].d;
	case TLCS900_XBC0: return c.xbc[0].d;
	case TLCS900_XDE0: return c.xde[0].d;
	case TLCS900_XHL0: return c.xhl[0].d;
	case TLCS900_XWA1: return c.xwa[1].d;
	case TLCS900_XBC1: return c.xbc[1].d;
	case TLCS900_XDE1: return c.xde[1].d;
	case TLCS900_XHL1: return c.xhl[1].d;
	case TLCS900_XWA2: return c.xwa[2].d;
	case TLCS900_XBC2: return c.xbc[2].d;
	case TLCS900_XDE2: return c.xde[2].d;
	case TLCS900_XHL2: return c.xhl[2].d;
	case TLCS900_XWA3: return c.xwa[3].d;
	case TLCS900_XBC3: return c.xbc[3].d;
	case TLCS900_XDE3: return c.xde[3].d;
	case TLCS900_XHL3: return c.xhl[3].d;
	case TLCS900_XIX: return c.xix.d;
	case TLCS900_XIY: return c.xiy.d;
	case TLCS900_XIZ: return c.xiz.d;
	case TLCS900_XNSP: return c.xnsp.d;
	case TLCS900_XSSP: return c.xssp.d;
	}
	throw std::logic_error("tr_state_value: a state entry the state hash does not take");
}

// MAME's tmp95c061_device::tlcs900_check_irqs with the runtime chip's choice (ngp_tmp95c061_pending): the PC and
// then the SR pushed on XSSP, the IFF raised to the interrupt's level (not for the NMI), the handler's address
// read from the vector table, the request cleared, 18 cycles, HALT left
void tr_check_irqs(tlcs900_t *c)
{
	ngp_tmp95c061_irq irq = {};
	if (!ngp_tmp95c061_pending(&g_runtime_cpu, (c->sr.b.h >> 4) & 7, &irq))
		return;
	handover_interrupt(irq.vector);
	c->xssp.d -= 4;
	tl_WRMEML(c, c->xssp.d, c->pc.d);
	c->xssp.d -= 2;
	tl_WRMEMW(c, c->xssp.d, c->sr.w.l);
	if (irq.level != NGP_TMP95C061_KEEP_IFF)
		c->sr.b.h = uint8_t((c->sr.b.h & 0x8f) | (irq.level << 4));
	c->pc.d = tl_RDMEML(c, 0xffff00 + irq.vector);
	ngp_tmp95c061_acknowledge(&g_runtime_cpu, &irq);
	c->cycles += 18;
	c->prefetch_clear = true;
	c->halted = 0;
	g_tr_interrupts++;
}

// MAME's execute_run on the translation and the runtime's chip, until 'icount' (MAME's m_icount, which now()
// reads while a slice runs) is spent. The interrupts are checked when the core (an EI, a RETI, a write of the
// SR) or the chip (a line, a register) asked for it, as MAME's one m_check_irqs is set by both
void tr_execute_run(int &icount)
{
	tlcs900_t *c = &g_tr;
	ngp_tmp95c061 *chip = &g_runtime_cpu;
	do
	{
		c->cycles = 0;
		if (c->check_irqs || chip->check_irqs)
		{
			if (c->irq_inhibit)
				c->irq_inhibit = false;      // the shadow after EI and RETI: the next instruction runs first
			else
			{
				tr_check_irqs(c);
				c->check_irqs = 0;
				chip->check_irqs = 0;
			}
		}
		else
			c->irq_inhibit = false;

		if (c->halted)
			c->cycles += 8;
		else
		{
			on_instruction(c->pc.d);
			if (!ngp_translated_step(c))
			{
				char text[64];
				std::snprintf(text, sizeof(text), "no translation of the instruction at %06X", unsigned(c->pc.d & 0xffffff));
				throw std::runtime_error(text);
			}
			g_tr_steps++;
		}

		// tlcs900_handle_ad, tlcs900_handle_timers (with frame timing an instruction takes no time: they run in the
		// waits' steps, tr_pass_time)
		if (!g_frames_now)
			ngp_tmp95c061_run(chip, c->cycles);

		// tlcs900_check_hdma: the micro DMA's registers are the core's (LDC writes them), its cycles count against
		// the time but not in the timers
		for (int channel = 0; channel < 4; channel++)
		{
			chip->dmas[channel] = c->dmas[channel].d;
			chip->dmad[channel] = c->dmad[channel].d;
			chip->dmac[channel] = c->dmac[channel].w.l;
			chip->dmam[channel] = c->dmam[channel].b.l;
		}
		c->cycles += ngp_tmp95c061_dma(chip, (c->sr.b.h >> 4) & 7);
		for (int channel = 0; channel < 4; channel++)
		{
			c->dmas[channel].d = chip->dmas[channel];
			c->dmad[channel].d = chip->dmad[channel];
			c->dmac[channel].w.l = chip->dmac[channel];
			c->dmam[channel].b.l = chip->dmam[channel];
		}

		icount -= c->cycles;
	} while (icount > 0);
}

// --timing frames: a step of a wait on the runtime's chip, as after an instruction of 'cycles' cycles (the A/D,
// the timers, the micro DMA)
#ifdef NGP_DECOMPILED
void decompiled_pass_time(int cycles);
#endif

void tr_pass_time(int cycles)
{
	tlcs900_t *c = &g_tr;
	ngp_tmp95c061 *chip = &g_runtime_cpu;
#ifdef NGP_DECOMPILED
	// (the decompiled C's: no CPU, the micro DMA's registers the chip's own)
	if (g_dc_run)
	{
		decompiled_pass_time(cycles);
		return;
	}
#endif
	ngp_tmp95c061_run(chip, cycles);
	for (int channel = 0; channel < 4; channel++)
	{
		chip->dmas[channel] = c->dmas[channel].d;
		chip->dmad[channel] = c->dmad[channel].d;
		chip->dmac[channel] = c->dmac[channel].w.l;
		chip->dmam[channel] = c->dmam[channel].b.l;
	}
	ngp_tmp95c061_dma(chip, (c->sr.b.h >> 4) & 7);
	for (int channel = 0; channel < 4; channel++)
	{
		c->dmas[channel].d = chip->dmas[channel];
		c->dmad[channel].d = chip->dmad[channel];
		c->dmac[channel].w.l = chip->dmac[channel];
		c->dmam[channel].b.l = chip->dmam[channel];
	}
}

void reference_cpu::execute_run()
{
	if (g_tr_run && (g_tr_reached || g_frames_now) && !g_tr_active)
	{
		tl_state(&g_tr);
		g_tr.host = nullptr;
		g_tr.read8 = tr_read;
		g_tr.write8 = tr_write;
		g_tr_active = true;
		g_tr_frame = g_frame;
	}
	if (g_tr_active)
		tr_execute_run(m_icount);
	else
		tlcs900_device::execute_run();
}

void tr_summary()
{
	if (!g_tr_run)
		return;
	if (!g_tr_active)
	{
		std::cout << "run translated: the cartridge was never reached\n";
		return;
	}
	std::cout << "run translated from frame " << g_tr_frame << ": " << g_tr_steps << " instructions, "
		<< g_tr_interrupts << " interrupts taken\n";
}
#else
void tl_record(char, uint32_t, uint8_t) {}
void tl_begin(uint32_t) {}
void tl_end() {}
void tl_summary() {}
void tr_summary() {}
#endif
