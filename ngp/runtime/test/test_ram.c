/**
 *    Name:        test_ram.c
 *    Description: checks where the decompiled C's addresses go (ngp/ram.h's ram_at): the work RAM, the Z80's RAM
 *                 after it and the addresses outside them; or, in a build with NGP_RAM_GUARD, that an access
 *                 outside the work RAM stops the program
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    test_ram: every address of 004000-006FFF is its byte of the board's work RAM, with the high byte of the
 *    address too. Without the guard, 007000-007FFF is the Z80's RAM, and the addresses outside, at the edges
 *    and at random, are bytes of 0 that are none of the board's: what is written there changes nothing of the board
 *    but the count, and is 0 again the next time. With the guard, every byte of the work RAM can be read and written
 *    with it closed. Exits 0 when every check holds.
 *
 *    test_ram CASE (with the guard): one access that must stop the program with status 3 ("below", "above", "null",
 *    "top", a long that ends past 006FFF "long", a record that starts inside and whose field is past it "record",
 *    an array's element past it "index", and a "write"); it exits 1 if the program goes on.
 */
#include "ngp/ram.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct record
{
	uint8_t bytes[0x40];
	uint8_t last;
} record;

#ifndef NGP_RAM_GUARD

static int failures;

#define CHECK(condition, what) do { if (!(condition)) { printf("FAILED: %s\n", what); failures++; } } while (0)

static void check_outside(uint32_t address)
{
	static ngp_machine before;
	const uint8_t *board = (const uint8_t *)&ngp_board;
	const uint64_t count = ngp_board.ram_outside;
	uint8_t *place;
	unsigned index;
	int zeros = 1;

	place = ram_at(address);
	CHECK(ngp_board.ram_outside == count + 1, "an address outside is counted");
	CHECK(count || ngp_board.first_ram_outside == (address & 0xFFFFFFu), "the first one is kept");
	CHECK(place + NGP_RAM_PLACE <= board || place >= board + sizeof(ngp_board), "its place is none of the board's");
	for (index = 0; index < NGP_RAM_PLACE; index++)
		zeros &= place[index] == 0;
	CHECK(zeros, "its place is 0");
	memcpy(&before, &ngp_board, sizeof(before));
	memset(place, 0xA5, NGP_RAM_PLACE);
	CHECK(memcmp(&before, &ngp_board, sizeof(before)) == 0, "a write there changes nothing of the board");
	CHECK(*ram_at(address) == 0, "and is lost");
}

#endif

int main(int argc, char **argv)
{
	uint32_t address;
#ifdef NGP_RAM_GUARD
	const char *problem;
	volatile uint32_t read = 0;

	for (address = 0x4000; address < 0x7000; address++)
		if (ram_at(address) != &ngp_board.main_ram[address - 0x4000]
			|| ram_at(address | 0x94000000u) != &ngp_board.main_ram[address - 0x4000])
		{
			printf("FAILED: %06X is not its byte of the work RAM\n", (unsigned)address);
			return 1;
		}
	problem = ngp_ram_guard();
	if (problem || !ngp_ram_guarded())
	{
		printf("FAILED: %s\n", problem ? problem : "not guarded");
		return 1;
	}
	for (address = 0x4000; address < 0x7000; address++)
	{
		*ram_at(address) = (uint8_t)(address * 7);
		if (ngp_board.main_ram[address - 0x4000] != (uint8_t)(address * 7))
		{
			printf("FAILED: %06X with the guard closed\n", (unsigned)address);
			return 1;
		}
	}
	ngp_board.sound_ram[0] = 1;        /* (the board's other members are not the guard's) */
	ngp_board.io[0] = 1;
	if (argc < 2)
	{
		printf("all checks passed (with the guard)\n");
		return 0;
	}
	ngp_last_function = 0x200100;
	if (!strcmp(argv[1], "below"))
		read = *ram_at(0x3FFF);
	else if (!strcmp(argv[1], "above"))
		read = *ram_at(0x7000);
	else if (!strcmp(argv[1], "null"))
		read = ((volatile record *)(void *)ram_at(0))->last;
	else if (!strcmp(argv[1], "top"))
		read = *ram_at(0xFFFFFFFFu);
	else if (!strcmp(argv[1], "long"))
		read = *(volatile uint32_t *)(void *)ram_at(0x6FFE);
	else if (!strcmp(argv[1], "record"))
		read = ((volatile record *)(void *)ram_at(0x6FF0))->last;
	else if (!strcmp(argv[1], "index"))
		read = ((volatile uint16_t *)(void *)ram_at(0x6F00))[0x2000 + read];
	else if (!strcmp(argv[1], "write"))
		*ram_at(0x8000) = 1;
	else
	{
		printf("usage: test_ram [below|above|null|top|long|record|index|write]\n");
		return 2;
	}
	printf("FAILED: %s went on (%u)\n", argv[1], (unsigned)read);
	return 1;
#else
	static const uint32_t edges[] = { 0, 1, 0x7F, 0x80, 0xBF, 0xC0, 0x3F00, 0x3FFE, 0x3FFF, 0x8000, 0x8001, 0xBFFF,
		0xC000, 0xFFFF, 0x10000, 0x200000, 0x3FFFFF, 0x400000, 0xFF0000, 0xFFFFFF, 0x94003FFFu, 0xFFFFFFFFu };
	uint32_t seed = 0x12345678u;
	unsigned index;

	(void)argc;
	(void)argv;
	ngp_power_on();
	CHECK(ngp_ram_guard() == NULL && !ngp_ram_guarded(), "no guard in this build");
	for (address = 0x4000; address < 0x7000; address++)
		CHECK(ram_at(address) == &ngp_board.main_ram[address - 0x4000]
			&& ram_at(address | 0x94000000u) == &ngp_board.main_ram[address - 0x4000], "the work RAM's bytes");
	for (address = 0x7000; address < 0x8000; address++)
	{
		*ram_at(address) = (uint8_t)(address * 7);
		CHECK(ngp_board.sound_ram[address - 0x7000] == (uint8_t)(address * 7)
			&& ngp_read8(address) == (uint8_t)(address * 7), "the Z80's RAM after it, as on the bus");
	}
	/* a record that starts in the work RAM and ends past it, as over the bus */
	ngp_write8(0x6FF0 + 0x40, 0x3C);
	CHECK(((volatile record *)(void *)ram_at(0x6FF0))->last == 0x3C, "a record that ends past the work RAM");
	/* one that starts in the Z80's RAM and ends past it stays in the board's own bytes */
	CHECK(&((record *)(void *)ram_at(0x7FFF))->last < ngp_board.ram_end + sizeof(ngp_board.ram_end),
		"a record that ends past 007FFF");
	CHECK(ngp_board.ram_outside == 0, "none of those is counted");
	for (index = 0; index < sizeof(edges) / sizeof(edges[0]); index++)
		check_outside(edges[index]);
	for (index = 0; index < 2000; index++)
	{
		seed = seed * 1664525u + 1013904223u;
		address = seed >> 4;
		if ((address & 0xFFFFFFu) < 0x3FFFu || (address & 0xFFFFFFu) >= 0x8000u)
			check_outside(address);
	}
	ngp_power_on();
	CHECK(ngp_board.ram_outside == 0 && ngp_board.first_ram_outside == 0, "power on starts the count again");
	if (failures)
		printf("%d checks failed\n", failures);
	else
		printf("all checks passed\n");
	return failures ? 1 : 0;
#endif
}
