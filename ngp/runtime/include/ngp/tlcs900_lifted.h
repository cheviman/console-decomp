/**
 *    Name:        tlcs900_lifted.h
 *    Description: what the TLCS-900/H's lifted C calls (console-decomp's tlcs900/emit_c.py): the IR's shifts,
 *                 and the core's helpers the IR names (helper:NAME is tl_lifted_NAME), each MAME's exactly
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The IR masks a shift's count as x86 does (5 bits); the parity is tlcs900.c's tl_parity8, tl_parity16 and
 *    tl_parity32 as a value (1 when the number of bits set is even, the V flag the core sets); the carry and the
 *    overflow of a sum or a difference with a carry in are C and V as its additions and subtractions set them.
 */
#ifndef NGP_TLCS900_LIFTED_H
#define NGP_TLCS900_LIFTED_H

#include <stdint.h>

/* A call of something no header declares is an error in every file that includes this one, not a warning (C takes
   it as a function that returns an int, which the linker may never be asked for): the generated C calls nothing by
   accident. C++ has no such calls */
#ifndef __cplusplus
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(error : 4013)
#elif defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic error "-Wimplicit-function-declaration"
#endif
#endif

static inline uint32_t shl32(uint32_t value, int count)
{
	return value << (count & 31);
}

static inline uint32_t shr32(uint32_t value, int count)
{
	return value >> (count & 31);
}

static inline int32_t sar32(int32_t value, int count)
{
	count &= 31;
	return value < 0 ? ~(~value >> count) : value >> count;
}

static inline uint32_t tl_lifted_parity_even8(uint32_t value)
{
	value &= 0xFF;
	value ^= value >> 4;
	value ^= value >> 2;
	value ^= value >> 1;
	return (~value) & 1u;
}

static inline uint32_t tl_lifted_parity_even16(uint32_t value)
{
	value &= 0xFFFF;
	value ^= value >> 8;
	value ^= value >> 4;
	value ^= value >> 2;
	value ^= value >> 1;
	return (~value) & 1u;
}

static inline uint32_t tl_lifted_parity_even32(uint32_t value)
{
	return tl_lifted_parity_even16(value ^ (value >> 16));
}

/* C and V of a + b + c (ADD, ADC) and of a - b - c (SUB, SBC, CP, NEG), c 0 or 1 */
#define TL_CARRIES(bits, type, wide) \
static inline uint32_t tlcs900_carry_add##bits(uint32_t a, uint32_t b, uint32_t c) \
{ return (uint32_t)(((wide)(type)a + (type)b + (c & 1u)) >> bits) & 1u; } \
static inline uint32_t tlcs900_carry_sub##bits(uint32_t a, uint32_t b, uint32_t c) \
{ return (wide)(type)a < (wide)(type)b + (c & 1u); } \
static inline uint32_t tlcs900_overflow_add##bits(uint32_t a, uint32_t b, uint32_t c) \
{ const type result = (type)(a + b + (c & 1u)); return ((uint32_t)(type)((result ^ a) & (result ^ b)) >> (bits - 1)) & 1u; } \
static inline uint32_t tlcs900_overflow_sub##bits(uint32_t a, uint32_t b, uint32_t c) \
{ const type result = (type)(a - b - (c & 1u)); return ((uint32_t)(type)((result ^ a) & (a ^ b)) >> (bits - 1)) & 1u; }

TL_CARRIES(8, uint8_t, uint32_t)
TL_CARRIES(16, uint16_t, uint32_t)
TL_CARRIES(32, uint32_t, uint64_t)

/* The core's helpers the IR names as helper:NAME (value) and helper:NAME_carry and the like (the flag after it),
   run on a scratch CPU with the flags they read, the ones given: MAME's loops and corner cases exactly (tlcs900.c) */
#include "ngp/tlcs900.h"
#include "ngp/tlcs900_ops.h"

