// license:BSD-3-Clause
// copyright-holders:Sebastian Toyos
/*
 * decompiled.hxx: ngpref --run-decompiled (ngpref_decompiled), the game's decompiled C (ngp/game.h: what the
 * game's tools/decompile_program.py writes with console-decomp's tlcs900/emit.py) run from the hand-over on, with
 * frame timing (--timing frames) on the runtime's board (--runtime-board).
 *
 * As --run-functions (functions.hxx), MAME's core runs the BIOS up to the cartridge's first instruction; there the
 * registers it hands over go to the C: the ones the entry takes (ngp_game_entry), and the ones the whole program
 * shares (XIZ, the SR but its flags, F''s bits but its flags, and XSP as the memory stack's pointer). The program
 * owns the run from then on: where it waits it calls the console's step (ngp_console_step, the same as the
 * function form's), and its interrupts are taken by the runtime's game.c, on the runtime's chip. The frames asked
 * for done, or the program off its path (ngp_game_host.fault), the step jumps back here (longjmp). The C has no
 * CPU: the state's hash is compared without the registers and the stack (--state-skip). From the hand-over on, the
 * program's data is the game's assets (--assets DIR, assets/ by default: ngp_game_load_data), and the board holds no
 * dump of the cartridge or of the BIOS: MAME's core read them up to there, as the BIOS's boot did.
 */

#ifdef NGP_DECOMPILED
#include "ngp/data_assets.h"
#include "ngp/game.h"

uint64_t g_dc_frame = 0;
std::FILE *g_dc_trace = nullptr;      // NGP_TRACE_FUNCTIONS=FILE: the functions as they start, with the frame

uint32_t g_dc_stack_top = 0;          // the hand-over's XSP: the memory stack never goes above it

void decompiled_trace(uint32_t address)
{
	static bool above = false;
	if (!above && memory_sp > g_dc_stack_top)
	{
		above = true;
		std::fprintf(g_dc_trace, "%" PRIu64 " above SP %06X before %06X\n", g_frame, unsigned(memory_sp), unsigned(address));
	}
	std::fprintf(g_dc_trace, "%" PRIu64 " %06X\n", g_frame, unsigned(address));
	std::fflush(g_dc_trace);
}

// (with the trace: the registers the C shares, at each frame's end)
void decompiled_frame_end(uint64_t frame, uint64_t time)
{
	if (g_dc_trace)
		std::fprintf(g_dc_trace, "%" PRIu64 " end SR %04X SP %06X XIZ %06X chip %d\n", frame, unsigned(sr_rest),
			unsigned(memory_sp), unsigned(xiz), int(g_runtime_cpu.check_irqs));
	board_frame_end(frame, time);
}

// The time of a wait's step as the runtime's chip sees it: its devices, then the micro DMA with the C's IFF
void decompiled_pass_time(int cycles)
{
	ngp_tmp95c061_run(&g_runtime_cpu, cycles);
	ngp_tmp95c061_dma(&g_runtime_cpu, (sr_rest >> 12) & 7);
}

