/**
 *    Name:        test_game.c
 *    Description: checks what must never come back to the decompiled C (ngp/game.h: ngp_invalid_jump,
 *                 ngp_unreachable by both its names, ngp_power_off), with hosts that end the run and with hosts
 *                 that do not
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    test_game: with a host that ends the run, each one reaches it once, with its address, and the power off reaches
 *    its own function and not the fault's, with the frame that was running. Exits 0 when every check holds.
 *
 *    test_game CASE: a host that comes back, or has nothing there ("jump", "unreachable", "nothing", "power",
 *    "power-nothing"): the process must end with status 3 at the call; it exits 1 if the program goes on.
 */
#include "ngp/game.h"
#include "ngp/console.h"

/* (again, as a program's file may have it after ngp/game.h: in C23 it must not bring its own unreachable back) */
#include <stddef.h>

#include <setjmp.h>
#include <stdio.h>
#include <string.h>

/* What a game's table.c has, for a game of nothing */
uint32_t xiz, sr_rest, f_alt_rest, memory_sp, xiy;
static const void *no_table;
const game_table game_tables[] = { { "None", 0x200000u, &no_table } };
const size_t game_table_count = 0;

static void nothing(void)
{
}

const ngp_code_entry ngp_game_code[] = { { 0x200040u, nothing } };
const unsigned ngp_game_code_count = 1;
uint32_t *const ngp_game_scratch[] = { &xiy };
const unsigned ngp_game_scratch_count = 1;

void ngp_game_entry(const uint32_t *hand_over)
{
	(void)hand_over;
}

static int failures;

#define CHECK(condition, what) do { if (!(condition)) { printf("FAILED: %s\n", what); failures++; } } while (0)

static jmp_buf ended;
static unsigned faults, power_offs;
static uint32_t fault_at;

static void fault(const char *what, uint32_t address)
{
	(void)what;
	faults++;
	fault_at = address;
	longjmp(ended, 1);
}

static void power_off(void)
{
	power_offs++;
	longjmp(ended, 1);
}

static void fault_back(const char *what, uint32_t address)
{
	(void)what;
	(void)address;
}

/* As the decompiled C's functions that return a value: they end in a switch and then, with no return, in what
   never comes back, by the name the writer prints and by the runtime's */
static uint32_t by_the_writers_name(uint32_t index)
{
	switch (index)
	{
	case 0:
		return 10;
	case 4:
		return 20;
	}
	unreachable();
}

static uint32_t by_the_runtimes_name(uint32_t index)
{
	switch (index)
	{
	case 0:
		return 30;
	}
	ngp_unreachable();
}

static uint32_t by_a_default(uint32_t index)
{
	switch (index)
	{
	case 0:
		return 40;
	default:
		ngp_invalid_jump(0x3E1234u);
	}
}

static void call(unsigned which, uint32_t index)
{
	volatile uint32_t result = 0;

	if (setjmp(ended))
		return;
	if (which == 0)
		result = by_the_writers_name(index);
	else if (which == 1)
		result = by_the_runtimes_name(index);
	else if (which == 2)
		result = by_a_default(index);
	else
		ngp_power_off();
	printf("FAILED: %u went on (%u)\n", which, (unsigned)result);
	failures++;
}

static void check_ends(void)
{
	static const ngp_console_host host;
	static const ngp_k2ge_window window;

	CHECK(by_the_writers_name(0) == 10 && by_the_writers_name(4) == 20 && by_the_runtimes_name(0) == 30
		&& by_a_default(0) == 40, "the cases that return");
	ngp_game.fault = fault;
	ngp_game.power_off = power_off;
	call(0, 1);
	CHECK(faults == 1 && fault_at == 0, "the writer's name reaches the host's fault");
	call(1, 1);
	CHECK(faults == 2 && fault_at == 0, "the runtime's name reaches it");
	call(2, 1);
	CHECK(faults == 3 && fault_at == 0x3E1234u, "a jump reaches it, with its address");
	CHECK(power_offs == 0 && ngp_game_power_off_frame == 0, "none of them is a power off");
	ngp_console_start(0, 455, 0, &window, &host);
	call(3, 0);
	CHECK(faults == 3 && power_offs == 1, "the power off reaches its own function, and not the fault's");
	CHECK(ngp_game_power_off_frame == 455, "and its frame is the one that was running");
	ngp_game.power_off = NULL;
	call(3, 0);
	CHECK(faults == 4 && power_offs == 1, "with none, it reaches the fault's");
}

int main(int argc, char **argv)
{
	if (argc < 2)
	{
		check_ends();
		if (failures)
			printf("%d checks failed\n", failures);
		else
			printf("all checks passed\n");
		return failures ? 1 : 0;
	}
	ngp_game.fault = fault_back;
	ngp_game.power_off = nothing;
	if (!strcmp(argv[1], "jump"))
		ngp_invalid_jump(0x200100u);
	if (!strcmp(argv[1], "unreachable"))
		by_the_writers_name(1);
	if (!strcmp(argv[1], "power"))
		ngp_power_off();
	ngp_game.fault = NULL;
	ngp_game.power_off = NULL;
	if (!strcmp(argv[1], "nothing"))
		ngp_invalid_jump(0x200100u);
	if (!strcmp(argv[1], "power-nothing"))
		ngp_power_off();
	printf("FAILED: usage: test_game [jump|unreachable|nothing|power|power-nothing], or it went on\n");
	return 1;
}
