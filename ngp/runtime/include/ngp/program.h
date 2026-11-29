/**
 *    Name:        program.h
 *    Description: a Neo Geo Pocket Color game's program as C functions (the translator's function form, and the
 *                 decompiled program after it) on the TLCS-900/H's state: what its generated code calls, and what
 *                 its host gives it
 *    Version:     0.1.0
 *    Created:     28-11-2026
 *    Modified:    28-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The program runs with frame timing (ngp/frames.h): its instructions take no time, and the time passes in its
 *    frame waits and its HALTs, where the host moves the console on by a step (ngp_program_host.step). Each
 *    function of the program is a C function on the CPU's state; a call is a C call, a return a C return, a jump
 *    inside a function a goto. A jump to another function's start (a tail call) leaves the CPU's PC at it and
 *    returns with ngp_program_tail set: whoever called the function goes on with the one at the PC (ngp_run),
 *    so that functions that jump into each other in a loop never grow the C stack. A call or a jump through a
 *    register finds its function by the PC (ngp_call: the game's table of entries, ngp_program_entries). Code
 *    the program copies into RAM has an entry for each copy, with the bytes it was translated from: the one the
 *    RAM holds runs.
 *
 *    Every instruction starts with ngp_begin, MAME's execute_run's check before an instruction: when the core or
 *    the TMP95C061 has interrupts to check, the shadow of an EI or a RETI, or the interrupt of the highest level
 *    allowed, taken as tmp95c061.cpp's tlcs900_check_irqs takes it (the PC and the SR pushed, the IFF raised,
 *    the vector read) and its handler run as a call, until its RETI comes back to the instruction. Where the
 *    program goes on after a call is where it was going: a call that comes back elsewhere, or a PC no entry
 *    has, is the host's fault (ngp_program_host.fault), which ends the run.
 */
#ifndef NGP_PROGRAM_H
#define NGP_PROGRAM_H

#include "ngp/tlcs900.h"
#include "ngp/tmp95c061.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ngp_function)(tlcs900_t *c);

/* A function's entry: its address, its C, and for code in RAM the bytes it was translated from (NULL else) */
typedef struct ngp_entry
{
	uint32_t address;
	ngp_function function;
	const uint8_t *bytes;
	uint16_t length;
} ngp_entry;

/* The game's (its generated code): every function's entry, by address (an address twice for two copies in RAM) */
extern const ngp_entry ngp_program_entries[];
extern const unsigned ngp_program_entry_count;

/* What the host gives: the TMP95C061's devices the program's CPU runs on, a step of the time (frame timing:
   the console moves on and the chip's devices with it), a byte of RAM read with no side effect (for the copies
   in RAM), and what to do when the program leaves its path (it does not come back) */
typedef struct ngp_program_host
{
	ngp_tmp95c061 *chip;
	void (*step)(void);
	uint8_t (*peek)(uint32_t address);
	void (*fault)(const char *what, uint32_t pc);
	int (*instruction)(tlcs900_t *c);   /* (optional) the instruction at the PC alone: 0 when it has none */
} ngp_program_host;

extern ngp_program_host ngp_program;

/* Set by a tail call: the function at the PC goes on */
extern int ngp_program_tail;

/* The counts: interrupts taken, frame waits and HALTs' steps, instructions run alone (where a call came back
   to an address no function starts at; the first such address) */
extern uint64_t ngp_program_interrupts, ngp_program_steps, ngp_program_stepped, ngp_program_unwound;
extern uint32_t ngp_program_stepped_first;

/* MAME's check before an instruction (the slow part: ngp_check) */
void ngp_check(tlcs900_t *c);
static inline void ngp_begin(tlcs900_t *c)
{
	if (c->check_irqs || ngp_program.chip->check_irqs || c->irq_inhibit)
		ngp_check(c);
}

/* Runs 'function', and the functions its tail calls go on to */
void ngp_run(tlcs900_t *c, ngp_function function);

/* The function at the PC (a call or a jump through a register, a vector's handler), as ngp_run */
void ngp_call(tlcs900_t *c);

/* After a call made at 'at': the program goes on at 'expected', running first, function by function, the code
   the call came back to when it came back elsewhere (an address the program pushed for itself) */
void ngp_returned(tlcs900_t *c, uint32_t expected, uint32_t at);

/* A frame wait's branch back was taken: a step of the time */
void ngp_frame_wait(tlcs900_t *c);

/* HALT: steps of the time until the core has interrupts to check, then the check */
void ngp_halt(tlcs900_t *c);

/* The micro DMA's registers, the core's, copied to the chip and back around its run (for the host's step) */
void ngp_dma(tlcs900_t *c);

#ifdef __cplusplus
}
#endif

#endif
