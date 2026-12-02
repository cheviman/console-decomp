/**
 *    Name:        test_tables.c
 *    Description: checks the tables the decompiled C reads by name (ngp/game.h) on a small game's assets that it
 *                 writes: NAME[i], and TABLE8, TABLE16 and TABLE32 inside the table and past it; or, in a build with
 *                 NGP_RAM_GUARD, that a read past a table's copy stops the program
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    test_tables FOLDER: every byte of two tables is read with each macro. TABLE8, TABLE16 and TABLE32 must also read
 *    past them what the pieces have there, across two pieces too, with the byte after a gap that the copies do
 *    not have; and where no piece has a byte, they must stop the program (ngp_game.fault) at that byte's address.
 *    Exits 0 when every check holds.
 *
 *    test_tables FOLDER CASE (with the guard): one access of a copy that must stop the program with status 3: "past"
 *    (the first byte after it), "across" (a long that starts inside it and ends past it), "far" (the element 3FFFh),
 *    "next" (the first byte of the piece that follows it), "before" and "write"; it exits 1 if the program goes on.
 */
#include "ngp/game.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What a game's table.c has, for a game of nothing but two tables */
uint32_t xiz, sr_rest, f_alt_rest, memory_sp, xiy;
const void *Short_data;
const void *Last_data;
const game_table game_tables[] = { { "Short", 0x300100u, &Short_data }, { "Last", 0x300121u, &Last_data } };
const size_t game_table_count = 2;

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

/* And its program.h's */
#define Short_ADDRESS 0x300100u
#define Short ((const uint32_t *)Short_data)
#define Last_ADDRESS 0x300121u
#define Last ((const uint8_t *)Last_data)

static int failures;

#define CHECK(condition, what) do { if (!(condition)) { printf("FAILED: %s\n", what); failures++; } } while (0)

static jmp_buf stopped;
static uint32_t stopped_at;

static void fault(const char *what, uint32_t address)
{
	(void)what;
	stopped_at = address;
	longjmp(stopped, 1);
}

static void write_text(const char *folder, const char *name, const char *text)
{
	char path[1024];
	FILE *file;

	snprintf(path, sizeof(path), "%s/pieces/%s", folder, name);
	file = fopen(path, "wb");
	if (!file)
	{
		printf("FAILED: %s cannot be written\n", path);
		exit(2);
	}
	fputs(text, file);
	fclose(file);
}

static void make_folder(const char *folder)
{
	char command[1100];

#ifdef _WIN32
	char *at;

	snprintf(command, sizeof(command), "mkdir \"%s\\pieces\" 2>nul", folder);
	for (at = command; *at; at++)
		if (*at == '/')
			*at = '\\';
#else
	snprintf(command, sizeof(command), "mkdir -p \"%s/pieces\"", folder);
#endif
	if (system(command) != 0)
	{
		/* (it may be there already) */
	}
}

/* 1 when a read of 'bits' at 'offset' of Short stops the program at 'address' */
static int stops(unsigned bits, uint32_t offset, uint32_t address)
{
	volatile uint32_t read = 0;

	stopped_at = 0;
	if (!setjmp(stopped))
	{
		read = bits == 8 ? TABLE8(Short, offset) : bits == 16 ? TABLE16(Short, offset) : TABLE32(Short, offset);
		printf("FAILED: a read of %u bits at %08X went on (%X)\n", bits, (unsigned)offset, (unsigned)read);
		return 0;
	}
	return stopped_at == address;
}

