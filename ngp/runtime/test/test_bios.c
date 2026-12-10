/**
 *    Name:        test_bios.c
 *    Description: checks that the BIOS's boot in C (ngp/bios.h) writes its own palette at 008380-0083FF
 *    Version:     0.2.0
 *    Created:     30-11-2026
 *    Modified:    10-12-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The boot must write the constants of ngp_bios_mono_palette 8 times in 008380-0083FF, each address once. That
 *    they are the BIOS's 16 bytes at FF50B5 is ngpref --boot's check, against its dump: this repository has them in
 *    bios.c only. The host gives it nothing for them: ngp_boot is all zeros, and a second run with every other
 *    field of it different (restart, ad_frames, language, date) must make the same writes there. A boot that took
 *    its palette from anywhere but its constants fails.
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

static void run(writes *made, int restart, int others)
{
	ngp_boot boot;
	ngp_boot_cpu cpu;

	memset(&boot, 0, sizeof(boot));
	boot.restart = restart;
	if (others)
	{
		boot.ad_frames = 0x1234u;
		boot.language = 0x01;
		memset(boot.date, 0x5A, sizeof(boot.date));
	}
	made->count = 0;
	into = made;
	ngp_bios_boot(&boot, 0x200040u, keep, &cpu);
}

static void check(int restart)
{
	unsigned index, others;

	for (others = 0; others < 2; others++)
	{
		uint8_t times[0x80];

		memset(times, 0, sizeof(times));
		run(&first, restart, (int)others);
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
				if (first.data[index] != ngp_bios_mono_palette[(first.address[index] - 0x8380u) % NGP_BIOS_MONO_PALETTE_SIZE])
				{
					printf("FAILED: %06X is %02X, not the BIOS's byte\n", (unsigned)first.address[index],
						first.data[index]);
					failures++;
				}
			}
		for (index = 0; index < sizeof(times); index++)
			if (times[index] != 1)
			{
				printf("FAILED: %06X is written %u times\n", 0x8380u + index, times[index]);
				failures++;
			}
		if (others)
		{
			/* Nothing of the host's reaches the palette: the writes there are the same as with all of it zero */
			unsigned same = 1, a = 0, b = 0, seen = 0;

			run(&second, restart, 0);
			for (;;)
			{
				while (a < first.count && !(first.address[a] >= 0x8380u && first.address[a] < 0x8400u))
					a++;
				while (b < second.count && !(second.address[b] >= 0x8380u && second.address[b] < 0x8400u))
					b++;
				if (a >= first.count || b >= second.count)
					break;
				if (first.address[a] != second.address[b] || first.data[a] != second.data[b])
					same = 0;
				a++;
				b++;
				seen++;
			}
			if (seen != sizeof(times) || a < first.count || b < second.count || !same)
			{
				printf("FAILED: the palette's writes change with what the host gives\n");
				failures++;
			}
		}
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
	printf("test_bios: the palette is the boot's constants, 8 times\n");
	return 0;
}
