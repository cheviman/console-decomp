/**
 *    Name:        ngpsound.cpp
 *    Description: the reference's sound side of the Neo Geo Pocket Color: MAME's Z80, MAME's T6W28 and the two
 *                 DACs, on the console's time (ngpsound.h)
 *    Version:     0.1.0
 *    Created:     26-11-2026
 *    Modified:    30-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    Built as arcade-decomp's konami/reference/sound/ksound.cpp is (the shared core, tools/core): MAME's
 *    files are included inside a namespace of their own (ns) after that folder's stand-in for MAME's emu.h,
 *    the Z80 core is system32/reference/mame/z80's (MAME 0.289's), the T6W28 and the DACs are ngp/reference/
 *    mame's copies of MAME 0.289's t6w28.cpp (BSD-3-Clause, Wilbert Pol) and dac.cpp (BSD-3-Clause, smf). As
 *    MAME's ngp.cpp wires them: the Z80's memory is the console's (shared RAM, the T6W28, the comm byte, the
 *    INT5 trigger), its INT line is the timer's, its NMI line is the console's; the Z80 runs at half the
 *    master clock, and the T6W28 at half the master clock too, making a sample every 16 of its clocks. The two
 *    DACs are DAC_8BIT_R2R, with nothing routed into them: each gives -1 + byte / 128 until its next write.
 *    The speaker sums 0.50 of each T6W28 output and 0.25 of its side's DAC (output 0 and the DAC at I/O 23 on
 *    the left); the sum is exact in MAME's floats, and the mix written out (ns_frame_mix) is it taken down to
 *    a whole number with 1.0 as 32768, at the T6W28's rate, each sample with the DACs' levels at its time.
 *
 *    The Z80 runs in slices that end where the console's time asks, so that a write to the T6W28 or a DAC
 *    happens at the right moment; the T6W28 is brought up to the present before each write. The Z80 starts
 *    stopped and runs only while the console lets it.
 *
 *    Two things of MAME's that are not obvious: the T6W28 takes its tones' frequencies from port 1 only (the
 *    Z80's 4001), and port 0 gives the right side's volumes; MAME's io_w writes the TMP95C061's 0000A0 and
 *    0000A1 both to port 0, so the TMP95C061 alone can only change those volumes. And t6w28.cpp's
 *    device_start leaves port 1's registers (m_register[8..15]) as the memory had them: the chips are built
 *    in zeroed memory, so that they start at 0 and a run does not depend on the one before it.
 *    test_ngpsound.cpp is the check.
 *
 *    Beside MAME's T6W28, the runtime's (ngp/t6w28.h) takes the same writes and makes the same runs of
 *    samples, and every value is compared with MAME's (ns_t6w28_unlike); the runtime's mix (ngp/mix.h) mixes
 *    each run of its samples with the DACs' bytes, and every value is compared with MAME's sum (ns_mix_unlike).
 */
#include "ngpsound.h"
#include "ngp/mix.h"
#include "ngp/t6w28.h"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <ostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace ns
{
#include "emu.h"
#include "logmacro.h"
#include "z80.cpp"
#include "z80dasm.cpp"
#include "t6w28.cpp"
#include "dac.cpp"
}

namespace
{

constexpr uint64_t kZ80Period = 2;           // master clocks a Z80 cycle (6.144 MHz / 2 = 3.072 MHz)
constexpr uint64_t kT6w28Period = 32;        // master clocks a T6W28 sample (3.072 MHz / 16 = 192 kHz)

// how many samples of a chip that makes one every 'period' start before board time 'time'
uint64_t samples_before(uint64_t time, uint64_t period)
{
	return (time + period - 1) / period;
}

// ---- time: the console's, and while the Z80 runs, where its slice started and how long it is ----

uint64_t g_time = 0;                        // master clock the sound side has reached
bool g_running = false;
uint64_t g_slice_start = 0;
int g_slice_budget = 0;                     // Z80 cycles
uint64_t g_z80_cycles = 0;
bool g_z80_enabled = false;                 // the Z80 runs only when the console lets it

class sound_cpu : public ns::z80_device
{
public:
	// built in zeroed memory, as the T6W28 is (below)
	static void *operator new(size_t size)
	{
		void *memory = ::operator new(size);
		std::memset(memory, 0, size);
		return memory;
	}
	static void operator delete(void *memory) { ::operator delete(memory); }

	explicit sound_cpu(const ns::machine_config &config) : ns::z80_device(config, "audiocpu", nullptr, 3072000) {}

	// how many of the slice's cycles have gone by
	int cycles_done() const { return g_slice_budget - cycles_left(); }

