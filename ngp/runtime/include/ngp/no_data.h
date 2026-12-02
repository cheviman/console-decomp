/**
 *    Name:        no_data.h
 *    Description: the reads over the TMP95C061's bus that find nothing, by address, for the end of a run to say
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    A read of one of these gives 0, and the board (machine.c) tells it here:
 *    - nothing is at the address: 0000C0-003FFF, 00C000-1FFFFF, 400000-7FFFFF and A00000-FEFFFF. MAME's ngp.cpp has
 *      nothing in its map there, and what MAME reads where it has nothing is 0 unless a driver says another value,
 *      which this one does not;
 *    - the address is in the cartridge's space (200000-3FFFFF, 800000-9FFFFF) and past the cartridge's end. MAME puts
 *      any cartridge at the start of 4 MB, and reads what the rest of them was made with;
 *    - the cartridge or the BIOS has a byte there, and with no dump the game's assets have none. This one is a
 *      failure: it is not the original's byte (ngp_hooks.missing).
 *    They are counted by the 64 KB the address is in, with the addresses as the bus has them. The flash's IDs are the
 *    board's, with or without a cartridge there, and are none of these.
 */
#ifndef NGP_NO_DATA_H
#define NGP_NO_DATA_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NGP_NO_DATA_BLOCKS 256u      /* the 16 MB, by 64 KB */
#define NGP_NO_DATA_LINE   160u      /* what a line takes, at most */

typedef enum ngp_no_data_kind
{
	NGP_NOTHING_THERE,               /* nothing is at the address */
	NGP_PAST_CARTRIDGE,              /* past the cartridge's end */
	NGP_NO_PIECE                     /* the cartridge's or the BIOS's, and the assets have none */
} ngp_no_data_kind;

/* None yet: a run's count starts (at the hand-over) */
void ngp_no_data_start(void);

/* A read of 'address' that finds nothing, by what is running ('by': the instruction, or the function that started
   last, or 0) */
void ngp_no_data_read(uint32_t address, ngp_no_data_kind kind, uint32_t by);

/* How many of a kind */
uint64_t ngp_no_data_count(ngp_no_data_kind kind);

/* The reads of a kind in a block (the top 8 bits of their address), as a line: "8E0000-8EFFFF, past the cartridge:
   19445 reads, from 8E196E to 8E196F; the first at 8E196E, by 39F12E" ("by what is not known" with none). 1, or 0
   and nothing written when there are none */
int ngp_no_data_line(unsigned block, ngp_no_data_kind kind, char *text, size_t size);

/* All of them: a line for how many of each kind, and a line for each block and kind with any */
void ngp_no_data_print(FILE *out);

#ifdef __cplusplus
}
#endif

#endif
