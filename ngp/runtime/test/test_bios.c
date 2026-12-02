/**
 *    Name:        test_bios.c
 *    Description: checks that the BIOS's boot in C (ngp/bios.h) takes the palette at 008380-0083FF from the host
 *    Version:     0.1.0
 *    Created:     30-11-2026
 *    Modified:    30-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The palette here is made up. The boot must write it 8 times, each byte once. Then each of its 16 bytes is
 *    changed alone: the boot must make the same writes, but for that byte's 8, which must be the new value. A value
 *    that bios.c kept, or a byte taken from another place, fails.
 */
#include "ngp/bios.h"

#include <stdio.h>
#include <string.h>

#define MOST 8192u

typedef struct
{
	uint32_t address[MOST];
	uint8_t data[MOST];
	unsigned count;
} writes;

static writes first, second, *into;
static int failures;

static void keep(uint32_t address, uint8_t data)
{
	if (into->count < MOST)
	{
		into->address[into->count] = address;
		into->data[into->count] = data;
	}
	into->count++;
}

static void run(writes *made, int restart, const uint8_t *palette)
{
	ngp_boot boot;
	ngp_boot_cpu cpu;

	memset(&boot, 0, sizeof(boot));
	boot.restart = restart;
	boot.mono_palette = palette;
	made->count = 0;
	into = made;
	ngp_bios_boot(&boot, 0x200040u, keep, &cpu);
}

static void check(int restart)
{
	uint8_t palette[NGP_BIOS_MONO_PALETTE_SIZE], times[0x80];
	unsigned index, changed;

	for (index = 0; index < sizeof(palette); index++)
		palette[index] = (uint8_t)(0xA1u + index);
	memset(times, 0, sizeof(times));
	run(&first, restart, palette);
	if (!first.count || first.count > MOST)
	{
		printf("FAILED: %u writes\n", first.count);
		failures++;
		return;
	}
	for (index = 0; index < first.count; index++)
		if (first.address[index] >= 0x8380u && first.address[index] < 0x8400u)
		{
			times[first.address[index] - 0x8380u]++;
			if (first.data[index] != palette[(first.address[index] - 0x8380u) % sizeof(palette)])
			{
				printf("FAILED: %06X is not the host's byte\n", (unsigned)first.address[index]);
				failures++;
			}
		}
	for (index = 0; index < sizeof(times); index++)
		if (times[index] != 1)
		{
			printf("FAILED: %06X is written %u times\n", 0x8380u + index, times[index]);
			failures++;
		}

	for (changed = 0; changed < sizeof(palette); changed++)
	{
		unsigned different = 0;

		palette[changed] ^= 0xFF;
		run(&second, restart, palette);
		for (index = 0; second.count == first.count && index < first.count; index++)
		{
			const uint32_t address = first.address[index];
			const int its = address >= 0x8380u && address < 0x8400u && (address - 0x8380u) % sizeof(palette) == changed;

			if (second.address[index] != address || (second.data[index] != first.data[index]) != its
				|| (its && second.data[index] != palette[changed]))
				break;
			different += (unsigned)its;
		}
		if (second.count != first.count || index != first.count || different != 8)
		{
			printf("FAILED: with byte %u changed, the writes are not the same but for its 8\n", changed);
			failures++;
		}
		palette[changed] ^= 0xFF;
	}
}

int main(void)
{
	check(0);
	check(1);
	if (failures)
	{
		printf("test_bios: %d failed\n", failures);
		return 1;
	}
	printf("test_bios: the palette is the host's\n");
	return 0;
}
