/**
 *    Name:        test_sound.c
 *    Description: checks of sound_cpu.c: a jump of the decompiled Z80 program to code its C does not have ends the
 *                 run (sound_invalid_jump), and when its interrupts are taken
 *    Version:     0.2.0
 *    Created:     29-11-2026
 *    Modified:    30-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The program here stands in for a game's: a main loop, an IRQ and an NMI, each of which can make the jump.
 *    test_sound: with a host that ends the run, each jump reaches it once, with its address and the time of its
 *    block, and nothing of the program runs after it. Then the interrupts asked for while the program is a long turn
 *    ahead of the console, while it starts and while it is stopped, and the driver's restart from an NMI taken when it
 *    is asked for. Exits 0 when every check holds.
 *    test_sound CASE: a host that comes back ("back") or has nothing there ("nothing"): the process must end with
 *    status 3 at the jump; it exits 1 if the program goes on.
 */
#include "ngp/sound_cpu.h"
#include "sound/support.h"

#include <inttypes.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, what) do { if (!(condition)) { printf("FAILED: %s\n", what); failures++; } } while (0)

/* ---- the program ---- */

enum { NOWHERE, MAIN_LOOP, IRQ, NMI };

static int jump_in;                   /* where the jump is */
static unsigned turns, after;         /* the main loop's turns, and what ran after the jump */
static unsigned starts, irqs, nmis;   /* its starts, and the handlers' runs */
static int start_cycles, turn_cycles; /* what its start takes before its write to a port, and more for each turn */
static int restart_in_nmi;            /* the next NMI starts the driver over */

static void jump(int where, uint32_t address)
{
	if (jump_in != where)
		return;
	sound_invalid_jump(address);
	after++;
}

void SoundReset(void)
{
	starts++;
	interrupts_off();
	z80_block(50 + start_cycles);
	z80_block(10);
	port_out(0, 0);
	interrupts_on();
}

void SoundIRQ(void)
{
	z80_block(20);
	irqs++;
	jump(IRQ, 0x0038u);
	port_out(0, 0);
	z80_block(14);
	interrupts_on();
}

void SoundNMI(void)
{
	z80_block(30);
	nmis++;
	jump(NMI, 0x0066u);
	if (restart_in_nmi)
	{
		restart_in_nmi = 0;
		sound_restart();
	}
}

void SoundMainLoop(void)
{
	z80_block(100);
	if (++turns == 3)
		jump(MAIN_LOOP, 0x0EEEu);
	z80_block(40 + turn_cycles);
}

void sound_registers_push(void)
{
}

void sound_registers_pop(void)
{
}

/* ---- the host ---- */

static jmp_buf ended;
static unsigned faults;
static uint32_t fault_at;
static char fault_text[160];

static void fault(const char *what, uint32_t address)
{
	faults++;
	fault_at = address;
	snprintf(fault_text, sizeof(fault_text), "%s", what);
	longjmp(ended, 1);
}

static void fault_back(const char *what, uint32_t address)
{
	(void)what;
	(void)address;
}

static void psg_write(uint64_t time, unsigned offset, uint8_t data)
{
	(void)time;
	(void)offset;
	(void)data;
}

static uint8_t comm_read(void)
{
	return 0;
}

static void comm_write(uint8_t data)
{
	(void)data;
}

static void int5(int state)
{
	(void)state;
}

static ngp_sound_host host = { psg_write, comm_read, comm_write, int5, NULL, fault };

/* The program from its reset for 4000 clocks, the jump at 'where'. With a host that ends the run, it comes back
   here by it */
static void run(int where)
{
	jump_in = where;
	turns = after = faults = 0;
	fault_at = 0;
	fault_text[0] = '\0';
	ngp_sound_attach(0, &host);
	if (setjmp(ended))
		return;
	ngp_sound_start(0);
	ngp_sound_run(1000);
	ngp_sound_irq(1000);
	ngp_sound_nmi(1200);
	ngp_sound_run(4000);
}

