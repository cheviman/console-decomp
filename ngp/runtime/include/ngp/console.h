/**
 *    Name:        console.h
 *    Description: the Neo Geo Pocket Color's time with frame timing (ngp/frames.h), as a program running as C
 *                 functions moves it: the steps of its waits, the K2GE's lines, the clock's seconds, the frames
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The program calls ngp_console_step where it waits (ngp_program_host.step): the TMP95C061's devices run for a
 *    step of at most NGP_FRAMES_STEP master clocks towards the console's next event, and at the event the events
 *    due fire, in the order ngpref --timing frames fires them: the sound side brought up to it, the K2GE's (the
 *    start of a line, MAME's timer_callback: VBLANK raised or lowered, HBLANK raised, the line before drawn; the
 *    end of an HBLANK at dot 480 of lines 0-150 and 198), a second of the clock; and at VBLANK (the start of line
 *    152) the frame ends. Then the next event is chosen, and the time goes on until it is short of one again.
 *    Nothing is allocated: the K2GE's memory and the picture's pens are the host's.
 */
#ifndef NGP_CONSOLE_H
#define NGP_CONSOLE_H

#include "ngp/k2ge.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What the console calls of its host */
typedef struct ngp_console_host
{
	uint8_t *k2ge;                                         /* the K2GE's 16 KB */
	uint8_t *pens;                                         /* the picture: 160 x 152 pens (ngp/k2ge.h) */
	void (*pass)(int cycles);                              /* the TMP95C061's A/D, timers and micro DMA for a step */
	void (*cpu_line)(unsigned line, int state);            /* a line of the TMP95C061 (NGP_TMP95C061_INT4, _TIO) */
	void (*sound_until)(uint64_t time);                    /* the sound side brought up to 'time' (may be NULL) */
	void (*frame_end)(uint64_t frame, uint64_t time);      /* VBLANK of frame 'frame' began at 'time' */
} ngp_console_host;

/* The console's time from 'now' (master clocks since the start of frame 0), in frame 'frame' (1 the first),
   with the clock's next second at 'next_second', the window the K2GE took at its line 0 */
void ngp_console_start(uint64_t now, uint64_t frame, uint64_t next_second, const ngp_k2ge_window *window,
	const ngp_console_host *host);

/* The present, the frame running, and the beam's line and dot now (for the K2GE's reads) */
uint64_t ngp_console_now(void);
uint64_t ngp_console_frame(void);
unsigned ngp_console_line(void);
unsigned ngp_console_dot(void);

/* A step of the program's wait */
void ngp_console_step(void);

#ifdef __cplusplus
}
#endif

#endif