	// end the running slice early, with no more than 'left' cycles to go: how many it took off
	int cut_slice(int left)
	{
		const int taken = cycles_left() - left;
		if (taken <= 0)
			return 0;
		m_icount -= taken;
		m_cut += taken;
		return taken;
	}
	int run_slice(int cycles)
	{
		m_cut = 0;
		const int done = run(cycles);
		return done - m_cut;
	}

	// the timing model takes the interrupts itself, as the core's take_interrupt does in interrupt mode 1 and its
	// NMI: the return address on the stack, IFF1 off (and IFF2 for the IRQ, kept for the NMI's RETN), the refresh
	// register counted up, on to the handler
	void interrupt_to(uint16_t handler, bool nmi)
	{
		m_sp.w = uint16_t(m_sp.w - 1);
		space(ns::AS_PROGRAM).write(m_sp.w, m_pc.b.h);
		m_sp.w = uint16_t(m_sp.w - 1);
		space(ns::AS_PROGRAM).write(m_sp.w, m_pc.b.l);
		m_pc.w = handler;
		m_iff1 = false;
		if (!nmi)
			m_iff2 = false;
		m_r++;
	}

	bool interrupts_on() const { return m_iff1; }

	// back to the start of the instruction whose opcode the core read as the slice ended (as s32sound.cpp does)
	void restart_at(uint16_t address)
	{
		m_pc.w = address;
		m_ref = 0xffff00;
	}

	// the Z80's registers, for the state hash: PC, SP, AF (F as the flags are now), BC, DE, HL, IX, IY
	void registers(uint16_t *out)
	{
		const ns::PAIR16 *pairs[] = { &m_pc, &m_sp, &m_af, &m_bc, &m_de, &m_hl, &m_ix, &m_iy };
		for (int index = 0; index < 8; index++)
			out[index] = pairs[index]->w;
		out[2] = uint16_t((m_af.w & 0xff00) | get_f());
	}

private:
	int m_cut = 0;
};

ns::machine_config g_config;
std::unique_ptr<sound_cpu> g_z80;
uint8_t g_executed[0x10000 / 8];
uint8_t *g_shared_ram = nullptr;            // the 4 KB both CPUs see, for the state hash

// ---- the timing model (ns_use_timing: the table tools/decompile_sound.py --timing writes): the rules of the
// runtime's sound_cpu.c, kept around MAME's core by its instruction hook, as arcade-decomp's s32sound.cpp keeps
// them. The time is the model's: every block of the table adds its cycles when it starts, a condition's longer way
// its extra ones; the NMI and the IRQ are taken only where a block starts (this code pushes the address and jumps
// to the handler itself: the core never sees the lines); every access happens at its block's start. At the main
// loop's top the Z80 takes the interrupts asked for, then stops if its time is past the console's, and else starts a
// turn; an NMI or an IRQ asked for brings it there at once. An IRQ asked for before the time of the start's write to a
// port is lost (that write takes the line down). ----

struct block_timing
{
	int cycles;
	uint16_t last;          // the block's last instruction
	uint8_t length;         // its length
	int extra;              // its condition's longer way
};

struct
{
	bool on = false;                // the model keeps the Z80's time (while the game's driver runs: wanted, driver)
	bool wanted = false;
	std::vector<uint8_t> driver;    // the driver's first bytes, as the timing table says them
	std::map<uint16_t, block_timing> blocks;
	std::set<uint16_t> repeats;
	uint16_t loop = 0;
	uint16_t irq = 0x38;
	uint64_t clock = 0;             // where the next block starts, Z80 cycles
	uint64_t access = 0;            // when the current block's accesses happen
	uint64_t until = 0;             // where the console stops the Z80 (master clocks)
	bool stop = false;
	bool rewind = false;            // the core fetched the loop top's opcode before it stopped
	bool line = false;              // the IRQ
	bool nmi = false;               // an NMI asked for, not taken yet
	bool started = false;           // past its reset: it has come to the main loop's top
	uint64_t line_down = 0;         // when its start last took the IRQ's line down (master clocks)
	int previous = -1;
	uint8_t previous_opcode = 0;
	const block_timing *current = nullptr;
} g_model;

constexpr int kInterruptCycles = 13;
constexpr int kNmiCycles = 11;

uint64_t board_time(uint64_t z80) { return z80 * kZ80Period; }
uint64_t z80_time(uint64_t board) { return (board + kZ80Period - 1) / kZ80Period; }

// ---- the decompiled program (ns_use_decompiled): the runtime's sound_cpu.c runs it, on these chips ----

const ns_decompiled *g_decompiled = nullptr;            // the decompiled program, while it runs the driver
const ns_decompiled *g_decompiled_wanted = nullptr;
const ns_host *g_host = nullptr;
// ns_decompiled_only: the driver's bytes that every start of the Z80 must find in the RAM, and what ends the run
void (*g_driver_missing)() = nullptr;
unsigned g_driver_address = 0;
const uint8_t *g_driver_data = nullptr;
size_t g_driver_size = 0;
// ns_watch_ram
void (*g_ram_written)(unsigned offset) = nullptr;
const uint8_t *(*g_ram_hashed)() = nullptr;
unsigned g_skip_first = 1, g_skip_last = 0;     // ns_state_skip: the shared RAM's stack, out of the state hash

void decompiled_psg_write(uint64_t, unsigned offset, uint8_t data);
uint8_t decompiled_comm_read() { return g_host->comm_read(); }
void decompiled_comm_write(uint8_t data) { g_host->comm_write(data); }
void decompiled_int5(int state) { g_host->int5(state); }
// NGP_TRACE_SOUND=FILE: the functions the Z80's program starts, with their time (the decompiled program's
// sound_trace; MAME's Z80, the entries of NGP_TRACE_SOUND_ENTRIES as it reaches them under the timing model)
std::FILE *g_sound_trace = nullptr;
// NGP_SOUND_JUMPS=FILE: where the Z80's JP (HL) went under the timing model, a pair a line (its address, the target),
// each once: the targets of a jump whose table the driver reads out of the sound data the game loads
std::FILE *g_sound_jumps = nullptr;
std::set<uint32_t> g_sound_jumped;
std::set<uint16_t> g_sound_entries;
void decompiled_trace(uint16_t address, uint64_t time)
{
	if (g_sound_trace)
		std::fprintf(g_sound_trace, "%04X %llu\n", unsigned(address), (unsigned long long)time);
}

// The present: while the Z80 runs, its block's or its instruction's. Else it is the console's, for what the
// TLCS-900/H does to the chips (ns_psg_write). The models' Z80s may be ahead of that time (they stop only at the top
// of the main loop), but a write of the TLCS-900/H's is not
uint64_t now()
{
	if (g_decompiled)
		return g_running ? g_decompiled->now() : g_time;
	if (g_model.on)
		return g_running ? board_time(g_model.access) : g_time;
	return g_running ? g_slice_start + uint64_t(g_z80->cycles_done()) * kZ80Period : g_time;
}

// ---- a chip's samples: 'outputs' channels interleaved, from sample number 'first' on ----

struct samples
{
	int outputs = 1;
	std::vector<float> data;
	uint64_t first = 0;
	uint64_t made = 0;                // samples made so far