[[noreturn]] void decompiled_run()
{
	if (!g_runtime_board)
		throw std::logic_error("--run-decompiled runs on the runtime's board (--runtime-board)");
	g_cpu->tl_state(&g_tr);
	g_tr_active = true;                 // (the TMP95C061's registers are the runtime chip's)
	g_frames_now = true;
	g_dc_frame = g_frame;
	uint32_t hand_over[20];
	for (int bank = 0; bank < 4; bank++)
	{
		hand_over[bank * 4 + 0] = g_tr.xwa[bank].d;
		hand_over[bank * 4 + 1] = g_tr.xbc[bank].d;
		hand_over[bank * 4 + 2] = g_tr.xde[bank].d;
		hand_over[bank * 4 + 3] = g_tr.xhl[bank].d;
	}
	hand_over[16] = g_tr.xix.d;
	hand_over[17] = g_tr.xiy.d;
	hand_over[18] = g_tr.xiz.d;
	hand_over[19] = g_tr.xssp.d;
	xiz = g_tr.xiz.d;
	xiy = g_tr.xiy.d;
	sr_rest = g_tr.sr.w.l & ~0xD7u;
	f_alt_rest = g_tr.f2.b.l & ~0xD7u;
	memory_sp = g_tr.xssp.d;
	g_dc_stack_top = memory_sp;
	// The program's data from here on is the game's assets (--assets): the board has no dump of the cartridge or
	// of the BIOS in it, and serves both spaces from the pieces (its save area and its flash's IDs stay its own)
	if (const char *problem = ngp_game_load_data(g_dc_assets.c_str()))
		throw std::runtime_error(std::string("--run-decompiled: the game's data in ") + g_dc_assets + ": " + problem);
	ngp_board.cartridge = nullptr;
	ngp_board.cartridge_size = 0;
	ngp_board.bios = nullptr;
	ngp_game.chip = &g_runtime_cpu;
	ngp_game.step = ngp_console_step;
	ngp_game.fault = functions_fault;
	if (const char *path = std::getenv("NGP_TRACE_FUNCTIONS"))
	{
		g_dc_trace = std::fopen(path, "w");
		ngp_game.trace = decompiled_trace;
	}
	g_fn_frame = g_frame;
	g_fn_vblank = functions_vblank(g_fn_frame);
	g_fn_next = g_until_next;
	g_fn_line_starts = g_until_line_starts;
	if (g_cpu_time >= g_fn_next)
		throw std::logic_error("--run-decompiled: the hand-over came at an event's time");
	const ngp_console_host host = { g_runtime_k2ge, g_runtime_pens.data(), board_pass, board_cpu_line,
		board_sound_until, decompiled_frame_end };
	ngp_console_start(g_cpu_time, g_frame, g_next_second, &g_window, &host);
	g_runtime_board_on = true;
	int why = setjmp(g_fn_jump);
	if (why == 0)
	{
		ngp_game_entry(hand_over);
		g_fn_fault = "the program's first function came back";
		why = 2;
	}
	if (why == 1)
		throw frames_done{};
	throw std::runtime_error(g_fn_fault);
}

// --decompiled-sound: the runtime's sound_cpu.c runs the game's decompiled Z80 program on ngpsound's chips
#include "ngp/sound_cpu.h"

ngp_sound_host g_dc_sound_host;

void decompiled_sound_attach(uint64_t time, const ns_decompiled_host *host)
{
	g_dc_sound_host = { host->psg_write, host->comm_read, host->comm_write, host->int5, host->trace };
	ngp_sound_attach(time, &g_dc_sound_host);
}

void decompiled_sound_use()
{
	static const ns_decompiled program = { decompiled_sound_attach, ngp_sound_run, ngp_sound_start, ngp_sound_stop,
		ngp_sound_nmi, ngp_sound_irq, ngp_sound_now, ngp_sound_cycles };
	if (g_dc_sound)
		ns_use_decompiled(&program);
}

void decompiled_summary()
{
	if (!g_dc_run)
		return;
	std::cout << "run as the decompiled C from frame " << g_dc_frame << ": " << ngp_game_interrupts
		<< " interrupts taken, " << ngp_game_steps << " waits' steps, " << ngp_game_objects_ended << " objects ended\n";
	size_t bytes = 0;
	const size_t pieces = ngp_assets_count(&bytes);
	std::cout << "the program's data: " << pieces << " pieces of the assets, " << bytes << " bytes; "
		<< ngp_board.data_missing << " reads over the bus where they have none";
	if (ngp_board.data_missing)
		std::cout << " (the first at " << std::hex << std::uppercase << ngp_board.first_missing << std::dec << ")";
	std::cout << '\n';
}
#else
void decompiled_sound_use() {}
[[noreturn]] void decompiled_run()
{
	throw std::logic_error("--run-decompiled needs ngpref_decompiled");
}
void decompiled_summary() {}
#endif
