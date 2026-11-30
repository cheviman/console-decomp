/**
 *    Name:        test_insert.c
 *    Description: checks that a cartridge with no dump (ngp_insert with none, its bytes through hooks.data_at) is
 *                 the board a dump with its save area erased gives, and that ngp_insert_save puts a kept save in
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    For each size of cartridge, bytes made up at random stand for the dump: the chips (their IDs among them), the
 *    save area and every byte the program reads in both chips must be the same with the dump plugged in and with
 *    none; then with a save in the dump's save area and the same save put in by ngp_insert_save; and then after
 *    a block erase and a program in each. No read of the insertion is counted as missing. It exits 0 when every
 *    check holds.
 */
#include "ngp/machine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition, what) \
	do { if (!(condition)) { printf("FAILED: %s (a cartridge of %X bytes)\n", what, (unsigned)size); failures++; } } while (0)

static uint8_t *image, *first_space, *second_space;
static uint32_t size;

/* The stand-in for the game's assets: the dump's bytes but the save area's, which no asset holds */
static const uint8_t *image_at(uint32_t address)
{
	const uint32_t offset = address - 0x200000u;

	if (offset >= size || (offset >= ngp_board.save_base && offset - ngp_board.save_base < NGP_SAVE_SIZE))
		return NULL;
	return &image[offset];
}

static void read_space(uint8_t *space)
{
	uint32_t offset;

	for (offset = 0; offset < NGP_CARTRIDGE_SPACE; offset++)
		space[offset] = ngp_cartridge_byte(offset);
}

static int same_board(const ngp_flash_chip *chips, const uint8_t *save)
{
	return memcmp(chips[0].org_data, ngp_board.flash[0].org_data, 16) == 0
		&& memcmp(chips[1].org_data, ngp_board.flash[1].org_data, 16) == 0
		&& memcmp(chips[0].id_data, ngp_board.flash[0].id_data, 16) == 0
		&& memcmp(chips[1].id_data, ngp_board.flash[1].id_data, 16) == 0
		&& chips[0].present == ngp_board.flash[0].present && chips[1].present == ngp_board.flash[1].present
		&& chips[0].manufacturer_id == ngp_board.flash[0].manufacturer_id
		&& chips[1].manufacturer_id == ngp_board.flash[1].manufacturer_id
		&& chips[0].device_id == ngp_board.flash[0].device_id && chips[1].device_id == ngp_board.flash[1].device_id
		&& memcmp(save, ngp_board.save, NGP_SAVE_SIZE) == 0;
}

/* A block erase of the save area's first block, then a byte programmed in it, through the bus */
static void write_save(uint32_t save_base)
{
	const uint32_t base = save_base < NGP_CHIP_SIZE ? 0x200000u : 0x800000u - NGP_CHIP_SIZE;
	const uint32_t chip = save_base < NGP_CHIP_SIZE ? 0x200000u : 0x800000u;

	ngp_write8(chip + 0x5555, 0xAA);
	ngp_write8(chip + 0x2AAA, 0x55);
	ngp_write8(chip + 0x5555, 0x80);
	ngp_write8(chip + 0x5555, 0xAA);
	ngp_write8(chip + 0x2AAA, 0x55);
	ngp_write8(base + save_base, 0x30);
	ngp_write8(chip, 0xF0);
	ngp_write8(chip + 0x5555, 0xAA);
	ngp_write8(chip + 0x2AAA, 0x55);
	ngp_write8(chip + 0x5555, 0xA0);
	ngp_write8(base + save_base + 0x10, 0x5A);
}

/* The dump's board against the one with no dump, with the save 'kept' in both (NULL: erased) */
static void compare(uint32_t save_base, const uint8_t *kept, const char *what)
{
	static ngp_flash_chip chips[2];
	static uint8_t save[NGP_SAVE_SIZE];
	int step;

	for (step = 0; step < 2; step++)
	{
		memset(&ngp_board, 0xA5, sizeof(ngp_board));
		memset(&ngp_board.hooks, 0, sizeof(ngp_board.hooks));
		if (kept)
			memcpy(&image[save_base], kept, NGP_SAVE_SIZE);
		else
			memset(&image[save_base], 0xFF, NGP_SAVE_SIZE);
		ngp_insert(image, size, save_base);
		ngp_power_on();
		if (step)
			write_save(save_base);
		read_space(first_space);
		memcpy(chips, ngp_board.flash, sizeof(chips));
		memcpy(save, ngp_board.save, sizeof(save));
		CHECK(!step || save[0x10] == 0x5A, "the byte programmed is in the save area");

		memset(&ngp_board, 0x5A, sizeof(ngp_board));
		memset(&ngp_board.hooks, 0, sizeof(ngp_board.hooks));
		ngp_board.hooks.data_at = image_at;
		ngp_board.data_missing = 0;
		ngp_insert(NULL, size, save_base);
		if (kept)
			ngp_insert_save(kept);
		CHECK(ngp_board.data_missing == 0, "no read of the insertion counted as missing");
		ngp_power_on();
		if (step)
			write_save(save_base);
		CHECK(same_board(chips, save), what);
		read_space(second_space);
		CHECK(memcmp(first_space, second_space, NGP_CARTRIDGE_SPACE) == 0, what);
	}
}

int main(void)
{
	static const uint32_t sizes[] = { 0x80000, 0x100000, 0x200000, 0x400000 };
	static uint8_t kept[NGP_SAVE_SIZE];
	uint32_t seed = 0x12345678u, offset;
	unsigned index;

	image = malloc(NGP_CARTRIDGE_SPACE);
	first_space = malloc(NGP_CARTRIDGE_SPACE);
	second_space = malloc(NGP_CARTRIDGE_SPACE);
	if (!image || !first_space || !second_space)
	{
		printf("FAILED: no memory\n");
		return 2;
	}
	for (offset = 0; offset < NGP_CARTRIDGE_SPACE; offset++)
	{
		seed = seed * 1664525u + 1013904223u;
		image[offset] = (uint8_t)(seed >> 24);
	}
	for (offset = 0; offset < NGP_SAVE_SIZE; offset++)
	{
		seed = seed * 1664525u + 1013904223u;
		kept[offset] = (uint8_t)(seed >> 24);
	}
	for (index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index++)
	{
		size = sizes[index];
		compare(size - NGP_SAVE_SIZE, NULL, "a cartridge that never saved, without its dump");
		compare(size - NGP_SAVE_SIZE, kept, "a cartridge with a save, without its dump");
	}
	if (failures)
		printf("%d checks failed\n", failures);
	else
		printf("all checks passed\n");
	free(image);
	free(first_space);
	free(second_space);
	return failures ? 1 : 0;
}