	explicit samples(int count) : outputs(count) {}
	void push(const float *values)
	{
		data.insert(data.end(), values, values + outputs);
		made++;
	}
};

// the T6W28's samples and the DACs' levels at each sample's time, and the DACs' last written bytes
samples g_t6w28_samples(2);
std::vector<uint8_t> g_dac_left;
std::vector<uint8_t> g_dac_right;
uint8_t g_dac_left_value = 0;
uint8_t g_dac_right_value = 0;

// the runtime's T6W28, its samples of the run in hand, and the values where it gave another sample than MAME's
ngp_t6w28 g_runtime_t6w28;
int16_t g_runtime_samples[2 * NGP_T6W28_MAX_RUN];
uint64_t g_runtime_unlike = 0;

// MAME's DACs (I/O 23 the left, 22 the right); a write is preceded by a catch_up (ns_dac_write), which is
// what the DAC's own update before it does in MAME, so their streams are not hooked
std::unique_ptr<ns::dac_8bit_r2r_device> g_left_dac;
std::unique_ptr<ns::dac_8bit_r2r_device> g_right_dac;

// the speaker's samples not yet taken, as MAME sums them, and the runtime's mix of the run in hand and the
// values where it gave another
std::vector<int16_t> g_mix_samples;
int16_t g_runtime_mix[2 * NGP_T6W28_MAX_RUN];
uint64_t g_mix_unlike = 0;

// ---- the T6W28 ----

class t6w28_chip : public ns::t6w28_device
{
public:
	explicit t6w28_chip(const ns::machine_config &config) : ns::t6w28_device(config, "t6w28", nullptr, 3072000)
	{
		stream().m_before_change = [this]() { catch_up(now()); };
	}

