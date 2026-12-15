/**
 *    Name:        ngpref.cpp
 *    Description: the reference: a Neo Geo Pocket Color game's original program, with the console's BIOS, on
 *                 MAME's cores (TMP95C061, Z80, T6W28, K2GE), frame by frame from a controls script
 *    Version:     0.1.1
 *    Created:     26-11-2026
 *    Modified:    10-12-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The console is the runtime's board (ngp/machine.h): MAME 0.289's ngp.cpp (mame/, BSD-3-Clause, Wilbert
 *    Pol) in C, its memory map, its I/O at 000080-0000BF, its real-time clock and its flash cartridge, with
 *    the cartridge read in place and its save area (game/data.h's GAME_SAVE_BASE) in the board's RAM. Here it
 *    wires the chips as ngp.cpp does: the TMP95C061 (tlcs900/mame) runs the BIOS and the game and keeps its
 *    own registers, the K2GE (video/k2gevideo) raises INT4 at VBLANK and pulses TI0 at every HBLANK, the Z80,
 *    the T6W28 and the DACs are the sound side (sound/ngpsound), and timer 3's output (TO3, port A) raises the
 *    Z80's IRQ. The run ends saying how many of the flash's programs and erases fell outside the save area,
 *    where the board cannot keep them (MAME's flash would have).
 *
 *    Time is the master clock (6.144 MHz): a TMP95C061 cycle, a dot of the screen; a frame is 199 lines of
 *    515 dots. As MAME's scheduler does, the TMP95C061 runs up to the next event of the console (a line's
 *    start, the end of an HBLANK, a second of the clock), the Z80 then runs up to it, and the event fires; when
 *    the TMP95C061 changes a line of the Z80, the Z80 is first brought up to that moment. A frame ends when its
 *    VBLANK starts (line 152), after the K2GE has drawn its last line: the controls script is applied there,
 *    and the hashes and the pictures are taken.
 *
 *    What MAME takes from the computer it runs on is fixed here, so that two runs are the same: the clock
 *    starts at --rtc's date, and the NVRAM (the work RAM and the first 32 I/O bytes, as MAME's ngpc.nv) is the
 *    file --nvram names, or none (the BIOS then starts as a console that has never been set up).
 *
 *    Over a run: --trace writes the addresses executed; --banks the register banks each instruction ran with;
 *    --jumps where each JP or CALL through a register
 *    went when it was taken ("FROM TO"); --rom-reads the cartridge's and the BIOS's bytes the TMP95C061 reads as data, under
 *    the instruction that read them, as "PC FIRST-LAST" ranges (mdref's and kref's format, which arcade-decomp's
 *    coverage.py reads). The core reads its instructions through the same space as its data: its RDOP marks
 *    them (tlcs900.cpp's one change), and they are left out. --handover writes what the program takes from what
 *    the BIOS left when it started the cartridge (handover.hxx): the bytes it reads before writing them, the BIOS's
 *    code it goes on entering, and the BIOS's writes from power on to then; --handover-state the console's memories
 *    there, for a build of the game with no BIOS to start from, and --handover-run its time and the runtime's chips
 *    as text (ngp/handover_values.h), to compare that build's with. --boot puts the BIOS's boot in C
 *    (ngp/bios.h) in place of what the BIOS left at the hand-over, and writes how it differs from it (boot.hxx);
 *    --bus-hashes writes a hash a frame of the program's bus: every byte the TMP95C061 fetches, reads or
 *    writes, with its address, so that a run with --boot can be compared with one without it. --watch FIRST LAST
 *    FILE writes every write of the TMP95C061 to those bytes (hexadecimal), with the frame and the instruction's PC,
 *    and with --watch-reads every read too: a watch of the RAM while a scenario plays. --copied-code PC TO LENGTH,
 *    again for each, names the instructions that copy code of the program to the work RAM: a byte whose last write
 *    was one of those copies' is hashed as 0 in the state, as the decompiled C has it (ngp/copies.h).
 *    --power-off PC, again for each, names the instructions where the console goes off for the decompiled C (its
 *    host does that part): the frame in which the first one ran after the hand-over is printed at the end, as the
 *    C's is, and the run goes on. --z80-code PC FILE: the bytes of the Z80's RAM in FILE's places whose last write was
 *    by the program's copy of its driver (the instruction at PC) are hashed as 0, in the state and in the sound's,
 *    as a decompiled game whose assets have no code there has them (ngp/z80_code.h). Built as ngpref_translated
 *    (NGP_TRANSLATED, with the game's program translated to C), --check-translated FILE runs the translation beside
 *    MAME's core an instruction at a time and writes where they differ (translated.hxx); --run-translated runs MAME's
 *    core to the hand-over (the cartridge's first instruction) and from there the translated program alone as the
 *    TMP95C061's core, on the runtime's devices (translated.hxx), for its hashes to be compared with ngpref's;
 *    --bus-data-only leaves the fetches out of --bus-hashes (the translated program fetches nothing).
 *
 *    Beside MAME's K2GE, the runtime's (ngp/k2ge.h) takes the window and draws every line when MAME's does,
 *    from the same memory; at the end of every frame their pens are compared, and the run ends saying how
 *    many lines differed. Its registers and timing keep their own 16 KB, which the CPU's writes reach as they
 *    reach MAME's: every read is compared with MAME's, and at the end of every frame the memories and the calls
 *    of the VBLANK and HBLANK lines; the runtime's lines are drawn from that memory. The runtime's T6W28
 *    (ngp/t6w28.h) runs beside MAME's in the sound side (ngpsound.cpp), and the run ends saying how many of its
 *    sample values differed.
 *
 *    The runtime's TMP95C061 devices (ngp/tmp95c061.h) run beside MAME's: they get the same register writes
 *    and input lines, and after every instruction the same cycles; every read, the interrupt each check takes
 *    (its vector, the PC and the IFF), the micro DMA's cycles and bus bytes (MAME's reads replayed), and after
 *    every step the timers, the A/D, the lines, the requests and port A's writes are compared, and every
 *    register at the end of every frame. An input that comes while MAME's has done part of a step, a register's write
 *    or a micro DMA that the runtime's has not (part_begin) is compared twice: what it changes, as it comes, and
 *    everything, when both have done that part. --chips-wrong KIND N checks those comparisons: the runtime's chip,
 *    and nothing else, goes wrong once, and the run must say so. KIND is what is counted up to N: step (a timer's
 *    count is wrong only as the chips are compared after a step), input (the same, as they are compared after a part
 *    that an input came in), port (a write of port A is left out), level (an input that came in such a part reaches
 *    it with the opposite state), or request (INT5's request is wrong only as such an input is compared as it comes).
 *    The TMP95C061 is built in zeroed memory, as MAME's constructors and device_reset leave some of the core's
 *    members unset.
 */
#include "emu.h"
#include "tmp95c061.h"

#include "game/data.h"
#include "game/extract.h"
#include "ngp/copies.h"
#include "ngp/no_data.h"
#include "ngp/z80_code.h"
#include "ngp/script.h"
#include "ngp/machine.h"
#include "ngpsound.h"
#include "k2gevideo.h"
#include "ngp/k2ge.h"
#include "ngp/tmp95c061.h"
#include "ngp/bios.h"
#include "ngp/handover_values.h"
#include "ngp/frames.h"
#include "ngp/console.h"

// --timing frames (ngp/frames.h): from the hand-over on, the program runs in no time and the time passes while it
// waits
bool g_frame_timing = false;           // the option
bool g_frames_now = false;             // the hand-over is past: the program's instructions take no time
bool g_passing_time = false;           // a step of a wait: the TMP95C061's A/D, timers and micro DMA run for it
uint32_t g_entry = 0;                  // the cartridge's first instruction (its header's long at 1C)

// --runtime-board (with --run-functions, functions.hxx): from the hand-over on the K2GE, its lines, the clock and
// the frames are the runtime's (ngp/console.h): MAME's are left behind, and only its Z80 (the sound side) goes on
bool g_runtime_board = false;          // the option
bool g_runtime_board_on = false;       // the hand-over is past: the runtime's board runs

// --run-functions (functions.hxx): the program's functions from the hand-over on, with frame timing
#include <functional>
struct handover_reached {};            // MAME's core is stopped before the cartridge's first instruction
struct frames_done {};                 // the program's steps ended the frames asked for
struct powered_off {};                 // the decompiled C's console went off
bool g_fn_run = false;
// --run-decompiled (decompiled.hxx, ngpref_decompiled): the game's decompiled C from the hand-over on, likewise
bool g_dc_run = false;
// --decompiled-sound (ngpref_decompiled): the game's decompiled Z80 program in place of MAME's Z80
bool g_dc_sound = false;
// --sound-driver NAME ADDRESS (ngpref_decompiled): the piece of the assets that the game's driver has at that address
// of the Z80's RAM, and only reads: what a start of the Z80 is known by (decompiled.hxx)
std::string g_sound_driver;
uint32_t g_sound_driver_address = 0;
// --assets DIR (ngpref_decompiled): the game's assets, which the decompiled C's data comes from (assets/data)
std::string g_dc_assets = "assets";
std::function<void(uint64_t, uint64_t)> g_end_frame;
uint64_t g_frames = 0;
#ifdef NGP_TRANSLATED
#include "ngp/tlcs900.h"

// --run-translated (translated.hxx): from the hand-over on, the translated program is the TMP95C061's core, on
// the runtime's devices; g_tr is its state
bool g_tr_active = false;
tlcs900_t g_tr = {};
#endif

#include <algorithm>
#include <cinttypes>
#include <csetjmp>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{

// ---- the console's timing (MAME's ngp.cpp: 6.144 MHz, the screen's set_raw 515 x 199) ----

constexpr uint64_t kClock = NGP_MASTER_CLOCK;
constexpr uint64_t kLine = NGP_LINE_CLOCKS;
constexpr uint64_t kFrame = NGP_FRAME_CLOCKS;
constexpr uint64_t kVblankLine = NGP_VBLANK_LINE;

// ---- the TMP95C061, with what the reference needs of it ----

class reference_cpu : public tmp95c061_device
{
public:
	explicit reference_cpu(const machine_config &config) : tmp95c061_device(config, "maincpu", nullptr, uint32_t(kClock)) {}

#ifdef NGP_TRANSLATED
	static bool translated() { return g_tr_active; }
#else
	static bool translated() { return false; }
#endif

	// The core's PC and XSSP: the translated program's once it runs the CPU (--run-translated)
#ifdef NGP_TRANSLATED
	uint32_t pc() const { return translated() ? g_tr.pc.d : m_pc.d; }
	uint32_t sp() const { return translated() ? g_tr.xssp.d : m_xssp.d; }
#else
	uint32_t pc() const { return m_pc.d; }
	uint32_t sp() const { return m_xssp.d; }
#endif

	// Whether the core is reading its instruction stream (RDOP), not data: the translated program reads none
	bool fetching() const { return !translated() && m_fetching; }

	// The status register (its RFP, bits 8-9, the register bank)
#ifdef NGP_TRANSLATED
	uint32_t sr_now() const { return translated() ? g_tr.sr.w.l : m_sr.w.l; }
#else
	uint32_t sr_now() const { return m_sr.w.l; }
#endif

	// Where MAME's ngp.cpp starts the BIOS when the NVRAM was loaded (machine_reset: set_state_int(TLCS900_PC))
	void set_pc(uint32_t address)
	{
		m_pc.d = address;
		m_prefetch_clear = true;
	}

	// The instruction at 'pc', as MAME's dasm900 writes it, read from the bus without side effects; its length
	// in bytes goes to 'length' when one is given
	std::string disassemble(uint32_t pc, uint8_t (*read)(offs_t), uint32_t *length = nullptr)
	{
		if (!m_disassembler)
			m_disassembler = create_disassembler();
		uint8_t window[32];
		g_machine.m_side_effects_disabled = true;
		for (uint32_t index = 0; index < 16; index++)
			window[(pc + index) & 31] = read(pc + index);
		g_machine.m_side_effects_disabled = false;
		const util::disasm_interface::data_buffer bytes(window, 31);
		std::ostringstream text;
		const offs_t result = m_disassembler->disassemble(text, pc, bytes, bytes);
		if (length)
			*length = result & util::disasm_interface::LENGTHMASK;
		return text.str();
	}

	// The runtime's registers (ngp/tmp95c061.h) against MAME's, at the end of a frame
	void compare_registers(uint64_t frame);

	// The chips' state compared, after something that both of them have done: 'step' of the time, or with an input
	// that came before the runtime's had done it (--chips-wrong can go wrong here)
	void compare_after(const char *where, bool step, bool input_came);

	// --timing frames: whether the core is in HALT, whether it has interrupts to check before its next
	// instruction, and a step of a wait: the A/D, the timers and the micro DMA run for 'cycles' (as after an
	// instruction of that many cycles), MAME's and the runtime's beside it, or the runtime's alone under the
	// translated program
	bool halted_now() const;
	bool check_pending() const;
	void pass_time(int cycles);

#ifdef NGP_TRANSLATED
	// --check-translated (translated.hxx): the core's state as the translated program's CPU, and how two differ
	void tl_state(tlcs900_t *c) const
	{
		for (int bank = 0; bank < 4; bank++)
		{
			c->xwa[bank].d = m_xwa[bank].d;
			c->xbc[bank].d = m_xbc[bank].d;
			c->xde[bank].d = m_xde[bank].d;
			c->xhl[bank].d = m_xhl[bank].d;
			c->dmas[bank].d = m_dmas[bank].d;
			c->dmad[bank].d = m_dmad[bank].d;
			c->dmac[bank].d = m_dmac[bank].d;
			c->dmam[bank].d = m_dmam[bank].d;
		}
		c->xix.d = m_xix.d;
		c->xiy.d = m_xiy.d;
		c->xiz.d = m_xiz.d;
		c->xssp.d = m_xssp.d;
		c->xnsp.d = m_xnsp.d;
		c->pc.d = m_pc.d;
		c->sr.d = m_sr.d;
		c->f2.d = m_f2.d;
		c->prefetch_clear = m_prefetch_clear;
		c->irq_inhibit = m_irq_inhibit;
		c->check_irqs = m_check_irqs;
		c->dummy.d = m_dummy.d;
		c->op = m_op;
		c->ea1.d = m_ea1.d;
		c->ea2.d = m_ea2.d;
		c->imm1.d = m_imm1.d;
		c->imm2.d = m_imm2.d;
		c->cycles = m_cycles;
		c->halted = m_halted;
		c->regbank = m_regbank;
	}

