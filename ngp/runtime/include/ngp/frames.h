/**
 *    Name:        frames.h
 *    Description: frame timing for the Neo Geo Pocket Color: the console's time as the translated and the
 *                 decompiled program run, and as ngpref --timing frames runs the original: instructions take
 *                 no time, and the time passes only where the program waits
 *    Version:     0.1.0
 *    Created:     28-11-2026
 *    Modified:    28-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The Mega Drive's frame timing (md/frames.h) for a console whose CPU also plays samples on its timers and
 *    takes the line interrupts of its video chip: here the time does not jump to the next frame, it passes in
 *    steps, and the interrupts come at their times while the program waits.
 *
 *    From the hand-over on (the cartridge's first instruction; the BIOS's boot runs at the console's pace
 *    before it), the program runs at one moment: its instructions take no time, the TMP95C061's timers and A/D
 *    do not move while it runs, and the interrupts it asks for itself (an EI, a write of an interrupt
 *    register, a request already there) are taken between its instructions as the core takes them. The
 *    program waits where it takes the branch back of one of the game's frame waits (loops that write nothing and
 *    test what an interrupt, the Z80 or the I/O changes, and delay loops) or is in HALT. A wait is a step of the
 *    time: NGP_FRAMES_STEP master clocks, or less where the console has an event sooner (a line's start, the end
 *    of an HBLANK, a second of the clock, the frame's end): the TMP95C061's A/D and timers and its micro DMA run
 *    for the step, and the board's events fire at their times. Then the program goes on at that moment: an
 *    interrupt whose request the step raised is taken before its next instruction, if its level is allowed,
 *    and the loop tests again (one step a time round); HALT goes on with steps until one leaves the core
 *    interrupts to check. So the program never lags, and every interrupt the time raises comes while it waits,
 *    at most NGP_FRAMES_STEP clocks after its request.
 */
#ifndef NGP_FRAMES_H
#define NGP_FRAMES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The master clocks a step of a wait takes (MAME's core counts 8 cycles a step of HALT) */
#define NGP_FRAMES_STEP 8u

/* The game's (a source of its own, which ngpref and the program link): its frame waits, the addresses of the
   branches back of the loops where it waits for an interrupt, the cartridge's and the BIOS's */
extern const uint32_t ngp_game_frame_waits[];
extern const unsigned ngp_game_frame_wait_count;

/* Whether the instruction at 'pc' is one of the game's frame waits */
int ngp_frame_wait_at(uint32_t pc);

#ifdef __cplusplus
}
#endif

#endif