	// MAME leaves some members to whatever memory a device is built in (the T6W28's port 1 registers,
	// m_register[8..15], which its device_start does not set): built in zeroed memory, they start at 0 in
	// every run, and a run does not depend on the one before it
	static void *operator new(size_t size)
	{
		void *memory = ::operator new(size);
		std::memset(memory, 0, size);
		return memory;
	}
	static void operator delete(void *memory) { ::operator delete(memory); }
	void catch_up(uint64_t time)
	{
		const uint64_t due = samples_before(time, kT6w28Period);
		if (due <= g_t6w28_samples.made)
			return;
		const int count = int(due - g_t6w28_samples.made);
		generate(count);
		for (int index = 0; index < count; index++)
		{
			const float values[2] = { stream().m_outputs[0][size_t(index)], stream().m_outputs[1][size_t(index)] };
			g_t6w28_samples.push(values);
			g_dac_left.push_back(g_dac_left_value);
			g_dac_right.push_back(g_dac_right_value);
		}

		// The speaker's samples: the DACs' levels over the run (each the same until its next write, which
		// comes after a catch_up), and 0.50 of each T6W28 output with 0.25 of its side's DAC, as MAME sums
		// them, exact in floats, taken down to a whole number with 1.0 as 32768
		g_left_dac->generate(count);
		g_right_dac->generate(count);
		for (int index = 0; index < count; index++)
		{
			const float left = 0.50f * stream().m_outputs[0][size_t(index)]
				+ 0.25f * g_left_dac->stream().m_outputs[0][size_t(index)];
			const float right = 0.50f * stream().m_outputs[1][size_t(index)]
				+ 0.25f * g_right_dac->stream().m_outputs[0][size_t(index)];
			g_mix_samples.push_back(int16_t(std::floor(left * 32768.0f)));
			g_mix_samples.push_back(int16_t(std::floor(right * 32768.0f)));
		}

		// The runtime's chip makes the same run, each value compared as MAME's stream holds it (put_int's
		// value / 32768), and the runtime's mix of it with the DACs' bytes is compared with MAME's sums; a run
		// longer than the chip takes counts as unlike, every value of it
		if (count > NGP_T6W28_MAX_RUN)
		{
			g_runtime_unlike += uint64_t(count) * 2;
			g_mix_unlike += uint64_t(count) * 2;
			return;
		}
		ngp_t6w28_generate(&g_runtime_t6w28, unsigned(count), g_runtime_samples);
		for (int index = 0; index < count; index++)
			for (int output = 0; output < 2; output++)
				if (stream().m_outputs[output][size_t(index)] != float(g_runtime_samples[index * 2 + output]) * (1.0f / 32768.0f))
					g_runtime_unlike++;
		ngp_mix(g_runtime_samples, unsigned(count), g_dac_left_value, g_dac_right_value, g_runtime_mix);
		const size_t first = g_mix_samples.size() - size_t(count) * 2;
		for (size_t index = 0; index < size_t(count) * 2; index++)
			if (g_runtime_mix[index] != g_mix_samples[first + index])
				g_mix_unlike++;
	}
	void write(unsigned offset, uint8_t data)
	{
		catch_up(now());
		ns::t6w28_device::write(offset, data);
		ngp_t6w28_write(&g_runtime_t6w28, offset, data);
	}
	void set_enable(bool enable)
	{
		ns::t6w28_device::set_enable(enable);
		ngp_t6w28_set_enable(&g_runtime_t6w28, enable ? 1 : 0);
	}
};

std::unique_ptr<t6w28_chip> g_t6w28;

// (the decompiled program's write: at the time its block starts, which now() gives while it runs)
void decompiled_psg_write(uint64_t, unsigned offset, uint8_t data)
{
	g_t6w28->write(offset, data);
}

void g_host_attach_decompiled(uint64_t time)
{
	static const ns_decompiled_host decompiled_host = { decompiled_psg_write, decompiled_comm_read,
		decompiled_comm_write, decompiled_int5, decompiled_trace };
	g_decompiled->attach(time, &decompiled_host);
}

uint16_t g_z80_pc = 0;

uint8_t z80_byte(uint16_t address)
{
	return g_shared_ram && address < 0x1000 ? g_shared_ram[address] : uint8_t(0);
}

// something asked for that the Z80 takes now: the NMI, or the IRQ if it lets interrupts in
bool takes_interrupt()
{
	return g_model.nmi || (g_model.line && g_z80->interrupts_on() && g_model.previous_opcode != 0xFB);
}

// a block starts at 'pc': the NMI asked for, then the IRQ if the Z80 takes one, then the block's time
void start_block(uint16_t pc)
{
	while (takes_interrupt())
	{
		const bool nmi = g_model.nmi;
		if (nmi)
			g_model.nmi = false;
		pc = nmi ? uint16_t(0x66) : g_model.irq;
		g_z80->interrupt_to(pc, nmi);
		g_model.clock += nmi ? kNmiCycles : kInterruptCycles;
		g_model.previous_opcode = 0;
	}
	const auto found = g_model.blocks.find(pc);
	if (found == g_model.blocks.end())
	{
		char text[80];
		std::snprintf(text, sizeof(text), "the Z80 starts a block at %04X the timing model does not have", unsigned(pc));
		throw std::runtime_error(text);
	}
	g_model.current = &found->second;
	g_model.access = g_model.clock;
	g_model.clock += uint64_t(found->second.cycles);
}

void on_instruction(ns::offs_t address)
{
	const uint16_t pc = uint16_t(address);
	g_z80_pc = pc;
	g_executed[pc >> 3] |= uint8_t(1u << (pc & 7));
	if (!g_model.on)
		return;
	if (g_sound_jumps && g_model.previous >= 0 && z80_byte(uint16_t(g_model.previous)) == 0xE9
		&& g_sound_jumped.insert(uint32_t(g_model.previous) << 16 | pc).second)
	{
		std::fprintf(g_sound_jumps, "%04X %04X\n", unsigned(g_model.previous), unsigned(pc));
		std::fflush(g_sound_jumps);
	}
	if (g_sound_trace && g_sound_entries.count(pc))
		std::fprintf(g_sound_trace, "%04X %llu\n", unsigned(pc), (unsigned long long)board_time(g_model.clock));
	const int previous = g_model.previous;
	g_model.previous = pc;
	if (previous == pc && g_model.repeats.count(pc))
	{
		g_model.clock += 21;    // another round of a block move
		return;
	}
	// a JP (HL) to where the timing model has no block (a target the decompiler was not given): its time would go
	// to the block before, so the run stops there (but while NGP_SOUND_JUMPS records the targets)
	if (previous >= 0 && z80_byte(uint16_t(previous)) == 0xE9 && !g_model.blocks.count(pc) && !g_sound_jumps)
	{
		char text[96];
		std::snprintf(text, sizeof(text), "the Z80's JP (HL) at %04X goes to %04X, where the timing model has no block",
			unsigned(previous), unsigned(pc));
		throw std::runtime_error(text);
	}
	if (pc == 0x0000)
		g_model.started = false;
	if (g_model.blocks.count(pc))
	{
		const block_timing *last = g_model.current;
		if (last != nullptr && previous == last->last && pc != uint16_t(last->last + last->length))
			g_model.clock += uint64_t(last->extra);
		if (pc == g_model.loop)
			g_model.started = true;
		if (pc == g_model.loop && board_time(g_model.clock) >= g_model.until && !takes_interrupt())
		{
			g_model.stop = true;
			g_model.rewind = true;
			g_model.previous = previous;
			g_model.current = nullptr;
			g_slice_budget -= g_z80->cut_slice(0);
			return;
		}
		start_block(pc);
	}
	g_model.previous_opcode = z80_byte(pc);
}

// the timing model: the Z80 up to the main loop's top past 'until'
void run_model(uint64_t until)
{
	if (!g_z80_enabled)
	{
		g_model.clock = std::max(g_model.clock, z80_time(until));
		return;
	}
	if (g_model.rewind)
	{
		if (board_time(g_model.clock) >= until && !takes_interrupt())
			return;
		g_z80->restart_at(g_model.loop);
		g_model.rewind = false;
	}
	g_model.until = until;
	g_model.stop = false;
	while (!g_model.stop)
	{
		g_slice_budget = 1 << 20;
		g_running = true;
		const int done = g_z80->run_slice(g_slice_budget);
		g_running = false;
		g_z80_cycles += uint64_t(std::max(done, 0));
	}
}

// the Z80 (while the console lets it run) up to board time 'until'
void run_to(uint64_t until)
{
	if (g_decompiled)
	{
		if (until > g_time)
		{
			g_running = true;
			g_decompiled->run(until);
			g_running = false;
			g_time = until;
		}
		return;
	}
	if (g_model.on)
	{
		run_model(until);
		g_time = std::max(g_time, until);
		return;
	}
	while (g_time < until)
	{
		if (!g_z80_enabled)
		{
			g_time = until;
			break;
		}
		g_slice_start = g_time;
		g_slice_budget = int(std::max<uint64_t>((until - g_time + kZ80Period - 1) / kZ80Period, 1));
		g_running = true;
		const int done = g_z80->run_slice(g_slice_budget);
		g_running = false;
		g_time += uint64_t(std::max(done, 0)) * kZ80Period;
		g_z80_cycles += uint64_t(std::max(done, 0));
	}
}

// ---- recording ----

uint64_t g_frame_samples_hash = 0;
std::vector<int16_t> g_mix;

uint64_t hash_bytes(const void *data, size_t size, uint64_t hash)
{
	const uint8_t *bytes = static_cast<const uint8_t *>(data);
	for (size_t index = 0; index < size; index++)
		hash = (hash ^ bytes[index]) * 0x100000001b3ull;
	return hash;
}

// the chip's samples that start before 'due' out of it, into the hash
uint64_t take(samples &source, uint64_t due, uint64_t hash, std::vector<float> &out)
{
	const size_t count = size_t(std::min<uint64_t>(due - source.first, source.data.size() / size_t(source.outputs))) * size_t(source.outputs);
	out.assign(source.data.begin(), source.data.begin() + ptrdiff_t(count));
	source.data.erase(source.data.begin(), source.data.begin() + ptrdiff_t(count));
	source.first += count / size_t(source.outputs);
	return hash_bytes(out.data(), out.size() * sizeof(float), hash);
}

} // namespace

