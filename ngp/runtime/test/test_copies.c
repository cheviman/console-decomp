/**
 *    Name:        test_copies.c
 *    Description: checks --copied-code's meaning (ngp/copies.h) with both of its sides: the original's writes, marked
 *                 one by one, and the C's zeros must give the same hash at every step, and must not when one of
 *                 them goes wrong
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The two sides here are small models of the programs': a RAM each, the copies' bytes written by the original and
 *    zeros by the C, and the other writes the same in both. It checks runs of copies and other writes made up at
 *    random; a copy missing, late, in another order, of another length or at another place, over other bytes and over
 *    zeros; a write by every kind of writer over a copied byte, which must be hashed again; the writes the option
 *    does not say; what is refused; and that without the option nothing changes. It exits 0 when every check holds.
 */
#include "ngp/copies.h"

#include <stdio.h>
#include <string.h>

#define START 0xcbf29ce484222325ull
#define LINK  0x3F1CD9u
#define WRITE 0x3F1F54u
#define ERASE 0x3F2032u

static int failures;

#define CHECK(condition, what) do { if (!(condition)) { printf("FAILED: %s\n", what); failures++; } } while (0)

typedef struct side
{
	uint8_t ram[0x3000];
	ngp_copies copies;
	ngp_copy_marks marks;            /* (the original's only) */
} side;

static side original, decompiled;

static uint64_t fnv(uint64_t hash, const uint8_t *data, size_t size)
{
	while (size--)
		hash = (hash ^ *data++) * 0x100000001b3ull;
	return hash;
}

static uint64_t original_hash(void)
{
	uint8_t taken[0x3000];

	ngp_copy_marks_take(&original.marks, original.ram, taken);
	return ngp_copies_hash(&original.copies, fnv(START, taken, sizeof(taken)));
}

static uint64_t decompiled_hash(void)
{
	return ngp_copies_hash(&decompiled.copies, fnv(START, decompiled.ram, sizeof(decompiled.ram)));
}

static void give_option(ngp_copies *copies)
{
	CHECK(!ngp_copies_add(copies, "3F1CD9", "6D26", "89") && !ngp_copies_add(copies, "3f1f54", "6E00", "115")
		&& !ngp_copies_add(copies, "3F2032", "6E00", "98"), "the three copies are taken");
}

/* Both from power on, the RAM filled with 'fill' */
static void start(uint8_t fill, int option)
{
	memset(&original, 0, sizeof(original));
	memset(&decompiled, 0, sizeof(decompiled));
	memset(original.ram, fill, sizeof(original.ram));
	memset(decompiled.ram, fill, sizeof(decompiled.ram));
	if (option)
	{
		give_option(&original.copies);
		give_option(&decompiled.copies);
	}
}

static void original_write(uint32_t pc, uint32_t address, uint8_t value)
{
	original.ram[address - 0x4000] = value;
	ngp_copy_marks_write(&original.marks, &original.copies, pc, address);
}

static void original_copy(uint32_t pc, uint32_t to, uint32_t length)
{
	uint32_t index;

	for (index = 0; index < length; index++)
		original_write(pc, to + index, (uint8_t)(0x11 + index * 7 + pc));
}

/* (what ngp_code_copied does: ngp/game.h) */
static const char *decompiled_copy(uint32_t to, uint32_t length)
{
	memset(&decompiled.ram[to - 0x4000], 0, length);
	return ngp_copies_made(&decompiled.copies, to, length);
}

static void both_copy(uint32_t pc, uint32_t to, uint32_t length)
{
	original_copy(pc, to, length);
	CHECK(!decompiled_copy(to, length), "a copy of the option's");
}

static void both_write(uint32_t pc, uint32_t address, uint8_t value)
{
	original_write(pc, address, value);
	decompiled.ram[address - 0x4000] = value;
}