	static std::string tl_unlike(const tlcs900_t &t, const tlcs900_t &m)
	{
		std::string text;
		char buffer[96];
		auto check = [&](const char *name, uint32_t translated, uint32_t mame) {
			if (translated != mame)
			{
				std::snprintf(buffer, sizeof(buffer), " %s %X (MAME's %X)", name, translated, mame);
				text += buffer;
			}
		};
		static const char *banked[4] = { "XWA", "XBC", "XDE", "XHL" };
		for (int bank = 0; bank < 4; bank++)
		{
			const tl_pair *tr[4] = { &t.xwa[bank], &t.xbc[bank], &t.xde[bank], &t.xhl[bank] };
			const tl_pair *mr[4] = { &m.xwa[bank], &m.xbc[bank], &m.xde[bank], &m.xhl[bank] };
			for (int reg = 0; reg < 4; reg++)
			{
				std::snprintf(buffer, sizeof(buffer), "%s%d", banked[reg], bank);
				check(std::string(buffer).c_str(), tr[reg]->d, mr[reg]->d);
			}
			std::snprintf(buffer, sizeof(buffer), "DMA%d", bank);
			const std::string dma(buffer);
			check((dma + "S").c_str(), t.dmas[bank].d, m.dmas[bank].d);
			check((dma + "D").c_str(), t.dmad[bank].d, m.dmad[bank].d);
			check((dma + "C").c_str(), t.dmac[bank].d, m.dmac[bank].d);
			check((dma + "M").c_str(), t.dmam[bank].d, m.dmam[bank].d);
		}
		check("XIX", t.xix.d, m.xix.d);
		check("XIY", t.xiy.d, m.xiy.d);
		check("XIZ", t.xiz.d, m.xiz.d);
		check("XSSP", t.xssp.d, m.xssp.d);
		check("XNSP", t.xnsp.d, m.xnsp.d);
		check("PC", t.pc.d, m.pc.d);
		check("SR", t.sr.d, m.sr.d);
		check("F'", t.f2.d, m.f2.d);
		check("prefetch_clear", t.prefetch_clear, m.prefetch_clear);
		check("irq_inhibit", t.irq_inhibit, m.irq_inhibit);
		check("check_irqs", uint32_t(t.check_irqs), uint32_t(m.check_irqs));
		check("cycles", uint32_t(t.cycles), uint32_t(m.cycles));
		check("halted", uint32_t(t.halted), uint32_t(m.halted));
		check("regbank", uint32_t(t.regbank), uint32_t(m.regbank));
		return text;
	}
#endif

protected:
#ifdef NGP_TRANSLATED
	// --run-translated: MAME's execute_run until the cartridge's first instruction has begun, then the translated
	// program's (translated.hxx), from the state MAME's core and the runtime's chip had there
	void execute_run() override;
#endif

	// The runtime's TMP95C061 beside this one: MAME's execute_run calls these around each instruction, and each
	// runs MAME's, then the runtime's, and compares them (below, with the runtime's chip)
	void execute_set_input(int line, int state) override;
	void tlcs900_handle_ad() override;
	void tlcs900_handle_timers() override;
	void tlcs900_check_hdma() override;
	void tlcs900_check_irqs() override;

private:
	void compare_beside(const char *where);

	// What an input changes, compared as it comes in the middle of a part: 'mame' and 'runtime' are what each chip
	// added to timer 0's changes with it
	void compare_input(int mame, int runtime);

	// The lines and what they set, which only an input changes in the middle of a part
	template <typename Note> void compare_lines(Note note);

	std::unique_ptr<util::disasm_interface> m_disassembler;
};

machine_config g_config;
reference_cpu *g_cpu = nullptr;

// ---- the console (the runtime's board, ngp_board) ----

uint8_t g_controls = 0;                // the script's: NGP_UP... and NGP_POWER

// The internal registers' handlers, by address (000000-00007F)
const address_map::entry *g_internal[0x80] = {};

// ---- time ----

uint64_t g_cpu_time = 0;               // the master clock the TMP95C061 has reached
uint64_t g_slice_start = 0;
int g_slice_budget = 0;
bool g_in_slice = false;
uint64_t g_event_time = 0;             // while an event fires, its own time
bool g_in_event = false;

uint64_t now()
{
	if (g_runtime_board_on)
		return ngp_console_now();
	if (g_in_event)
		return g_event_time;
	if (g_in_slice)
		return g_slice_start + uint64_t(g_slice_budget - g_cpu->cycles_left());
	return g_cpu_time;
}

// ---- the real-time clock: the board keeps it, and a second passes every kClock ----

uint64_t g_next_second = kClock;

// The days of a month, for --rtc's check (the board's clock counts them as MAME's device_rtc_interface does)
int days_in_month(int month, int year)
{
	static const int days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
	return month == 2 && leap ? 29 : days[(month - 1) % 12];
}

// ---- the TMP95C061's bus: the board's map (MAME's ngp_state::main_mem; an 8-bit bus: set_am8_16(1)) ----

std::vector<uint8_t> g_executed(size_t(1) << 21, 0);  // 16 MB of addresses, a bit each
uint64_t g_instructions = 0;
uint32_t g_instruction_pc = 0;        // the instruction running: the last one the hook saw begin

// --rom-reads: (instruction, address) pairs of the cartridge's and the BIOS's bytes the TMP95C061 reads as data; not its
// instruction fetches (RDOP marks them) nor the reference's own reads (the disassembler's, the stack's)
std::set<uint64_t> g_rom_reads;
bool g_record_rom_reads = false;

// The board's data_read hook: a byte of the cartridge read
void record_rom_read(uint32_t address)
{
	if (g_record_rom_reads && !g_cpu->fetching() && !g_machine.m_side_effects_disabled)
		g_rom_reads.insert(uint64_t(g_instruction_pc) << 24 | address);
}

// While MAME's micro DMA runs (its check after every instruction), its bus's bytes are recorded, for the
// runtime's to replay and be compared with (the runtime's TMP95C061, below)
struct bus_access
{
	bool write;
	uint32_t address;
	uint8_t data;
	bool operator==(const bus_access &other) const
	{
		return write == other.write && address == other.address && data == other.data;
	}
};
bool g_hdma_recording = false;
std::vector<bus_access> g_mame_hdma_bus;

uint64_t g_frame = 0;                 // the frame running (1 the first)
uint8_t bus_r8(offs_t address);

// --handover: what the program takes from what the BIOS left
#include "handover.hxx"

// --check-translated: the game's translated program beside MAME's core
#include "translated.hxx"

// --bus-hashes: the program's bus, every byte the TMP95C061 fetches, reads or writes (its micro DMA's too, not
// the reads without side effects of the disassembler), with its address, a hash a frame
bool g_bus_record = false;
bool g_bus_data_only = false;          // --bus-data-only: the reads and writes, not the fetches
uint64_t g_bus_hash = 0xcbf29ce484222325ull;

void bus_hash(uint8_t kind, uint32_t address, uint8_t data)
{
	if (!g_bus_record || g_machine.m_side_effects_disabled || (kind == 2 && g_bus_data_only))
		return;
	const uint8_t bytes[5] = { kind, uint8_t(address), uint8_t(address >> 8), uint8_t(address >> 16), data };
	for (uint8_t byte : bytes)
		g_bus_hash = (g_bus_hash ^ byte) * 0x100000001b3ull;
}

// --watch: the TMP95C061's writes (and with --watch-reads its reads, not its fetches) of the bytes FIRST-LAST, a
// line each: "FRAME PC W|R ADDRESS VALUE" (the instruction's PC; its micro DMA's under the instruction it stopped)
std::ofstream g_watch;
uint32_t g_watch_first = 1, g_watch_last = 0;
bool g_watch_reads = false;

void watch(char kind, uint32_t address, uint8_t data)
{
	if (address < g_watch_first || address > g_watch_last || g_machine.m_side_effects_disabled || !g_watch.is_open())
		return;
	char text[64];
	std::snprintf(text, sizeof(text), "%" PRIu64 " %06X %c %06X %02X\n", g_frame, g_instruction_pc, kind, address,
		data);
	g_watch << text;
}

// --copied-code: which of its copies wrote each byte of the work RAM last (ngp/copies.h). The instruction that runs
// is g_running_pc from its start (on_instruction) to its end (tlcs900_handle_ad, the first thing MAME's core does
// after it): an interrupt's pushes, before the next one, and the micro DMA's writes, after it, are no instruction's.
// With --run-decompiled it is followed up to the hand-over, where the C's copies take over
ngp_copy_marks g_copy_marks = {};
uint32_t g_running_pc = NGP_COPY_NO_PC;
bool g_copy_marking = true;

void copy_mark(uint32_t pc, uint32_t address)
{
	if (g_copy_marking && !g_machine.m_side_effects_disabled)
		ngp_copy_marks_write(&g_copy_marks, &ngp_code_copies, pc, address);
}

// --z80-code: which bytes of the RAM both CPUs share the program's copy of its Z80 driver wrote last. It is the same:
// the TLCS-900/H's writes by the instruction that runs, and MAME's Z80's, a script's pokes and the rest by none
ngp_z80_code g_z80_code = {};

void z80_code_mark(uint32_t pc, uint32_t address)
{
	if (g_copy_marking && !g_machine.m_side_effects_disabled && address >= 0x7000 && address < 0x8000)
		ngp_z80_code_write(&g_z80_code, pc, address - 0x7000);
}

void z80_wrote(unsigned offset)
{
	z80_code_mark(NGP_COPY_NO_PC, 0x7000 + offset);
}

// The shared RAM as the hashes take it
const uint8_t *hashed_sound_ram()
{
	static uint8_t taken[NGP_Z80_RAM];
	if (!g_z80_code.given)
		return ngp_board.sound_ram;
	ngp_z80_code_take(&g_z80_code, ngp_board.sound_ram, taken);
	return taken;
}

// At the hand-over, before the cartridge's first instruction: nothing of the cartridge's code has run, so a copy
// before it is another's, and the C's start (--run-decompiled, --handover-state) would not have it
void copies_at_handover()
{
	static bool checked = false;
	if (!checked)
		ngp_no_data_start();
	if (!checked && ngp_z80_code_copied(&g_z80_code))
		throw std::runtime_error("--z80-code: the instruction copied something before the hand-over");
	if (!checked && (ngp_code_copies.total || ngp_copy_marks_bytes(&g_copy_marks)))
		throw std::runtime_error("--copied-code: a copy was made, or begun, before the hand-over");
	checked = true;
}

uint8_t bus_r8(offs_t address)
{
	const uint8_t data = ngp_read8(address);
	tl_record('R', uint32_t(address), data);
	if (g_watch_reads && !g_cpu->fetching())
		watch('R', uint32_t(address), data);
	if (g_hdma_recording)
		g_mame_hdma_bus.push_back({ false, uint32_t(address), data });
	handover_read(uint32_t(address), data);
	bus_hash(g_cpu->fetching() ? 2 : 0, uint32_t(address), data);
	return data;
}

void bus_w8(offs_t address, uint8_t data)
{
	if (g_hdma_recording)
		g_mame_hdma_bus.push_back({ true, uint32_t(address), data });
	handover_write(uint32_t(address), data);
	bus_hash(1, uint32_t(address), data);
	watch('W', uint32_t(address), data);
	tl_record('W', uint32_t(address), data);
	if (ngp_code_copies.count)
		copy_mark(g_running_pc, uint32_t(address));
	if (g_z80_code.given)
		z80_code_mark(g_running_pc, uint32_t(address) & 0xffffff);
	ngp_write8(address, data);
}

// Words and longs on the 8-bit bus: their bytes in order, the lowest address first
uint16_t bus_r16(offs_t address)
{
	const uint8_t low = bus_r8(address);
	return uint16_t(low | (bus_r8(address + 1) << 8));
}

uint32_t bus_r32(offs_t address)
{
	const uint16_t low = bus_r16(address);
	return uint32_t(low) | (uint32_t(bus_r16(address + 2)) << 16);
}

void bus_w16(offs_t address, uint16_t data)
{
	bus_w8(address, uint8_t(data));
	bus_w8(address + 1, uint8_t(data >> 8));
}

void bus_w32(offs_t address, uint32_t data)
{
	bus_w16(address, uint16_t(data));
	bus_w16(address + 2, uint16_t(data >> 16));
}

// ---- what the board asks of the chips (its hooks) ----

// ---- the runtime's TMP95C061 (ngp/tmp95c061.h) beside MAME's ----
// MAME's execute_run calls the four overrides around each instruction: they run MAME's, then the
// runtime's, and compare the chip's state (compare_beside) and the bus's bytes of the micro DMA
// (tlcs900_check_hdma). The internal registers are read and written beside MAME's (runtime_internal_read
// and runtime_internal_write, called by internal_read and internal_write), the ports' writes are kept
// apart and compared, and the registers are compared at the end of every frame (compare_registers).

