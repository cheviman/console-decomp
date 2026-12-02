/**
 *    Name:        test_no_data.c
 *    Description: checks what a read over the bus gives where there is nothing, past the cartridge and where the
 *                 game's assets have no byte (ngp/no_data.h), and which of them end the run
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    A board with no dump, with cartridges of 512 KB, 2 MB and 4 MB, whose assets have every byte but one in 4096 (and
 *    likewise for the BIOS). One address in 17 of the 16 MB, and each side of every edge, must be 0 where it should
 *    be and be counted as what it is, by its bus address. Only one the cartridge or the BIOS has and no piece does may
 *    reach the host's 'missing', with that address. The flash's IDs, the save area and a byte programmed outside it
 *    may not. With the dump in the slot, the same reads past the cartridge must give the same. Exits 0 when every
 *    check holds.
 */
#include "ngp/machine.h"
#include "ngp/no_data.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SOME 0x6Bu                   /* a byte of the assets */
#define RUNNING 0x39F12Eu

static int failures;

static void failed(const char *what, uint32_t size, uint32_t address)
{
	if (failures++ < 20)
		printf("FAILED: %s (%06X, a cartridge of %X bytes)\n", what, (unsigned)address, (unsigned)size);
}

static uint32_t size;
static uint64_t missing;
static uint32_t missing_at;

/* The bytes the assets do not have, by their place in the bus */
static int hole(uint32_t address)
{
	return (address & 0xFFFu) == 0xABCu;
}

/* The board asks by the cartridge's offset from 200000, the second chip's past 400000 */
static const uint8_t *assets_at(uint32_t address)
{
	static const uint8_t byte = SOME;

	return hole(address) ? NULL : &byte;
}

static void missing_read(uint32_t address)
{
	missing++;
	missing_at = address;
}

static uint32_t running(void)
{
	return RUNNING;
}

static void insert(const uint8_t *dump, uint32_t bytes)
{
	size = bytes;
	memset(&ngp_board.hooks, 0, sizeof(ngp_board.hooks));
	if (!dump)
		ngp_board.hooks.data_at = assets_at;
	ngp_board.hooks.missing = missing_read;
	ngp_board.hooks.running = running;
	ngp_board.bios = NULL;
	ngp_insert(dump, bytes, bytes - NGP_SAVE_SIZE);
	ngp_power_on();
	missing = 0;
	ngp_no_data_start();
}

/* Whether the board has one of its flash's IDs there (with a chip or none) */
static int id_byte(uint32_t offset)
{
	const uint32_t in_chip = offset & 0x1FFFFFu;

	return (in_chip & ~3u) == 0 || (in_chip & ~3u) == 0x7C000u || (in_chip & ~3u) == 0xFC000u
		|| (in_chip & ~3u) == 0x1FC000u;
}

/* What a read of 'address' is: a kind of no_data.h's, or -1 for one that finds something */
static int kind_of(uint32_t address)
{
	uint32_t offset;

	if (address >= 0xFF0000u)
		return hole(address) ? NGP_NO_PIECE : -1;
	if (address >= 0x200000u && address < 0x400000u)
		offset = address - 0x200000u;
	else if (address >= 0x800000u && address < 0xA00000u)
		offset = address - 0x800000u + 0x200000u;
	else if (address < 0xC0u || (address >= 0x4000u && address < 0xC000u))
		return -1;
	else
		return NGP_NOTHING_THERE;
	if (id_byte(offset) || (offset >= size - NGP_SAVE_SIZE && offset < size))
		return -1;
	if (offset >= size)
		return NGP_PAST_CARTRIDGE;
	return hole(0x200000u + offset) ? NGP_NO_PIECE : -1;
}

static void check_read(uint32_t address)
{
	const int kind = kind_of(address);
	uint64_t before[3], after;
	const uint64_t missed = missing, counted = ngp_board.data_missing;
	uint8_t read;
	int each;

	for (each = 0; each < 3; each++)
		before[each] = ngp_no_data_count((ngp_no_data_kind)each);
	read = ngp_read8(address | 0x5A000000u);     /* (the bus has 24 bits) */
	for (each = 0; each < 3; each++)
	{
		after = ngp_no_data_count((ngp_no_data_kind)each);
		if (after != before[each] + (each == kind))
			failed("a read is not counted as what it is", size, address);
	}
	if (kind >= 0 && read != 0)
		failed("a read that finds nothing is not 0", size, address);
	if ((missing != missed) != (kind == NGP_NO_PIECE) || (missing != missed && missing_at != address))
		failed("a read reaches 'missing' and should not, or the other way round, or with another address", size,
			address);
	if ((ngp_board.data_missing != counted) != (kind == NGP_NO_PIECE))
		failed("data_missing", size, address);
}

