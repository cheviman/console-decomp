/**
 *    Name:        hardware.c
 *    Description: the Neo Geo Pocket Color's side of ngp/hardware.h: each call is the bytes on the console's bus,
 *                 or in the BIOS's work area, that the program's own code wrote and read
 *    Version:     0.2.0
 *    Created:     14-12-2026
 *    Modified:    16-12-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 */
#include "ngp/game.h"

#ifdef NGP_HARDWARE_CHECK
#include <stdio.h>
#include <stdlib.h>

static void region(const char *call, uint32_t address, uint32_t first, uint32_t after)
{
	if (address >= first && address < after)
		return;
	fprintf(stderr, "%s: %06X is not in %06X-%06X\n", call, (unsigned)address, (unsigned)first, (unsigned)after - 1);
	exit(3);
}
#define REGION(call, address, first, after) region(call, address, first, after)
#else
#define REGION(call, address, first, after) ((void)0)
#endif

uint32_t video_map_get(uint32_t cell)
{
	REGION("video_map_get", cell, 0x9000u, 0x9FFFu);
	return ngp_read16(cell);
}

void video_map_put(uint32_t cell, uint32_t entry)
{
	REGION("video_map_put", cell, 0x9000u, 0x9FFFu);
	ngp_write16(cell, entry);
}

void video_map_put_pair(uint32_t cell, uint32_t entries)
{
	REGION("video_map_put_pair", cell, 0x9000u, 0x9FFDu);
	ngp_write32(cell, entries);
}

void video_tiles_put(uint32_t place, uint32_t pixels)
{
	REGION("video_tiles_put", place, 0xA000u, 0xBFFFu);
	ngp_write16(place, pixels);
}

uint32_t video_sprite_offset_x(void)
{
	return ngp_read8(0x8020u);
}

void video_planes_order(uint32_t order)
{
	ngp_write8(0x8030u, (uint8_t)order);
}

void video_backdrop_select(uint32_t value)
{
	ngp_write8(0x8118u, (uint8_t)value);
}

void video_backdrop_colour(uint32_t colour)
{
	ngp_write16(0x83E0u, colour);
}

void video_outside_colour(uint32_t colour)
{
	ngp_write16(0x83F0u, colour);
}

void video_window_colour(uint32_t value)
{
	ngp_write8(0x8012u, (uint8_t)value);
}

void video_raster_stop(void)
{
	ngp_write8(0x20u, ngp_read8(0x20u) & 0x8Eu);     /* TRUN */
}

void video_raster_clock(uint32_t mode)
{
	ngp_write8(0x24u, (uint8_t)mode);                /* T01MOD */
}

void video_raster_lines(uint32_t lines)
{
	ngp_write8(0x22u, (uint8_t)lines);               /* TREG0 */
}

void sound_driver_stop(void)
{
	ngp_write16(0xB8u, 0xAAAAu);
}

void sound_driver_start(void)
{
	ngp_write16(0xB8u, 0x5555u);
}

uint32_t sound_comm_read(void)
{
	return ngp_read8(0xBCu);
}

void sound_comm_write(uint32_t value)
{
	ngp_write8(0xBCu, (uint8_t)value);
}

void sound_nmi(void)
{
	ngp_write8(0xBAu, 1u);
}

uint32_t sound_done_count(void)
{
	return ngp_read8(0x7007u);
}

uint32_t input_buttons(void)
{
	return RAM8(0x6F82u);
}

uint32_t input_state_flags(void)
{
	return RAM8(0x6F83u);
}

void watchdog_clear(void)
{
	ngp_write8(0x6Fu, 0x4Eu);
}

uint32_t system_shutdown_requested(void)
{
	return RAM8(0x6F85u);
}

void system_shutdown_set(uint32_t value)
{
	RAM8(0x6F85u) = (uint8_t)value;
}

uint32_t system_answer(void)
{
	return RAM8(0x6F86u);
}

void system_answer_set(uint32_t value)
{
	RAM8(0x6F86u) = (uint8_t)value;
}

uint32_t system_language(void)
{
	return RAM8(0x6F87u);
}

uint32_t system_os_mode(void)
{
	return RAM8(0x6F91u);
}

void system_call_select(uint32_t routine)
{
	RAM32(0x6C49u) = routine;
}

uint32_t save_read(uint32_t address)
{
#ifdef NGP_HARDWARE_CHECK
	if (address < 0x200000u || address >= 0x400000u)
		region("save_read", address, 0x4000u, 0x7000u);
#endif
	return ngp_read8(address);
}

void irq_off(void)
{
	sr_rest = (sr_rest & 0x8FFFu) | 0x7000u;         /* the SR's level (IFF) 7 */
	ngp_ei(7);
}

void irq_on(void)
{
	sr_rest = sr_rest & 0x8FFFu;                     /* level 0 */
	ngp_ei(0);
}

void irq_point(void)
{
	ngp_check();
}

void irq_vectors_install(uint32_t table)
{
	uint32_t index;

	for (index = 0; index < 0x48u; index += 2u)  /* 36 words */
		RAM16(0x6FB8u + index) = DATA16(table + index);  /* BIOSIntVectors */
}

uint32_t irq_save(void)
{
	return sr_rest & ~0xD7u;                         /* PUSH SR: all of it but the flags */
}

void irq_restore(uint32_t state)
{
	sr_rest = state;                                 /* POP SR */
	ngp_sr_written();
}

void irq_level_set(uint32_t level)
{
	sr_rest = (sr_rest & 0x8FFFu) | ((level & 7u) << 12);   /* the SR's level (IFF) */
	ngp_ei(level);
}

void bank_select(uint32_t bank)
{
	sr_rest = (sr_rest & ~0x700u) | ((bank & 7u) << 8);   /* the SR's RFP */
}

uint32_t stack_pointer(void)
{
	return memory_sp;
}

void stack_pointer_set(uint32_t place)
{
	memory_sp = place;
}

void stack_push16(uint32_t value)
{
	memory_sp = memory_sp - 2u;
	ngp_write16(memory_sp, value);
}

void stack_push32(uint32_t value)
{
	memory_sp = memory_sp - 4u;
	ngp_write32(memory_sp, value);
}

uint32_t stack_pop32(void)
{
	const uint32_t value = ngp_read32(memory_sp);

	memory_sp = memory_sp + 4u;
	return value;
}

void stack_drop(uint32_t bytes)
{
	memory_sp = memory_sp + bytes;
}

void system_call_begin(void)
{
	ngp_ei(7);
}

void system_call_end(void)
{
	ngp_reti();
}

void frame_wait(void)
{
	ngp_frame_wait();
}