ngp_tmp95c061 g_runtime_cpu;
std::vector<std::pair<unsigned, uint8_t>> g_mame_port_writes, g_runtime_port_writes;
std::vector<bus_access> g_runtime_hdma_bus;
size_t g_hdma_replay = 0;              // the next of MAME's bytes a read of the runtime's takes
uint64_t g_cpu_reads_unlike = 0, g_cpu_states_unlike = 0, g_cpu_irqs_unlike = 0, g_cpu_dma_unlike = 0,
	g_cpu_registers_unlike = 0, g_cpu_irqs_taken = 0, g_cpu_dma_moves = 0;
std::string g_cpu_first_unlike;

void note_cpu_unlike(uint64_t &count, const std::string &what)
{
	if (!count++ && g_cpu_first_unlike.empty())
		g_cpu_first_unlike = what;
}

// MAME's chip does a step of the time (its timers), a write of one of its registers or a micro DMA first, and then
// the runtime's does it. In between, MAME's is ahead, and it can reach the Z80 from there (port A's TO3 is the Z80's
// IRQ; a micro DMA can write to the board): the sound side then runs, and the Z80's program can raise or clear
// INT5. Both chips take that input there. All that they hold can only be compared when both are done: that
// comparison is put off until then, never left out, and counted. (In the middle, it would also empty the lists of the
// ports' writes, with MAME's write in one and the runtime's still to come in the other.) But by then another input
// of the same part can have hidden what the first one did: a wrong one that raises INT5 too early, before one that
// raises it. So what an input changes is compared as it comes too (compare_input), and counted.
enum chip_part { PART_STEP, PART_WRITE, PART_DMA, PART_NONE };

struct parts_with_inputs
{
	uint64_t inputs, parts;            // how many inputs came in them, and how many parts had any
};

parts_with_inputs g_put_off[PART_NONE] = {};
chip_part g_part = PART_NONE;
uint64_t g_part_inputs = 0;
uint64_t g_inputs_compared = 0;        // in the middle of a part, as they came
// The first input that another one came after in the same part (the one that only compare_input sees): its place,
// counted from 1 as --chips-wrong level and request count, and where it was; 0 and empty if there was none
uint64_t g_first_followed = 0;
std::string g_first_followed_where;

// (a write inside a micro DMA is part of that one: false, and its end does nothing)
bool part_begin(chip_part part)
{
	if (g_part != PART_NONE)
		return false;
	g_part = part;
	g_part_inputs = 0;
	return true;
}

// Both chips have done the part that part_begin said it began: whether any input came in it
bool part_end(bool began)
{
	if (!began)
		return false;
	const bool came = g_part_inputs != 0;
	if (came)
	{
		g_put_off[g_part].inputs += g_part_inputs;
		g_put_off[g_part].parts++;
	}
	g_part = PART_NONE;
	return came;
}

// --chips-wrong KIND N: what the runtime's chip gets wrong, once, at the N-th place of that kind
std::string g_chips_wrong;
uint64_t g_chips_wrong_number = 0, g_chips_wrong_places = 0;

bool chips_wrong(const char *kind)
{
	return g_chips_wrong == kind && ++g_chips_wrong_places == g_chips_wrong_number;
}

// The host's bus hooks: the bytes of MAME's micro DMA, replayed by ngp_tmp95c061_dma; a read takes MAME's
// next read (its writes skipped), which must be of the same address, and every byte is kept in
// g_runtime_hdma_bus to be compared with MAME's whole sequence
uint8_t runtime_bus_read8(uint32_t address)
{
	if (reference_cpu::translated())
		return bus_r8(address);
	while (g_hdma_replay < g_mame_hdma_bus.size() && g_mame_hdma_bus[g_hdma_replay].write)
		g_hdma_replay++;
	uint8_t data = 0;
	if (g_hdma_replay < g_mame_hdma_bus.size())
	{
		const bus_access &entry = g_mame_hdma_bus[g_hdma_replay++];
		if (entry.address == address)
			data = entry.data;
	}
	g_runtime_hdma_bus.push_back({ false, address, data });
	return data;
}

void runtime_bus_write8(uint32_t address, uint8_t data)
{
	if (reference_cpu::translated())
	{
		bus_w8(address, data);
		return;
	}
	g_runtime_hdma_bus.push_back({ true, address, data });
}

uint16_t runtime_bus_read16(uint32_t address)
{
	return uint16_t(runtime_bus_read8(address) | (runtime_bus_read8(address + 1) << 8));
}

uint32_t runtime_bus_read32(uint32_t address)
{
	const uint16_t low = runtime_bus_read16(address);
	return uint32_t(low) | (uint32_t(runtime_bus_read16(address + 2)) << 16);
}

void runtime_bus_write16(uint32_t address, uint16_t data)
{
	runtime_bus_write8(address, uint8_t(data));
	runtime_bus_write8(address + 1, uint8_t(data >> 8));
}

void runtime_bus_write32(uint32_t address, uint32_t data)
{
	runtime_bus_write16(address, uint16_t(data));
	runtime_bus_write16(address + 2, uint16_t(data >> 16));
}

// ngp.cpp binds port A's write only (TO3 to the Z80's IRQ): another port's write reaches nothing
void runtime_port_write(unsigned port, uint8_t data)
{
	if (reference_cpu::translated())
	{
		if (port == NGP_TMP95C061_PORT_A)
			ngp_port_a(data);
		return;
	}
	if (port == NGP_TMP95C061_PORT_A && !chips_wrong("port"))
		g_runtime_port_writes.push_back({ port, data });
}

uint16_t runtime_an_read(unsigned channel)
{
	return channel == 0 ? 0x3ff : 0;
}

static const ngp_tmp95c061_host g_runtime_cpu_host = {
	runtime_port_write,
	nullptr,
	runtime_an_read,
	runtime_bus_read8,
	runtime_bus_read16,
	runtime_bus_read32,
	runtime_bus_write8,
	runtime_bus_write16,
	runtime_bus_write32,
};

// The chip built as MAME's is (main calls it after cpu.start(), and ngp_tmp95c061_reset after cpu.reset():
// the K2GE's reset calls the CPU's lines between the two)
void runtime_cpu_start()
{
	ngp_tmp95c061_init(&g_runtime_cpu, &g_runtime_cpu_host);
}

void runtime_internal_read(uint32_t address, uint8_t data)
{
	const uint8_t runtime = g_machine.m_side_effects_disabled ? ngp_tmp95c061_peek(&g_runtime_cpu, address)
		: ngp_tmp95c061_read(&g_runtime_cpu, address);
	if (runtime != data)
	{
		char text[96];
		std::snprintf(text, sizeof(text), "a read of %02X at %" PRIu64 ": MAME %02X, runtime %02X", unsigned(address),
			now(), data, runtime);
		note_cpu_unlike(g_cpu_reads_unlike, text);
	}
}

void runtime_internal_write(uint32_t address, uint8_t data)
{
	ngp_tmp95c061_write(&g_runtime_cpu, address, data);
}

// A difference of the chips' state: the run's first is described
void describe_unlike(const char *where, const char *name, uint32_t mame, uint32_t runtime)
{
	if (!g_cpu_first_unlike.empty())
		return;
	char text[160];
	std::snprintf(text, sizeof(text), "%s at %" PRIu64 ", %s: MAME %08X, runtime %08X (frame %" PRIu64
		", PC %06X)", where, now(), name, mame, runtime, now() / kFrame, g_cpu->pc());
	g_cpu_first_unlike = text;
}

template <typename Note> void reference_cpu::compare_lines(Note note)
{
	if (uint32_t(m_nmi_state == ASSERT_LINE) != g_runtime_cpu.nmi_state)
		note("nmi_state", uint32_t(m_nmi_state == ASSERT_LINE), g_runtime_cpu.nmi_state);
	static const int lines[5] = { TLCS900_NMI, TLCS900_INT0, TLCS900_INT4, TLCS900_INT5, TLCS900_TIO };
	for (int index = 0; index < 5; index++)
		if (uint32_t(m_level[lines[index]] == ASSERT_LINE) != g_runtime_cpu.level[index])
			note("level", uint32_t(m_level[lines[index]] == ASSERT_LINE), g_runtime_cpu.level[index]);
	if (!m_check_irqs && g_runtime_cpu.check_irqs)
		note("check_irqs", 0, 1);
}

void reference_cpu::compare_input(int mame, int runtime)
{
	static const char *const where[PART_NONE] = { "an input in the middle of a step",
		"an input in the middle of a register's write", "an input in the middle of a micro DMA" };
	// INT0's request in INTE0AD, and INT4's and INT5's in INTE45 (the A/D's and the timers' can already be in one
	// chip only). A step touches none of them; a write of these registers reaches no input; and a micro DMA
	// only clears its request after its move, which is what reaches one
	static const uint8_t requests[2] = { 0x08, 0x88 };
	const bool wrong = chips_wrong("request");
	bool unlike = false;
	auto note = [&unlike](const char *name, uint32_t of_mame, uint32_t of_runtime) {
		describe_unlike(where[g_part], name, of_mame, of_runtime);
		unlike = true;
	};
	compare_lines(note);
	const bool kept = g_machine.m_side_effects_disabled;
	g_machine.m_side_effects_disabled = true;
	for (int index = 0; index < 2; index++)
	{
		const address_map::entry *entry = g_internal[0x70 + index];
		const uint8_t of_mame = uint8_t((entry && entry->read ? entry->read(0x70 + index - entry->start) : 0)
			& requests[index]);
		const uint8_t of_runtime = uint8_t((g_runtime_cpu.int_reg[index] & requests[index])
			^ (wrong && index == 1 ? 0x80 : 0));
		if (of_mame != of_runtime)
			note("a line's request", of_mame, of_runtime);
	}
	g_machine.m_side_effects_disabled = kept;
	if (mame != runtime)
		note("timer 0's changes", uint32_t(mame), uint32_t(runtime));
	if (g_part_inputs > 1 && !g_first_followed)
	{
		// The input before this one, of the same part, was followed: only its comparison as it came sees it
		char text[120];
		std::snprintf(text, sizeof(text), "%s at %" PRIu64 " (frame %" PRIu64 ")", where[g_part], now(),
			now() / kFrame);
		g_first_followed = g_inputs_compared;
		g_first_followed_where = text;
	}
	g_inputs_compared++;
	if (unlike)
		g_cpu_states_unlike++;
}

void reference_cpu::compare_beside(const char *where)
{
	// A call with differences counts once
	bool unlike = false;
	auto note = [where, &unlike](const char *name, uint32_t mame, uint32_t runtime) {
		describe_unlike(where, name, mame, runtime);
		unlike = true;
	};
	if (m_timer_pre != g_runtime_cpu.timer_pre)
		note("timer_pre", m_timer_pre, g_runtime_cpu.timer_pre);
	for (int index = 0; index < 6; index++)
		if (m_timer_8[index] != g_runtime_cpu.timer_8[index])
			note("timer_8", m_timer_8[index], g_runtime_cpu.timer_8[index]);
	for (int index = 0; index < 4; index++)
		if (m_timer_change[index] != g_runtime_cpu.timer_change[index])
			note("timer_change", uint32_t(m_timer_change[index]), uint32_t(g_runtime_cpu.timer_change[index]));
	if (m_ad_cycles_left != g_runtime_cpu.ad_cycles_left)
		note("ad_cycles_left", uint32_t(m_ad_cycles_left), uint32_t(g_runtime_cpu.ad_cycles_left));
	compare_lines(note);
	g_machine.m_side_effects_disabled = true;
	for (int index = 0; index < NGP_TMP95C061_INT_REGS; index++)
	{
		const address_map::entry *entry = g_internal[0x70 + index];
		const uint8_t mame = entry && entry->read ? entry->read(0x70 + index - entry->start) : 0;
		if (mame != g_runtime_cpu.int_reg[index])
			note("int_reg", mame, g_runtime_cpu.int_reg[index]);
	}
	g_machine.m_side_effects_disabled = false;
	if (g_mame_port_writes != g_runtime_port_writes)
		note("the ports' writes (their count)", uint32_t(g_mame_port_writes.size()),
			uint32_t(g_runtime_port_writes.size()));
	g_mame_port_writes.clear();
	g_runtime_port_writes.clear();
	if (unlike)
		g_cpu_states_unlike++;
}

void reference_cpu::compare_after(const char *where, bool step, bool input_came)
{
	const bool wrong = (step && chips_wrong("step")) || (input_came && chips_wrong("input"));
	if (wrong)
		g_runtime_cpu.timer_pre ^= 8;
	compare_beside(where);
	if (wrong)
		g_runtime_cpu.timer_pre ^= 8;
}

void reference_cpu::execute_set_input(int line, int state)
{
	const int runtime_line = line == TLCS900_NMI ? NGP_TMP95C061_NMI : line == TLCS900_INT0 ? NGP_TMP95C061_INT0
		: line == TLCS900_INT4 ? NGP_TMP95C061_INT4 : line == TLCS900_INT5 ? NGP_TMP95C061_INT5
		: line == TLCS900_TIO ? NGP_TMP95C061_TIO : -1;
	const bool known = runtime_line >= 0;
#ifdef NGP_TRANSLATED
	if (translated())
	{
		// Only the runtime's chip, which the translated program runs on
		if (!known)
			g_runtime_cpu.check_irqs = 1;
		else if (ngp_tmp95c061_set_input(&g_runtime_cpu, runtime_line, state == ASSERT_LINE))
			g_tr.halted = 0;
		return;
	}
#endif
	const bool opposite = g_part != PART_NONE && chips_wrong("level");
	const int mame_changes = m_timer_change[0], runtime_changes = g_runtime_cpu.timer_change[0];
	const int released = runtime_line < 0 ? 0
		: ngp_tmp95c061_set_input(&g_runtime_cpu, runtime_line, (state == ASSERT_LINE) != opposite);
	if (runtime_line < 0)
		g_runtime_cpu.check_irqs = 1;
	const int kept = m_halted;
	m_halted = 1;
	tmp95c061_device::execute_set_input(line, state);
	const bool mame_released = m_halted == 0;
	m_halted = mame_released ? 0 : kept;
	if (known && released != (mame_released ? 1 : 0))
		note_cpu_unlike(g_cpu_states_unlike, "an input: HALT released by one chip and not the other");
	if (g_part != PART_NONE)
	{
		g_part_inputs++;               // (everything is compared at the end of the part)
		compare_input(m_timer_change[0] - mame_changes, g_runtime_cpu.timer_change[0] - runtime_changes);
	}
	else
		compare_beside("an input");
}