static void check(int where, uint32_t address, const char *name)
{
	char time[64];

	run(where);
	snprintf(time, sizeof(time), "time %" PRIu64 " ", ngp_sound_now());
	if (faults != 1 || fault_at != address || after != 0 || !strstr(fault_text, time))
	{
		printf("FAILED: the jump in %s: %u faults, at %04X, %u times on after it, \"%s\" (its block's %s)\n", name,
			faults, (unsigned)fault_at, after, fault_text, time);
		failures++;
	}
}

/* The interrupts, with no jump. A turn takes 100140 cycles (200280 clocks), so the first one, at 120, is the only one
   until the console's time is past 200400: in all that time the program is ahead of the console */
static void check_interrupts(void)
{
	uint64_t before;

	jump_in = NOWHERE;
	turns = starts = irqs = nmis = 0;
	start_cycles = 0;
	turn_cycles = 100000;
	ngp_sound_attach(0, &host);
	ngp_sound_nmi(0);
	ngp_sound_irq(0);
	CHECK(nmis == 0 && irqs == 0 && starts == 0, "stopped, the Z80 takes nothing");
	ngp_sound_start(0);
	ngp_sound_run(1000);
	CHECK(starts == 1 && turns == 1 && nmis == 0 && irqs == 0, "its start, a turn, and nothing of what was asked before");
	ngp_sound_nmi(2000);
	CHECK(nmis == 1 && turns == 1, "an NMI is taken when it is asked for, in a long turn");
	ngp_sound_nmi(3000);
	CHECK(nmis == 2 && turns == 1, "and so is a second one before the next turn");
	ngp_sound_irq(30000);
	ngp_sound_irq(60000);
	ngp_sound_irq(90000);
	CHECK(irqs == 3 && turns == 1, "every IRQ asked for in a long turn is taken");
	before = ngp_sound_cycles();
	ngp_sound_run(90000);
	CHECK(ngp_sound_cycles() == before && turns == 1, "a run to a time already past does nothing more");
	ngp_sound_run(300000);
	CHECK(irqs == 3 && nmis == 2 && turns == 2, "none is taken again at the next turn");

	restart_in_nmi = 1;
	ngp_sound_nmi(310000);
	CHECK(nmis == 3 && starts == 2 && turns == 2, "the driver starts over from an NMI taken when it is asked for");
	ngp_sound_irq(600000);
	CHECK(irqs == 4 && turns == 3, "and it goes on after that, with its interrupts on");

	ngp_sound_stop(600000);
	ngp_sound_nmi(600100);
	ngp_sound_irq(600100);
	CHECK(nmis == 3 && irqs == 4, "stopped again, it takes nothing");

	turns = starts = irqs = 0;
	turn_cycles = 0;
	start_cycles = 8000;                  /* its write to a port is at 16100 */
	ngp_sound_attach(0, &host);
	ngp_sound_start(0);
	ngp_sound_irq(16098);
	CHECK(starts == 1 && irqs == 0, "an IRQ asked for before the start's write to a port is lost");
	ngp_sound_run(17000);
	CHECK(turns > 1 && irqs == 0, "and it is not taken later");
	ngp_sound_irq(17000);
	CHECK(irqs == 1, "the next one is taken");
	ngp_sound_attach(0, &host);
	ngp_sound_start(0);
	irqs = 0;
	ngp_sound_irq(16100);
	CHECK(irqs == 1, "and so is one asked for when the start writes to the port");
	turn_cycles = start_cycles = 0;
}

int main(int argc, char **argv)
{
	if (argc >= 2)
	{
		host.fault = !strcmp(argv[1], "back") ? fault_back : NULL;
		run(MAIN_LOOP);
		printf("FAILED: usage: test_sound [back|nothing], or it went on\n");
		return 1;
	}
	run(NOWHERE);
	CHECK(faults == 0 && turns > 3, "with no jump, the program runs to the end");
	check(MAIN_LOOP, 0x0EEEu, "the main loop");
	CHECK(turns == 3, "the main loop stops at its turn");
	check(IRQ, 0x0038u, "the IRQ");
	check(NMI, 0x0066u, "the NMI");
	run(NOWHERE);
	CHECK(faults == 0 && turns > 3, "and it can start again after a fault");
	check_interrupts();
	if (failures)
		printf("%d checks failed\n", failures);
	else
		printf("all checks passed\n");
	return failures ? 1 : 0;
}
