/**
 *    Name:        console.c
 *    Description: the Neo Geo Pocket Color's time with frame timing, as a program running as C functions moves
 *                 it: ngp/console.h
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The K2GE's two timers are MAME's k1ge.cpp's: the line timer at dot 0 of every line (timer_callback), and the
 *    HBLANK's end at dot 480 of the lines it raised HBLANK on (hblank_on_timer_callback). The steps and the order
 *    of the events are ngpref's under --timing frames (run_until, run_frames_until), so that a program run here
 *    gives the reference's hashes.
 */

#include "ngp/console.h"
#include "ngp/frames.h"
#include "ngp/machine.h"
#include "ngp/tmp95c061.h"

#define LINE    ((uint64_t)NGP_LINE_CLOCKS)
#define FRAME   ((uint64_t)NGP_FRAME_CLOCKS)
#define SECOND  ((uint64_t)NGP_MASTER_CLOCK)
#define NONE    UINT64_MAX

static struct
{
	ngp_console_host host;
	ngp_k2ge_window window;
	uint64_t now;
	uint64_t frame;
	uint64_t vblank;               /* the start of the running frame's line 152 */
	uint64_t next_line;            /* the next line's start */
	uint64_t hblank_off;           /* the end of the HBLANK raised on this line, or NONE */
	uint64_t next_second;
	uint64_t next;                 /* the next event */
} console;

static uint64_t vblank_of(uint64_t frame)
{
	return (frame - 1) * FRAME + NGP_VBLANK_LINE * LINE;
}

static void choose_next(void)
{
	uint64_t next = console.next_line;
	if (console.hblank_off < next)
		next = console.hblank_off;
	if (console.next_second < next)
		next = console.next_second;
	if (console.vblank < next)
		next = console.vblank;
	console.next = next;
}

void ngp_console_start(uint64_t now, uint64_t frame, uint64_t next_second, const ngp_k2ge_window *window,
	const ngp_console_host *host)
{
	const uint64_t line = (now % FRAME) / LINE;
	const uint64_t dot = now % LINE;

	console.host = *host;
	console.window = *window;
	console.now = now;
	console.frame = frame;
	console.vblank = vblank_of(frame);
	console.next_line = (now / LINE + 1) * LINE;
	/* the HBLANK's end the line timer set at this line's start, if it is still to come */
	console.hblank_off = (line < 151 || line == NGP_LINES - 1) && dot < NGP_K2GE_HBLANK_OFF
		? now - dot + NGP_K2GE_HBLANK_OFF : NONE;
	console.next_second = next_second;
	choose_next();
}

uint64_t ngp_console_now(void)
{
	return console.now;
}

uint64_t ngp_console_frame(void)
{
	return console.frame;
}

unsigned ngp_console_line(void)
{
	return (unsigned)((console.now % FRAME) / LINE);
}

unsigned ngp_console_dot(void)
{
	return (unsigned)(console.now % LINE);
}

/* MAME's timer_callback at a line's start, with the runtime's K2GE */
static void line_starts(uint64_t time)
{
	const unsigned line = (unsigned)((time % FRAME) / LINE);
	ngp_k2ge_calls calls;

	ngp_k2ge_line_start(console.host.k2ge, line, &console.window, &calls);
	if (calls.vblank != NGP_K2GE_NO_CALL)
		console.host.cpu_line(NGP_TMP95C061_INT4, calls.vblank);
	if (calls.hblank != NGP_K2GE_NO_CALL)
		console.host.cpu_line(NGP_TMP95C061_TIO, calls.hblank);
	if (calls.hblank_off)
		console.hblank_off = time + NGP_K2GE_HBLANK_OFF;
	if (line >= 1 && line <= NGP_K2GE_HEIGHT)
		ngp_k2ge_draw_line(console.host.k2ge, &console.window, line - 1,
			console.host.pens + (line - 1) * NGP_K2GE_WIDTH);
	console.next_line = time + LINE;
}

/* The events at 'time', in ngpref's order */
static void fire(uint64_t time)
{
	if (console.host.sound_until)
		console.host.sound_until(time);
	if (time == console.next_line)
		line_starts(time);
	else if (time == console.hblank_off)
	{
		console.hblank_off = NONE;
		console.host.cpu_line(NGP_TMP95C061_TIO, 0);
	}
	if (console.next_second <= time)
	{
		ngp_clock_second();
		console.next_second += SECOND;
	}
	if (time >= console.vblank)
	{
		console.host.frame_end(console.frame, time);
		console.frame++;
		console.vblank = vblank_of(console.frame);
	}
}

void ngp_console_step(void)
{
	uint64_t step = console.next - console.now;

	if (step > NGP_FRAMES_STEP)
		step = NGP_FRAMES_STEP;
	console.host.pass((int)step);
	console.now += step;
	while (console.now >= console.next)
	{
		fire(console.next);
		choose_next();
	}
}