// The first of the four after an instruction: --check-translated compares it here, before the A/D's end can set
// check_irqs (translated.hxx)
void reference_cpu::tlcs900_handle_ad()
{
	g_running_pc = NGP_COPY_NO_PC;
	tl_end();
	if (g_frames_now && !g_passing_time)
		return;                        // frame timing: an instruction takes no time
	tmp95c061_device::tlcs900_handle_ad();
}

void reference_cpu::tlcs900_handle_timers()
{
	if (g_frames_now && !g_passing_time)
	{
		compare_beside("an instruction");
		return;
	}
	const bool began = part_begin(PART_STEP);
	tmp95c061_device::tlcs900_handle_timers();
	ngp_tmp95c061_run(&g_runtime_cpu, m_cycles);
	const bool input_came = part_end(began);
	compare_after(input_came ? "a step with an input in it" : "an instruction", true, input_came);
}

void reference_cpu::tlcs900_check_hdma()
{
	for (int channel = 0; channel < 4; channel++)
	{
		g_runtime_cpu.dmas[channel] = m_dmas[channel].d;
		g_runtime_cpu.dmad[channel] = m_dmad[channel].d;
		g_runtime_cpu.dmac[channel] = m_dmac[channel].w.l;
		g_runtime_cpu.dmam[channel] = m_dmam[channel].b.l;
	}
	const int kept = m_cycles;
	g_mame_hdma_bus.clear();
	g_hdma_recording = true;
	const bool began = part_begin(PART_DMA);
	tmp95c061_device::tlcs900_check_hdma();
	g_hdma_recording = false;
	g_runtime_hdma_bus.clear();
	g_hdma_replay = 0;
	const int cycles = ngp_tmp95c061_dma(&g_runtime_cpu, (m_sr.b.h >> 4) & 7);
	if (cycles != m_cycles - kept || g_runtime_hdma_bus != g_mame_hdma_bus)
		note_cpu_unlike(g_cpu_dma_unlike, "the micro DMA: the cycles or the bus's bytes");
	if (cycles > 0)
		g_cpu_dma_moves++;
	const bool input_came = part_end(began);
	compare_after(input_came ? "a micro DMA with an input in it" : "the micro DMA", false, input_came);
}

void reference_cpu::tlcs900_check_irqs()
{
	ngp_tmp95c061_irq irq = {};
	const bool runtime_pending = ngp_tmp95c061_pending(&g_runtime_cpu, (m_sr.b.h >> 4) & 7, &irq);
	const int kept_cycles = m_cycles;
	const int kept_iff = (m_sr.b.h >> 4) & 7;
	tmp95c061_device::tlcs900_check_irqs();
	const bool mame_taken = m_cycles > kept_cycles;
	if (mame_taken)
		handover_interrupt(runtime_pending ? irq.vector : 0xffu);
	if (runtime_pending)
	{
		ngp_tmp95c061_acknowledge(&g_runtime_cpu, &irq);
		g_cpu_irqs_taken++;
		g_machine.m_side_effects_disabled = true;
		const uint32_t vector = bus_r32(0xffff00 + irq.vector);
		g_machine.m_side_effects_disabled = false;
		const int new_iff = (m_sr.b.h >> 4) & 7;
		if (!mame_taken || m_pc.d != vector || new_iff != (irq.level == NGP_TMP95C061_KEEP_IFF ? kept_iff : irq.level))
			note_cpu_unlike(g_cpu_irqs_unlike, "an interrupt: MAME's, the runtime's, or the PC or the IFF");
	}
	else if (mame_taken)
		note_cpu_unlike(g_cpu_irqs_unlike, "an interrupt: MAME took one, the runtime did not");
	compare_beside("an interrupt check");
	g_runtime_cpu.check_irqs = 0;
}

void reference_cpu::compare_registers(uint64_t frame)
{
	if (translated())
		return;
	g_machine.m_side_effects_disabled = true;
	for (uint32_t offset = 0; offset < 0x80; offset++)
	{
		if (offset >= 0x60 && offset <= 0x67)
			continue;
		const address_map::entry *entry = g_internal[offset];
		const uint8_t mame = entry && entry->read ? entry->read(offset - entry->start) : 0;
		const uint8_t runtime = ngp_tmp95c061_peek(&g_runtime_cpu, offset);
		if (mame != runtime)
		{
			char text[96];
			std::snprintf(text, sizeof(text), "a register at the end of frame %" PRIu64 ", %02X: MAME %02X, runtime %02X",
				frame, unsigned(offset), mame, runtime);
			note_cpu_unlike(g_cpu_registers_unlike, text);
			break;
		}
	}
	g_machine.m_side_effects_disabled = false;
}

// The TMP95C061's own registers (000000-00007F), through its internal map; the runtime's are read and written
// beside them
uint8_t internal_read(uint32_t address)
{
	// With the translated program, the runtime's chip alone
	if (reference_cpu::translated())
		return g_machine.m_side_effects_disabled ? ngp_tmp95c061_peek(&g_runtime_cpu, address)
			: ngp_tmp95c061_read(&g_runtime_cpu, address);
	const address_map::entry *entry = g_internal[address];
	const uint8_t data = entry && entry->read ? entry->read(address - entry->start) : 0;
	runtime_internal_read(address, data);
	return data;
}

void internal_write(uint32_t address, uint8_t data)
{
	if (reference_cpu::translated())
	{
		ngp_tmp95c061_write(&g_runtime_cpu, address, data);
		return;
	}
	const address_map::entry *entry = g_internal[address];
	const bool began = part_begin(PART_WRITE);
	if (entry && entry->write)
		entry->write(address - entry->start, data);
	runtime_internal_write(address, data);
	if (part_end(began))
		g_cpu->compare_after("a register's write with an input in it", false, true);
}

// The sound side, at the present
void psg_write(uint8_t data)
{
	ns_psg_write(now(), data);
}

void psg_enable(int on)
{
	ns_psg_enable(now(), on);
}

void dac_write(unsigned which, uint8_t data)
{
	ns_dac_write(now(), int(which), data);
}

void z80_run(int run)
{
	if (run)
		ns_z80_start(now());
	else
		ns_z80_stop(now());
}

void z80_nmi()
{
	ns_z80_nmi(now());
}

void z80_irq()
{
	ns_z80_irq(now());
}

// The power button's NMI, when the board lets it through (MAME's ngp_state::power_callback)
void power_nmi(int asserted)
{
	g_cpu->set_input_line(TLCS900_NMI, asserted ? ASSERT_LINE : CLEAR_LINE);
}

// ---- the lines between the chips ----

// A call of one of the K2GE's lines: when, and the state it was called with. MAME's calls and the runtime's
// are kept apart and compared at the end of every frame
struct line_call
{
	uint64_t time;
	int state;
	bool operator==(const line_call &other) const { return time == other.time && state == other.state; }
};
std::vector<line_call> g_mame_vblank, g_mame_hblank, g_runtime_vblank, g_runtime_hblank;

void vblank_pin(int state)
{
	g_mame_vblank.push_back({ now(), state });
	g_cpu->set_input_line(TLCS900_INT4, state ? ASSERT_LINE : CLEAR_LINE);
}

void hblank_pin(int state)
{
	g_mame_hblank.push_back({ now(), state });
	g_cpu->set_input_line(TLCS900_TIO, state ? ASSERT_LINE : CLEAR_LINE);
}

// The runtime's K2GE registers (ngp/k2ge.h) beside MAME's: its own 16 KB, which every write of the CPU reaches
// as it reaches MAME's; every read is compared with MAME's, and the memories and the lines' calls at the end of
// every frame
uint8_t g_runtime_k2ge[NGP_K2GE_SIZE];
uint64_t g_runtime_reads_unlike = 0, g_runtime_memory_unlike = 0, g_runtime_calls_unlike = 0;
std::string g_runtime_first_register_unlike;

void note_register_unlike(uint64_t &count, const std::string &what)
{
	if (!count++ && g_runtime_first_register_unlike.empty())
		g_runtime_first_register_unlike = what;
}

void board_cpu_line(unsigned line, int state);

uint8_t k2ge_read(uint32_t offset)
{
	if (g_runtime_board_on)
		return ngp_k2ge_read(g_runtime_k2ge, offset & 0x3fff, ngp_console_line(), ngp_console_dot());
	const uint8_t data = nv_read(offset);
	const uint64_t time = now() % kFrame;
	const uint8_t runtime = ngp_k2ge_read(g_runtime_k2ge, offset, unsigned(time / kLine), unsigned(time % kLine));
	if (runtime != data)
	{
		char text[96];
		std::snprintf(text, sizeof(text), "a read of %04X at %" PRIu64 ": MAME %02X, runtime %02X", unsigned(offset),
			now(), data, runtime);
		note_register_unlike(g_runtime_reads_unlike, text);
	}
	return data;
}

void k2ge_write(uint32_t offset, uint8_t data)
{
	if (g_runtime_board_on)
	{
		// the runtime's K2GE alone: a write to 000 calls VBLANK (the TMP95C061's INT4)
		const int call = ngp_k2ge_write(g_runtime_k2ge, offset & 0x3fff, data);
		if (call != NGP_K2GE_NO_CALL)
			board_cpu_line(NGP_TMP95C061_INT4, call);
		return;
	}
	nv_write(offset, data);
	const int call = ngp_k2ge_write(g_runtime_k2ge, offset, data);
	if (call != NGP_K2GE_NO_CALL)
		g_runtime_vblank.push_back({ now(), call });
}

// The calls up to 'time' of a line, MAME's against the runtime's; those compared are dropped
bool same_calls(std::vector<line_call> &mame, std::vector<line_call> &runtime, uint64_t time)
{
	auto due = [time](const line_call &call) { return call.time <= time; };
	const auto mame_end = std::find_if_not(mame.begin(), mame.end(), due);
	const auto runtime_end = std::find_if_not(runtime.begin(), runtime.end(), due);
	const bool same = std::equal(mame.begin(), mame_end, runtime.begin(), runtime_end);
	mame.erase(mame.begin(), mame_end);
	runtime.erase(runtime.begin(), runtime_end);
	return same;
}

void compare_runtime_registers(uint64_t frame, uint64_t time)
{
	if (std::memcmp(nv_memory(), g_runtime_k2ge, NGP_K2GE_SIZE))
	{
		size_t offset = 0;
		while (nv_memory()[offset] == g_runtime_k2ge[offset])
			offset++;
		char text[96];
		std::snprintf(text, sizeof(text), "the memory at the end of frame %" PRIu64 ", first at %04zX", frame, offset);
		note_register_unlike(g_runtime_memory_unlike, text);
	}
	const bool vblank = same_calls(g_mame_vblank, g_runtime_vblank, time);
	const bool hblank = same_calls(g_mame_hblank, g_runtime_hblank, time);
	if (!vblank || !hblank)
		note_register_unlike(g_runtime_calls_unlike, "the " + std::string(vblank ? "HBLANK" : "VBLANK")
			+ " calls of frame " + std::to_string(frame));
}

void int5(int state)
{
	g_cpu->set_input_line(TLCS900_INT5, state ? ASSERT_LINE : CLEAR_LINE);
}

#ifdef NGP_RAM_IMAGE
// The game's C keeps variables of the work RAM in its own memory (ram_image.c, generated): the RAM's image of them,
// taken at the hand-over, written before a frame's hashes and junk after, so that a read of one by address shows
extern "C" {
void ngp_ram_image_load(void);
void ngp_ram_image_write(void);
void ngp_ram_image_poison(void);
void ngp_ram_image_poke(uint32_t address, uint8_t value);
}
#endif

void script_poke(void *context, uint32_t address, uint8_t value)
{
	(void)context;
	if (address >= 0x4000 && address < 0x7000)
	{
		if (ngp_code_copies.count)
			copy_mark(NGP_COPY_NO_PC, address);
		ngp_board.main_ram[address - 0x4000] = value;
#ifdef NGP_RAM_IMAGE
		ngp_ram_image_poke(address, value);
#endif
	}
	else if (address >= 0x7000 && address < 0x8000)
	{
		z80_code_mark(NGP_COPY_NO_PC, address);
		ngp_board.sound_ram[address - 0x7000] = value;
	}
}

// --boot: the BIOS's boot in C put in place of the BIOS's at the hand-over
#include "boot.hxx"

// ---- running ----

std::ofstream g_log;                  // --log: every instruction of the frames --log-frames names
uint64_t g_log_first = 0, g_log_last = 0;

// --jumps: where each JP or CALL through a register went, when it was taken. Those are the ones whose
// memory operand is a register's (the prefixes B0-BF and F3-F5: (r), (r+d8), (r+d16), (r+r8), (r+r16),
// (-r), (r+)); with an address in it (F0-F2) the target is in the instruction.
std::set<std::pair<uint32_t, uint32_t>> g_jumps;
bool g_record_jumps = false;