extern "C" void ns_attach(uint64_t time, uint8_t *shared_ram, const ns_host *host)
{
	g_z80 = std::make_unique<sound_cpu>(g_config);
	g_z80->space(ns::AS_PROGRAM).read = [shared_ram, host](ns::offs_t address) -> uint8_t {
		if (address < 0x1000)
			return shared_ram[address];
		if (address == 0x8000)
			return host->comm_read();
		return uint8_t(0);
	};
	g_z80->space(ns::AS_PROGRAM).write = [shared_ram, host](ns::offs_t address, uint8_t data) {
		if (address < 0x1000)
		{
			shared_ram[address] = data;
			if (g_ram_written)
				g_ram_written(address);
			return;
		}
		if (address >= 0x4000 && address <= 0x4001)
		{
			g_t6w28->write(address & 1, data);
			return;
		}
		if (address == 0x8000)
		{
			host->comm_write(data);
			return;
		}
		if (address == 0xc000)
		{
			host->int5(1);
			return;
		}
	};
	g_z80->space(ns::AS_IO).read = [](ns::offs_t) -> uint8_t { return uint8_t(0); };
	g_z80->space(ns::AS_IO).write = [host](ns::offs_t, uint8_t) {
		g_z80->set_input_line(ns::INPUT_LINE_IRQ0, ns::CLEAR_LINE);
		if (!g_model.started)
			g_model.line_down = board_time(g_model.access);
		g_model.line = false;
		host->int5(0);
	};
	g_z80->irq_vector = []() { return 0xff; };
	g_z80->instruction_hook = on_instruction;
	g_z80->start();
	g_z80->reset();

	g_t6w28 = std::make_unique<t6w28_chip>(g_config);
	ngp_t6w28_reset(&g_runtime_t6w28);
	g_runtime_unlike = 0;
	g_t6w28->start();
	g_t6w28->reset();
	g_t6w28->set_enable(false);

	g_left_dac = std::make_unique<ns::dac_8bit_r2r_device>(g_config, "ldac", nullptr, 0);
	g_right_dac = std::make_unique<ns::dac_8bit_r2r_device>(g_config, "rdac", nullptr, 0);
	g_left_dac->start();
	g_right_dac->start();
	g_mix_samples.clear();
	g_mix_unlike = 0;

	g_time = time;
	g_running = false;
	g_slice_start = 0;
	g_slice_budget = 0;
	g_t6w28_samples.data.clear();
	g_t6w28_samples.first = g_t6w28_samples.made = samples_before(time, kT6w28Period);
	g_dac_left.clear();
	g_dac_right.clear();
	g_dac_left_value = 0;
	g_dac_right_value = 0;
	g_z80_enabled = false;
	g_z80_cycles = 0;
	g_z80_pc = 0;
	g_frame_samples_hash = 0;
	g_shared_ram = shared_ram;
	std::memset(g_executed, 0, sizeof(g_executed));
	g_mix.clear();
	g_model.clock = z80_time(time);
	g_model.line = g_model.nmi = g_model.stop = g_model.rewind = g_model.started = false;
	g_model.line_down = 0;
	g_model.previous = -1;
	g_model.previous_opcode = 0;
	g_model.current = nullptr;
	g_host = host;
	g_decompiled = nullptr;
	g_model.on = false;
	if (const char *path = std::getenv("NGP_SOUND_JUMPS"))
		g_sound_jumps = std::fopen(path, "w");
	if (const char *path = std::getenv("NGP_TRACE_SOUND"))
	{
		g_sound_trace = std::fopen(path, "w");
		if (const char *entries = std::getenv("NGP_TRACE_SOUND_ENTRIES"))
		{
			std::ifstream in(entries);
			std::string word;
			while (in >> word)
				g_sound_entries.insert(uint16_t(std::stoul(word, nullptr, 16)));
		}
	}
}

