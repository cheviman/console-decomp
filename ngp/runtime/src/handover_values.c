/**
 *    Name:        handover_values.c
 *    Description: the console's time and chips at the BIOS's hand-over as text (ngp/handover_values.h)
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 */
#include "ngp/handover_values.h"

#include "ngp/machine.h"

#include <inttypes.h>
#include <stdio.h>

/* A line: the member's name and its values, as signed numbers (each width's own) */
#define LINE(type, name, values, count) \
	do \
	{ \
		const type *list = (const type *)(values); \
		unsigned item; \
		fprintf(file, "%s", name); \
		for (item = 0; item < (unsigned)(count); item++) \
			fprintf(file, " %" PRId64, (int64_t)list[item]); \
		fprintf(file, "\n"); \
	} while (0)
#define ONE(type, owner, member)  LINE(type, #member, &(owner)->member, 1)
#define LIST(type, owner, member) LINE(type, #member, (owner)->member, sizeof((owner)->member) / sizeof(type))

int ngp_write_handover_values(const char *path, uint64_t time, uint64_t next_second, const ngp_tmp95c061 *chip,
	const ngp_t6w28 *t6w28, uint64_t t6w28_samples)
{
	const ngp_clock *clock = &ngp_board.clock;
	FILE *file = fopen(path, "w");
	int written;

	if (!file)
		return 0;
	fprintf(file, "time %" PRIu64 "\n", time);
	fprintf(file, "next_second %" PRIu64 "\n", next_second);
	fprintf(file, "clock %d %d %d %d %d %d\n", clock->year, clock->month, clock->day, clock->hour, clock->minute,
		clock->second);
	fprintf(file, "old_to3 %u\n", (unsigned)ngp_board.old_to3);
	fprintf(file, "flash %u %u\n", (unsigned)ngp_board.flash[0].state, (unsigned)ngp_board.flash[0].command);
	fprintf(file, "# the TMP95C061's devices (ngp/tmp95c061.h)\n");
	LIST(uint8_t, chip, port_latch);
	LIST(uint8_t, chip, port_control);
	LIST(uint8_t, chip, port_function);
	ONE(uint8_t, chip, trun);
	LIST(uint8_t, chip, t8_reg);
	LIST(uint8_t, chip, t8_mode);
	ONE(uint8_t, chip, t8_invert);
	ONE(uint8_t, chip, trdc);
	ONE(uint8_t, chip, to1);
	ONE(uint8_t, chip, to3);
	LIST(uint16_t, chip, t16_reg);
	LIST(uint16_t, chip, t16_cap);
	LIST(uint8_t, chip, t16_mode);
	LIST(uint8_t, chip, t16_invert);
	ONE(uint8_t, chip, t45cr);
	LIST(uint8_t, chip, pgreg);
	ONE(uint8_t, chip, pg01cr);
	ONE(uint8_t, chip, watchdog_mode);
	LIST(uint8_t, chip, serial_control);
	LIST(uint8_t, chip, serial_mode);
	LIST(uint8_t, chip, baud_rate);
	ONE(uint8_t, chip, od_enable);
	LIST(uint16_t, chip, ad_result);
	ONE(uint8_t, chip, ad_mode);
	LIST(uint8_t, chip, int_reg);
	ONE(uint8_t, chip, iimc);
	LIST(uint8_t, chip, dma_vector);
	LIST(uint8_t, chip, block_cs);
	ONE(uint8_t, chip, external_cs);
	LIST(uint8_t, chip, mem_start_reg);
	LIST(uint8_t, chip, mem_start_mask);
	ONE(uint8_t, chip, dram_refresh);
	ONE(uint8_t, chip, dram_access);
	ONE(uint32_t, chip, timer_pre);
	LIST(uint8_t, chip, timer_8);
	LIST(int32_t, chip, timer_change);
	ONE(int32_t, chip, ad_cycles_left);
	ONE(uint8_t, chip, nmi_state);
	LIST(uint8_t, chip, level);
	ONE(uint8_t, chip, check_irqs);
	LIST(uint32_t, chip, dmas);
	LIST(uint32_t, chip, dmad);
	LIST(uint16_t, chip, dmac);
	LIST(uint8_t, chip, dmam);
	fprintf(file, "# the T6W28 (ngp/t6w28.h)\n");
	LIST(int32_t, t6w28, reg);
	LIST(int32_t, t6w28, last_register);
	LIST(int32_t, t6w28, volume);
	LIST(uint32_t, t6w28, rng);
	LIST(int32_t, t6w28, noise_mode);
	ONE(int32_t, t6w28, feedback_mask);
	ONE(int32_t, t6w28, whitenoise_taps);
	ONE(int32_t, t6w28, whitenoise_invert);
	LIST(int32_t, t6w28, period);
	LIST(int32_t, t6w28, count);
	LIST(int32_t, t6w28, output);
	ONE(int32_t, t6w28, enabled);
	fprintf(file, "t6w28_samples %" PRIu64 "\n", t6w28_samples);
	written = !ferror(file);
	return fclose(file) == 0 && written;
}