struct pending_jump
{
	bool waiting = false;
	uint32_t from = 0;        // the jump's address
	uint32_t next = 0;        // the instruction after it, where it goes when it is not taken
	uint32_t sp = 0;          // XSP before it (for a RET, as after it)
	bool always = false;      // its condition is T: going to the instruction after it is a jump there too
};
pending_jump g_pending_jump;

// By address, in the cartridge and the BIOS (RAM's code can change): a JP or CALL through a register's
// length, or 0 for any other instruction
std::unordered_map<uint32_t, uint32_t> g_jump_lengths;

uint32_t computed_jump_length(uint32_t pc)
{
	g_machine.m_side_effects_disabled = true;
	const uint8_t first = bus_r8(pc);
	g_machine.m_side_effects_disabled = false;
	if ((first < 0xb0 || first > 0xbf) && (first < 0xf3 || first > 0xf5))
		return 0;
	const bool lasting = pc >= 0x200000;
	if (lasting)
	{
		const auto found = g_jump_lengths.find(pc);
		if (found != g_jump_lengths.end())
			return found->second;
	}
	uint32_t length = 0;
	const std::string text = g_cpu->disassemble(pc, bus_r8, &length);
	if (text.rfind("jp ", 0) != 0 && text.rfind("call ", 0) != 0)
		length = 0;
	if (lasting)
		g_jump_lengths[pc] = length;
	return length;
}

// A RET (0E) of the BIOS's
bool bios_ret(uint32_t pc)
{
	g_machine.m_side_effects_disabled = true;
	const uint8_t first = bus_r8(pc);
	g_machine.m_side_effects_disabled = false;
	return first == 0x0e;
}

// The jump waiting has ended at 'pc'. An interrupt taken between the two pushed the PC and SR (6 bytes, on
// top of the 4 a CALL pushes; tmp95c061.cpp's tlcs900_check_irqs) and 'pc' is its handler's: the PC it
// pushed is where the jump went.
void end_jump(uint32_t pc)
{
	g_pending_jump.waiting = false;
	const uint32_t sp = g_cpu->sp();
	uint32_t to = pc;
	if (int64_t(g_pending_jump.sp) - int64_t(sp) >= 6)
	{
		g_machine.m_side_effects_disabled = true;
		to = bus_r32(sp + 2) & 0xffffff;
		g_machine.m_side_effects_disabled = false;	}
	if (to != g_pending_jump.next || g_pending_jump.always)
		g_jumps.emplace(g_pending_jump.from, to);
}

[[noreturn]] void functions_run();
[[noreturn]] void decompiled_run();
void decompiled_sound_use();

// --handover-run: the time and the runtime's chips before the cartridge's first instruction runs, once
std::string g_handover_run_path;
bool g_handover_run_done = false;

void handover_run()
{
	if (g_handover_run_done || g_handover_run_path.empty())
		return;
	g_handover_run_done = true;
	ngp_t6w28 t6w28;
	uint64_t samples = 0;
	ns_t6w28_state(&t6w28, &samples);
	if (!ngp_write_handover_values(g_handover_run_path.c_str(), now(), g_next_second, &g_runtime_cpu, &t6w28, samples))
		throw std::runtime_error("the hand-over's run cannot be written to " + g_handover_run_path);
}

// --banks: the register banks (the SR's RFP) each instruction ran with from the hand-over on (--timing frames),
// by address: bit n for bank n
bool g_record_banks = false;
std::unordered_map<uint32_t, uint8_t> g_banks;

// --power-off: the instructions where the console goes off, and the first of them run from the hand-over on
std::set<uint32_t> g_power_off;
bool g_handed_over = false;
uint64_t g_power_off_frame = 0;       // the frame that was running, or 0
uint32_t g_power_off_pc = 0;

void on_instruction(offs_t pc)
{
	pc &= 0xffffff;
	if (pc == g_entry)
	{
		g_handed_over = true;
		copies_at_handover();
		handover_state();
		handover_run();
	}
	// --timing frames: MAME's core is stopped before the cartridge's first instruction runs (caught in
	// run_cpu_until), where the frame timing begins
	if (g_frame_timing && !g_frames_now && pc == g_entry)
		throw handover_reached{};
	tl_begin(pc);
	handover_instruction(pc);
	boot_instruction();
	g_executed[pc >> 3] |= uint8_t(1u << (pc & 7));
	if (g_record_banks && g_frames_now)     // (from the hand-over: the BIOS's boot runs in its own banks)
		g_banks[pc] |= uint8_t(1u << ((g_cpu->sr_now() >> 8) & 3));
	g_instructions++;
	g_instruction_pc = g_running_pc = pc;
	if (!g_power_off.empty() && g_handed_over && !g_power_off_frame && g_power_off.count(pc))
	{
		g_power_off_frame = g_frame;
		g_power_off_pc = pc;
	}
	if (g_pending_jump.waiting)
		end_jump(pc);
	if (g_record_jumps)
	{
		if (const uint32_t length = computed_jump_length(pc))
		{
			// (the condition is the low nibble of the instruction's last byte: 8 is T)
			g_machine.m_side_effects_disabled = true;
			const bool always = (bus_r8((pc + length - 1) & 0xffffff) & 0x0f) == 0x08;
			g_machine.m_side_effects_disabled = false;
			g_pending_jump = { true, pc, (pc + length) & 0xffffff, g_cpu->sp(), always };
		}
		else if (pc >= 0xff0000 && bios_ret(pc))
			// a RET of the BIOS's: where it goes (its handlers return into the game's vectors, which they push)
			g_pending_jump = { true, pc, 0x1000000, g_cpu->sp() + 4, true };
	}
	if (g_log.is_open() && g_frame >= g_log_first && g_frame <= g_log_last)
	{
		char text[48];
		std::snprintf(text, sizeof(text), "%" PRIu64 " %06X  ", g_frame, pc);
		g_log << text << g_cpu->disassemble(pc, bus_r8) << '\n';
	}
}

bool reference_cpu::halted_now() const
{
#ifdef NGP_TRANSLATED
	if (translated())
		return g_tr.halted != 0;
#endif
	return m_halted != 0;
}

bool reference_cpu::check_pending() const
{
#ifdef NGP_TRANSLATED
	if (translated())
		return g_tr.check_irqs || g_runtime_cpu.check_irqs;
#endif
	return m_check_irqs != 0;
}

void reference_cpu::pass_time(int cycles)
{
	g_passing_time = true;
#ifdef NGP_TRANSLATED
	if (translated())
	{
		tr_pass_time(cycles);
		g_passing_time = false;
		return;
	}
#endif
	m_cycles = cycles;
	tlcs900_handle_ad();
	tlcs900_handle_timers();
	tlcs900_check_hdma();
	g_passing_time = false;
}

// --timing frames: the program runs an instruction at a time in no time until it waits (it takes the branch back
// of a frame wait, or is in HALT); then a step of the time passes (NGP_FRAMES_STEP, cut at 'time'), and the
// program goes on: the loop tests again, HALT goes on until a step leaves the core interrupts to check
bool g_waiting = false;
uint64_t g_frame_waits_taken = 0, g_frame_steps = 0;

void run_frames_until(uint64_t time)
{
	uint64_t instructions = 0;
	while (g_cpu_time < time)
	{
		if (g_cpu->halted_now() ? g_cpu->check_pending() : !g_waiting)
		{
			g_cpu->run(1);
			const uint32_t ran = g_instruction_pc;
			if (ngp_frame_wait_at(ran) && (g_cpu->pc() & 0xffffff) < ran)
			{
				g_waiting = true;
				g_frame_waits_taken++;
			}
			if (++instructions > 20000000)
			{
				char text[96];
				std::snprintf(text, sizeof(text), "20000000 instructions with no time passing (no frame wait): at %06X",
					unsigned(g_cpu->pc() & 0xffffff));
				throw std::runtime_error(text);
			}
			continue;
		}
		const uint64_t step = std::min<uint64_t>(NGP_FRAMES_STEP, time - g_cpu_time);
		g_cpu->pass_time(int(step));
		g_cpu_time += step;
		g_frame_steps++;
		g_waiting = false;
		instructions = 0;
	}
}

// Runs the TMP95C061 until it reaches 'time' (it ends past it by what is left of its last instruction)
void run_cpu_until(uint64_t time)
{
	if (g_frames_now)
	{
		run_frames_until(time);
		return;
	}
	if (g_cpu_time >= time)
		return;
	g_slice_start = g_cpu_time;
	g_slice_budget = int(time - g_cpu_time);
	g_in_slice = true;
	int ran = 0;
	bool handed_over = false;
	try
	{
		ran = g_cpu->run(g_slice_budget);
	}
	catch (const handover_reached &)
	{
		handed_over = true;
	}
	if (handed_over)
	{
		// --timing frames: MAME's core stopped before the cartridge's first instruction, at the time its slice
		// had reached; from there the program runs with frame timing (with --run-functions the program's
		// functions take over, and run to the end of the run: functions_run never comes back)
		g_in_slice = false;
		g_cpu_time = g_slice_start + uint64_t(g_slice_budget - g_cpu->cycles_left());
		g_frames_now = true;
		if (g_fn_run)
			functions_run();
		if (g_dc_run)
			decompiled_run();
		run_frames_until(time);
		return;
	}
	g_in_slice = false;
	g_cpu_time = g_slice_start + uint64_t(ran);
}

// Runs the console up to 'time': the TMP95C061 and the Z80 up to each event before it, and the event
// The runtime's K2GE (ngp/k2ge.h) beside MAME's: at the start of every line, when MAME's timer_callback runs, it
// starts the line on its own memory (the status, the window at line 0, the lines' calls) and draws the line
// before it from that memory; the frames' pens are compared when they end
ngp_k2ge_window g_window = {};
std::vector<uint8_t> g_runtime_pens(size_t(NV_WIDTH) * NV_HEIGHT);
uint64_t g_runtime_lines_unlike = 0;
std::string g_runtime_first_unlike;

void runtime_line(uint64_t time)
{
	const unsigned line = unsigned((time % kFrame) / kLine);
	ngp_k2ge_calls calls;
	ngp_k2ge_line_start(g_runtime_k2ge, line, &g_window, &calls);
	if (calls.vblank != NGP_K2GE_NO_CALL)
		g_runtime_vblank.push_back({ time, calls.vblank });
	if (calls.hblank != NGP_K2GE_NO_CALL)
		g_runtime_hblank.push_back({ time, calls.hblank });
	if (calls.hblank_off)
		g_runtime_hblank.push_back({ time + NGP_K2GE_HBLANK_OFF, 0 });
	if (line >= 1 && line <= NGP_K2GE_HEIGHT)
		ngp_k2ge_draw_line(g_runtime_k2ge, &g_window, line - 1, &g_runtime_pens[size_t(line - 1) * NV_WIDTH]);
}

// --runtime-board: the picture from the runtime's pens, each through the palette as it is now (MAME's pen_color
// at the frame's end)
void runtime_picture(uint8_t *rgb)
{
	for (size_t index = 0; index < size_t(NV_WIDTH) * NV_HEIGHT; index++)
	{
		const uint32_t colour = ngp_k2ge_rgb(ngp_k2ge_pen_colour(g_runtime_k2ge, g_runtime_pens[index]));
		rgb[index * 3 + 0] = uint8_t(colour >> 16);
		rgb[index * 3 + 1] = uint8_t(colour >> 8);
		rgb[index * 3 + 2] = uint8_t(colour);
	}
}

void compare_runtime_picture(uint64_t frame)
{
	std::vector<uint16_t> pens(size_t(NV_WIDTH) * NV_HEIGHT);
	nv_pens(pens.data());
	for (unsigned line = 0; line < NV_HEIGHT; line++)
		for (unsigned x = 0; x < NV_WIDTH; x++)
			if (pens[line * NV_WIDTH + x] != g_runtime_pens[line * NV_WIDTH + x])
			{
				if (!g_runtime_lines_unlike++)
					g_runtime_first_unlike = "frame " + std::to_string(frame) + ", line " + std::to_string(line)
						+ ", x " + std::to_string(x);
				break;
			}
}

// The console's events at 'next' (a line's start, the end of an HBLANK, a second of the clock), the Z80 and the
// sound chips brought up to it first
void fire_events(uint64_t next, bool line_starts)
{
	ns_run_until(next);
	g_in_event = true;
	nv_fire(next, &g_event_time);
	if (line_starts)
		runtime_line(next);
	if (g_next_second <= next)
	{
		g_event_time = g_next_second;
		ngp_clock_second();
		g_next_second += kClock;
	}
	g_in_event = false;
}

// The event run_until is running the TMP95C061 up to, and whether a line starts there (--run-functions takes over
// from them)
uint64_t g_until_next = 0;
bool g_until_line_starts = false;

void run_until(uint64_t time)
{
	for (;;)
	{
		const uint64_t next = std::min({ nv_next_event(), g_next_second, time });
		const bool line_starts = nv_next_event() == next && next % kLine == 0;
		g_until_next = next;
		g_until_line_starts = line_starts;
		run_cpu_until(next);
		fire_events(next, line_starts);
		if (next >= time)
			return;
	}
}

// --run-functions: the program's functions own the run from the hand-over on
#include "functions.hxx"
// --run-decompiled: the game's decompiled C owns the run from the hand-over on
#include "decompiled.hxx"

// ---- the outputs (mdref's forms) ----

uint64_t fnv(uint64_t hash, const void *data, size_t size)
{
	const uint8_t *bytes = static_cast<const uint8_t *>(data);
	for (size_t index = 0; index < size; index++)
		hash = (hash ^ bytes[index]) * 0x100000001b3ull;
	return hash;
}