extern "C" void ns_run_until(uint64_t time)
{
	run_to(time);
}

// The game's driver in the shared RAM (ns_decompiled_only's bytes, or the timing table's signature): the model and
// the decompiled program are its
bool driver_present()
{
	if (g_driver_data)
		return std::memcmp(g_shared_ram + g_driver_address, g_driver_data, g_driver_size) == 0;
	if (g_model.driver.empty() || !g_shared_ram)
		return false;
	return std::memcmp(g_shared_ram, g_model.driver.data(), g_model.driver.size()) == 0;
}

extern "C" void ns_z80_start(uint64_t time)
{
	// (the Z80 starts from its reset: from here it runs the game's driver as the model or the decompiled program
	// says, or the code the RAM holds on MAME's core, freely)
	run_to(time);
	const bool driver = driver_present();
	if (g_driver_missing && !driver)
	{
		g_driver_missing();
		std::fputs("the Z80 starts with another driver, and the host did not end the run\n", stderr);
		std::_Exit(3);
	}
	g_model.on = g_model.wanted && driver && !g_decompiled_wanted;
	const bool decompiled = g_decompiled_wanted && driver;
	if (decompiled && !g_decompiled)
	{
		g_decompiled = g_decompiled_wanted;
		g_host_attach_decompiled(time);
	}
	else if (!decompiled)
		g_decompiled = nullptr;
	if (g_decompiled)
	{
		g_running = true;
		g_decompiled->start(time);
		g_running = false;
		g_time = std::max(g_time, time);
		g_z80_enabled = true;
		return;
	}
	if (g_model.on)
	{
		g_model.clock = std::max(g_model.clock, z80_time(time));
		g_model.line = g_model.nmi = g_model.rewind = g_model.started = false;
		g_model.previous = -1;
		g_model.previous_opcode = 0;
		g_model.current = nullptr;
	}
	g_z80->reset();
	g_z80->set_input_line(ns::INPUT_LINE_IRQ0, ns::CLEAR_LINE);
	g_z80_enabled = true;
}

