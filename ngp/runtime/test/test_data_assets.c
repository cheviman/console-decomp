/**
 *    Name:        test_data_assets.c
 *    Description: checks ngp/data_assets.h's loader on a folder of pieces it writes: the items' bytes in the
 *                 TMP95C061's order, the index, the runs and the problems it reports
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    test_data_assets FOLDER: writes FOLDER/good, FOLDER/overlap and FOLDER/nosection, loads each (one load a run:
 *    the second and third through test_data_assets FOLDER overlap|nosection), and exits 0 when every check holds.
 */
#include "ngp/data_assets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition, what) do { if (!(condition)) { printf("FAILED: %s\n", what); failures++; } } while (0)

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

	snprintf(command, sizeof(command), "mkdir \"%s\\pieces\" 2>nul", folder);
	if (system(command) != 0)
	{
		/* (it may be there already) */
	}
}

static int byte_is(uint32_t address, unsigned value)
{
	const uint8_t *byte = ngp_assets_data_at(address);

	return byte && *byte == value;
}

static int good_layout(const char *base)
{
	char folder[1024];
	const char *problem;
	uint32_t address = 0;
	size_t size = 0, bytes = 0;
	const uint8_t *data;

	snprintf(folder, sizeof(folder), "%s/good", base);
	make_folder(folder);
	write_text(folder, "pieces.txt",
		"# a piece a line: NAME ADDRESS FILE\n"
		"Header 200000 header\n"
		"Entry 20001C header\n"
		"Table 300000 tables\n"
		"Next 300006 tables\n"
		"Far 310000 tables\n"
		"BiosData FF5741 bios\n");
	write_text(folder, "code.txt", "MainLoop 2000E7\n");
	write_text(folder, "header.txt",
		"[Header]\n"
		"text \"AB\\x22\\x5Cz\"\n"
		"hex 00FF10\n"
		"\n"
		"# a comment\n"
		"[Entry]\n"
		"u32 0x0020010D\n");
	write_text(folder, "tables.txt",
		"[Table]\r\n"
		"u16 0x1234 0xABCD\r\n"
		"u8 0x01 0x02\r\n"
		"[Next]\r\n"
		"u8 0x7F\r\n"
		"ref MainLoop\r\n"
		"[Far]\r\n"
		"ref Table+0x2 Next\r\n");
	write_text(folder, "bios.txt", "[BiosData]\nu16 0x0102 0x0304\n");
	problem = ngp_assets_load(folder);
	CHECK(problem == NULL, problem ? problem : "load");
	if (problem)
		return 1;
	CHECK(ngp_assets_loaded(), "loaded");
	/* text and hex */
	CHECK(byte_is(0x200000, 'A') && byte_is(0x200001, 'B') && byte_is(0x200002, 0x22) && byte_is(0x200003, 0x5C)
		&& byte_is(0x200004, 'z'), "a text's characters and its \\xNN");
	CHECK(byte_is(0x200005, 0x00) && byte_is(0x200006, 0xFF) && byte_is(0x200007, 0x10), "a hex item's bytes");
	CHECK(ngp_assets_data_at(0x200008) == NULL, "no byte past a piece");
	/* the TMP95C061's order */
	CHECK(byte_is(0x20001C, 0x0D) && byte_is(0x20001D, 0x01) && byte_is(0x20001E, 0x20) && byte_is(0x20001F, 0x00),
		"a u32's lowest byte first");
	CHECK(byte_is(0x300000, 0x34) && byte_is(0x300001, 0x12) && byte_is(0x300002, 0xCD) && byte_is(0x300003, 0xAB),
		"a u16's lowest byte first");
	CHECK(byte_is(0x300004, 0x01) && byte_is(0x300005, 0x02), "u8 items");
	CHECK(byte_is(0x300006, 0x7F), "the next piece's first byte");
	CHECK(byte_is(0x300007, 0xE7) && byte_is(0x300008, 0x00) && byte_is(0x300009, 0x20) && byte_is(0x30000A, 0x00),
		"a ref to a code place, lowest byte first");
	CHECK(byte_is(0x310000, 0x02) && byte_is(0x310001, 0x00) && byte_is(0x310002, 0x30) && byte_is(0x310003, 0x00),
		"a ref with an offset");
	CHECK(byte_is(0x310004, 0x06) && byte_is(0x310006, 0x30), "a ref to a piece");
	CHECK(byte_is(0xFF5741, 0x02) && byte_is(0xFF5742, 0x01) && byte_is(0xFF5744, 0x03), "a piece in the BIOS's space");
	/* by name */
	data = ngp_assets_piece("Next", &address, &size);
	CHECK(data && address == 0x300006u && size == 5u && data[0] == 0x7F, "a piece by its name");
	CHECK(ngp_assets_piece("MainLoop", NULL, NULL) == NULL, "a code place is no piece");
	CHECK(ngp_assets_piece("Nothing", NULL, NULL) == NULL, "no piece of an unknown name");
	/* runs */
	CHECK(ngp_assets_run(0x300000, 0x100) == 11u, "a run over two pieces without a gap");
	CHECK(ngp_assets_run(0x300002, 3) == 3u, "a run cut at 'most'");
	CHECK(ngp_assets_run(0x310000, 0x100) == 8u, "a run ends at a gap");
	CHECK(ngp_assets_run(0x2FFFFF, 0x100) == 0u, "no run where no piece is");
	CHECK(ngp_assets_count(&bytes) == 6u && bytes == 8u + 4u + 6u + 5u + 8u + 4u, "the count of pieces and bytes");
	return 0;
}

static int bad(const char *base, const char *which)
{
	char folder[1024];
	const char *problem;

	snprintf(folder, sizeof(folder), "%s/%s", base, which);
	make_folder(folder);
	if (strcmp(which, "overlap") == 0)
	{
		write_text(folder, "pieces.txt", "First 300000 tables\nSecond 300002 tables\n");
		write_text(folder, "tables.txt", "[First]\nu32 0x01020304\n[Second]\nu8 0x05\n");
	}
	else
	{
		write_text(folder, "pieces.txt", "First 300000 tables\nSecond 300010 tables\n");
		write_text(folder, "tables.txt", "[First]\nu32 0x01020304\n");
	}
	problem = ngp_assets_load(folder);
	printf("%s: %s\n", which, problem ? problem : "(loaded)");
	CHECK(problem != NULL, which);
	CHECK(!ngp_assets_loaded(), "not loaded after a problem");
	return 0;
}

int main(int argc, char **argv)
{
	if (argc < 2)
	{
		printf("usage: test_data_assets FOLDER [overlap|nosection]\n");
		return 2;
	}
	if (argc >= 3)
		bad(argv[1], argv[2]);
	else
		good_layout(argv[1]);
	if (failures)
		printf("%d checks failed\n", failures);
	else
		printf("all checks passed\n");
	return failures ? 1 : 0;
}