// The console's state: the TMP95C061's registers, its memories, the K2GE's, the I/O, the game's save area
// (the board's first 16 KB from GAME_SAVE_BASE; not the BIOS's bytes after it, as the hashes always were). The
// SR is STATE_GENFLAGS: MAME's core adds no TLCS900_SR entry, which read 0 until 27-11-2026
// --state-skip FIRST LAST: bytes of the work RAM the state hash leaves out (none: FIRST > LAST)
uint32_t g_state_skip_first = 1, g_state_skip_last = 0;
// --sound-state-skip: the Z80's stack in the shared RAM (its 0000-0FFF), out of both hashes, and its registers
uint32_t g_sound_skip_first = 1, g_sound_skip_last = 0;

uint64_t state_hash()
{
	static const int registers[] = { TLCS900_PC, STATE_GENFLAGS, TLCS900_XWA0, TLCS900_XBC0, TLCS900_XDE0,
		TLCS900_XHL0, TLCS900_XWA1, TLCS900_XBC1, TLCS900_XDE1, TLCS900_XHL1, TLCS900_XWA2, TLCS900_XBC2,
		TLCS900_XDE2, TLCS900_XHL2, TLCS900_XWA3, TLCS900_XBC3, TLCS900_XDE3, TLCS900_XHL3, TLCS900_XIX,
		TLCS900_XIY, TLCS900_XIZ, TLCS900_XNSP, TLCS900_XSSP };
	uint64_t hash = 0xcbf29ce484222325ull;
	// (--copied-code: the bytes the copies left are 0. From the hand-over on with --run-decompiled there are none of
	// the original's, and the C has left its zeros)
	uint8_t taken[sizeof(ngp_board.main_ram)];
	const uint8_t *ram = ngp_board.main_ram;
	if (ngp_code_copies.count)
	{
		ngp_copy_marks_take(&g_copy_marks, ngp_board.main_ram, taken);
		ram = taken;
	}
	// (--state-skip, the comparison with the decompiled C: no CPU's registers, which the C keeps in its variables)
	for (int index : registers)
	{
		if (g_state_skip_first <= g_state_skip_last)
			break;
#ifdef NGP_TRANSLATED
		const uint32_t value = g_tr_active ? tr_state_value(index) : uint32_t(g_cpu->state_value(index));
#else
		const uint32_t value = g_cpu->state_value(index);
#endif
		hash = fnv(hash, &value, sizeof(value));
	}
	if (g_state_skip_first <= g_state_skip_last)
	{
		// --state-skip: the work RAM but FIRST-LAST (the stack, which the decompiled program keeps in its C)
		const size_t first = g_state_skip_first - 0x4000, after = g_state_skip_last + 1 - 0x4000;
		hash = fnv(hash, ram, first);
		hash = fnv(hash, ram + after, sizeof(ngp_board.main_ram) - after);
	}
	else
		hash = fnv(hash, ram, sizeof(ngp_board.main_ram));
	const uint8_t *sound_ram = hashed_sound_ram();
	if (g_sound_skip_first <= g_sound_skip_last)
	{
		hash = fnv(hash, sound_ram, g_sound_skip_first);
		hash = fnv(hash, sound_ram + g_sound_skip_last + 1, sizeof(ngp_board.sound_ram) - (g_sound_skip_last + 1));
	}
	else
		hash = fnv(hash, sound_ram, sizeof(ngp_board.sound_ram));
	hash = fnv(hash, ngp_board.io, sizeof(ngp_board.io));
	hash = fnv(hash, g_runtime_board_on ? g_runtime_k2ge : nv_memory(), 0x4000);
	hash = fnv(hash, ngp_board.save, 0x4000);
	hash = fnv(hash, &ngp_board.flash_writes, sizeof(ngp_board.flash_writes));
	return ngp_copies_hash(&ngp_code_copies, hash);
}

std::vector<uint8_t> g_picture(size_t(NV_WIDTH) * NV_HEIGHT * 3);

void write_bmp(const std::string &path)
{
	const int row = (NV_WIDTH * 3 + 3) & ~3;
	const uint32_t size = 54 + uint32_t(row) * NV_HEIGHT;
	std::vector<uint8_t> file(size, 0);
	auto put32 = [&](size_t at, uint32_t value) { for (int byte = 0; byte < 4; byte++) file[at + byte] = uint8_t(value >> (8 * byte)); };
	file[0] = 'B';
	file[1] = 'M';
	put32(2, size);
	put32(10, 54);
	put32(14, 40);
	put32(18, uint32_t(NV_WIDTH));
	put32(22, uint32_t(NV_HEIGHT));
	file[26] = 1;
	file[28] = 24;
	for (int y = 0; y < NV_HEIGHT; y++)
		for (int x = 0; x < NV_WIDTH; x++)
		{
			const uint8_t *pixel = &g_picture[(size_t(y) * NV_WIDTH + size_t(x)) * 3];
			uint8_t *out = &file[54 + size_t(NV_HEIGHT - 1 - y) * size_t(row) + size_t(x) * 3];
			out[0] = pixel[2];
			out[1] = pixel[1];
			out[2] = pixel[0];
		}
	std::ofstream out(path, std::ios::binary);
	out.write(reinterpret_cast<const char *>(file.data()), std::streamsize(file.size()));
}

void write_wav(const std::string &path, const std::vector<int16_t> &samples, uint32_t rate)
{
	std::vector<uint8_t> file(44 + samples.size() * 2, 0);
	auto put32 = [&](size_t at, uint32_t value) { for (int byte = 0; byte < 4; byte++) file[at + byte] = uint8_t(value >> (8 * byte)); };
	auto put16 = [&](size_t at, uint16_t value) { file[at] = uint8_t(value); file[at + 1] = uint8_t(value >> 8); };
	std::memcpy(&file[0], "RIFF", 4);
	put32(4, uint32_t(file.size() - 8));
	std::memcpy(&file[8], "WAVEfmt ", 8);
	put32(16, 16);
	put16(20, 1);
	put16(22, 2);
	put32(24, rate);
	put32(28, rate * 4);
	put16(32, 4);
	put16(34, 16);
	std::memcpy(&file[36], "data", 4);
	put32(40, uint32_t(samples.size() * 2));
	for (size_t index = 0; index < samples.size(); index++)
		put16(44 + index * 2, uint16_t(samples[index]));
	std::ofstream out(path, std::ios::binary);
	out.write(reinterpret_cast<const char *>(file.data()), std::streamsize(file.size()));
}

void write_addresses(const std::string &path, const std::vector<uint8_t> &bits, uint32_t count, int digits, const char *title)
{
	std::ofstream out(path);
	out << "# " << title << ", one per line\n";
	for (uint32_t address = 0; address < count; address++)
		if (bits[address >> 3] & (1u << (address & 7)))
		{
			char line[16];
			std::snprintf(line, sizeof(line), "%0*X\n", digits, address);
			out << line;
		}
}

// The reads as "PC FIRST-LAST" lines: by instruction, runs of consecutive bytes (mdref's write_reads)
void write_reads(const std::string &path, const std::set<uint64_t> &reads, const char *title)
{
	std::ofstream out(path);
	out << "# " << title << ": PC FIRST-LAST\n";
	uint32_t pc = 0, first = 0, last = 0;
	bool open = false;
	auto flush = [&]() {
		char text[40];
		std::snprintf(text, sizeof(text), "%06X %06X-%06X\n", pc, first, last);
		out << text;
	};
	for (const uint64_t pair : reads)
	{
		const uint32_t here_pc = uint32_t(pair >> 24), here = uint32_t(pair & 0xffffff);
		if (open && here_pc == pc && here == last + 1)
		{
			last = here;
			continue;
		}
		if (open)
			flush();
		pc = here_pc;
		first = last = here;
		open = true;
	}
	if (open)
		flush();
}

void write_jumps(const std::string &path)
{
	std::ofstream out(path);
	out << "# where each TMP95C061 JP or CALL through a register went, by ngpref: FROM TO\n";
	for (const auto &jump : g_jumps)
	{
		char text[24];
		std::snprintf(text, sizeof(text), "%06X %06X\n", jump.first, jump.second);
		out << text;
	}
}

// The console's memories at the end of a frame, a file each: DIR/FRAME_main_ram.bin... The ones the state hash reads:
// with --runtime-board the runtime's K2GE and the sound RAM the hash takes, and the cartridge's save area
void dump_frame(const std::string &folder, uint64_t frame)
{
	const struct { const char *name; const void *data; size_t size; } memories[] = {
		{ "main_ram", ngp_board.main_ram, sizeof(ngp_board.main_ram) },
		{ "sound_ram", hashed_sound_ram(), sizeof(ngp_board.sound_ram) },
		{ "io", ngp_board.io, sizeof(ngp_board.io) },
		{ "k2ge", g_runtime_board_on ? g_runtime_k2ge : nv_memory(), 0x4000 },
		{ "save", ngp_board.save, 0x4000 },
	};
	for (const auto &memory : memories)
	{
		std::ofstream out(folder + "/" + std::to_string(frame) + "_" + memory.name + ".bin", std::ios::binary);
		out.write(reinterpret_cast<const char *>(memory.data), std::streamsize(memory.size));
	}
}

// MAME's ngpc.nv: the work RAM (004000-006FFF) and the first 32 I/O bytes (000080-00009F)
constexpr size_t kNvramSize = NGP_NVRAM_SIZE;

bool read_nvram(const std::string &path)
{
	std::ifstream in(path, std::ios::binary);
	std::vector<uint8_t> data(kNvramSize);
	if (!in.read(reinterpret_cast<char *>(data.data()), std::streamsize(kNvramSize)))
		return false;
	ngp_nvram_read(data.data());
	return true;
}

void write_nvram(const std::string &path)
{
	std::vector<uint8_t> data(kNvramSize);
	ngp_nvram_write(data.data());
	std::ofstream out(path, std::ios::binary);
	out.write(reinterpret_cast<const char *>(data.data()), std::streamsize(kNvramSize));
}

// YYYYMMDDhhmmss
bool parse_date(const char *text, ngp_clock &clock)
{
	if (std::strlen(text) != 14)
		return false;
	int fields[6];
	const int widths[6] = { 4, 2, 2, 2, 2, 2 };
	for (int field = 0, at = 0; field < 6; at += widths[field], field++)
	{
		const std::string part(text + at, size_t(widths[field]));
		if (part.find_first_not_of("0123456789") != std::string::npos)
			return false;
		fields[field] = std::atoi(part.c_str());
	}
	clock = { fields[0], fields[1], fields[2], fields[3], fields[4], fields[5] };
	return clock.month >= 1 && clock.month <= 12 && clock.day >= 1 && clock.day <= days_in_month(clock.month, clock.year)
		&& clock.hour < 24 && clock.minute < 60 && clock.second < 60;
}

} // namespace

