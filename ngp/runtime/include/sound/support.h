/**
 *    Name:        support.h
 *    Description: what a Neo Geo Pocket Color game's decompiled Z80 sound program calls (arcade-decomp's
 *                 tools/core/decompile_sound.py and z80/emit.py): the shared RAM, the Z80's bus and ports, the
 *                 timing model, the interrupts' masks and the core's helpers
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The 4 KB the Z80 shares with the TLCS-900/H (the board's sound_ram: the Z80's 0000-0FFF, 007000-007FFF on the
 *    other side) hold the program's variables, as lvalues over those bytes (SOUND_RAM8 and the like), the lowest
 *    byte first. Every other address goes over the Z80's bus (z80_read8, z80_write8: the T6W28 at 4000-4001, the
 *    byte the CPUs pass at 8000, C000 the TLCS-900/H's INT5), the ports through port_out (a write to any clears the
 *    Z80's IRQ and the INT5). The timing model and the rest are the runtime's (sound_cpu.c).
 */
#ifndef NGP_SOUND_SUPPORT_H
#define NGP_SOUND_SUPPORT_H

#include "ngp/machine.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SOUND_RAM8(address)   (ngp_board.sound_ram[(address) & 0x0FFFu])
#define SOUND_RAM16(address)  (*(uint16_t *)(void *)&ngp_board.sound_ram[(address) & 0x0FFFu])
#define SOUND_RAM8S(address)  (*(int8_t *)(void *)&SOUND_RAM8(address))
#define SOUND_RAM16S(address) (*(int16_t *)(void *)&SOUND_RAM8(address))
#define sound_ram_at(address) ((void *)&ngp_board.sound_ram[(address) & 0x0FFFu])

#define AS8(variable)  (*(uint8_t *)(void *)&(variable))
#define AS16(variable) (*(uint16_t *)(void *)&(variable))
#define AT8(variable, offset)  (*(uint8_t *)((uint8_t *)(void *)&(variable) + (offset)))
#define AT16(variable, offset) (*(uint16_t *)(void *)((uint8_t *)(void *)&(variable) + (offset)))

/* a place in the 256-byte page of 'base' */
#define IN_PAGE(base, low) ((uint16_t)(((base) & 0xFF00u) | (uint8_t)(low)))

uint8_t z80_read8(uint16_t address);
uint16_t z80_read16(uint16_t address);
void z80_write8(uint16_t address, uint8_t value);
void z80_write16(uint16_t address, uint16_t value);
uint8_t port_in(uint8_t port);
void port_out(uint8_t port, uint8_t value);
void move_block(uint16_t source, uint16_t destination, uint16_t count, bool upward);

void sound_invalid_jump(uint32_t address);    /* the default of a switch on a jump's target: it ends the run */
void sound_restart(void);                     /* the driver starts over at 0000 (its NMI's command 0) */
void sound_trace(uint16_t address);           /* (a build for the checks: a function started) */

/* the timing model (sound_cpu.c) */
void z80_block(int cycles);
void z80_cycles(int cycles);
void interrupts_on(void);
void interrupts_on_after_block(void);
void interrupts_off(void);

/* the core's helpers: the Z80's flags as MAME's core makes them */
static inline uint32_t parity8(uint32_t value)
{
	value &= 0xFFu;
	value ^= value >> 4;
	value ^= value >> 2;
	value ^= value >> 1;
	return (~value) & 1u;
}

static inline uint32_t z80_carry_add8(uint32_t a, uint32_t b, uint32_t c) { return ((a & 0xFFu) + (b & 0xFFu) + c) >> 8 & 1u; }
static inline uint32_t z80_carry_sub8(uint32_t a, uint32_t b, uint32_t c) { return ((a & 0xFFu) - (b & 0xFFu) - c) >> 8 & 1u; }
static inline uint32_t z80_carry_add16(uint32_t a, uint32_t b, uint32_t c) { return ((a & 0xFFFFu) + (b & 0xFFFFu) + c) >> 16 & 1u; }
static inline uint32_t z80_carry_sub16(uint32_t a, uint32_t b, uint32_t c) { return ((a & 0xFFFFu) - (b & 0xFFFFu) - c) >> 16 & 1u; }

static inline uint32_t z80_overflow_add8(uint32_t a, uint32_t b, uint32_t c)
{
	const uint32_t result = a + b + c;
	return ((a ^ result) & (b ^ result)) >> 7 & 1u;
}

static inline uint32_t z80_overflow_sub8(uint32_t a, uint32_t b, uint32_t c)
{
	const uint32_t result = a - b - c;
	return ((a ^ b) & (a ^ result)) >> 7 & 1u;
}

static inline uint32_t z80_overflow_add16(uint32_t a, uint32_t b, uint32_t c)
{
	const uint32_t result = a + b + c;
	return ((a ^ result) & (b ^ result)) >> 15 & 1u;
}

static inline uint32_t z80_overflow_sub16(uint32_t a, uint32_t b, uint32_t c)
{
	const uint32_t result = a - b - c;
	return ((a ^ b) & (a ^ result)) >> 15 & 1u;
}

#ifdef __cplusplus
}
#endif

#endif
