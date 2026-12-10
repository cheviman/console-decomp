// license:BSD-3-Clause
// copyright-holders:Sebastian Toyos
/*
 * functions.hxx: ngpref --run-functions, the game's program as C functions (ngp/program.h: what the game's
 * tools/recompile.py writes with console-decomp's tlcs900/functions.py) run from the hand-over on, with frame
 * timing (ngp/frames.h, --timing frames).
 *
 * MAME's core runs the BIOS up to the cartridge's first instruction, where on_instruction stops it before that
 * instruction runs (handover_reached, caught in run_cpu_until): its state is copied into the translation's CPU
 * (g_tr), and the program's function at the entry is called; it never comes back. From then on the program owns
 * the run, as a port's does: where it waits (a frame wait, HALT) it calls the host's step (functions_step), which
 * moves the console on as run_until and run_frames_until do with MAME's core under --timing frames, in the same
 * order: the TMP95C061's devices for a step of at most NGP_FRAMES_STEP clocks towards the next event, the events
 * at their times, and at VBLANK the frame's end (the controls, the hashes); the program goes on after each step
 * (it runs only while the time is short of the next event, as there). When the frames asked for are done, or the
 * program leaves its path (ngp_program_host.fault), the step jumps back to functions_run (longjmp), which ends
 * the run. The hooks the board and the K2GE call reach the runtime's chip, as with --run-translated.
 */

#ifdef NGP_TRANSLATED
#ifndef NGP_DECOMPILED
#include "ngp/program.h"
#endif

uint64_t g_fn_next = 0;                 // the event the console is moving to, as run_until chose it
bool g_fn_line_starts = false;
uint64_t g_fn_frame = 0, g_fn_vblank = 0;
std::jmp_buf g_fn_jump;
std::string g_fn_fault;

uint64_t functions_vblank(uint64_t frame)
{
	return (frame - 1) * kFrame + kVblankLine * kLine;
}

// A step of a wait: the devices for at most NGP_FRAMES_STEP clocks; at the event, the events, the frame's end at
// VBLANK, and the next event (run_until's choice), until the time is short of one again
void functions_step()
{
	const uint64_t step = std::min<uint64_t>(NGP_FRAMES_STEP, g_fn_next - g_cpu_time);
	g_cpu->pass_time(int(step));
	g_cpu_time += step;
	g_frame_steps++;
	while (g_cpu_time >= g_fn_next)
	{
		fire_events(g_fn_next, g_fn_line_starts);
		if (g_fn_next >= g_fn_vblank)
		{
			g_end_frame(g_fn_frame, g_fn_vblank);
			if (++g_fn_frame > g_frames)
				std::longjmp(g_fn_jump, 1);
			g_frame = g_fn_frame;
			g_fn_vblank = functions_vblank(g_fn_frame);
		}
		g_fn_next = std::min({ nv_next_event(), g_next_second, g_fn_vblank });
		g_fn_line_starts = nv_next_event() == g_fn_next && g_fn_next % kLine == 0;
	}
}

void functions_fault(const char *what, uint32_t pc)
{
	char text[160];
	std::snprintf(text, sizeof(text), "%s, at %06X", what, unsigned(pc));
	g_fn_fault = text;
	std::longjmp(g_fn_jump, 2);
}

// --runtime-board: the runtime's console moves the time; the TMP95C061's lines reach the runtime's chip, as
// execute_set_input does with the translated program
void board_cpu_line(unsigned line, int state)
{
	if (ngp_tmp95c061_set_input(&g_runtime_cpu, line, state))
		g_tr.halted = 0;
}

void board_pass(int cycles)
{
	g_cpu->pass_time(cycles);
	g_frame_steps++;
}

void board_sound_until(uint64_t time)
{
	ns_run_until(time);
}

void board_frame_end(uint64_t frame, uint64_t time)
{
	g_frame = frame;
	g_end_frame(frame, time);
	if (frame >= g_frames)
		std::longjmp(g_fn_jump, 1);
	g_frame = frame + 1;
}

#ifndef NGP_DECOMPILED
uint8_t functions_peek(uint32_t address)
{
	return ngp_translated_peek(address);
}

[[noreturn]] void functions_run()
{
	g_cpu->tl_state(&g_tr);
	g_tr.host = nullptr;
	g_tr.read8 = tr_read;
	g_tr.write8 = tr_write;
	g_tr_active = true;
	g_frames_now = true;
	g_tr_frame = g_frame;
	ngp_program.chip = &g_runtime_cpu;
	ngp_program.step = functions_step;
	ngp_program.peek = functions_peek;
	ngp_program.fault = functions_fault;
	ngp_program.instruction = ngp_translated_step;
	g_fn_frame = g_frame;
	g_fn_vblank = functions_vblank(g_fn_frame);
	g_fn_next = g_until_next;
	g_fn_line_starts = g_until_line_starts;
	if (g_cpu_time >= g_fn_next)
		throw std::logic_error("--run-functions: the hand-over came at an event's time");
	if (g_runtime_board)
	{
		const ngp_console_host host = { g_runtime_k2ge, g_runtime_pens.data(), board_pass, board_cpu_line,
			board_sound_until, board_frame_end };
		ngp_console_start(g_cpu_time, g_frame, g_next_second, &g_window, &host);
		g_runtime_board_on = true;
		ngp_program.step = ngp_console_step;
	}
	int why = setjmp(g_fn_jump);
	if (why == 0)
	{
		ngp_call(&g_tr);
		g_fn_fault = "the program's first function came back";
		why = 2;
	}
	if (why == 1)
		throw frames_done{};
	throw std::runtime_error(g_fn_fault);
}

void functions_summary()
{
	if (!g_fn_run)
		return;
	std::cout << "run as functions from frame " << g_tr_frame << ": " << ngp_program_interrupts << " interrupts taken, "
		<< ngp_program_steps << " waits' steps, " << ngp_program_unwound << " calls left, " << ngp_program_stepped
		<< " instructions alone";
	if (ngp_program_stepped)
		std::cout << " (the first at " << std::hex << std::uppercase << ngp_program_stepped_first << std::dec << ')';
	std::cout << '\n';
}
#else
// (ngpref_decompiled: the function form is not linked: its runtime's names are the decompiled C's)
[[noreturn]] void functions_run()
{
	throw std::logic_error("--run-functions is ngpref_translated's");
}
void functions_summary() {}
#endif
#else
void board_cpu_line(unsigned, int) {}
[[noreturn]] void functions_run()
{
	throw std::logic_error("--run-functions needs ngpref_translated");
}
void functions_summary() {}
#endif
