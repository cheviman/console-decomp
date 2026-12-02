/**
 *    Name:        no_data.c
 *    Description: the reads over the bus that find nothing, by address (ngp/no_data.h)
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 */
#include "ngp/no_data.h"

#include <inttypes.h>
#include <string.h>

#define KINDS 3u

typedef struct reads
{
	uint64_t count;
	uint32_t lowest, highest;        /* the addresses read */
	uint32_t first, by;              /* the first one, and what was running */
} reads;

static reads found[KINDS][NGP_NO_DATA_BLOCKS];
static uint64_t totals[KINDS];

void ngp_no_data_start(void)
{
	memset(found, 0, sizeof(found));
	memset(totals, 0, sizeof(totals));
}

void ngp_no_data_read(uint32_t address, ngp_no_data_kind kind, uint32_t by)
{
	reads *block;

	address &= 0xFFFFFFu;
	totals[kind]++;
	block = &found[kind][address >> 16];
	if (!block->count++)
	{
		block->lowest = block->highest = block->first = address;
		block->by = by;
	}
	if (address < block->lowest)
		block->lowest = address;
	if (address > block->highest)
		block->highest = address;
}

uint64_t ngp_no_data_count(ngp_no_data_kind kind)
{
	return totals[kind];
}

int ngp_no_data_line(unsigned block, ngp_no_data_kind kind, char *text, size_t size)
{
	static const char *const kinds[KINDS] = { "nothing there", "past the cartridge", "NO PIECE HAS IT" };
	const reads *each = &found[kind][block];
	char by[32];

	if (!each->count)
		return 0;
	if (each->by)
		snprintf(by, sizeof(by), "%06X", (unsigned)each->by);
	else
		snprintf(by, sizeof(by), "what is not known");
	snprintf(text, size, "%02X0000-%02XFFFF, %s: %" PRIu64 " reads, from %06X to %06X; the first at %06X, by %s",
		block, block, kinds[kind], each->count, (unsigned)each->lowest, (unsigned)each->highest,
		(unsigned)each->first, by);
	return 1;
}

void ngp_no_data_print(FILE *out)
{
	char text[NGP_NO_DATA_LINE];
	unsigned block, kind;

	fprintf(out, "reads over the bus that find nothing, from the hand-over on: %" PRIu64 " where there is nothing, %"
		PRIu64 " past the cartridge, %" PRIu64 " that no piece has\n", ngp_no_data_count(NGP_NOTHING_THERE),
		ngp_no_data_count(NGP_PAST_CARTRIDGE), ngp_no_data_count(NGP_NO_PIECE));
	for (kind = 0; kind < KINDS; kind++)
		for (block = 0; block < NGP_NO_DATA_BLOCKS; block++)
			if (ngp_no_data_line(block, (ngp_no_data_kind)kind, text, sizeof(text)))
				fprintf(out, "  %s\n", text);
	fflush(out);
}