static void same(const char *what)
{
	char first[NGP_COPIES_TEXT], second[NGP_COPIES_TEXT];

	ngp_copies_made_text(&original.copies, first, sizeof(first));
	ngp_copies_made_text(&decompiled.copies, second, sizeof(second));
	if (original_hash() != decompiled_hash() || strcmp(first, second))
	{
		printf("FAILED: %s: the two sides are not the same (%s; %s)\n", what, first, second);
		failures++;
	}
}

static void unlike(const char *what)
{
	if (original_hash() == decompiled_hash())
	{
		printf("FAILED: %s: the two sides have the same hash\n", what);
		failures++;
	}
}

/* Copies and other writes, in an order made up at random, over the copies' places and around them */
static void random_runs(void)
{
	static const struct { uint32_t pc, to, length; } kinds[3] = { { LINK, 0x6D26, 89 }, { WRITE, 0x6E00, 115 },
		{ ERASE, 0x6E00, 98 } };
	static const uint32_t writers[4] = { 0xFF50A6, 0x3F1F59, 0x200040, NGP_COPY_NO_PC };
	uint32_t seed = 0x12345678u;
	unsigned step, index;

	start(0x5A, 1);
	same("at the start");
	for (step = 0; step < 4000; step++)
	{
		seed = seed * 1664525u + 1013904223u;
		if ((seed >> 28) < 2)
		{
			index = (seed >> 20) % 3;
			both_copy(kinds[index].pc, kinds[index].to, kinds[index].length);
		}
		else
			both_write(writers[(seed >> 26) & 3], 0x6D00 + (seed >> 8) % 0x200, (uint8_t)(seed >> 18));
		same("a run made up at random");
		if (failures)
			return;
	}
	CHECK(original.marks.put_back[0] && original.marks.put_back[1] && original.marks.put_back[2],
		"the run puts bytes of all three back");
	CHECK(original.marks.unlike == 0, "and has no write the option does not say");
	CHECK(original.copies.total == original.marks.times[0] + original.marks.times[1] + original.marks.times[2],
		"a copy counted for each one made");
}

static void wrong_copies(void)
{
	unsigned fill;

	/* with other bytes there before, and with zeros, where the zeros of a copy change nothing */
	for (fill = 0; fill < 2; fill++)
	{
		const uint8_t value = fill ? 0xC3 : 0x00;

		start(value, 1);
		original_copy(WRITE, 0x6E00, 115);
		unlike("a copy the C does not make");
		CHECK(!decompiled_copy(0x6E00, 115), "the copy");
		same("made late, it is the same from then on");
		original_copy(WRITE, 0x6E00, 115);
		unlike("a second copy to the same place the C does not make");
		CHECK(!decompiled_copy(0x6E00, 115), "the copy");
		CHECK(!decompiled_copy(0x6E00, 115), "the copy");
		unlike("one the original does not make");

		start(value, 1);
		original_copy(WRITE, 0x6E00, 115);
		CHECK(!decompiled_copy(0x6E00, 98), "the copy");
		unlike("a copy of another length");

		start(value, 1);
		original_copy(LINK, 0x6D26, 89);
		original_copy(ERASE, 0x6E00, 98);
		CHECK(!decompiled_copy(0x6E00, 98) && !decompiled_copy(0x6D26, 89), "the copies");
		unlike("two copies in the other order");

		start(value, 1);
		CHECK(decompiled_copy(0x6E01, 115) != NULL && decompiled.copies.total == 0,
			"a copy the option does not have is refused, and not counted");
	}
}

