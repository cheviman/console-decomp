/**
 *    Name:        sound_cpu.c
 *    Description: runs a Neo Geo Pocket Color game's decompiled Z80 sound program on the console's time: the
 *                 timing model (ngp/sound_cpu.h, sound/support.h)
 *    Version:     0.2.0
 *    Created:     29-11-2026
 *    Modified:    30-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The sound program is C (arcade-decomp's decompile_sound.py) and keeps the Z80's time itself: every basic
 *    block of the original starts with z80_block(cycles). The rules, which ngpref keeps for MAME's Z80 with
 *    --sound-timing, are SegaSonic's runtime's and s32ref's, but for the ones of the loop's top and of the start:
 *      - the Z80's time moves on by each block's cycles (arcade-decomp's z80/timing.py), a condition's longer way
 *        its extra ones, every round of a block move but its last 21;
 *      - when a block starts, the NMI the TLCS-900/H asked for is taken (11 cycles; IFF1 off, kept in IFF2 for
 *        its RETN), then the IRQ if its line is up and the Z80 lets interrupts in (not right after an EI that
 *        ended the block before): 13 cycles, then the handler; after it returns the same is looked at again;
 *      - everything a block reads and writes happens at the time it starts;
 *      - the console runs the program whenever its time moves on: from its reset once the TLCS-900/H lets the Z80
 *        run, then the main loop a turn at a time until the Z80's time is past the console's. At the loop's top it
 *        takes the interrupts asked for, then waits there if its time is past, and else starts a turn. Stopped, the
 *        Z80 waits there; started again, it starts from its reset;
 *      - an NMI and an IRQ are taken when they are asked for, at the loop's top: the Z80 may have run a whole turn
 *        ahead of the console's time, which can be longer than a frame, and the original answers in the middle of
 *        it. (One taken only at the next turn answers too late, and a second one asked for before it is lost: the
 *        line is one flag.) The handler's time goes after that turn;
 *      - an IRQ asked for before the Z80's time of its start's write to a port is lost: that write takes the line
 *        down, and the start runs with the interrupts off;
 *      - the driver's restart (its NMI's command 0, sound_restart): the Z80 goes back to its reset, out of the
 *        NMI and the calls it was in.
 *    The registers the program's functions share (its registers.h) are kept around an interrupt's handler, which
 *    pushes what it uses and pops it before it returns.
 */
#include "ngp/sound_cpu.h"
#include "sound/support.h"

#include <inttypes.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define Z80_PERIOD 2u            /* master clocks a Z80 cycle */
#define IRQ_CYCLES 13
#define NMI_CYCLES 11

static struct
{
	const ngp_sound_host *host;
	uint64_t clock;           /* where the next block starts, master clocks */
	uint64_t access;          /* when the block running does what it does */
	uint64_t cycles;
	int iff1, iff2;
	int after_ei;             /* EI ended the block before */
	int line;                 /* the IRQ */
	int nmi;                  /* an NMI the TLCS-900/H asked for, not taken yet */
	int enabled;              /* the TLCS-900/H lets the Z80 run */
	int started;              /* past its reset: the main loop runs */
	uint64_t line_down;       /* when its start last took the IRQ's line down */
	int depth;                /* interrupts' handlers running */
	jmp_buf restart;
} z80;

/* A console time as the Z80's: up to its next cycle (the Z80 counts in cycles of two master clocks) */
static uint64_t z80_time(uint64_t time)
{
	return (time + Z80_PERIOD - 1u) / Z80_PERIOD * Z80_PERIOD;
}

/* The NMI asked for, then the IRQ if the Z80 takes one, until there is nothing more to take */
static void take_interrupts(void)
{
	for (;;)
	{
		if (z80.nmi)
		{
			z80.nmi = 0;
			z80.iff2 = z80.iff1;
			z80.iff1 = 0;
			z80.clock += NMI_CYCLES * Z80_PERIOD;
			z80.depth++;
			sound_registers_push();
			SoundNMI();
			sound_registers_pop();
			z80.depth--;
			z80.iff1 = z80.iff2;          /* its RETN */
			continue;
		}
		if (!z80.iff1 || z80.after_ei || !z80.line)
			break;
		z80.iff1 = z80.iff2 = 0;
		z80.clock += IRQ_CYCLES * Z80_PERIOD;
		z80.depth++;
		sound_registers_push();
		SoundIRQ();
		sound_registers_pop();
		z80.depth--;
	}
}

void z80_block(int cycles)
{
	take_interrupts();
	z80.after_ei = 0;
	z80.access = z80.clock;
	z80.clock += (uint64_t)cycles * Z80_PERIOD;
	z80.cycles += (uint64_t)cycles;
}

void z80_cycles(int cycles)
{
	z80.clock += (uint64_t)cycles * Z80_PERIOD;
	z80.cycles += (uint64_t)cycles;
}

void interrupts_on(void)
{
	z80.iff1 = z80.iff2 = 1;
}

void interrupts_on_after_block(void)
{
	z80.iff1 = z80.iff2 = 1;
	z80.after_ei = 1;
}

void interrupts_off(void)
{
	z80.iff1 = z80.iff2 = 0;
}

/* F000-F007, where nothing is on the Z80's bus: the main loop's registers between its turns (BC, DE, IX, IY: the
   game's decompile_sound_program.py) */
static uint8_t loop_registers[8];

