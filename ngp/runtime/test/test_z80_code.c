/**
 *    Name:        test_z80_code.c
 *    Description: checks --z80-code's meaning (ngp/z80_code.h) with both sides of a comparison: the original's copy of
 *                 a driver with its code, and the decompiled game's, with zeros in its place
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    test_z80_code FILE (it writes FILE): the driver here is made up. After the copy, the two RAMs must be taken as the
 *    same. A change of any byte on one side alone must show, but for the code the copy left. A write over each of
 *    those, by every kind of writer, must make it count again, and another copy must take it back. It checks the
 *    wrong files and arguments, a file with no places, and no option. It exits 0 when every check holds.
 */
#include "ngp/copies.h"
#include "ngp/z80_code.h"

#include <stdio.h>
#include <string.h>

#define COPY 0x3F1C1Eu

static int failures;

#define CHECK(condition, what) do { if (!(condition)) { printf("FAILED: %s\n", what); failures++; } } while (0)

static ngp_z80_code code;
static uint8_t original[NGP_Z80_RAM], decompiled[NGP_Z80_RAM];

static int write_file(const char *path, const char *text)
{
	FILE *file = fopen(path, "wb");

	if (!file)
	{
		printf("FAILED: %s cannot be written\n", path);
		failures++;
		return 0;
	}
	fputs(text, file);
	fclose(file);
	return 1;
}

static const char *load(const char *path, const char *text)
{
	memset(&code, 0, sizeof(code));
	return write_file(path, text) ? ngp_z80_code_load(&code, "3F1C1E", path) : "no file";
}

/* A byte of the driver: never 0, as the code's are */
static uint8_t driver(unsigned offset)
{
	return (uint8_t)(offset * 7u % 255u + 1u);
}

/* The places: 0000-0004, 0006 and 0100-01FF */
static int in_places(unsigned offset)
{
	return offset <= 4 || offset == 6 || (offset >= 0x100 && offset <= 0x1FF);
}

/* The program's copy of the driver (0000-0300 here) on the two sides */
static void copy(void)
{
	unsigned offset;

	for (offset = 0; offset <= 0x300; offset++)
	{
		original[offset] = driver(offset);
		ngp_z80_code_write(&code, COPY, offset);
		decompiled[offset] = in_places(offset) ? 0 : driver(offset);
	}
}

static int same(void)
{
	uint8_t taken[NGP_Z80_RAM];

	ngp_z80_code_take(&code, original, taken);
	return memcmp(taken, decompiled, sizeof(taken)) == 0;
}

static void start(const char *path)
{
	static ngp_z80_code loaded;

	if (!loaded.given)
	{
		CHECK(load(path, "# FIRST LAST\n0000 0004\r\n\n0006 0006\n 0100\t01FF \n") == NULL, "the file is taken");
		loaded = code;
	}
	code = loaded;
	memset(original, 0x5A, sizeof(original));
	memset(decompiled, 0x5A, sizeof(decompiled));
}

static void check_marks(const char *path)
{
	static const uint32_t writers[] = { COPY + 2, COPY - 5, 0xFF349Eu, 0, NGP_COPY_NO_PC };
	unsigned offset, writer;

	start(path);
	CHECK(code.given && code.pc == COPY && code.ranges == 3 && code.bytes == 5 + 1 + 0x100, "its places and bytes");
	CHECK(same() && ngp_z80_code_copied(&code) == 0, "before the copy, the RAM as it is");
	copy();
	CHECK(same(), "after the copy, the two sides are the same");
	CHECK(ngp_z80_code_copied(&code) == code.bytes && code.put_back == 0, "only the places' bytes are the copy's");
	for (offset = 0; offset < NGP_Z80_RAM; offset++)
	{
		/* (a change on one side that no write told) */
		original[offset] ^= 0xFF;
		if (same() != in_places(offset))
		{
			printf("FAILED: %04X changed on the original's side: it is %s\n", offset, same() ? "not seen" : "seen");
			failures++;
		}
		original[offset] ^= 0xFF;
		decompiled[offset] ^= 0xFF;
		if (same())
		{
			printf("FAILED: %04X changed on the decompiled side is not seen\n", offset);
			failures++;
		}
		decompiled[offset] ^= 0xFF;
	}
	for (writer = 0; writer < sizeof(writers) / sizeof(writers[0]); writer++)
		for (offset = 0; offset <= 0x300 && !failures; offset++)
		{
			/* (neither the driver's byte there nor 0) */
			const uint8_t value = driver(offset) == 1 ? 2 : 1;

			start(path);
			copy();
			original[offset] = value;
			ngp_z80_code_write(&code, writers[writer], offset);
			CHECK(!same(), "a write over a byte that only the original makes");
			CHECK(code.put_back == (in_places(offset) ? 1u : 0u)
				&& ngp_z80_code_copied(&code) == code.bytes - (unsigned)in_places(offset), "it is put back, alone");
			decompiled[offset] = value;
			CHECK(same(), "the same write on both sides");
			copy();
			CHECK(same() && ngp_z80_code_copied(&code) == code.bytes, "the next copy takes it again");
		}
	/* the copy's instruction out of the places, and past the RAM */
	start(path);
	original[0x500] = 1;
	ngp_z80_code_write(&code, COPY, 0x500);
	CHECK(!same() && ngp_z80_code_copied(&code) == 0, "the copy's write out of the places is compared");
	ngp_z80_code_write(&code, COPY, NGP_Z80_RAM);
	ngp_z80_code_write(&code, COPY, 0xFFFFFFFFu);
	CHECK(ngp_z80_code_copied(&code) == 0, "a write past the RAM is none of its");
}