static void written_again(void)
{
	static const uint32_t writers[] = { 0xFF50A6, 0x3F1F59, WRITE + 2, NGP_COPY_NO_PC };
	unsigned writer, index;

	for (writer = 0; writer < sizeof(writers) / sizeof(writers[0]); writer++)
		for (index = 0; index < 115; index++)
		{
			const uint32_t address = 0x6E00 + index;
			uint64_t before;

			start(0x5A, 1);
			both_copy(WRITE, 0x6E00, 115);
			before = original_hash();
			/* (what is there is no matter while it is the copy's) */
			original.ram[address - 0x4000] ^= 0xFF;
			CHECK(original_hash() == before, "a copied byte is hashed as 0, whatever it is");
			original_write(writers[writer], address, 0x77);
			unlike("a write over a copied byte that only the original makes");
			CHECK(original.marks.put_back[1] == 1 && ngp_copy_marks_bytes(&original.marks) == 114,
				"it is put back, alone");
			decompiled.ram[address - 0x4000] = 0x76;
			unlike("and another value in the C");
			decompiled.ram[address - 0x4000] = 0x77;
			same("the same write in both");
			/* another copy over it makes it a copy's again */
			both_copy(ERASE, 0x6E00, 98);
			same("another copy over it");
			CHECK(ngp_copy_marks_bytes(&original.marks) == (index < 98 ? 115u : 114u), "and it is a copy's again");
			if (failures)
				return;
		}
	/* the bytes next to a copy are never its */
	start(0x5A, 1);
	both_copy(WRITE, 0x6E00, 115);
	both_copy(LINK, 0x6D26, 89);
	for (index = 0; index < 0x3000; index++)
	{
		const uint32_t address = 0x4000 + index;
		const int copied = (address >= 0x6E00 && address < 0x6E00 + 115) || (address >= 0x6D26 && address < 0x6D26 + 89);
		const uint64_t before = original_hash();

		original.ram[index] ^= 0xFF;
		if ((original_hash() == before) != copied)
		{
			printf("FAILED: %04X is %s copies, and its hash is not so\n", (unsigned)address, copied ? "the" : "none of the");
			failures++;
		}
		original.ram[index] ^= 0xFF;
	}
}

static void wrong_option(void)
{
	/* (an instruction of the option that writes what it does not say: its run must be told) */
	start(0x5A, 1);
	original_write(WRITE, 0x6E01, 1);
	CHECK(original.marks.unlike == 1 && original.marks.first_unlike == 0x6E01 && !ngp_copy_marks_bytes(&original.marks),
		"a copy that does not start at its first byte");
	start(0x5A, 1);
	original_copy(WRITE, 0x6E00, 116);
	CHECK(original.marks.unlike == 1 && original.marks.first_unlike == 0x6E73 && original.copies.total == 1
		&& ngp_copy_marks_bytes(&original.marks) == 115, "a copy longer than the option says");
	start(0x5A, 1);
	original_copy(WRITE, 0x6E00, 100);
	CHECK(original.copies.total == 0 && original.marks.unlike == 0, "a copy that is not whole is not counted");
	original_copy(WRITE, 0x6E00, 115);
	CHECK(original.copies.total == 1 && original.marks.unlike == 1 && original.marks.first_unlike == 0x6E00,
		"and is told when the next one starts");
	start(0x5A, 1);
	original_copy(WRITE, 0x6D00, 115);
	CHECK(original.copies.total == 0 && original.marks.unlike == 115 && !ngp_copy_marks_bytes(&original.marks),
		"a copy to another place");
	/* outside the work RAM it has no byte */
	ngp_copy_marks_write(&original.marks, &original.copies, WRITE, 0x7000);
	ngp_copy_marks_write(&original.marks, &original.copies, WRITE, 0x3FFF);
	CHECK(original.marks.unlike == 115, "a write outside the work RAM is none of its");
}

