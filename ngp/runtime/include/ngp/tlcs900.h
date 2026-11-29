/**
 *    Name:        tlcs900.h
 *    Description: the TLCS-900/H's state and operations, for the program translated to C
 *    Version:     0.1.0
 *    Created:     28-11-2026
 *    Modified:    28-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The CPU is MAME 0.289's tlcs900_device's state (tlcs900.h, Wilbert Pol), its members by the same names
 *    without the m_, so that the operations (tlcs900.c, MAME's 900tbl.hxx in C, written by
 *    tlcs900/port_ops.py) are MAME's statement for statement, and its operands where MAME's decode leaves
 *    them: what tlcs900/translate.py writes for each instruction sets them from the instruction's bytes and
 *    calls the operation. The bus is the host's: a byte read and a byte write; the words and longs go on it a
 *    byte at a time, the lowest address first, as MAME's 8-bit space splits them.
 */

#ifndef NGP_TLCS900_H
#define NGP_TLCS900_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* MAME's PAIR (emucore.h), little-endian */
typedef union
{
	struct { uint8_t l, h, h2, h3; } b;
	struct { uint16_t l, h; } w;
	struct { int8_t l, h, h2, h3; } sb;
	struct { int16_t l, h; } sw;
	uint32_t d;
	int32_t sd;
} tl_pair;

typedef struct tlcs900_t tlcs900_t;

struct tlcs900_t
{
	tl_pair xwa[4], xbc[4], xde[4], xhl[4];
	tl_pair xix, xiy, xiz, xssp, xnsp;
	tl_pair pc, sr, f2;
	tl_pair dmas[4], dmad[4], dmac[4], dmam[4];
	bool prefetch_clear, irq_inhibit;
	int check_irqs;
	tl_pair dummy;                     /* for illegal register references */
	uint8_t op;
	tl_pair ea1, ea2, imm1, imm2;
	int cycles;
	uint8_t *p1_reg8, *p2_reg8;
	uint16_t *p1_reg16, *p2_reg16;
	uint32_t *p1_reg32, *p2_reg32;
	int halted;
	int regbank;

	/* the host's bus */
	void *host;
	uint8_t (*read8)(void *host, uint32_t address);
	void (*write8)(void *host, uint32_t address, uint8_t data);
};

static inline uint8_t tl_RDMEM(tlcs900_t *c, uint32_t address)
{
	return c->read8(c->host, address & 0xffffff);
}

static inline uint16_t tl_RDMEMW(tlcs900_t *c, uint32_t address)
{
	const uint8_t low = tl_RDMEM(c, address);
	return (uint16_t)(low | (tl_RDMEM(c, address + 1) << 8));
}

static inline uint32_t tl_RDMEML(tlcs900_t *c, uint32_t address)
{
	const uint16_t low = tl_RDMEMW(c, address);
	return low | ((uint32_t)tl_RDMEMW(c, address + 2) << 16);
}

static inline void tl_WRMEM(tlcs900_t *c, uint32_t address, uint8_t data)
{
	c->write8(c->host, address & 0xffffff, data);
}

static inline void tl_WRMEMW(tlcs900_t *c, uint32_t address, uint16_t data)
{
	tl_WRMEM(c, address, (uint8_t)data);
	tl_WRMEM(c, address + 1, (uint8_t)(data >> 8));
}

static inline void tl_WRMEML(tlcs900_t *c, uint32_t address, uint32_t data)
{
	tl_WRMEMW(c, address, (uint16_t)data);
	tl_WRMEMW(c, address + 2, (uint16_t)(data >> 16));
}

/* MAME's register accessors (900tbl.hxx's): the translated decode calls them */
uint8_t *tl_get_reg8_current(tlcs900_t *c, uint8_t reg);
uint16_t *tl_get_reg16_current(tlcs900_t *c, uint8_t reg);
uint32_t *tl_get_reg32_current(tlcs900_t *c, uint8_t reg);
tl_pair *tl_get_reg(tlcs900_t *c, uint8_t reg);
uint8_t *tl_get_reg8(tlcs900_t *c, uint8_t reg);
uint16_t *tl_get_reg16(tlcs900_t *c, uint8_t reg);
uint32_t *tl_get_reg32(tlcs900_t *c, uint8_t reg);

#include "ngp/tlcs900_ops.h"

#ifdef __cplusplus
}
#endif

#endif