static void check_all(uint32_t bytes)
{
	static const uint32_t edges[] = { 0, 0x7F, 0x80, 0xBF, 0xC0, 0x3FFF, 0x4000, 0x6FFF, 0x7000, 0x7FFF, 0x8000, 0xBFFF,
		0xC000, 0x1FFFFF, 0x200000, 0x200003, 0x200004, 0x27FFFF, 0x280000, 0x2FFFFF, 0x300000, 0x3F7FFF, 0x3F8000,
		0x3FFFFF, 0x400000, 0x7FFFFF, 0x800000, 0x800003, 0x800004, 0x87C000, 0x8E196E, 0x9F7FFF, 0x9F8000,
		0x9FFFFF, 0xA00000, 0xFEFFFF, 0xFF0000, 0xFFFFFF };
	uint32_t address;
	unsigned index;

	insert(NULL, bytes);
	if (ngp_board.data_missing)
		failed("the insertion counts a missing byte", bytes, 0);
	for (index = 0; index < sizeof(edges) / sizeof(edges[0]); index++)
		check_read(edges[index]);
	for (address = 0xABC; address < 0x1000000u; address += 0x10000u)
		check_read(address);
	for (address = 0; address < 0x1000000u; address += 17)
		check_read(address);
}

/* A byte programmed in the cartridge outside the save area, where no piece has one: it is no read of the program's */
static void check_program(void)
{
	insert(NULL, 0x200000u);
	ngp_write8(0x205555u, 0xAA);
	ngp_write8(0x202AAAu, 0x55);
	ngp_write8(0x205555u, 0xA0);
	ngp_write8(0x300ABCu, 0x00);
	if (missing || ngp_board.data_missing || ngp_no_data_count(NGP_NO_PIECE))
		failed("a byte programmed counts as a missing read", size, 0x300ABCu);
}

static void check_dump(void)
{
	uint8_t *dump = malloc(0x200000u);

	if (!dump)
	{
		printf("FAILED: no memory\n");
		exit(2);
	}
	memset(dump, SOME, 0x200000u);
	insert(dump, 0x200000u);
	if (ngp_read8(0x8E196Eu) != 0 || ngp_no_data_count(NGP_PAST_CARTRIDGE) != 1)
		failed("with its dump, past the cartridge", size, 0x8E196Eu);
	if (ngp_read8(0x300ABCu) != SOME || missing || ngp_no_data_count(NGP_NO_PIECE))
		failed("with its dump, every byte of the cartridge is there", size, 0x300ABCu);
	free(dump);
}

static void check_text(const char *expected, unsigned block, ngp_no_data_kind kind)
{
	char text[NGP_NO_DATA_LINE];

	if (!ngp_no_data_line(block, kind, text, sizeof(text)) || strcmp(text, expected))
	{
		printf("FAILED: the line of %02X is \"%s\", and must be \"%s\"\n", block, text, expected);
		failures++;
	}
}

static void check_lines(void)
{
	char text[NGP_NO_DATA_LINE];

	insert(NULL, 0x200000u);
	ngp_read8(0x8E196Eu);
	ngp_read8(0x8E196Cu);
	ngp_read8(0x8E1970u);
	check_text("8E0000-8EFFFF, past the cartridge: 3 reads, from 8E196C to 8E1970; the first at 8E196E, by 39F12E", 0x8E,
		NGP_PAST_CARTRIDGE);
	ngp_read8(0x300ABCu);
	check_text("300000-30FFFF, NO PIECE HAS IT: 1 reads, from 300ABC to 300ABC; the first at 300ABC, by 39F12E", 0x30,
		NGP_NO_PIECE);
	ngp_no_data_read(0xFF012345u, NGP_NOTHING_THERE, 0);
	check_text("010000-01FFFF, nothing there: 1 reads, from 012345 to 012345; the first at 012345, by what is not known",
		0x01, NGP_NOTHING_THERE);
	if (ngp_no_data_line(0x30, NGP_PAST_CARTRIDGE, text, sizeof(text))
		|| ngp_no_data_line(0x31, NGP_NO_PIECE, text, sizeof(text)))
		failed("a line of a kind or a block with no reads", size, 0x300000u);
	ngp_no_data_start();
	if (ngp_no_data_count(NGP_PAST_CARTRIDGE) || ngp_no_data_count(NGP_NO_PIECE)
		|| ngp_no_data_count(NGP_NOTHING_THERE))
		failed("a run's start has none", size, 0);
}

int main(void)
{
	check_all(0x80000u);
	check_all(0x200000u);
	check_all(0x400000u);
	check_program();
	check_dump();
	check_lines();
	if (failures)
		printf("%d checks failed\n", failures);
	else
		printf("all checks passed\n");
	return failures ? 1 : 0;
}
