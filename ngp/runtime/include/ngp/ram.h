/**
 *    Name:        ram.h
 *    Description: the work RAM for a game's decompiled C, by the address the program has (ram_at), and what an
 *                 address outside it does
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The C reaches its variables (RAM8 and the like, ngp/game.h) and its records ((struct X *)ram_at(address))
 *    through ram_at, an address at each access: it keeps no pointer of C's, whose address it would need back. The
 *    original's accesses went over the bus, where an address outside the work RAM (004000-006FFF) is something else.
 *
 *    Normally one compare tells them apart (none for an address known when it is compiled):
 *    - 004000-006FFF is the work RAM, and 007000-007FFF, which follows it on the bus and in the board, the Z80's:
 *      the bus's own bytes, whose reads and writes do nothing else. So a record or an access that starts in the
 *      work RAM and ends past it reaches what it does over the bus, up to 007FFF.
 *    - any other address is ngp_ram_outside's place: NGP_RAM_PLACE bytes of 0 that nothing else uses, each time.
 *      What is written there is lost. It is the bus's answer where the bus has nothing (0000C0-003FFF,
 *      00C000-1FFFFF, 400000-7FFFFF, A00000-FEFFFF: 0, and a write lost), and not where it has something: the
 *      TMP95C061's registers, the I/O, the K2GE, the cartridge and the BIOS. Each one is counted in
 *      ngp_board.ram_outside, for the host to report: it is not the original's access, or may not be.
 *    Past 007FFF the board has NGP_RAM_PLACE bytes of its own, where a record that starts below it ends (what is
 *    there is not the K2GE, and is not counted). What one compare of the address cannot see is how far from it an
 *    index goes: an element of an array (NAME[i], a record's array) that is far enough past its end reaches the
 *    board's other members.
 *
 *    Built with NGP_RAM_GUARD (a check's build), nothing is compared: the work RAM stands in the board between two
 *    areas that cover the rest of the 24 bits (and 64 KB more), which ngp_ram_guard closes to every access. The
 *    first access of any byte outside 004000-006FFF, at any width and however it got there (a record that starts
 *    inside and ends past it, an index), stops the program and says where. It needs pages of 4 KB.
 *
 *    In that build, the copy of each table the C reads by its name (ngp/game.h) is its piece alone, between closed
 *    areas too (ngp_ram_guard_table): a read that ends past the table's last byte stops the program and says which
 *    table, and at which of its bytes. The copy ends where the closed area starts, so it may start at an odd address:
 *    the host must take those.
 */
#ifndef NGP_RAM_H
#define NGP_RAM_H

#include "ngp/machine.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* An address outside 004000-007FFF, counted: NGP_RAM_PLACE bytes of 0, the same ones each time */
uint8_t *ngp_ram_outside(uint32_t address);

/* The function of the program that started last (the C written with --trace-functions: ngp_trace_function), or 0 */
extern uint32_t ngp_last_function;

/* Before the program runs: with NGP_RAM_GUARD, the areas around the work RAM closed, so that an access of them
   prints where it is (the address, the frame, the function that started last) and ends the process with status 3.
   NULL, or what failed. Without NGP_RAM_GUARD it does nothing */
const char *ngp_ram_guard(void);

/* 1 once they are closed */
int ngp_ram_guarded(void);

#ifdef NGP_RAM_GUARD
/* A copy, only for reading, of the 'size' bytes of the table 'name', which the program has at 'address' ('name' must
   last): its last byte is followed by a closed area of 128 KB, and one of 64 KB is before its first page (the bytes
   between that page's start and the copy are 0, and open). From ngp_ram_guard on, a read of those areas, or a
   write of any of it, prints the table, the byte, the frame and the function, and ends the process with status 3.
   NULL: no memory for it */
const void *ngp_ram_guard_table(const char *name, uint32_t address, const uint8_t *bytes, size_t size);

static inline uint8_t *ram_at(uint32_t address)
{
	return (uint8_t *)&ngp_board + offsetof(ngp_machine, guard_below) + (address & 0xFFFFFFu);
}
#else
static inline uint8_t *ram_at(uint32_t address)
{
	const uint32_t offset = (address & 0xFFFFFFu) - 0x4000u;

	return offset < 0x4000u ? (uint8_t *)&ngp_board + offsetof(ngp_machine, main_ram) + offset
		: ngp_ram_outside(address);
}
#endif

#ifdef __cplusplus
}
#endif

#endif