#ifdef __cplusplus
extern "C" {
#endif

/* (tlcs900.c's own: the shifts, rotates and divisions its operations call) */
uint8_t tl_rl8(tlcs900_t *c, uint8_t a, uint8_t s);
uint16_t tl_rl16(tlcs900_t *c, uint16_t a, uint8_t s);
uint32_t tl_rl32(tlcs900_t *c, uint32_t a, uint8_t s);
uint8_t tl_rlc8(tlcs900_t *c, uint8_t a, uint8_t s);
uint16_t tl_rlc16(tlcs900_t *c, uint16_t a, uint8_t s);
uint32_t tl_rlc32(tlcs900_t *c, uint32_t a, uint8_t s);
uint8_t tl_rr8(tlcs900_t *c, uint8_t a, uint8_t s);
uint16_t tl_rr16(tlcs900_t *c, uint16_t a, uint8_t s);
uint32_t tl_rr32(tlcs900_t *c, uint32_t a, uint8_t s);
uint8_t tl_rrc8(tlcs900_t *c, uint8_t a, uint8_t s);
uint16_t tl_rrc16(tlcs900_t *c, uint16_t a, uint8_t s);
uint32_t tl_rrc32(tlcs900_t *c, uint32_t a, uint8_t s);
uint8_t tl_sla8(tlcs900_t *c, uint8_t a, uint8_t s);
uint16_t tl_sla16(tlcs900_t *c, uint16_t a, uint8_t s);
uint32_t tl_sla32(tlcs900_t *c, uint32_t a, uint8_t s);
uint8_t tl_sra8(tlcs900_t *c, uint8_t a, uint8_t s);
uint16_t tl_sra16(tlcs900_t *c, uint16_t a, uint8_t s);
uint32_t tl_sra32(tlcs900_t *c, uint32_t a, uint8_t s);
uint8_t tl_srl8(tlcs900_t *c, uint8_t a, uint8_t s);
uint16_t tl_srl16(tlcs900_t *c, uint16_t a, uint8_t s);
uint32_t tl_srl32(tlcs900_t *c, uint32_t a, uint8_t s);
uint16_t tl_div8(tlcs900_t *c, uint16_t a, uint8_t b);
uint32_t tl_div16(tlcs900_t *c, uint32_t a, uint16_t b);
uint16_t tl_divs8(tlcs900_t *c, int16_t a, int8_t b);
uint32_t tl_divs16(tlcs900_t *c, int32_t a, int16_t b);

#ifdef __cplusplus
}
#endif

#define TL_LIFTED_SCRATCH(f) tlcs900_t scratch; scratch.sr.b.l = (uint8_t)(f); scratch.cycles = 0

/* The shifts and rotations by a count in a register (the low 4 bits, 0 being 16: at least one, so nothing but the
   carry of RL and RR comes in): the result, and the last bit out, which is C after it (S, Z and V are the
   result's; a constant count is a C shift: tlcs900/lift.py) */