uint8_t z80_read8(uint16_t address)
{
	if (address < 0x1000u)
		return ngp_board.sound_ram[address];
	if (address >= 0xF000u && address < 0xF008u)
		return loop_registers[address - 0xF000u];
	if (address == 0x8000u)
		return z80.host->comm_read();
	return 0;
}

uint16_t z80_read16(uint16_t address)
{
	const uint8_t low = z80_read8(address);
	return (uint16_t)(low | z80_read8((uint16_t)(address + 1u)) << 8);
}

void z80_write8(uint16_t address, uint8_t value)
{
	if (address < 0x1000u)
		ngp_board.sound_ram[address] = value;
	else if (address >= 0xF000u && address < 0xF008u)
		loop_registers[address - 0xF000u] = value;
	else if (address == 0x4000u || address == 0x4001u)
		z80.host->psg_write(z80.access, address & 1u, value);
	else if (address == 0x8000u)
		z80.host->comm_write(value);
	else if (address == 0xC000u)
		z80.host->int5(1);
}

void z80_write16(uint16_t address, uint16_t value)
{
	z80_write8(address, (uint8_t)value);
	z80_write8((uint16_t)(address + 1u), (uint8_t)(value >> 8));
}

uint8_t port_in(uint8_t port)
{
	(void)port;
	return 0;
}

/* (MAME's ngp.cpp: a write to any port clears the Z80's IRQ and the TLCS-900/H's INT5) */
void port_out(uint8_t port, uint8_t value)
{
	(void)port;
	(void)value;
	if (!z80.started)
		z80.line_down = z80.access;
	z80.line = 0;
	z80.host->int5(0);
}

void move_block(uint16_t source, uint16_t destination, uint16_t count, bool upward)
{
	const uint32_t rounds = count ? count : 0x10000u;
	uint32_t round;

	for (round = 0; round < rounds; round++)
	{
		z80_write8(destination, z80_read8(source));
		source = (uint16_t)(upward ? source + 1u : source - 1u);
		destination = (uint16_t)(upward ? destination + 1u : destination - 1u);
	}
	z80.clock += 21u * Z80_PERIOD * (uint64_t)(rounds - 1u);
	z80.cycles += 21u * (uint64_t)(rounds - 1u);
}

void sound_trace(uint16_t address)
{
	if (z80.host->trace)
		z80.host->trace(address, z80.clock);
}

/* A jump to code the program's C does not have: the host ends the run, and if it does not, the process ends here.
   It never comes back, as the C has nothing right to go on with */
void sound_invalid_jump(uint32_t address)
{
	char what[120];

	snprintf(what, sizeof(what), "the Z80's program jumped to code its C does not have, at the time %" PRIu64
		" (master clocks)", z80.access);
	if (z80.host->fault)
		z80.host->fault(what, address);
	fflush(NULL);
	fprintf(stderr, "%s, to %04X, and the host did not end the run\n", what, (unsigned)address);
	fflush(stderr);
	_Exit(3);
}

/* The driver starts over at 0000: its RETN puts IFF1 back, and the NMI and the calls it was in are left */
void sound_restart(void)
{
	z80.iff1 = z80.iff2;
	z80.depth = 0;
	longjmp(z80.restart, 1);
}

/* ---- the console's side ---- */

void ngp_sound_attach(uint64_t time, const ngp_sound_host *host)
{
	z80.host = host;
	z80.clock = z80.access = z80_time(time);
	z80.cycles = 0;
	z80.iff1 = z80.iff2 = 0;
	z80.after_ei = z80.line = z80.nmi = 0;
	z80.enabled = z80.started = 0;
	z80.line_down = 0;
	z80.depth = 0;
	memset(loop_registers, 0, sizeof(loop_registers));
}

void ngp_sound_run(uint64_t time)
{
	if (!z80.enabled)
	{
		if (z80.clock < z80_time(time))
			z80.clock = z80_time(time);
		return;
	}
	if (setjmp(z80.restart))
		z80.started = 0;
	if (!z80.started)
	{
		SoundReset();
		z80.started = 1;
	}
	for (;;)
	{
		take_interrupts();
		if (z80.clock >= time)
			break;
		SoundMainLoop();
	}
}

void ngp_sound_start(uint64_t time)
{
	ngp_sound_run(time);
	if (z80.clock < z80_time(time))
		z80.clock = z80_time(time);
	z80.enabled = 1;
	z80.started = 0;
	z80.iff1 = z80.iff2 = 0;
	z80.after_ei = 0;
	z80.line = 0;
	z80.nmi = 0;              /* (MAME's reset forgets an NMI asked for while the Z80 was stopped) */
}

void ngp_sound_stop(uint64_t time)
{
	ngp_sound_run(time);
	z80.enabled = 0;
}

void ngp_sound_nmi(uint64_t time)
{
	ngp_sound_run(time);
	z80.nmi = 1;
	ngp_sound_run(time);      /* (its handler, between two turns. Stopped, the Z80 takes nothing) */
}

void ngp_sound_irq(uint64_t time)
{
	ngp_sound_run(time);
	if (time < z80.line_down)
		return;
	z80.line = 1;
	ngp_sound_run(time);
}

uint64_t ngp_sound_now(void)
{
	return z80.access;
}

uint64_t ngp_sound_cycles(void)
{
	return z80.cycles;
}