static void refused(void)
{
	static const char *const wrong[][3] = { { "3F1F5G", "6E00", "115" }, { "", "6E00", "115" }, { "3F1F54", "6E00", "73h" },
		{ "3F1F54", "6E00", "0x73" }, { "3F1F54", "6E00", "" }, { "3F1F54", "6E00", "0" }, { "3F1F54", "3FFF", "2" },
		{ "3F1F54", "6FFF", "2" }, { "3F1F54", "7000", "1" }, { "3F1F54", "4000", "12289" }, { " 3F1F54", "6E00", "115" },
		{ "3F1F54", "-1", "115" }, { "13F1F5400", "6E00", "115" } };
	ngp_copies copies, before;
	unsigned index;

	memset(&copies, 0, sizeof(copies));
	memcpy(&before, &copies, sizeof(copies));
	for (index = 0; index < sizeof(wrong) / sizeof(wrong[0]); index++)
		if (!ngp_copies_add(&copies, wrong[index][0], wrong[index][1], wrong[index][2])
			|| memcmp(&copies, &before, sizeof(copies)))
		{
			printf("FAILED: \"%s\" \"%s\" \"%s\" is taken\n", wrong[index][0], wrong[index][1], wrong[index][2]);
			failures++;
		}
	CHECK(!ngp_copies_add(&copies, "3F1F54", "6FFF", "1") && !ngp_copies_add(&copies, "3F1F55", "4000", "12288"),
		"the ends of the work RAM, and all of it");
	CHECK(ngp_copies_add(&copies, "3F1F54", "6E00", "115") != NULL && copies.count == 2, "one instruction twice");
	for (index = 2; index < NGP_COPIES + 2; index++)
	{
		char pc[12];

		snprintf(pc, sizeof(pc), "%X", 0x200000u + index);
		CHECK((ngp_copies_add(&copies, pc, "5000", "16") == NULL) == (index < NGP_COPIES), "as many as it takes");
	}
}

static void without_it(void)
{
	char text[NGP_COPIES_TEXT];
	unsigned index;

	start(0x5A, 0);
	original_copy(WRITE, 0x6E00, 115);
	CHECK(original_hash() == fnv(START, original.ram, sizeof(original.ram)) && !ngp_copy_marks_bytes(&original.marks),
		"without the option, the original's bytes as they are");
	CHECK(!decompiled_copy(0x6E00, 115) && !decompiled_copy(0x5000, 3)
		&& decompiled_hash() == fnv(START, decompiled.ram, sizeof(decompiled.ram)),
		"without it, any copy of the C's, and its bytes as they are");
	unlike("without it, a copy is a difference");
	ngp_copies_option_text(&decompiled.copies, text, sizeof(text));
	CHECK(!strcmp(text, "not given"), "the text without it");
	for (index = 2; index < NGP_COPIES + 1; index++)
		CHECK((decompiled_copy(0x5000 + 16 * index, 16) == NULL) == (index < NGP_COPIES), "as many different copies as "
			"there is room for");
}

static void texts(void)
{
	char text[NGP_COPIES_TEXT];

	start(0x5A, 1);
	ngp_copies_made_text(&decompiled.copies, text, sizeof(text));
	CHECK(!strcmp(text, "none"), "the text of no copy");
	ngp_copies_option_text(&decompiled.copies, text, sizeof(text));
	CHECK(!strcmp(text, "3F1CD9 to 6D26 (89), 3F1F54 to 6E00 (115), 3F2032 to 6E00 (98)"), "the option's text");
	both_copy(WRITE, 0x6E00, 115);
	both_copy(ERASE, 0x6E00, 98);
	both_copy(WRITE, 0x6E00, 115);
	ngp_copies_made_text(&decompiled.copies, text, sizeof(text));
	CHECK(!strncmp(text, "6E00 (98) 1, 6E00 (115) 2: 3 copies, 328 bytes, order ", 54) && strlen(text) == 54 + 16,
		"the text of the copies");
	same("the texts");
	ngp_copies_start(&decompiled.copies);
	ngp_copies_made_text(&decompiled.copies, text, sizeof(text));
	CHECK(!strcmp(text, "none") && decompiled.copies.count == 3, "a run that starts has none made, and the option");
	ngp_copies_start(&original.copies);
	CHECK(ngp_copies_hash(&original.copies, 1) == ngp_copies_hash(&decompiled.copies, 1), "and the hash of none");
}

int main(void)
{
	random_runs();
	wrong_copies();
	written_again();
	wrong_option();
	refused();
	without_it();
	texts();
	if (failures)
		printf("%d checks failed\n", failures);
	else
		printf("all checks passed\n");
	return failures ? 1 : 0;
}