extern "C" void ns_z80_stop(uint64_t time)
{
	if (g_decompiled)
	{
		g_running = true;
		g_decompiled->stop(time);
		g_running = false;
		g_time = std::max(g_time, time);
		g_z80_enabled = false;
		return;
	}
	run_to(time);
	g_z80_enabled = false;
}

extern "C" void ns_z80_nmi(uint64_t time)
{
	if (g_decompiled)
	{
		g_running = true;
		g_decompiled->nmi(time);
		g_running = false;
		g_time = std::max(g_time, time);
		return;
	}
	run_to(time);
	if (g_model.on)
	{
		g_model.nmi = true;
		run_model(time);        // (its handler, between two turns. Stopped, the Z80 takes nothing)
		return;
	}
	g_z80->set_input_line(ns::INPUT_LINE_NMI, ns::ASSERT_LINE);
	g_z80->set_input_line(ns::INPUT_LINE_NMI, ns::CLEAR_LINE);
}

extern "C" void ns_z80_irq(uint64_t time)
{
	if (g_decompiled)
	{
		g_running = true;
		g_decompiled->irq(time);
		g_running = false;
		g_time = std::max(g_time, time);
		return;
	}
	run_to(time);
	if (g_model.on)
	{
		if (time < g_model.line_down)
			return;
		g_model.line = true;
		run_model(time);
		return;
	}
	g_z80->set_input_line(ns::INPUT_LINE_IRQ0, ns::ASSERT_LINE);
}

extern "C" void ns_psg_write(uint64_t time, uint8_t data)
{
	run_to(time);
	g_t6w28->write(0, data);
}

extern "C" void ns_psg_enable(uint64_t time, int enable)
{
	run_to(time);
	g_t6w28->set_enable(enable != 0);
}

extern "C" void ns_dac_write(uint64_t time, int left, uint8_t data)
{
	run_to(time);
	g_t6w28->catch_up(time);
	if (left)
	{
		g_dac_left_value = data;
		g_left_dac->write(data);
	}
	else
	{
		g_dac_right_value = data;
		g_right_dac->write(data);
	}
}