#define TL_LIFTED_SHIFT(name, type) \
static inline uint32_t tl_lifted_##name(uint32_t a, uint32_t s) \
{ TL_LIFTED_SCRATCH(0); return tl_##name(&scratch, (type)a, (uint8_t)s); } \
static inline uint32_t tl_lifted_##name##_carry(uint32_t a, uint32_t s) \
{ TL_LIFTED_SCRATCH(0); tl_##name(&scratch, (type)a, (uint8_t)s); return scratch.sr.b.l & 1u; }

#define TL_LIFTED_ROTATE(name, type) \
static inline uint32_t tl_lifted_##name(uint32_t a, uint32_t s, uint32_t carry) \
{ TL_LIFTED_SCRATCH(carry & 1u); return tl_##name(&scratch, (type)a, (uint8_t)s); } \
static inline uint32_t tl_lifted_##name##_carry(uint32_t a, uint32_t s, uint32_t carry) \
{ TL_LIFTED_SCRATCH(carry & 1u); tl_##name(&scratch, (type)a, (uint8_t)s); return scratch.sr.b.l & 1u; }

TL_LIFTED_SHIFT(rlc8, uint8_t)
TL_LIFTED_SHIFT(rlc16, uint16_t)
TL_LIFTED_SHIFT(rlc32, uint32_t)
TL_LIFTED_SHIFT(rrc8, uint8_t)
TL_LIFTED_SHIFT(rrc16, uint16_t)
TL_LIFTED_SHIFT(rrc32, uint32_t)
TL_LIFTED_SHIFT(sla8, uint8_t)
TL_LIFTED_SHIFT(sla16, uint16_t)
TL_LIFTED_SHIFT(sla32, uint32_t)
TL_LIFTED_SHIFT(sra8, uint8_t)
TL_LIFTED_SHIFT(sra16, uint16_t)
TL_LIFTED_SHIFT(sra32, uint32_t)
TL_LIFTED_SHIFT(srl8, uint8_t)
TL_LIFTED_SHIFT(srl16, uint16_t)
TL_LIFTED_SHIFT(srl32, uint32_t)
TL_LIFTED_ROTATE(rl8, uint8_t)
TL_LIFTED_ROTATE(rl16, uint16_t)
TL_LIFTED_ROTATE(rl32, uint32_t)
TL_LIFTED_ROTATE(rr8, uint8_t)
TL_LIFTED_ROTATE(rr16, uint16_t)
TL_LIFTED_ROTATE(rr32, uint32_t)

/* DIV RR,src: tl_div8 (a word by a byte), tl_div16 (a long by a word), DIVS the same signed: the quotient in the
   low half and the remainder in the high one, and V, the only flag it changes */
#define TL_LIFTED_DIVIDE(name, wide, narrow) \
static inline uint32_t tl_lifted_##name(uint32_t a, uint32_t b) \
{ TL_LIFTED_SCRATCH(0); return tl_##name(&scratch, (wide)a, (narrow)b); } \
static inline uint32_t tl_lifted_##name##_overflow(uint32_t a, uint32_t b) \
{ TL_LIFTED_SCRATCH(0); tl_##name(&scratch, (wide)a, (narrow)b); return (scratch.sr.b.l >> 2) & 1u; }

TL_LIFTED_DIVIDE(div8, uint16_t, uint8_t)
TL_LIFTED_DIVIDE(div16, uint32_t, uint16_t)
TL_LIFTED_DIVIDE(divs8, int16_t, int8_t)
TL_LIFTED_DIVIDE(divs16, int32_t, int16_t)

/* DAA r: tl_op_DAABR on the register, from C, H and N: the result, and C and H after it */
#define TL_LIFTED_DAA \
	uint8_t value = (uint8_t)a; \
	TL_LIFTED_SCRATCH((carry & 1u) | (half_carry & 1u) << 4 | (subtract & 1u) << 1); \
	scratch.p1_reg8 = &value; \
	tl_op_DAABR(&scratch)

static inline uint32_t tl_lifted_daa(uint32_t a, uint32_t carry, uint32_t half_carry, uint32_t subtract)
{
	TL_LIFTED_DAA;
	return value;
}

static inline uint32_t tl_lifted_daa_carry(uint32_t a, uint32_t carry, uint32_t half_carry, uint32_t subtract)
{
	TL_LIFTED_DAA;
	return scratch.sr.b.l & 1u;
}

static inline uint32_t tl_lifted_daa_half_carry(uint32_t a, uint32_t carry, uint32_t half_carry, uint32_t subtract)
{
	TL_LIFTED_DAA;
	return (scratch.sr.b.l >> 4) & 1u;
}

/* The effects: EI (the IFF, and the interrupts checked after the next instruction), LDF (the register bank),
   HALT, NORMAL (the system mode off), as the core's operations do them */
static inline void tl_lifted_ei(tlcs900_t *c, uint32_t level)
{
	c->sr.b.h = (uint8_t)((c->sr.b.h & 0x8f) | ((level & 0x07) << 4));
	c->check_irqs = 1;
	c->irq_inhibit = true;
}

static inline void tl_lifted_ldf(tlcs900_t *c, uint32_t bank)
{
	c->sr.b.h = (uint8_t)((c->sr.b.h & 0xf8) | (bank & 0x07));
	c->regbank = (int)(bank & 0x03);
}

static inline void tl_lifted_halt(tlcs900_t *c)
{
	c->halted = 1;
}

static inline void tl_lifted_normal(tlcs900_t *c)
{
	c->sr.b.h &= 0x7f;
}

/* POP SR has written the SR: the register bank is its RFP's, and the interrupts are checked again (tl_op_POPWSR) */
static inline void tl_lifted_sr_written(tlcs900_t *c)
{
	c->regbank = c->sr.b.h & 0x03;
	c->check_irqs = 1;
}

#endif