int main(int argc, char **argv)
{
	const char *usage =
		"usage: ngpref [--frames N] [--script FILE] [--rom FOLDER] [--bios FOLDER] [--nvram FILE] [--save-nvram FILE]"
		" [--rtc YYYYMMDDhhmmss] [--hashes FILE] [--trace FILE] [--banks FILE] [--jumps FILE] [--rom-reads FILE]"
		" [--dump FRAME ... --dump-dir DIR] [--chips-wrong KIND N]"
		" [--video-hashes FILE] [--video-dump FRAME ... --video-dir DIR] [--sound-hashes FILE] [--sound-wav FILE]"
		" [--sound-trace FILE] [--log FILE [--log-frames FIRST LAST]] [--handover FILE] [--handover-state FILE]"
		" [--handover-run FILE] [--boot FILE]"
		" [--bus-hashes FILE] [--watch FIRST LAST FILE [--watch-reads]]"
		" [--check-translated FILE | --run-translated] [--bus-data-only] [--state-skip FIRST LAST]"
		" [--copied-code PC TO LENGTH ...] (again for each copy) [--power-off PC ...] (again for each)"
		" [--z80-code PC FILE]\n";
	std::string rom_folder = "rom", bios_folder, nvram_path, save_nvram_path, script_path;
	std::string sound_timing_path;
	std::string hashes_path, trace_path, banks_path, dump_folder = ".", video_hashes_path, video_folder = ".";
	std::string sound_hashes_path, sound_wav_path, sound_trace_path, log_path, jumps_path, rom_reads_path;
	std::string handover_path, boot_path, bus_hashes_path;
	std::set<uint64_t> dump_frames, video_dump_frames;
	uint64_t frames = 600;
	bool frames_given = false;
	ngp_board.clock = { 2000, 1, 1, 0, 0, 0 };     // --rtc's, or MAME's own date when it has none

	for (int index = 1; index < argc; index++)
	{
		const std::string option = argv[index];
		const bool has_value = index + 1 < argc;
		auto frame_list = [&](std::set<uint64_t> &list) {
			while (index + 1 < argc && argv[index + 1][0] != '-')
				list.insert(std::strtoull(argv[++index], nullptr, 10));
		};
		if (option == "--frames" && has_value)
		{
			frames = std::strtoull(argv[++index], nullptr, 10);
			frames_given = true;
		}
		else if (option == "--script" && has_value)
			script_path = argv[++index];
		else if (option == "--rom" && has_value)
			rom_folder = argv[++index];
		else if (option == "--bios" && has_value)
			bios_folder = argv[++index];
		else if (option == "--nvram" && has_value)
			nvram_path = argv[++index];
		else if (option == "--save-nvram" && has_value)
			save_nvram_path = argv[++index];
		else if (option == "--rtc" && has_value)
		{
			if (!parse_date(argv[++index], ngp_board.clock))
			{
				std::cerr << "--rtc takes a date and time as YYYYMMDDhhmmss\n";
				return 1;
			}
		}
		else if (option == "--hashes" && has_value)
			hashes_path = argv[++index];
		else if (option == "--banks" && has_value)
			banks_path = argv[++index];
		else if (option == "--trace" && has_value)
			trace_path = argv[++index];
		else if (option == "--jumps" && has_value)
			jumps_path = argv[++index];
		else if (option == "--rom-reads" && has_value)
			rom_reads_path = argv[++index];
		else if (option == "--handover" && has_value)
			handover_path = argv[++index];
		else if (option == "--handover-state" && has_value)
			g_handover_state_path = argv[++index];
		else if (option == "--handover-run" && has_value)
			g_handover_run_path = argv[++index];
		else if (option == "--boot" && has_value)
			boot_path = argv[++index];
		else if (option == "--bus-hashes" && has_value)
			bus_hashes_path = argv[++index];
		else if (option == "--dump")
			frame_list(dump_frames);
		else if (option == "--dump-dir" && has_value)
			dump_folder = argv[++index];
		else if (option == "--video-hashes" && has_value)
			video_hashes_path = argv[++index];
		else if (option == "--video-dump")
			frame_list(video_dump_frames);
		else if (option == "--video-dir" && has_value)
			video_folder = argv[++index];
		else if (option == "--sound-hashes" && has_value)
			sound_hashes_path = argv[++index];
		else if (option == "--sound-wav" && has_value)
			sound_wav_path = argv[++index];
		else if (option == "--sound-trace" && has_value)
			sound_trace_path = argv[++index];
		else if (option == "--watch" && index + 3 < argc)
		{
			g_watch_first = uint32_t(std::strtoul(argv[++index], nullptr, 16));
			g_watch_last = uint32_t(std::strtoul(argv[++index], nullptr, 16));
			g_watch.open(argv[++index]);
		}
		else if (option == "--watch-reads")
			g_watch_reads = true;
		else if (option == "--chips-wrong" && index + 2 < argc)
		{
			g_chips_wrong = argv[++index];
			g_chips_wrong_number = std::strtoull(argv[++index], nullptr, 10);
			if ((g_chips_wrong != "step" && g_chips_wrong != "input" && g_chips_wrong != "port"
				&& g_chips_wrong != "level" && g_chips_wrong != "request") || !g_chips_wrong_number)
			{
				std::cerr << "--chips-wrong takes step, input, port, level or request, and a number from 1 on\n";
				return 1;
			}
		}
		else if (option == "--sound-timing" && has_value)
			sound_timing_path = argv[++index];
		else if (option == "--sound-state-skip" && index + 2 < argc)
		{
			g_sound_skip_first = uint32_t(std::strtoul(argv[++index], nullptr, 16));
			g_sound_skip_last = uint32_t(std::strtoul(argv[++index], nullptr, 16));
			if (g_sound_skip_last > 0xfff || g_sound_skip_first > g_sound_skip_last)
			{
				std::cerr << "--sound-state-skip takes two addresses of the Z80's RAM (0000-0FFF), the first not above the last\n";
				return 1;
			}
		}
		else if (option == "--state-skip" && index + 2 < argc)
		{
			g_state_skip_first = uint32_t(std::strtoul(argv[++index], nullptr, 16));
			g_state_skip_last = uint32_t(std::strtoul(argv[++index], nullptr, 16));
			if (g_state_skip_first < 0x4000 || g_state_skip_last > 0x6fff || g_state_skip_first > g_state_skip_last)
			{
				std::cerr << "--state-skip takes two addresses of the work RAM (4000-6FFF), the first not above the last\n";
				return 1;
			}
		}
		else if (option == "--copied-code" && index + 3 < argc)
		{
			if (const char *problem = ngp_copies_add(&ngp_code_copies, argv[index + 1], argv[index + 2], argv[index + 3]))
			{
				std::cerr << "--copied-code " << problem << ": " << argv[index + 1] << ' ' << argv[index + 2] << ' '
					<< argv[index + 3] << '\n';
				return 1;
			}
			index += 3;
		}
		else if (option == "--z80-code" && index + 2 < argc)
		{
			if (const char *problem = ngp_z80_code_load(&g_z80_code, argv[index + 1], argv[index + 2]))
			{
				std::cerr << "--z80-code " << problem << ": " << argv[index + 1] << ' ' << argv[index + 2] << '\n';
				return 1;
			}
			index += 2;
		}
		else if (option == "--power-off" && has_value)
		{
			char *end;
			const char *text = argv[++index];
			const unsigned long pc = std::strtoul(text, &end, 16);
			if (end == text || *end || pc > 0xffffff)
			{
				std::cerr << "--power-off takes an instruction's address, in hexadecimal\n";
				return 1;
			}
			g_power_off.insert(uint32_t(pc));
		}
		else if (option == "--bus-data-only")
			g_bus_data_only = true;
		else if (option == "--timing" && has_value)
		{
			const std::string timing = argv[++index];
			if (timing != "frames" && timing != "console")
			{
				std::cerr << "--timing takes frames or console\n";
				return 1;
			}
			g_frame_timing = timing == "frames";
		}
#ifdef NGP_TRANSLATED
		else if (option == "--check-translated" && has_value)
		{
			g_tl_out.open(argv[++index]);
			g_tl_check = true;
		}
		else if (option == "--run-translated")
			g_tr_run = true;
		else if (option == "--run-functions")
			g_fn_run = true;
		else if (option == "--runtime-board")
			g_runtime_board = true;
#endif
#ifdef NGP_DECOMPILED
		else if (option == "--run-decompiled")
			g_dc_run = true;
		else if (option == "--decompiled-sound")
			g_dc_sound = true;
		else if (option == "--assets" && has_value)
			g_dc_assets = argv[++index];
		else if (option == "--sound-driver" && index + 2 < argc)
		{
			char *end;
			const char *text = argv[index + 2];
			const unsigned long address = std::strtoul(text, &end, 16);
			if (end == text || *end || address > 0xfff || !*argv[index + 1])
			{
				std::cerr << "--sound-driver takes a piece's name and an address of the Z80's RAM (0000-0FFF)\n";
				return 1;
			}
			g_sound_driver = argv[index + 1];
			g_sound_driver_address = uint32_t(address);
			index += 2;
		}
		else if (option == "--copied-code-wrong" && index + 2 < argc)
		{
			if (!ngp_game_take_wrong_copy(argv[index + 1], argv[index + 2]))
			{
				std::cerr << "--copied-code-wrong takes a copy's number, 1 the first, and missing or late\n";
				return 1;
			}
			index += 2;
		}
#endif
		else if (option == "--log" && has_value)
			log_path = argv[++index];
		else if (option == "--log-frames" && index + 2 < argc)
		{
			g_log_first = std::strtoull(argv[++index], nullptr, 10);
			g_log_last = std::strtoull(argv[++index], nullptr, 10);
		}
		else
		{
			std::cerr << usage;
			return 1;
		}
	}
	if (bios_folder.empty())
		bios_folder = rom_folder;
	g_record_jumps = !jumps_path.empty();
	g_record_banks = !banks_path.empty();
	g_record_rom_reads = !rom_reads_path.empty();
	g_boot = !boot_path.empty();
	g_handover_record = !handover_path.empty() || g_boot;     // the boot is compared with what it records
	g_bus_record = !bus_hashes_path.empty();
#ifdef NGP_TRANSLATED
	if (g_dc_run && (g_fn_run || g_tr_run || g_tl_check || g_boot || !g_frame_timing || !g_runtime_board))
	{
		std::cerr << "--run-decompiled runs the decompiled C with --timing frames and --runtime-board, from the hand-over: "
			"not with --run-functions, --run-translated, --check-translated or --boot\n";
		return 1;
	}
	if ((g_runtime_board && !g_fn_run && !g_dc_run) || (g_fn_run && (g_tr_run || g_tl_check || g_boot || !g_frame_timing)))
	{
		std::cerr << "--run-functions runs the program's functions with --timing frames, from the hand-over: not with "
			"--run-translated, --check-translated or --boot\n";
		return 1;
	}
#ifdef NGP_DECOMPILED
	if (ngp_game_wrong_copy.number && !g_dc_run)
	{
		std::cerr << "--copied-code-wrong is for --run-decompiled's copies\n";
		return 1;
	}
#endif
#ifdef NGP_DECOMPILED
	if (!g_sound_driver.empty() && !(g_dc_run && g_dc_sound))
	{
		std::cerr << "--sound-driver is for --run-decompiled with --decompiled-sound\n";
		return 1;
	}
	if (g_dc_sound && sound_timing_path.empty() && g_sound_driver.empty())
	{
		std::cerr << "--decompiled-sound has nothing to know the game's driver by: it takes --sound-timing, or with "
			"--run-decompiled --sound-driver\n";
		return 1;
	}
#endif
	if (g_z80_code.given && (g_tr_run || g_fn_run))
	{
		std::cerr << "--z80-code follows the instructions MAME's core runs: not with --run-translated or "
			"--run-functions\n";
		return 1;
	}
	if (!g_power_off.empty() && (g_tr_run || g_fn_run))
	{
		std::cerr << "--power-off follows the instructions MAME's core runs: not with --run-translated or "
			"--run-functions\n";
		return 1;
	}
	if (ngp_code_copies.count && (g_tr_run || g_fn_run))
	{
		std::cerr << "--copied-code follows the instructions MAME's core runs: not with --run-translated or "
			"--run-functions\n";
		return 1;
	}
	if (g_tr_run && (g_tl_check || g_boot))
	{
		std::cerr << "--run-translated takes the CPU from MAME's at the hand-over: not with --check-translated or --boot\n";
		return 1;
	}
#endif

	if (const char *problem = game_rom_set_load(rom_folder.c_str()))
	{
		std::cerr << "The cartridge in " << rom_folder << " cannot be read: " << problem << '\n';
		return 1;
	}
	if (const char *problem = game_bios_load(bios_folder.c_str()))
	{
		std::cerr << "The BIOS in " << bios_folder << " cannot be read: " << problem << '\n';
		return 1;
	}
	g_entry = (game_program[0x1C] | (game_program[0x1D] << 8) | (game_program[0x1E] << 16)) & 0xffffffu;

	// The cartridge in the board (MAME's load_ngp_cart and machine_start: a 2 MB one is flash chip 0, a Toshiba
	// 16 Mbit), its save area in the board's RAM, and the BIOS
	ngp_insert(game_program, GAME_PROGRAM_SIZE, GAME_SAVE_BASE);
	ngp_board.bios = game_bios;
	ngp_power_on();

	const bool nvram_loaded = !nvram_path.empty();
	if (nvram_loaded && !read_nvram(nvram_path))
	{
		std::cerr << "The NVRAM " << nvram_path << " cannot be read (" << kNvramSize << " bytes)\n";
		return 1;
	}
	g_boot_restart = nvram_loaded;

	ngp_script *script = nullptr;
	if (!script_path.empty())
	{
		char error[256];
		script = ngp_script_load(script_path.c_str(), error, sizeof(error));
		if (!script)
		{
			std::cerr << error << '\n';
			return 1;
		}
		if (!frames_given && ngp_script_frames(script))
			frames = ngp_script_frames(script);
		ngp_script_apply(script, 0, &g_controls, script_poke, nullptr);
	}
	ngp_board.controls = g_controls;               // held at power on: no NMI for them

	// The TMP95C061 (MAME's ngp_common): an 8-bit bus, port A to the Z80's IRQ, the main battery full
	// Static, so built in zeroed memory: MAME's constructors and device_reset leave some of the core's members
	// unset (m_timer_8 and, until the reset, m_timer_pre), which the runtime's chip compares
	static reference_cpu cpu(g_config);
	g_cpu = &cpu;
	cpu.set_am8_16(1);
	cpu.space(AS_PROGRAM).r8 = bus_r8;
	cpu.space(AS_PROGRAM).r16 = bus_r16;
	cpu.space(AS_PROGRAM).r32 = bus_r32;
	cpu.space(AS_PROGRAM).w8 = bus_w8;
	cpu.space(AS_PROGRAM).w16 = bus_w16;
	cpu.space(AS_PROGRAM).w32 = bus_w32;
	cpu.space(AS_PROGRAM).width = 8;
	cpu.porta_write().set([](offs_t, uint8_t data) {
		g_mame_port_writes.push_back({ NGP_TMP95C061_PORT_A, data });
		ngp_port_a(data);
	});
	cpu.an_read<0>().set([] { return uint16_t(0x3ff); });
	cpu.instruction_hook = on_instruction;
	cpu.log_handler = [](const std::string &message) { std::cerr << message; };
	cpu.start();
	runtime_cpu_start();
	for (const address_map::entry &entry : cpu.internal_map().m_entries)
		for (offs_t address = entry.start; address <= entry.end && address < 0x80; address++)
			g_internal[address] = &entry;

	// What the board asks of the chips
	ngp_board.hooks.internal_read = internal_read;
	ngp_board.hooks.internal_write = internal_write;
	ngp_board.hooks.k2ge_read = k2ge_read;
	ngp_board.hooks.k2ge_write = k2ge_write;
	ngp_board.hooks.psg_write = psg_write;
	ngp_board.hooks.psg_enable = psg_enable;
	ngp_board.hooks.dac_write = dac_write;
	ngp_board.hooks.z80_run = z80_run;
	ngp_board.hooks.z80_nmi = z80_nmi;
	ngp_board.hooks.z80_irq = z80_irq;
	ngp_board.hooks.nmi = power_nmi;
	ngp_board.hooks.data_read = record_rom_read;
	ngp_board.hooks.running = [] { return g_instruction_pc; };

	static const ns_host sound_host = { ngp_comm_read, ngp_comm_write, int5 };
	if (!sound_timing_path.empty() && !ns_use_timing(sound_timing_path.c_str()))
	{
		std::cerr << sound_timing_path << ": no timing model's blocks in it\n";
		return 1;
	}
	if (g_sound_skip_first <= g_sound_skip_last)
		ns_state_skip(g_sound_skip_first, g_sound_skip_last);
	decompiled_sound_use();
	if (g_z80_code.given)
		ns_watch_ram(z80_wrote, hashed_sound_ram);
	ns_attach(0, ngp_board.sound_ram, &sound_host);
	nv_attach(now, vblank_pin, hblank_pin);
	const int reset_call = ngp_k2ge_reset(g_runtime_k2ge);
	if (reset_call != NGP_K2GE_NO_CALL)
		g_runtime_vblank.push_back({ now(), reset_call });

	// MAME's machine_reset (TO3 low: ngp_power_on): the CPU from its reset vector, or the BIOS's restart when the
	// NVRAM was loaded
	cpu.reset();
	ngp_tmp95c061_reset(&g_runtime_cpu);
	if (nvram_loaded)
		cpu.set_pc(0xff1800);

	if (!log_path.empty())
	{
		g_log.open(log_path);
		if (!g_log_last)
			g_log_first = 1, g_log_last = 1;
	}
	std::ofstream hashes, video_hashes, sound_hashes, bus_hashes;
	if (!hashes_path.empty())
		hashes.open(hashes_path);
	if (!bus_hashes_path.empty())
		bus_hashes.open(bus_hashes_path);
	if (!video_hashes_path.empty())
		video_hashes.open(video_hashes_path);
	if (!sound_hashes_path.empty())
		sound_hashes.open(sound_hashes_path);
	std::vector<int16_t> sound_mix;

	// VBLANK: the frame ends
	auto end_frame = [&](uint64_t frame, uint64_t time) {
		g_frame = frame;
		ngp_script_apply(script, frame, &g_controls, script_poke, nullptr);
		ngp_set_controls(g_controls);
		ns_end_frame(time);
		if (!g_runtime_board_on)
		{
			compare_runtime_picture(frame);
			compare_runtime_registers(frame, time);
		}
		g_cpu->compare_registers(frame);
		if (sound_hashes.is_open())
		{
			char text[64];
			std::snprintf(text, sizeof(text), "%" PRIu64 " %016" PRIx64 " %016" PRIx64 "\n", frame,
				ns_frame_samples_hash(), ns_state_hash());
			sound_hashes << text;
		}
		if (!sound_wav_path.empty())
		{
			size_t count = 0;
			const int16_t *mix = ns_frame_mix(&count);
			sound_mix.insert(sound_mix.end(), mix, mix + count * 2);
		}
#ifdef NGP_RAM_IMAGE
		ngp_ram_image_write();
#endif
		if (hashes.is_open())
		{
			char text[48];
			std::snprintf(text, sizeof(text), "%" PRIu64 " %016" PRIx64 "\n", frame, state_hash());
			hashes << text;
		}
		if (bus_hashes.is_open())
		{
			char text[48];
			std::snprintf(text, sizeof(text), "%" PRIu64 " %016" PRIx64 "\n", frame, g_bus_hash);
			bus_hashes << text;
			g_bus_hash = 0xcbf29ce484222325ull;
		}
		if (dump_frames.count(frame))
			dump_frame(dump_folder, frame);
		if (video_hashes.is_open() || video_dump_frames.count(frame))
		{
			if (g_runtime_board_on)
				runtime_picture(g_picture.data());
			else
				nv_picture(g_picture.data());
			if (video_hashes.is_open())
			{
				char text[48];
				std::snprintf(text, sizeof(text), "%" PRIu64 " %016" PRIx64 "\n", frame,
					fnv(0xcbf29ce484222325ull, g_picture.data(), g_picture.size()));
				video_hashes << text;
			}
			if (video_dump_frames.count(frame))
				write_bmp(video_folder + "/frame_" + std::to_string(frame) + ".bmp");
		}
#ifdef NGP_RAM_IMAGE
		ngp_ram_image_poison();
#endif
	};

	int status = 0;
	uint64_t frame = 0;
	g_end_frame = end_frame;
	g_frames = frames;
	try
	{
		for (frame = 1; frame <= frames; frame++)
		{
			g_frame = frame;
			const uint64_t vblank = (frame - 1) * kFrame + kVblankLine * kLine;
			run_until(vblank);
			end_frame(frame, vblank);
		}
		frame--;
	}
	catch (const frames_done &)
	{
		frame = frames;                // --run-functions: the program's steps ended the frames
	}
	catch (const powered_off &)
	{
		frame = g_frame - 1;           // --run-decompiled: the last frame that ended
	}
	catch (const std::exception &error)
	{
		// (once the program's functions or the decompiled C own the run, the frame is theirs: g_frame)
		if (g_fn_run || g_dc_run)
			frame = g_frame;
		std::cerr << "TMP95C061 stopped at PC " << std::hex << cpu.pc() << std::dec << " in frame " << frame << ": "
			<< error.what() << '\n';
		status = 2;
		// (--run-decompiled with --dump: the memories where the program left its path, as frame 0's)
		if (g_dc_run && !dump_frames.empty())
			dump_frame(dump_folder, 0);
	}

	size_t unique = 0;
	for (uint8_t bits : g_executed)
		for (; bits; bits &= uint8_t(bits - 1))
			unique++;
	std::cout << "frames:            " << frame << '\n'
		<< "instructions:      " << g_instructions << '\n'
		<< "unique addresses:  " << unique << '\n'
		<< "final PC:          " << std::hex << cpu.pc() << std::dec << '\n'
		<< "flash writes:      " << ngp_board.flash_writes << '\n'
		<< "flash outside the save area: " << ngp_board.flash_lost << '\n'
		<< "Z80 cycles:        " << ns_z80_cycles() << '\n'
		<< "runtime K2GE lines unlike MAME's: " << g_runtime_lines_unlike;
	if (g_runtime_lines_unlike)
		std::cout << " (the first in " << g_runtime_first_unlike << ')';
	std::cout << '\n'
		<< "runtime K2GE registers unlike MAME's: " << g_runtime_reads_unlike << " reads, "
		<< g_runtime_memory_unlike << " frames' memory, " << g_runtime_calls_unlike << " frames' line calls";
	if (!g_runtime_first_register_unlike.empty())
		std::cout << " (the first: " << g_runtime_first_register_unlike << ')';
	std::cout << '\n'
		<< "runtime T6W28 sample values unlike MAME's: " << ns_t6w28_unlike() << '\n'
		<< "runtime mix values unlike MAME's: " << ns_mix_unlike() << '\n'
		<< "runtime TMP95C061 unlike MAME's: " << g_cpu_reads_unlike << " reads, " << g_cpu_states_unlike
		<< " states, " << g_cpu_irqs_unlike << " interrupt checks, " << g_cpu_dma_unlike << " micro DMA checks, "
		<< g_cpu_registers_unlike << " frames' registers";
	if (!g_cpu_first_unlike.empty())
		std::cout << " (the first: " << g_cpu_first_unlike << ')';
	std::cout << '\n'
		<< "runtime TMP95C061: " << g_cpu_irqs_taken << " interrupts taken, " << g_cpu_dma_moves
		<< " micro DMA moves\n"
		<< "runtime TMP95C061, inputs compared when both chips were done: " << g_put_off[PART_STEP].inputs << " in "
		<< g_put_off[PART_STEP].parts << " steps, " << g_put_off[PART_WRITE].inputs << " in "
		<< g_put_off[PART_WRITE].parts << " register writes, " << g_put_off[PART_DMA].inputs << " in "
		<< g_put_off[PART_DMA].parts << " micro DMAs\n"
		<< "runtime TMP95C061, inputs in the middle of those compared as they came: " << g_inputs_compared;
	// Those that another input came after in the same part: the end of the part does not see them
	const uint64_t followed = g_put_off[PART_STEP].inputs - g_put_off[PART_STEP].parts
		+ g_put_off[PART_WRITE].inputs - g_put_off[PART_WRITE].parts + g_put_off[PART_DMA].inputs
		- g_put_off[PART_DMA].parts;
	std::cout << ", " << followed << " of them followed by another in the same part";
	if (g_first_followed)
		std::cout << " (the first: place " << g_first_followed << ", " << g_first_followed_where << ')';
	std::cout << '\n';
	if (g_chips_wrong_number)
		std::cout << "the runtime's TMP95C061 was asked to go wrong (--chips-wrong " << g_chips_wrong << ' '
			<< g_chips_wrong_number << "): " << (g_chips_wrong_places >= g_chips_wrong_number ? "it did"
			: "it did not") << ", of " << g_chips_wrong_places << " places\n";
	tl_summary();
	tr_summary();
	functions_summary();
	decompiled_summary();
	if (g_frame_timing)
		std::cout << "frame timing: " << g_frame_waits_taken << " frame waits taken, " << g_frame_steps
			<< " steps of time\n";
	std::cout.flush();
	ngp_no_data_print(stdout);
	uint64_t power_off_frame = g_power_off_frame;
#ifdef NGP_DECOMPILED
	if (g_dc_run)
		power_off_frame = ngp_game_power_off_frame;
#endif
	if (g_dc_run || !g_power_off.empty())       // (the original's is followed only with the option)
		std::cout << "power off: " << (power_off_frame ? "frame " + std::to_string(power_off_frame) : "none") << '\n';
	if (!g_dc_run && g_power_off_frame)
		std::cout << "  its first instruction: " << std::hex << std::uppercase << g_power_off_pc << std::dec
			<< std::nouppercase << '\n';
	char copies[NGP_COPIES_TEXT];
	ngp_copies_option_text(&ngp_code_copies, copies, sizeof(copies));
	std::cout << "copied code: " << copies << '\n';
	if (ngp_code_copies.count || g_dc_run)         // (the original's are followed only with the option)
	{
		ngp_copies_made_text(&ngp_code_copies, copies, sizeof(copies));
		std::cout << "copies of code made: " << copies << '\n';
	}
	if (g_z80_code.given)
	{
		std::cout << "the Z80's code: " << g_z80_code.bytes << " bytes in " << g_z80_code.ranges << " places, copied by "
			<< std::hex << std::uppercase << g_z80_code.pc << std::dec << std::nouppercase << '\n';
		if (g_copy_marking)
			std::cout << "bytes of it hashed as 0 in the last frame: " << ngp_z80_code_copied(&g_z80_code) << "; "
				<< g_z80_code.put_back << " times one of them was written by something else\n";
	}
	if (ngp_code_copies.count && g_copy_marking)
	{
		for (unsigned copy = 0; copy < ngp_code_copies.count; copy++)
		{
			std::snprintf(copies, sizeof(copies), "  by %06X: %" PRIu64 " copies, %" PRIu64
				" times one of their bytes was written by something else", unsigned(ngp_code_copies.copy[copy].pc),
				g_copy_marks.times[copy], g_copy_marks.put_back[copy]);
			std::cout << copies << (g_copy_marks.next[copy] ? " (and one is not whole)\n" : "\n");
		}
		std::cout << "bytes of copies, hashed as 0 in the last frame: " << ngp_copy_marks_bytes(&g_copy_marks) << '\n';
		if (g_copy_marks.unlike)
		{
			std::snprintf(copies, sizeof(copies), "--copied-code is not what those instructions do: %" PRIu64
				" of their writes are no such copy (the first at %06X)", g_copy_marks.unlike,
				unsigned(g_copy_marks.first_unlike));
			std::cerr << copies << '\n';
			status = status ? status : 1;
		}
	}
	if (!banks_path.empty())
	{
		std::vector<std::pair<uint32_t, uint8_t>> rows(g_banks.begin(), g_banks.end());
		std::sort(rows.begin(), rows.end());
		std::ofstream out(banks_path);
		out << "# the register banks each TMP95C061 instruction ran with, by ngpref: ADDRESS BANKS\n";
		for (const auto &row : rows)
		{
			char text[32];
			std::snprintf(text, sizeof(text), "%06X ", unsigned(row.first));
			out << text;
			for (int bank = 0; bank < 4; bank++)
				if (row.second & (1u << bank))
					out << bank;
			out << '\n';
		}
	}
	if (!trace_path.empty())
		write_addresses(trace_path, g_executed, 1u << 24, 6, "TMP95C061 addresses executed by ngpref");
	if (!jumps_path.empty())
		write_jumps(jumps_path);
	if (!rom_reads_path.empty())
		write_reads(rom_reads_path, g_rom_reads, "cartridge and BIOS bytes the TMP95C061 read as data, by ngpref");
	if (!handover_path.empty() && !handover_write_file(handover_path))
	{
		std::cerr << "The hand-over's file " << handover_path << " cannot be written\n";
		status = 1;
	}
	if (!g_handover_state_path.empty() && !g_handover_state_done)
	{
		std::cerr << "No " << g_handover_state_path << ": the BIOS did not start the cartridge in the run's frames\n";
		status = 1;
	}
	if (!g_handover_run_path.empty() && !g_handover_run_done)
	{
		std::cerr << "No " << g_handover_run_path << ": the BIOS did not start the cartridge in the run's frames\n";
		status = 1;
	}
	if (!boot_path.empty() && !boot_write_file(boot_path))
	{
		std::cerr << "The boot's file " << boot_path << " cannot be written\n";
		status = 1;
	}
	if (!sound_wav_path.empty())
		write_wav(sound_wav_path, sound_mix, ns_mix_rate());
	if (!sound_trace_path.empty())
	{
		std::vector<uint8_t> bits(ns_executed(), ns_executed() + 0x2000);
		write_addresses(sound_trace_path, bits, 0x10000, 4, "Z80 addresses executed by ngpref");
	}
	if (!save_nvram_path.empty())
		write_nvram(save_nvram_path);
	ngp_script_free(script);
	return status;
}
