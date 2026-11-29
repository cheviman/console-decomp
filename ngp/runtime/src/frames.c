/**
 *    Name:        frames.c
 *    Description: frame timing for the Neo Geo Pocket Color: ngp/frames.h
 *    Version:     0.1.0
 *    Created:     28-11-2026
 *    Modified:    28-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The game's frame waits are few (a handful of loops): a scan of its list answers.
 */

#include "ngp/frames.h"

int ngp_frame_wait_at(uint32_t pc)
{
	unsigned index;

	pc &= 0xFFFFFFu;
	for (index = 0; index < ngp_game_frame_wait_count; index++)
		if (ngp_game_frame_waits[index] == pc)
			return 1;
	return 0;
}