static void check_files(const char *path)
{
	static const char *const wrong[] = { "0000\n", "0000 0004 0005\n", "0004 0000\n", "0000 1000\n", "1000 1000\n",
		"00000 0004\n", "0000 0004\n0004 0008\n", "0100 0104\n0000 0004\n", "0000-0004\n", "-001 0004\n", "0x00 0004\n",
		"0000 000G\n", "0000 0004 # no\n", "0000 0004\nno\n" };
	char long_line[256];
	const char *problem;
	unsigned index;

	for (index = 0; index < sizeof(wrong) / sizeof(wrong[0]); index++)
	{
		problem = load(path, wrong[index]);
		if (!problem || !strstr(problem, "line ") || code.given || code.bytes)
		{
			printf("FAILED: the file \"%s\" is taken\n", wrong[index]);
			failures++;
		}
	}
	memset(long_line, ' ', sizeof(long_line));
	memcpy(long_line, "0000 0004", 9);
	long_line[sizeof(long_line) - 2] = '\n';
	long_line[sizeof(long_line) - 1] = '\0';
	problem = load(path, long_line);
	CHECK(problem && strstr(problem, "line 1 ") && !code.given, "a line that is too long is refused");
	problem = load(path, "# none\n0000 0004\n0006 0002\n");
	CHECK(problem && strstr(problem, "line 3 "), "the wrong line's number");
	CHECK(load(path, "0000 0FFF") == NULL && code.bytes == NGP_Z80_RAM, "all the RAM, and a last line with no end");
	CHECK(load(path, "0000 0004\n0005 0008\n") == NULL && code.bytes == 9 && code.ranges == 2, "two that touch");
	CHECK(ngp_z80_code_load(&code, "3F1C1E", path) != NULL && code.bytes == 9, "a second option is refused");
	memset(&code, 0, sizeof(code));
	CHECK(ngp_z80_code_load(&code, "", path) && ngp_z80_code_load(&code, "3F1C1G", path)
		&& ngp_z80_code_load(&code, "03F1C1E", path) && ngp_z80_code_load(&code, " 3F1C1E", path)
		&& ngp_z80_code_load(&code, "3F1C1E", "no/such/folder/and/file") && !code.given, "the wrong arguments");
}

static void check_none(const char *path)
{
	/* a file with no places: the copy's bytes count as they are */
	CHECK(load(path, "# none\n") == NULL && code.given && code.bytes == 0, "a file with no places is taken");
	memset(original, 0x5A, sizeof(original));
	memset(decompiled, 0x5A, sizeof(decompiled));
	copy();
	CHECK(!same() && ngp_z80_code_copied(&code) == 0, "and changes nothing");
	memcpy(decompiled, original, sizeof(decompiled));
	CHECK(same(), "the same RAM");
	/* no option */
	memset(&code, 0, sizeof(code));
	ngp_z80_code_write(&code, 0, 0);
	CHECK(same() && ngp_z80_code_copied(&code) == 0, "with no option, the RAM as it is");
}

int main(int argc, char **argv)
{
	if (argc < 2)
	{
		printf("usage: test_z80_code FILE\n");
		return 2;
	}
	check_marks(argv[1]);
	check_files(argv[1]);
	check_none(argv[1]);
	remove(argv[1]);
	if (failures)
		printf("%d checks failed\n", failures);
	else
		printf("all checks passed\n");
	return failures ? 1 : 0;
}