static void check_reads(void)
{
	/* 300100: Short (8 bytes); 300108-30010B no piece; 30010C: After (4); 300120: One (1), Last (3), Next (2) */
	static const uint8_t bytes[8] = { 0x04, 0x03, 0x02, 0x81, 0x08, 0x07, 0x06, 0x85 };
	uint32_t offset;

	CHECK(Short[0] == 0x81020304u && Short[1] == 0x85060708u, "a table's elements by its name");
	CHECK(Last[0] == 0x22 && Last[1] == 0x33 && Last[2] == 0x44, "the elements of one at an odd address");
	for (offset = 0; offset < 8; offset++)
	{
		CHECK(TABLE8(Short, offset) == bytes[offset], "TABLE8 inside the table");
		if (offset < 7)
			CHECK(TABLE16(Short, offset) == (bytes[offset] | (uint32_t)bytes[offset + 1] << 8),
				"TABLE16 inside the table");
		if (offset < 5)
			CHECK(TABLE32(Short, offset) == (bytes[offset] | (uint32_t)bytes[offset + 1] << 8
				| (uint32_t)bytes[offset + 2] << 16 | (uint32_t)bytes[offset + 3] << 24), "TABLE32 inside the table");
	}
	/* past the table: what the program has there */
	CHECK(TABLE32(Short, 12) == 0xD4C3B2A1u, "TABLE32 of a piece past a gap");
	CHECK(TABLE8(Short, 15) == 0xD4u, "TABLE8 of its last byte");
	CHECK(TABLE16(Last, 2) == 0x5544u && TABLE32(Last, 1) == 0x66554433u, "a read across two pieces");
	CHECK(TABLE8(Last, 0xFFFFFFFFu) == 0x11u, "the byte before the table");
	/* where no piece has a byte */
	CHECK(stops(8, 8, 0x300108u), "TABLE8 of a byte no piece has");
	CHECK(stops(16, 7, 0x300108u), "TABLE16 that ends in one");
	CHECK(stops(32, 6, 0x300108u), "TABLE32 that ends in one");
	CHECK(stops(32, 10, 0x30010Au), "TABLE32 that starts in one");
	CHECK(stops(32, 0xFFFCu, 0x3100FCu), "TABLE32 far past the table");
	/* the cartridge here has 2 MB: past it, the address is 0 and does not stop, over the bus too. Inside it, what no
	   piece has stops over the bus as well */
	CHECK(DATA8(0x8E196Eu) == 0 && DATA32(0x9FFFF0u) == 0, "DATA past the cartridge is 0");
	CHECK(ngp_read8(0x8E196Eu) == 0 && ngp_board.data_missing == 0, "a read over the bus past the cartridge is 0");
	CHECK(ngp_read8(0x300100u) == 0x04, "a read over the bus of a piece");
	stopped_at = 0;
	if (!setjmp(stopped))
	{
		ngp_read8(0x300108u);
		CHECK(0, "a read over the bus where no piece has a byte went on");
	}
	CHECK(stopped_at == 0x300108u && ngp_board.data_missing == 1 && ngp_board.first_missing == 0x300108u,
		"a read over the bus where no piece has a byte stops, at its address");
}

int main(int argc, char **argv)
{
	const char *problem;

	if (argc < 2)
	{
		printf("usage: test_tables FOLDER [past|across|far|next|before|write]\n");
		return 2;
	}
	make_folder(argv[1]);
	write_text(argv[1], "pieces.txt", "Short 300100 tables\nAfter 30010C tables\nOne 300120 tables\n"
		"Last 300121 tables\nNext 300124 tables\n");
	write_text(argv[1], "tables.txt", "[Short]\nu32 0x81020304 0x85060708\n[After]\nu32 0xD4C3B2A1\n"
		"[One]\nu8 0x11\n[Last]\nu8 0x22 0x33 0x44\n[Next]\nu8 0x55 0x66\n");
	ngp_insert(NULL, 0x200000u, 0x1F0000u);
	ngp_game.fault = fault;
	problem = ngp_game_load_data(argv[1]);
	if (!problem)
		problem = ngp_ram_guard();
	if (problem)
	{
		printf("FAILED: %s\n", problem);
		return 1;
	}
	if (argc >= 3)
	{
		volatile uint32_t read = 0;

#ifdef NGP_RAM_GUARD
		ngp_last_function = 0x200100;
		if (!strcmp(argv[2], "past"))
			read = ((volatile const uint8_t *)Short_data)[8];
		else if (!strcmp(argv[2], "across"))
			read = *(volatile const uint32_t *)(const void *)((const uint8_t *)Short_data + 6);
		else if (!strcmp(argv[2], "far"))
			read = ((volatile const uint32_t *)Short_data)[0x3FFF + read];
		else if (!strcmp(argv[2], "next"))
			read = ((volatile const uint8_t *)Last_data)[3];
		else if (!strcmp(argv[2], "before"))
			read = *((volatile const uint8_t *)Short_data - 0x1000);
		else if (!strcmp(argv[2], "write"))
			*(volatile uint8_t *)(uintptr_t)Short_data = 1;
		else
		{
			printf("usage: test_tables FOLDER [past|across|far|next|before|write]\n");
			return 2;
		}
#endif
		printf("FAILED: %s went on (%u)\n", argv[2], (unsigned)read);
		return 1;
	}
	check_reads();
	if (failures)
		printf("%d checks failed\n", failures);
	else
		printf("all checks passed%s\n", ngp_ram_guarded() ? " (with the guard)" : "");
	return failures ? 1 : 0;
}
