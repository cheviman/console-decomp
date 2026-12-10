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
 *    test_data_assets FOLDER refused: writes FOLDER/refused once for each pointer that does not fit, name that is
 *    none, item with no names and line of follows.txt that is wrong, and each must be refused with its own problem.
 *    The same folder with nothing wrong must load, before them and after each one.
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

static int byte_is(uint32_t address, unsigned value)
{
	const uint8_t *byte = ngp_assets_data_at(address);

	return byte && *byte == value;
}

static int bytes_are(uint32_t address, const uint8_t *values, size_t count)
{
	size_t index;

	for (index = 0; index < count; index++)
		if (!byte_is(address + (uint32_t)index, values[index]))
			return 0;
	return 1;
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
		"BiosData FF5741 bios\n"
		"LastLow 20FFFF refs\n"
		"Refs 320000 refs\n");
	write_text(folder, "code.txt", "MainLoop 2000E7\n");
	write_text(folder, "refs.txt",
		"[LastLow]\n"
		"u8 0x77\n"
		"[Refs]\n"
		"ref24 Table+0x2 MainLoop BiosData\n"
		"ref16 Header LastLow MainLoop+0x10\n"
		"dist16 Next Table\n"
		"dist16 Far Table+0x1\r\n"
		"dist16 Table Table\n");
	write_text(folder, "follows.txt", "# SECOND FIRST\n\nNext Table\r\n");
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
	CHECK(bytes_are(0x320000, (const uint8_t[]){ 0x02, 0x00, 0x30, 0xE7, 0x00, 0x20, 0x41, 0x57, 0xFF }, 9),
		"ref24: three bytes of each address");
	CHECK(bytes_are(0x320009, (const uint8_t[]){ 0x00, 0x00, 0xFF, 0xFF, 0xF7, 0x00 }, 6),
		"ref16: the low words, the first and the last one too");
	CHECK(bytes_are(0x32000F, (const uint8_t[]){ 0x06, 0x00, 0xFF, 0xFF, 0x00, 0x00 }, 6),
		"dist16: a distance, the longest and none");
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
	CHECK(ngp_assets_count(&bytes) == 8u && bytes == 8u + 4u + 6u + 5u + 8u + 4u + 1u + 21u,
		"the count of pieces and bytes");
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

/* A folder whose piece Third has the line 'item', and 'follows' as its follows.txt: what its load says */
static const char *load_with(const char *folder, const char *item, const char *follows)
{
	char text[512];

	/* First 300000 (4 bytes), Second 300004 (1), Third 300010 (its item); two code places, at the sides of the
	   addresses a ref16 can have, and one far from First */
	write_text(folder, "pieces.txt", "First 300000 tables\nSecond 300004 tables\nThird 300010 tables\n");
	write_text(folder, "code.txt", "Below 1FFFFF\nAbove 210000\nFar 310000\n");
	snprintf(text, sizeof(text), "[First]\nu32 0x01020304\n[Second]\nu8 0x05\n[Third]\nu8 0x06\n%s\n", item);
	write_text(folder, "tables.txt", text);
	write_text(folder, "follows.txt", follows);
	return ngp_assets_load(folder);
}

static void refused(const char *base)
{
	static const char right_item[] = "ref24 First", right_follows[] = "Second First\n";
	/* (whether it is follows.txt's, the wrong text, and what the problem must have) */
	static const struct { int in_follows; const char *line, *expected; } cases[] = {
		{ 0, "ref First+0xFFFFFFFF", "First+0xFFFFFFFF is at no address of a ref" },
		{ 0, "ref24 First+0xD00000", "First+0xD00000 is at no address of a ref24" },
		{ 0, "ref24 First First+0xD00000", "First+0xD00000 is at no address of a ref24" },
		{ 0, "ref16 First", "First is at no address of a ref16" },
		{ 0, "ref16 Below", "Below is at no address of a ref16" },
		{ 0, "ref16 Above", "Above is at no address of a ref16" },
		{ 0, "dist16 First Second", "Second is too far, or past the other, for a dist16" },
		{ 0, "dist16 Far First", "First is too far, or past the other, for a dist16" },
		{ 0, "dist16 First", "a dist16 is not of two names" },
		{ 0, "dist16", "a dist16 is not of two names" },
		{ 0, "dist16 Second First First", "a dist16 is not of two names" },
		{ 0, "ref", "a ref has no name" },
		{ 0, "ref24", "a ref24 has no name" },
		{ 0, "ref16", "a ref16 has no name" },
		{ 0, "ref Nothing", "is named Nothing" },
		{ 0, "ref24 First Nothing", "is named Nothing" },
		{ 0, "ref16 Nothing", "is named Nothing" },
		{ 0, "dist16 Nothing First", "is named Nothing" },
		{ 0, "dist16 First Nothing+0x2", "is named Nothing+0x2" },
		{ 0, "ref First+", "is named First+" },
		{ 0, "ref First+0x", "is named First+0x" },
		{ 0, "ref First+2", "is named First+2" },
		{ 0, "ref First+0x2G", "is named First+0x2G" },
		{ 0, "ref32 First", "'ref32' is no item" },
		{ 1, "Third Second\n", "Third does not come right after Second" },
		{ 1, "First Second\n", "First does not come right after Second" },
		{ 1, "Second First\nThird First\n", "Third does not come right after First" },
		{ 1, "First First\n", "First does not come right after First" },
		{ 1, "Nothing First\n", "Nothing is no piece" },
		{ 1, "Second Nothing\n", "Nothing is no piece" },
		{ 1, "Far First\n", "Far is no piece" },
		{ 1, "Second Far\n", "Far is no piece" },
		{ 1, "Second\n", "the line of Second is not of two pieces" },
		{ 1, "Second First First\n", "the line of Second is not of two pieces" },
	};
	char folder[1024];
	const char *problem;
	size_t index;

	snprintf(folder, sizeof(folder), "%s/refused", base);
	make_folder(folder);
	problem = load_with(folder, right_item, right_follows);
	CHECK(problem == NULL && ngp_assets_loaded(), problem ? problem : "the folder with nothing wrong");
	for (index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
	{
		const char *line = cases[index].line;

		problem = cases[index].in_follows ? load_with(folder, right_item, line)
			: load_with(folder, line, right_follows);
		if (!problem || !strstr(problem, cases[index].expected) || ngp_assets_loaded())
		{
			printf("FAILED: \"%s\" must be refused with \"%s\": %s\n", line, cases[index].expected,
				problem ? problem : "(loaded)");
			failures++;
		}
		problem = load_with(folder, right_item, right_follows);
		CHECK(problem == NULL && ngp_assets_loaded(), "the folder with nothing wrong, again");
	}
}

int main(int argc, char **argv)
{
	if (argc < 2)
	{
		printf("usage: test_data_assets FOLDER [overlap|nosection|refused]\n");
		return 2;
	}
	if (argc >= 3 && strcmp(argv[2], "refused") == 0)
		refused(argv[1]);
	else if (argc >= 3)
		bad(argv[1], argv[2]);
	else
		good_layout(argv[1]);
	if (failures)
		printf("%d checks failed\n", failures);
	else
		printf("all checks passed\n");
	return failures ? 1 : 0;
}