extern "C" void ns_end_frame(uint64_t time)
{
	run_to(time);
	g_t6w28->catch_up(time);

	std::vector<float> t6w28;
	uint64_t hash = 0xcbf29ce484222325ull;
	hash = take(g_t6w28_samples, samples_before(time, kT6w28Period), hash, t6w28);

	// hash the DACs' bytes at each sample's time
	const size_t sample_count = t6w28.size() / 2;
	for (size_t index = 0; index < sample_count; index++)
	{
		hash = hash_bytes(&g_dac_left[index], 1, hash);
		hash = hash_bytes(&g_dac_right[index], 1, hash);
	}
	g_frame_samples_hash = hash;

	// the speaker's samples of the same samples, as catch_up summed them
	g_mix.assign(g_mix_samples.begin(), g_mix_samples.begin() + ptrdiff_t(sample_count * 2));
	g_mix_samples.erase(g_mix_samples.begin(), g_mix_samples.begin() + ptrdiff_t(sample_count * 2));
	g_dac_left.erase(g_dac_left.begin(), g_dac_left.begin() + ptrdiff_t(sample_count));
	g_dac_right.erase(g_dac_right.begin(), g_dac_right.begin() + ptrdiff_t(sample_count));
}

extern "C" uint64_t ns_frame_samples_hash(void)
{
	return g_frame_samples_hash;
}

extern "C" uint64_t ns_state_hash(void)
{
	uint64_t hash = 0xcbf29ce484222325ull;
	const uint8_t *ram = g_ram_hashed ? g_ram_hashed() : g_shared_ram;
	// the Z80's registers (but with ns_state_skip: the decompiled program keeps them in its variables)
	if (g_skip_first > g_skip_last)
	{
		uint16_t registers[8];
		g_z80->registers(registers);
		hash = hash_bytes(registers, sizeof(registers), hash);
		hash = hash_bytes(ram, 0x1000, hash);
		return hash;
	}
	// the 4 KB shared RAM, but its stack
	hash = hash_bytes(ram, g_skip_first, hash);
	hash = hash_bytes(ram + g_skip_last + 1, 0x1000 - (g_skip_last + 1), hash);
	return hash;
}

extern "C" const int16_t *ns_frame_mix(size_t *count)
{
	*count = g_mix.size() / 2;
	return g_mix.data();
}

extern "C" uint32_t ns_mix_rate(void)
{
	return 192000;
}

extern "C" uint64_t ns_z80_cycles(void)
{
	return g_decompiled ? g_decompiled->cycles() : g_z80_cycles;
}

extern "C" void ns_t6w28_state(ngp_t6w28 *chip, uint64_t *made)
{
	*chip = g_runtime_t6w28;
	*made = g_t6w28_samples.made;
}

extern "C" void ns_state_skip(unsigned first, unsigned last)
{
	g_skip_first = first;
	g_skip_last = last;
}

extern "C" void ns_decompiled_only(unsigned address, const uint8_t *data, size_t size, void (*missing)(void))
{
	g_driver_address = address;
	g_driver_data = data;
	g_driver_size = size;
	g_driver_missing = missing;
}

extern "C" void ns_watch_ram(void (*written)(unsigned offset), const uint8_t *(*hashed)(void))
{
	g_ram_written = written;
	g_ram_hashed = hashed;
}

extern "C" void ns_use_decompiled(const ns_decompiled *program)
{
	g_decompiled_wanted = program;
}

extern "C" bool ns_use_timing(const char *path)
{
	std::ifstream in(path);
	if (!in)
		return false;
	std::string kind;
	while (in >> kind)
	{
		if (kind == "loop" || kind == "irq" || kind == "repeat")
		{
			std::string address;
			in >> address;
			const uint16_t value = uint16_t(std::stoul(address, nullptr, 16));
			if (kind == "loop")
				g_model.loop = value;
			else if (kind == "irq")
				g_model.irq = value;
			else
				g_model.repeats.insert(value);
		}
		else if (kind == "driver")
		{
			std::string address, bytes;
			in >> address >> bytes;
			g_model.driver.clear();
			for (size_t at = 0; at + 1 < bytes.size(); at += 2)
				g_model.driver.push_back(uint8_t(std::stoul(bytes.substr(at, 2), nullptr, 16)));
		}
		else if (kind == "block")
		{
			std::string address, last;
			int cycles = 0, length = 0, extra = 0;
			in >> address >> cycles >> last >> length >> extra;
			g_model.blocks[uint16_t(std::stoul(address, nullptr, 16))] = { cycles, uint16_t(std::stoul(last, nullptr, 16)),
				uint8_t(length), extra };
		}
		else
		{
			std::string rest;
			std::getline(in, rest);
		}
	}
	g_model.wanted = !g_model.blocks.empty() && !g_model.driver.empty();
	return g_model.wanted;
}

extern "C" const uint8_t *ns_executed(void)
{
	return g_executed;
}

extern "C" uint16_t ns_z80_pc(void)
{
	return g_z80_pc;
}

extern "C" uint64_t ns_t6w28_unlike(void)
{
	return g_runtime_unlike;
}

extern "C" uint64_t ns_mix_unlike(void)
{
	return g_mix_unlike;
}
