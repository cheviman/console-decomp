/**
 *    Name:        tlcs900.c
 *    Description: the TLCS-900/H's operations in C, for the translated program (ngp/tlcs900.h)
 *    Author:      Sebastian Toyos (the port); Wilbert Pol (MAME's 900tbl.hxx)
 *
 *    license:BSD-3-Clause
 *    copyright-holders:Wilbert Pol
 *    Written by console-decomp's tlcs900/port_ops.py from MAME 0.289's tlcs900/900tbl.hxx: every function
 *    before its decode, statement for statement, on the host's tlcs900_t. Do not edit: change port_ops.py.
 */

#include <stdlib.h>
#include "ngp/tlcs900.h"

#define FLAG_CF 0x01
#define FLAG_NF 0x02
#define FLAG_VF 0x04
#define FLAG_HF 0x10
#define FLAG_ZF 0x40
#define FLAG_SF 0x80

#define tl_logerror(c, ...) ((void)(c))
#define tl_tlcs900_shift_cycles(c, n) ((n) / 4)
/* op_LDX reads its own bytes: the translator writes it, and never calls tl_op_LDX */
#define tl_RDOP(c) (abort(), 0)

int tl_condition_true(tlcs900_t *c, uint8_t cond);
uint8_t* tl_get_reg8_current(tlcs900_t *c, uint8_t reg);
uint16_t* tl_get_reg16_current(tlcs900_t *c, uint8_t reg);
uint32_t* tl_get_reg32_current(tlcs900_t *c, uint8_t reg);
tl_pair* tl_get_reg(tlcs900_t *c, uint8_t reg);
uint8_t* tl_get_reg8(tlcs900_t *c, uint8_t reg);
uint16_t* tl_get_reg16(tlcs900_t *c, uint8_t reg);
uint32_t* tl_get_reg32(tlcs900_t *c, uint8_t reg);
void tl_parity8(tlcs900_t *c, uint8_t a);
void tl_parity16(tlcs900_t *c, uint16_t a);
void tl_parity32(tlcs900_t *c, uint32_t a);
uint8_t tl_adc8(tlcs900_t *c, uint8_t a, uint8_t b);
uint16_t tl_adc16(tlcs900_t *c, uint16_t a, uint16_t b);
uint32_t tl_adc32(tlcs900_t *c, uint32_t a, uint32_t b);
uint8_t tl_add8(tlcs900_t *c, uint8_t a, uint8_t b);
uint16_t tl_add16(tlcs900_t *c, uint16_t a, uint16_t b);
uint32_t tl_add32(tlcs900_t *c, uint32_t a, uint32_t b);
uint8_t tl_sbc8(tlcs900_t *c, uint8_t a, uint8_t b);
uint16_t tl_sbc16(tlcs900_t *c, uint16_t a, uint16_t b);
uint32_t tl_sbc32(tlcs900_t *c, uint32_t a, uint32_t b);
uint8_t tl_sub8(tlcs900_t *c, uint8_t a, uint8_t b);
uint16_t tl_sub16(tlcs900_t *c, uint16_t a, uint16_t b);
uint32_t tl_sub32(tlcs900_t *c, uint32_t a, uint32_t b);
uint8_t tl_and8(tlcs900_t *c, uint8_t a, uint8_t b);
uint16_t tl_and16(tlcs900_t *c, uint16_t a, uint16_t b);
uint32_t tl_and32(tlcs900_t *c, uint32_t a, uint32_t b);
uint8_t tl_or8(tlcs900_t *c, uint8_t a, uint8_t b);
uint16_t tl_or16(tlcs900_t *c, uint16_t a, uint16_t b);
uint32_t tl_or32(tlcs900_t *c, uint32_t a, uint32_t b);
uint8_t tl_xor8(tlcs900_t *c, uint8_t a, uint8_t b);
uint16_t tl_xor16(tlcs900_t *c, uint16_t a, uint16_t b);
uint32_t tl_xor32(tlcs900_t *c, uint32_t a, uint32_t b);
void tl_ldcf8(tlcs900_t *c, uint8_t a, uint8_t b);
void tl_ldcf16(tlcs900_t *c, uint8_t a, uint16_t b);
void tl_andcf8(tlcs900_t *c, uint8_t a, uint8_t b);
void tl_andcf16(tlcs900_t *c, uint8_t a, uint16_t b);
void tl_orcf8(tlcs900_t *c, uint8_t a, uint8_t b);
void tl_orcf16(tlcs900_t *c, uint8_t a, uint16_t b);
void tl_xorcf8(tlcs900_t *c, uint8_t a, uint8_t b);
void tl_xorcf16(tlcs900_t *c, uint8_t a, uint16_t b);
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

int tl_condition_true(tlcs900_t *c, uint8_t cond)
{
	switch ( cond & 0x0f )
	{
	/* F */
	case 0x00:
		return 0;

	/* LT */
	case 0x01:
		return ( ( ( c->sr.b.l & ( FLAG_SF | FLAG_VF ) ) == FLAG_SF ) ||
			( ( c->sr.b.l & ( FLAG_SF | FLAG_VF ) ) == FLAG_VF ) );

	/* LE */
	case 0x02:
		return ( ( ( c->sr.b.l & ( FLAG_SF | FLAG_VF ) ) == FLAG_SF ) ||
			( ( c->sr.b.l & ( FLAG_SF | FLAG_VF ) ) == FLAG_VF ) ||
			( c->sr.b.l & FLAG_ZF ) );

	/* ULE */
	case 0x03:
		return ( c->sr.b.l & ( FLAG_ZF | FLAG_CF ) );

	/* OV */
	case 0x04:
		return ( c->sr.b.l & FLAG_VF );

	/* MI */
	case 0x05:
		return ( c->sr.b.l & FLAG_SF );

	/* Z */
	case 0x06:
		return ( c->sr.b.l & FLAG_ZF );

	/* C */
	case 0x07:
		return ( c->sr.b.l & FLAG_CF );

	/* T */
	case 0x08:
		return 1;

	/* GE */
	case 0x09:
		return ! ( ( ( c->sr.b.l & ( FLAG_SF | FLAG_VF ) ) == FLAG_SF ) ||
			( ( c->sr.b.l & ( FLAG_SF | FLAG_VF ) ) == FLAG_VF ) );

	/* GT */
	case 0x0A:
		return ! ( ( ( c->sr.b.l & ( FLAG_SF | FLAG_VF ) ) == FLAG_SF ) ||
			( ( c->sr.b.l & ( FLAG_SF | FLAG_VF ) ) == FLAG_VF ) ||
			( c->sr.b.l & FLAG_ZF ) );

	/* UGT */
	case 0x0B:
		return ! ( c->sr.b.l & ( FLAG_ZF | FLAG_CF ) );

	/* NOV */
	case 0x0C:
		return ! ( c->sr.b.l & FLAG_VF );

	/* PL */
	case 0x0D:
		return ! ( c->sr.b.l & FLAG_SF );

	/* NZ */
	case 0x0E:
		return ! ( c->sr.b.l & FLAG_ZF );

	/* NC */
	case 0x0F:
		return ! ( c->sr.b.l & FLAG_CF );
	}
	return 0;
}


uint8_t* tl_get_reg8_current(tlcs900_t *c, uint8_t reg)
{
	switch( reg & 7 )
	{
	/* W */
	case 0:
		return &c->xwa[c->regbank].b.h;

	/* A */
	case 1:
		return &c->xwa[c->regbank].b.l;

	/* B */
	case 2:
		return &c->xbc[c->regbank].b.h;

	/* C */
	case 3:
		return &c->xbc[c->regbank].b.l;

	/* D */
	case 4:
		return &c->xde[c->regbank].b.h;

	/* E */
	case 5:
		return &c->xde[c->regbank].b.l;

	/* H */
	case 6:
		return &c->xhl[c->regbank].b.h;

	/* L */
	case 7:
		return &c->xhl[c->regbank].b.l;
	}
	/* keep compiler happy */
	return &c->dummy.b.l;
}


uint16_t* tl_get_reg16_current(tlcs900_t *c, uint8_t reg)
{
	switch( reg & 7 )
	{
	/* WA */
	case 0:
		return &c->xwa[c->regbank].w.l;

	/* BC */
	case 1:
		return &c->xbc[c->regbank].w.l;

	/* DE */
	case 2:
		return &c->xde[c->regbank].w.l;

	/* HL */
	case 3:
		return &c->xhl[c->regbank].w.l;

	/* IX */
	case 4:
		return &c->xix.w.l;

	/* IY */
	case 5:
		return &c->xiy.w.l;

	/* IZ */
	case 6:
		return &c->xiz.w.l;

	/* SP */
	/* TODO: Use correct user/system SP */
	case 7:
		return &c->xssp.w.l;
	}
	/* keep compiler happy */
	return &c->dummy.w.l;
}


uint32_t* tl_get_reg32_current(tlcs900_t *c, uint8_t reg)
{
	switch( reg & 7 )
	{
	/* XWA */
	case 0:
		return &c->xwa[c->regbank].d;

	/* XBC */
	case 1:
		return &c->xbc[c->regbank].d;

	/* XDE */
	case 2:
		return &c->xde[c->regbank].d;

	/* XHL */
	case 3:
		return &c->xhl[c->regbank].d;

	/* XIX */
	case 4:
		return &c->xix.d;

	/* XIY */
	case 5:
		return &c->xiy.d;

	/* XIZ */
	case 6:
		return &c->xiz.d;

	/* XSP */
	case 7:
		/* TODO: Add selector for user/system stack pointer */
		return &c->xssp.d;
	}
	/* keep compiler happy */
	return &c->dummy.d;
}


tl_pair* tl_get_reg(tlcs900_t *c, uint8_t reg)
{
	uint8_t   regbank;

	switch( reg & 0xf0 )
	{
	case 0x00: case 0x10: case 0x20: case 0x30: /* explicit register bank */
	case 0xd0:                                  /* "previous" register bank */
	case 0xe0:                                  /* current register bank */
		regbank = ( reg & 0xf0 ) >> 4;
		if ( regbank == 0x0d )
			regbank = ( c->regbank - 1 ) & 0x03;

		if ( regbank == 0x0e )
			regbank = c->regbank;

		switch ( reg & 0x0c )
		{
		case 0x00:  return &c->xwa[regbank];
		case 0x04:  return &c->xbc[regbank];
		case 0x08:  return &c->xde[regbank];
		case 0x0c:  return &c->xhl[regbank];
		}
		break;
	case 0xf0:  /* index registers and sp */
		switch ( reg & 0x0c )
		{
		case 0x00:  return &c->xix;
		case 0x04:  return &c->xiy;
		case 0x08:  return &c->xiz;
		/* TODO: Use correct SP */
		case 0x0c:  return &c->xssp;
		}
		break;
	}

	/* illegal/unknown register reference */
	tl_logerror(c, "Access to unknown tlcs-900 cpu register %02x\n", reg );
	return &c->dummy;
}


uint8_t* tl_get_reg8(tlcs900_t *c, uint8_t reg)
{
	tl_pair    *r = tl_get_reg(c, reg );

	switch ( reg & 0x03 )
	{
	case 0x00:      return &r->b.l;
	case 0x01:      return &r->b.h;
	case 0x02:      return &r->b.h2;
	case 0x03:      return &r->b.h3;
	}

	return &r->b.l;
}


uint16_t* tl_get_reg16(tlcs900_t *c, uint8_t reg)
{
	tl_pair    *r = tl_get_reg(c, reg );

	return ( reg & 0x02 ) ? &r->w.h : &r->w.l;
}


uint32_t* tl_get_reg32(tlcs900_t *c, uint8_t reg)
{
	tl_pair    *r = tl_get_reg(c, reg );

	return &r->d;
}



void tl_parity8(tlcs900_t *c, uint8_t a)
{
	int i, j;

	j = 0;
	for ( i = 0; i < 8; i++ )
	{
		if ( a & 1 ) j++;
		a >>= 1;
	}
	c->sr.b.l |= ( ( j & 1 ) ? 0 : FLAG_VF );
}


void tl_parity16(tlcs900_t *c, uint16_t a)
{
	int i, j;

	j = 0;
	for ( i = 0; i < 16; i++ )
	{
		if ( a & 1 ) j++;
		a >>= 1;
	}
	c->sr.b.l |= ( ( j & 1 ) ? 0 : FLAG_VF );
}


void tl_parity32(tlcs900_t *c, uint32_t a)
{
	int i, j;

	j = 0;
	for ( i = 0; i < 32; i++ )
	{
		if ( a & 1 ) j++;
		a >>= 1;
	}
	c->sr.b.l |= ( ( j & 1 ) ? 0 : FLAG_VF );
}


uint8_t tl_adc8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	uint8_t cy = c->sr.b.l & FLAG_CF;
	uint8_t result = a + b + cy;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( result & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( a ^ b ) ^ result ) & FLAG_HF ) |
		( ( ( result ^ a ) & ( result ^ b ) & 0x80 ) ? FLAG_VF : 0 ) |
		( ( ( result < a ) || ( ( result == a ) && cy ) ) ? FLAG_CF : 0 );

	return result;
}


uint16_t tl_adc16(tlcs900_t *c, uint16_t a, uint16_t b)
{
	uint8_t cy = c->sr.b.l & FLAG_CF;
	uint16_t result = a + b + cy;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 8 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( a ^ b ) ^ result ) & FLAG_HF ) |
		( ( ( result ^ a ) & ( result ^ b ) & 0x8000 ) ? FLAG_VF : 0 ) |
		( ( ( result < a ) || ( ( result == a ) && cy ) ) ? FLAG_CF : 0 );

	return result;
}


uint32_t tl_adc32(tlcs900_t *c, uint32_t a, uint32_t b)
{
	uint8_t cy = c->sr.b.l & FLAG_CF;
	uint32_t result = a + b + cy;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 24 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( result ^ a ) & ( result ^ b ) & 0x80000000 ) ? FLAG_VF : 0 ) |
		( ( ( result < a ) || ( ( result == a ) && cy ) ) ? FLAG_CF : 0 );

	return result;
}


uint8_t tl_add8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	uint8_t result = a + b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( result & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( a ^ b ) ^ result ) & FLAG_HF ) |
		( ( ( result ^ a ) & ( result ^ b ) & 0x80 ) ? FLAG_VF : 0 ) |
		( ( result < a ) ? FLAG_CF : 0 );

	return result;
}


uint16_t tl_add16(tlcs900_t *c, uint16_t a, uint16_t b)
{
	uint16_t result = a + b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 8 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( a ^ b ) ^ result ) & FLAG_HF ) |
		( ( ( result ^ a ) & ( result ^ b ) & 0x8000 ) ? FLAG_VF : 0 ) |
		( ( result < a ) ? FLAG_CF : 0 );

	return result;
}


uint32_t tl_add32(tlcs900_t *c, uint32_t a, uint32_t b)
{
	uint32_t result = a + b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 24 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( result ^ a ) & ( result ^ b ) & 0x80000000 ) ? FLAG_VF : 0 ) |
		( ( result < a ) ? FLAG_CF : 0 );

	return result;
}


uint8_t tl_sbc8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	uint8_t cy = c->sr.b.l & FLAG_CF;
	uint8_t result = a - b - cy;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_CF);
	c->sr.b.l |= ( result & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( a ^ b ) ^ result ) & FLAG_HF ) |
		( ( ( result ^ a ) & ( a ^ b ) & 0x80 ) ? FLAG_VF : 0 ) |
		( ( ( result > a ) || ( cy && b == 0xFF ) ) ? FLAG_CF : 0 ) | FLAG_NF;

	return result;
}


uint16_t tl_sbc16(tlcs900_t *c, uint16_t a, uint16_t b)
{
	uint8_t cy = c->sr.b.l & FLAG_CF;
	uint16_t result = a - b - cy;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 8 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( a ^ b ) ^ result ) & FLAG_HF ) |
		( ( ( result ^ a ) & ( a ^ b ) & 0x8000 ) ? FLAG_VF : 0 ) |
		( ( ( result > a ) || ( cy && b == 0xFFFF ) ) ? FLAG_CF : 0 ) | FLAG_NF;

	return result;
}


uint32_t tl_sbc32(tlcs900_t *c, uint32_t a, uint32_t b)
{
	uint8_t cy = c->sr.b.l & FLAG_CF;
	uint32_t result = a - b - cy;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 24 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( result ^ a ) & ( a ^ b ) & 0x80000000 ) ? FLAG_VF : 0 ) |
		( ( ( result > a ) || ( cy && b == 0xFFFFFFFF ) ) ? FLAG_CF : 0 ) | FLAG_NF;

	return result;
}


uint8_t tl_sub8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	uint8_t result = a - b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_CF);
	c->sr.b.l |= ( result & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( a ^ b ) ^ result ) & FLAG_HF ) |
		( ( ( result ^ a ) & ( a ^ b ) & 0x80 ) ? FLAG_VF : 0 ) |
		( ( result > a ) ? FLAG_CF : 0 ) | FLAG_NF;

	return result;
}


uint16_t tl_sub16(tlcs900_t *c, uint16_t a, uint16_t b)
{
	uint16_t result = a - b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 8 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( a ^ b ) ^ result ) & FLAG_HF ) |
		( ( ( result ^ a ) & ( a ^ b ) & 0x8000 ) ? FLAG_VF : 0 ) |
		( ( result > a ) ? FLAG_CF : 0 ) | FLAG_NF;

	return result;
}


uint32_t tl_sub32(tlcs900_t *c, uint32_t a, uint32_t b)
{
	uint32_t result = a - b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 24 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) |
		( ( ( result ^ a ) & ( a ^ b ) & 0x80000000 ) ? FLAG_VF : 0 ) |
		( ( result > a ) ? FLAG_CF : 0 ) | FLAG_NF;

	return result;
}


uint8_t tl_and8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	uint8_t result = a & b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( result & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) | FLAG_HF;

	tl_parity8(c, result );

	return result;
}


uint16_t tl_and16(tlcs900_t *c, uint16_t a, uint16_t b)
{
	uint16_t result = a & b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 8 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) | FLAG_HF;

	tl_parity16(c, result );

	return result;
}


uint32_t tl_and32(tlcs900_t *c, uint32_t a, uint32_t b)
{
	uint32_t result = a & b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 24 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF ) | FLAG_HF;

	return result;
}


uint8_t tl_or8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	uint8_t result = a | b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( result & FLAG_SF ) | ( result ? 0 : FLAG_ZF );

	tl_parity8(c, result );

	return result;
}


uint16_t tl_or16(tlcs900_t *c, uint16_t a, uint16_t b)
{
	uint16_t result = a | b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 8 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF );

	tl_parity16(c, result );

	return result;
}


uint32_t tl_or32(tlcs900_t *c, uint32_t a, uint32_t b)
{
	uint32_t result = a | b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 24 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF );

	return result;
}


uint8_t tl_xor8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	uint8_t result = a ^ b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( result & FLAG_SF ) | ( result ? 0 : FLAG_ZF );

	tl_parity8(c, result );

	return result;
}


uint16_t tl_xor16(tlcs900_t *c, uint16_t a, uint16_t b)
{
	uint16_t result = a ^ b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 8 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF );

	tl_parity16(c, result );

	return result;
}


uint32_t tl_xor32(tlcs900_t *c, uint32_t a, uint32_t b)
{
	uint32_t result = a ^ b;

	c->sr.b.l &= ~(FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF);
	c->sr.b.l |= ( ( result >> 24 ) & FLAG_SF ) | ( result ? 0 : FLAG_ZF );

	return result;
}


void tl_ldcf8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	if ( b & ( 1 << ( a & 0x07 ) ) )
		c->sr.b.l |= FLAG_CF;
	else
		c->sr.b.l &= ~ FLAG_CF;
}


void tl_ldcf16(tlcs900_t *c, uint8_t a, uint16_t b)
{
	if ( b & ( 1 << ( a & 0x0f ) ) )
		c->sr.b.l |= FLAG_CF;
	else
		c->sr.b.l &= ~ FLAG_CF;
}


void tl_andcf8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	if ( ( b & ( 1 << ( a & 0x07 ) ) ) && ( c->sr.b.l & FLAG_CF ) )
		c->sr.b.l |= FLAG_CF;
	else
		c->sr.b.l &= ~ FLAG_CF;
}


void tl_andcf16(tlcs900_t *c, uint8_t a, uint16_t b)
{
	if ( ( b & ( 1 << ( a & 0x0f ) ) ) && ( c->sr.b.l & FLAG_CF ) )
		c->sr.b.l |= FLAG_CF;
	else
		c->sr.b.l &= ~ FLAG_CF;
}


void tl_orcf8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	if ( b & ( 1 << ( a & 0x07 ) ) )
		c->sr.b.l |= FLAG_CF;
}


void tl_orcf16(tlcs900_t *c, uint8_t a, uint16_t b)
{
	if ( b & ( 1 << ( a & 0x0f ) ) )
		c->sr.b.l |= FLAG_CF;
}


void tl_xorcf8(tlcs900_t *c, uint8_t a, uint8_t b)
{
	if ( b & ( 1 << ( a & 0x07 ) ) )
		c->sr.b.l ^= FLAG_CF;
}


void tl_xorcf16(tlcs900_t *c, uint8_t a, uint16_t b)
{
	if ( b & ( 1 << ( a & 0x0f ) ) )
		c->sr.b.l ^= FLAG_CF;
}


uint8_t tl_rl8(tlcs900_t *c, uint8_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		if ( a & 0x80 )
		{
			a = ( a << 1 ) | ( c->sr.b.l & FLAG_CF );
			c->sr.b.l |= FLAG_CF;
		}
		else
		{
			a = ( a << 1 ) | ( c->sr.b.l & FLAG_CF );
			c->sr.b.l &= ~ FLAG_CF;
		}
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( a & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity8(c, a );

	return a;
}


uint16_t tl_rl16(tlcs900_t *c, uint16_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		if ( a & 0x8000 )
		{
			a = ( a << 1 ) | ( c->sr.b.l & FLAG_CF );
			c->sr.b.l |= FLAG_CF;
		}
		else
		{
			a = ( a << 1 ) | ( c->sr.b.l & FLAG_CF );
			c->sr.b.l &= ~ FLAG_CF;
		}
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( ( a >> 8 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity16(c, a );

	return a;
}


uint32_t tl_rl32(tlcs900_t *c, uint32_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		if ( a & 0x80000000 )
		{
			a = ( a << 1 ) | ( c->sr.b.l & FLAG_CF );
			c->sr.b.l |= FLAG_CF;
		}
		else
		{
			a = ( a << 1 ) | ( c->sr.b.l & FLAG_CF );
			c->sr.b.l &= ~ FLAG_CF;
		}
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( ( a >> 24 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity32(c, a );

	return a;
}

uint8_t tl_rlc8(tlcs900_t *c, uint8_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		a = ( a << 1 ) | ( ( a & 0x80 ) ? 1 : 0 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF );
	c->sr.b.l |= ( a & FLAG_SF ) | ( a ? 0 : FLAG_ZF ) | ( a & FLAG_CF );
	tl_parity8(c, a );

	return a;
}


uint16_t tl_rlc16(tlcs900_t *c, uint16_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		a = ( a << 1 ) | ( ( a & 0x8000 ) ? 1 : 0 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF );
	c->sr.b.l |= ( ( a >> 8 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF ) | ( a & FLAG_CF );
	tl_parity16(c, a );

	return a;
}


uint32_t tl_rlc32(tlcs900_t *c, uint32_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		a = ( a << 1 ) | ( ( a & 0x80000000 ) ? 1 : 0 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF );
	c->sr.b.l |= ( ( a >> 24 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF ) | ( a & FLAG_CF );
	tl_parity32(c, a );

	return a;
}


uint8_t tl_rr8(tlcs900_t *c, uint8_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		if ( c->sr.b.l & FLAG_CF )
		{
			c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
			a = ( a >> 1 ) | 0x80;
		}
		else
		{
			c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
			a = ( a >> 1 );
		}
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( a & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity8(c, a );

	return a;
}


uint16_t tl_rr16(tlcs900_t *c, uint16_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		if ( c->sr.b.l & FLAG_CF )
		{
			c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
			a = ( a >> 1 ) | 0x8000;
		}
		else
		{
			c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
			a = ( a >> 1 );
		}
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( ( a >> 8 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity16(c, a );

	return a;
}


uint32_t tl_rr32(tlcs900_t *c, uint32_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		if ( c->sr.b.l & FLAG_CF )
		{
			c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
			a = ( a >> 1 ) | 0x80000000;
		}
		else
		{
			c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
			a = ( a >> 1 );
		}
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( ( a >> 24 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity32(c, a );

	return a;
}


uint8_t tl_rrc8(tlcs900_t *c, uint8_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		a = ( a >> 1 ) | ( ( a & 0x01 ) ? 0x80 : 0 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF );
	c->sr.b.l |= ( ( a & FLAG_SF ) ? FLAG_CF | FLAG_SF : 0 ) | ( a ? 0 : FLAG_ZF );
	tl_parity8(c, a );

	return a;
}


uint16_t tl_rrc16(tlcs900_t *c, uint16_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		a = ( a >> 1 ) | ( ( a & 0x0001 ) ? 0x8000 : 0 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF );
	c->sr.b.l |= ( ( ( a >> 8 ) & FLAG_SF ) ? FLAG_CF | FLAG_SF : 0 ) | ( a ? 0 : FLAG_ZF );
	tl_parity16(c, a );

	return a;
}


uint32_t tl_rrc32(tlcs900_t *c, uint32_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		a = ( a >> 1 ) | ( ( a & 0x00000001 ) ? 0x80000000 : 0 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF );
	c->sr.b.l |= ( ( ( a >> 24 ) & FLAG_SF ) ? FLAG_CF | FLAG_SF : 0 ) | ( a ? 0 : FLAG_ZF );
	tl_parity32(c, a );

	return a;
}


uint8_t tl_sla8(tlcs900_t *c, uint8_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( ( a & 0x80 ) ? FLAG_CF : 0 );
		a = ( a << 1 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( a & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity8(c, a );

	return a;
}


uint16_t tl_sla16(tlcs900_t *c, uint16_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( ( a & 0x8000 ) ? FLAG_CF : 0 );
		a = ( a << 1 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( ( a >> 8 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity16(c, a );

	return a;
}


uint32_t tl_sla32(tlcs900_t *c, uint32_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( ( a & 0x80000000 ) ? FLAG_CF : 0 );
		a = ( a << 1 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( ( a >> 24 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity32(c, a );

	return a;
}


uint8_t tl_sra8(tlcs900_t *c, uint8_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
		a = ( a & 0x80 ) | ( a >> 1 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( a & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity8(c, a );

	return a;
}


uint16_t tl_sra16(tlcs900_t *c, uint16_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
		a = ( a & 0x8000 ) | ( a >> 1 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( ( a >> 8 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity16(c, a );

	return a;
}


uint32_t tl_sra32(tlcs900_t *c, uint32_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
		a = ( a & 0x80000000 ) | ( a >> 1 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( ( a >> 24 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity32(c, a );

	return a;
}


uint8_t tl_srl8(tlcs900_t *c, uint8_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
		a = ( a >> 1 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( a & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity8(c, a );

	return a;
}


uint16_t tl_srl16(tlcs900_t *c, uint16_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
		a = ( a >> 1 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( ( a >> 8 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity16(c, a );

	return a;
}


uint32_t tl_srl32(tlcs900_t *c, uint32_t a, uint8_t s)
{
	uint8_t count = ( s & 0x0f ) ? ( s & 0x0f ) : 16;

	for (uint8_t n = count; n > 0; n--)
	{
		c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | ( a & FLAG_CF );
		a = ( a >> 1 );
	}
	c->cycles += tl_tlcs900_shift_cycles(c, count);

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF );
	c->sr.b.l |= ( ( a >> 24 ) & FLAG_SF ) | ( a ? 0 : FLAG_ZF );
	tl_parity32(c, a );

	return a;
}


uint16_t tl_div8(tlcs900_t *c, uint16_t a, uint8_t b)
{
	ldiv_t  result;

	if ( !b )
	{
		c->sr.b.l |= FLAG_VF;
		return ( a << 8 ) | ( ( a >> 8 ) ^ 0xff );
	}

	if ( a >= ( 0x0200 * b ) ) {
		uint16_t diff = a - ( 0x0200 * b );
		uint16_t range = 0x100 - b;

		result = ldiv( diff, range );
		result.quot = 0x1ff - result.quot;
		result.rem = result.rem + b;
	}
	else
	{
		result = ldiv( a, b );
	}

	if ( result.quot > 0xff )
		c->sr.b.l |= FLAG_VF;
	else
		c->sr.b.l &= ~ FLAG_VF;

	return ( result.quot & 0xff ) | ( ( result.rem & 0xff ) << 8 );
}


uint32_t tl_div16(tlcs900_t *c, uint32_t a, uint16_t b)
{
	ldiv_t  result;

	if ( !b )
	{
		c->sr.b.l |= FLAG_VF;
		return ( a << 16 ) | ( ( a >> 16 ) ^ 0xffff );
	}

//  if ( a >= ( 0x02000000 * b ) ) {
//      uint32_t diff = a - ( 0x02000000 * b );
//      uint32_t range = 0x1000000 - b;
//
//      result = ldiv( diff, range );
//      result.quot = 0x1ffffff - result.quot;
//      result.rem = result.rem + b;
//  }
//  else
//  {
		result = ldiv( a, b );
//  }

	if ( result.quot > 0xffff )
		c->sr.b.l |= FLAG_VF;
	else
		c->sr.b.l &= ~ FLAG_VF;

	return ( result.quot & 0xffff ) | ( ( result.rem & 0xffff ) << 16 );
}


uint16_t tl_divs8(tlcs900_t *c, int16_t a, int8_t b)
{
	ldiv_t  result;

	if ( !b )
	{
		c->sr.b.l |= FLAG_VF;
		return ( a << 8 ) | ( ( a >> 8 ) ^ 0xff );
	}

	result = ldiv( a, b );

	if ( result.quot > 0xff )
		c->sr.b.l |= FLAG_VF;
	else
		c->sr.b.l &= ~ FLAG_VF;

	return ( result.quot & 0xff ) | ( ( result.rem & 0xff ) << 8 );
}


uint32_t tl_divs16(tlcs900_t *c, int32_t a, int16_t b)
{
	ldiv_t  result;

	if ( !b )
	{
		c->sr.b.l |= FLAG_VF;
		return ( a << 16 ) | ( ( a >> 16 ) ^ 0xffff );
	}

	result = ldiv( a, b );

	if ( result.quot > 0xffff )
		c->sr.b.l |= FLAG_VF;
	else
		c->sr.b.l &= ~ FLAG_VF;

	return ( result.quot & 0xffff ) | ( ( result.rem & 0xffff ) << 16 );
}


void tl_op_ADCBMI(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_adc8(c, tl_RDMEM(c, c->ea1.d ), c->imm2.b.l ) );
}


void tl_op_ADCBMR(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_adc8(c, tl_RDMEM(c, c->ea1.d ), *c->p2_reg8 ) );
}


void tl_op_ADCBRI(tlcs900_t *c)
{
	*c->p1_reg8 = tl_adc8(c, *c->p1_reg8, c->imm2.b.l );
}


void tl_op_ADCBRM(tlcs900_t *c)
{
	*c->p1_reg8 = tl_adc8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_ADCBRR(tlcs900_t *c)
{
	*c->p1_reg8 = tl_adc8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_ADCWMI(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_adc16(c, tl_RDMEMW(c, c->ea1.d ), c->imm2.w.l ) );
}


void tl_op_ADCWMR(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_adc16(c, tl_RDMEMW(c, c->ea1.d ), *c->p2_reg16 ) );
}


void tl_op_ADCWRI(tlcs900_t *c)
{
	*c->p1_reg16 = tl_adc16(c, *c->p1_reg16, c->imm2.w.l );
}


void tl_op_ADCWRM(tlcs900_t *c)
{
	*c->p1_reg16 = tl_adc16(c, *c->p1_reg16, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_ADCWRR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_adc16(c, *c->p1_reg16, *c->p2_reg16 );
}


void tl_op_ADCLMR(tlcs900_t *c)
{
	tl_WRMEML(c, c->ea1.d, tl_adc32(c, tl_RDMEML(c, c->ea1.d ), *c->p2_reg32 ) );
}


void tl_op_ADCLRI(tlcs900_t *c)
{
	*c->p1_reg32 = tl_adc32(c, *c->p1_reg32, c->imm2.d );
}


void tl_op_ADCLRM(tlcs900_t *c)
{
	*c->p1_reg32 = tl_adc32(c, *c->p1_reg32, tl_RDMEML(c, c->ea2.d ) );
}


void tl_op_ADCLRR(tlcs900_t *c)
{
	*c->p1_reg32 = tl_adc32(c, *c->p1_reg32, *c->p2_reg32 );
}


void tl_op_ADDBMI(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_add8(c, tl_RDMEM(c, c->ea1.d ), c->imm2.b.l ) );
}


void tl_op_ADDBMR(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_add8(c, tl_RDMEM(c, c->ea1.d ), *c->p2_reg8 ) );
}


void tl_op_ADDBRI(tlcs900_t *c)
{
	*c->p1_reg8 = tl_add8(c, *c->p1_reg8, c->imm2.b.l );
}


void tl_op_ADDBRM(tlcs900_t *c)
{
	*c->p1_reg8 = tl_add8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_ADDBRR(tlcs900_t *c)
{
	*c->p1_reg8 = tl_add8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_ADDWMI(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_add16(c, tl_RDMEMW(c, c->ea1.d ), c->imm2.w.l ) );
}


void tl_op_ADDWMR(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_add16(c, tl_RDMEMW(c, c->ea1.d ), *c->p2_reg16 ) );
}


void tl_op_ADDWRI(tlcs900_t *c)
{
	*c->p1_reg16 = tl_add16(c, *c->p1_reg16, c->imm2.w.l );
}


void tl_op_ADDWRM(tlcs900_t *c)
{
	*c->p1_reg16 = tl_add16(c, *c->p1_reg16, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_ADDWRR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_add16(c, *c->p1_reg16, *c->p2_reg16 );
}


void tl_op_ADDLMR(tlcs900_t *c)
{
	tl_WRMEML(c, c->ea1.d, tl_add32(c, tl_RDMEML(c, c->ea1.d ), *c->p2_reg32 ) );
}


void tl_op_ADDLRI(tlcs900_t *c)
{
	*c->p1_reg32 = tl_add32(c, *c->p1_reg32, c->imm2.d );
}


void tl_op_ADDLRM(tlcs900_t *c)
{
	*c->p1_reg32 = tl_add32(c, *c->p1_reg32, tl_RDMEML(c, c->ea2.d ) );
}


void tl_op_ADDLRR(tlcs900_t *c)
{
	*c->p1_reg32 = tl_add32(c, *c->p1_reg32, *c->p2_reg32 );
}


void tl_op_ANDBMI(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_and8(c, tl_RDMEM(c, c->ea1.d ), c->imm2.b.l ) );
}


void tl_op_ANDBMR(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_and8(c, tl_RDMEM(c, c->ea1.d ), *c->p2_reg8 ) );
}


void tl_op_ANDBRI(tlcs900_t *c)
{
	*c->p1_reg8 = tl_and8(c, *c->p1_reg8, c->imm2.b.l );
}


void tl_op_ANDBRM(tlcs900_t *c)
{
	*c->p1_reg8 = tl_and8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_ANDBRR(tlcs900_t *c)
{
	*c->p1_reg8 = tl_and8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_ANDWMI(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_and16(c, tl_RDMEMW(c, c->ea1.d ), c->imm2.w.l ) );
}


void tl_op_ANDWMR(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_and16(c, tl_RDMEMW(c, c->ea1.d ), *c->p2_reg16 ) );
}


void tl_op_ANDWRI(tlcs900_t *c)
{
	*c->p1_reg16 = tl_and16(c, *c->p1_reg16, c->imm2.w.l );
}


void tl_op_ANDWRM(tlcs900_t *c)
{
	*c->p1_reg16 = tl_and16(c, *c->p1_reg16, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_ANDWRR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_and16(c, *c->p1_reg16, *c->p2_reg16 );
}


void tl_op_ANDLMR(tlcs900_t *c)
{
	tl_WRMEML(c, c->ea1.d, tl_and32(c, tl_RDMEML(c, c->ea1.d ), *c->p2_reg32 ) );
}


void tl_op_ANDLRI(tlcs900_t *c)
{
	*c->p1_reg32 = tl_and32(c, *c->p1_reg32, c->imm2.d );
}


void tl_op_ANDLRM(tlcs900_t *c)
{
	*c->p1_reg32 = tl_and32(c, *c->p1_reg32, tl_RDMEML(c, c->ea2.d ) );
}


void tl_op_ANDLRR(tlcs900_t *c)
{
	*c->p1_reg32 = tl_and32(c, *c->p1_reg32, *c->p2_reg32 );
}


void tl_op_ANDCFBIM(tlcs900_t *c)
{
	tl_andcf8(c, c->imm1.b.l, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_ANDCFBIR(tlcs900_t *c)
{
	tl_andcf8(c, c->imm1.b.l, *c->p2_reg8 );
}


void tl_op_ANDCFBRM(tlcs900_t *c)
{
	tl_andcf8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_ANDCFBRR(tlcs900_t *c)
{
	tl_andcf8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_ANDCFWIR(tlcs900_t *c)
{
	tl_andcf16(c, c->imm1.b.l, *c->p2_reg16 );
}


void tl_op_ANDCFWRR(tlcs900_t *c)
{
	tl_andcf16(c, *c->p1_reg8, *c->p2_reg16 );
}


void tl_op_BITBIM(tlcs900_t *c)
{
	c->sr.b.l &= ~ ( FLAG_ZF | FLAG_NF );
	if ( tl_RDMEM(c, c->ea2.d ) & ( 1 << ( c->imm1.b.l & 0x07 ) ) )
		c->sr.b.l |= FLAG_HF;
	else
		c->sr.b.l |= FLAG_HF | FLAG_ZF;
}


void tl_op_BITBIR(tlcs900_t *c)
{
	c->sr.b.l &= ~ ( FLAG_ZF | FLAG_NF );
	if ( *c->p2_reg8 & ( 1 << ( c->imm1.b.l & 0x0f ) ) )
		c->sr.b.l |= FLAG_HF;
	else
		c->sr.b.l |= FLAG_HF | FLAG_ZF;
}


void tl_op_BITWIR(tlcs900_t *c)
{
	c->sr.b.l &= ~ ( FLAG_ZF | FLAG_NF );
	if ( *c->p2_reg16 & ( 1 << ( c->imm1.b.l & 0x0f ) ) )
		c->sr.b.l |= FLAG_HF;
	else
		c->sr.b.l |= FLAG_HF | FLAG_ZF;
}


void tl_op_BS1BRR(tlcs900_t *c)
{
	uint16_t  r = *c->p2_reg16;

	if ( r )
	{
		c->sr.b.l &= ~ FLAG_VF;
		*c->p1_reg8 = 15;
		while( r < 0x8000 )
		{
			r <<= 1;
			*c->p1_reg8 -= 1;
		}
	}
	else
		c->sr.b.l |= FLAG_VF;
}


void tl_op_BS1FRR(tlcs900_t *c)
{
	uint16_t  r = *c->p2_reg16;

	if ( r )
	{
		c->sr.b.l &= ~ FLAG_VF;
		*c->p1_reg8 = 0;
		while( ! ( r & 0x0001 ) )
		{
			r >>= 1;
			*c->p1_reg8 += 1;
		}
	}
	else
		c->sr.b.l |= FLAG_VF;
}


void tl_op_CALLI(tlcs900_t *c)
{
	c->xssp.d -= 4;
	tl_WRMEML(c, c->xssp.d, c->pc.d );
	c->pc.d = c->imm1.d;
	c->prefetch_clear = true;
}


void tl_op_CALLM(tlcs900_t *c)
{
	if ( tl_condition_true(c, c->op ) )
	{
		c->xssp.d -= 4;
		tl_WRMEML(c, c->xssp.d, c->pc.d );
		c->pc.d = c->ea2.d;
		c->cycles += 8;
		c->prefetch_clear = true;
	}
}


void tl_op_CALR(tlcs900_t *c)
{
	c->xssp.d -= 4;
	tl_WRMEML(c, c->xssp.d, c->pc.d );
	c->pc.d = c->ea1.d;
	c->prefetch_clear = true;
}


void tl_op_CCF(tlcs900_t *c)
{
	c->sr.b.l &= ~ FLAG_NF;
	c->sr.b.l ^= FLAG_CF;
}


void tl_op_CHGBIM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_RDMEM(c, c->ea2.d ) ^ ( 1 << ( c->imm1.b.l & 0x07 ) ) );
}


void tl_op_CHGBIR(tlcs900_t *c)
{
	*c->p2_reg8 ^= ( 1 << ( c->imm1.b.l & 0x07 ) );
}


void tl_op_CHGWIR(tlcs900_t *c)
{
	*c->p2_reg16 ^= ( 1 << ( c->imm1.b.l & 0x0f ) );
}


void tl_op_CPBMI(tlcs900_t *c)
{
	tl_sub8(c, tl_RDMEM(c, c->ea1.d ), c->imm2.b.l );
}


void tl_op_CPBMR(tlcs900_t *c)
{
	tl_sub8(c, tl_RDMEM(c, c->ea1.d ), *c->p2_reg8 );
}


void tl_op_CPBRI(tlcs900_t *c)
{
	tl_sub8(c, *c->p1_reg8, c->imm2.b.l );
}


void tl_op_CPBRM(tlcs900_t *c)
{
	tl_sub8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_CPBRR(tlcs900_t *c)
{
	tl_sub8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_CPWMI(tlcs900_t *c)
{
	tl_sub16(c, tl_RDMEMW(c, c->ea1.d ), c->imm2.w.l );
}


void tl_op_CPWMR(tlcs900_t *c)
{
	tl_sub16(c, tl_RDMEMW(c, c->ea1.d ), *c->p2_reg16 );
}


void tl_op_CPWRI(tlcs900_t *c)
{
	tl_sub16(c, *c->p1_reg16, c->imm2.w.l );
}


void tl_op_CPWRM(tlcs900_t *c)
{
	tl_sub16(c, *c->p1_reg16, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_CPWRR(tlcs900_t *c)
{
	tl_sub16(c, *c->p1_reg16, *c->p2_reg16 );
}


void tl_op_CPLMR(tlcs900_t *c)
{
	tl_sub32(c, tl_RDMEML(c, c->ea1.d ), *c->p2_reg32 );
}


void tl_op_CPLRI(tlcs900_t *c)
{
	tl_sub32(c, *c->p1_reg32, c->imm2.d );
}


void tl_op_CPLRM(tlcs900_t *c)
{
	tl_sub32(c, *c->p1_reg32, tl_RDMEML(c, c->ea2.d ) );
}


void tl_op_CPLRR(tlcs900_t *c)
{
	tl_sub32(c, *c->p1_reg32, *c->p2_reg32 );
}


void tl_op_CPD(tlcs900_t *c)
{
	uint8_t   result = *tl_get_reg8_current(c, 1 ) - tl_RDMEM(c, *c->p2_reg32 );
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	*c->p2_reg32 -= 1;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF );
	c->sr.b.l |= ( result & FLAG_SF ) | ( result ? FLAG_NF : FLAG_NF | FLAG_ZF ) |
		( *bc ? FLAG_VF : 0 );
}


void tl_op_CPDR(tlcs900_t *c)
{
	tl_op_CPD(c);

	if ( ( c->sr.b.l & ( FLAG_ZF | FLAG_VF ) ) == FLAG_VF )
	{
		c->pc.d -= 2;
		c->cycles += (-1);
		c->prefetch_clear = true;
	}
}


void tl_op_CPDW(tlcs900_t *c)
{
	uint16_t  result = *tl_get_reg16_current(c, 0 ) - tl_RDMEMW(c, *c->p2_reg32 );
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	*c->p2_reg32 -= 2;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF );
	c->sr.b.l |= ( ( result >> 8 ) & FLAG_SF ) | ( result ? FLAG_NF : FLAG_NF | FLAG_ZF ) |
		( *bc ? FLAG_VF : 0 );
}


void tl_op_CPDRW(tlcs900_t *c)
{
	tl_op_CPDW(c);

	if ( ( c->sr.b.l & ( FLAG_ZF | FLAG_VF ) ) == FLAG_VF )
	{
		c->pc.d -= 2;
		c->cycles += (-1);
		c->prefetch_clear = true;
	}
}


void tl_op_CPI(tlcs900_t *c)
{
	uint8_t   result = *tl_get_reg8_current(c, 1 ) - tl_RDMEM(c, *c->p2_reg32 );
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	*c->p2_reg32 += 1;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF );
	c->sr.b.l |= ( result & FLAG_SF ) | ( result ? FLAG_NF : FLAG_NF | FLAG_ZF ) |
		( *bc ? FLAG_VF : 0 );
}


void tl_op_CPIR(tlcs900_t *c)
{
	tl_op_CPI(c);

	if ( ( c->sr.b.l & ( FLAG_ZF | FLAG_VF ) ) == FLAG_VF )
	{
		c->pc.d -= 2;
		c->cycles += (-1);
		c->prefetch_clear = true;
	}
}


void tl_op_CPIW(tlcs900_t *c)
{
	uint16_t  result = *tl_get_reg16_current(c, 0 ) - tl_RDMEMW(c, *c->p2_reg32 );
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	*c->p2_reg32 += 2;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF );
	c->sr.b.l |= ( ( result >> 8 ) & FLAG_SF ) | ( result ? FLAG_NF : FLAG_NF | FLAG_ZF ) |
		( *bc ? FLAG_VF : 0 );
}


void tl_op_CPIRW(tlcs900_t *c)
{
	tl_op_CPIW(c);

	if ( ( c->sr.b.l & ( FLAG_ZF | FLAG_VF ) ) == FLAG_VF )
	{
		c->pc.d -= 2;
		c->cycles += (-1);
		c->prefetch_clear = true;
	}
}


void tl_op_CPLBR(tlcs900_t *c)
{
	*c->p1_reg8 = ~ *c->p1_reg8;
	c->sr.b.l |= FLAG_HF | FLAG_NF;
}


void tl_op_CPLWR(tlcs900_t *c)
{
	*c->p1_reg16 = ~ *c->p1_reg16;
	c->sr.b.l |= FLAG_HF | FLAG_NF;
}


void tl_op_DAABR(tlcs900_t *c)
{
	uint8_t   oldval = *c->p1_reg8;
	uint8_t   fixval = 0;
	uint8_t   carry = 0;
	uint8_t   high = *c->p1_reg8 & 0xf0;
	uint8_t   low = *c->p1_reg8 & 0x0f;

	if ( c->sr.b.l & FLAG_CF )
	{
		if ( c->sr.b.l & FLAG_HF )
		{
			fixval = 0x66;
		}
		else
		{
			if ( low < 0x0a )
				fixval = 0x60;
			else
				fixval = 0x66;
		}
		carry = 1;
	}
	else
	{
		if ( c->sr.b.l & FLAG_HF )
		{
			if ( *c->p1_reg8 < 0x9a )
				fixval = 0x06;
			else
				fixval = 0x66;
		}
		else
		{
			if ( high < 0x90 && low > 0x09 )
				fixval = 0x06;
			else if ( high > 0x80 && low > 0x09 )
				fixval = 0x66;
			else if ( high > 0x90 && low < 0x0a )
				fixval = 0x60;
		}
	}
	c->sr.b.l &= ~ ( FLAG_VF | FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_CF );
	if ( c->sr.b.l & FLAG_NF )
	{
		/* after SUB, SBC, or NEG operation */
		*c->p1_reg8 -= fixval;
		c->sr.b.l |= ( ( *c->p1_reg8 > oldval || carry ) ? FLAG_CF : 0 );
	}
	else
	{
		/* after ADD or ADC operation */
		*c->p1_reg8 += fixval;
		c->sr.b.l |= ( ( *c->p1_reg8 < oldval || carry ) ? FLAG_CF : 0 );
	}
	c->sr.b.l |= ( *c->p1_reg8 & FLAG_SF ) | ( *c->p1_reg8 ? 0 : FLAG_ZF ) |
		( ( ( oldval ^ fixval ) ^ *c->p1_reg8 ) & FLAG_HF );

	tl_parity8(c, *c->p1_reg8 );
}


void tl_op_DB(tlcs900_t *c)
{
	tl_logerror(c, "%08x: invalid or illegal instruction\n", c->pc.d );
}


void tl_op_DECBIM(tlcs900_t *c)
{
	uint8_t   cy = c->sr.b.l & FLAG_CF;

	tl_WRMEM(c, c->ea2.d, tl_sub8(c, tl_RDMEM(c, c->ea2.d ), c->imm1.b.l ? c->imm1.b.l : 8 ) );
	c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | cy;
}


void tl_op_DECBIR(tlcs900_t *c)
{
	uint8_t   cy = c->sr.b.l & FLAG_CF;

	*c->p2_reg8 = tl_sub8(c, *c->p2_reg8, c->imm1.b.l ? c->imm1.b.l : 8 );
	c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | cy;
}


void tl_op_DECWIM(tlcs900_t *c)
{
	uint8_t   cy = c->sr.b.l & FLAG_CF;

	tl_WRMEMW(c, c->ea2.d, tl_sub16(c, tl_RDMEMW(c, c->ea2.d ), c->imm1.b.l ? c->imm1.b.l : 8 ) );
	c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | cy;
}


void tl_op_DECWIR(tlcs900_t *c)
{
	*c->p2_reg16 -= c->imm1.b.l ? c->imm1.b.l : 8;
}


void tl_op_DECLIR(tlcs900_t *c)
{
	*c->p2_reg32 -= c->imm1.b.l ? c->imm1.b.l : 8;
}


void tl_op_DECF(tlcs900_t *c)
{
	/* 0x03 for MAX mode, 0x07 for MIN mode */
	c->sr.b.h = ( c->sr.b.h & 0xf8 ) | ( ( c->sr.b.h - 1 ) & 0x07 );
	c->regbank = c->sr.b.h & 0x03;
}


void tl_op_DIVBRI(tlcs900_t *c)
{
	*c->p1_reg16 = tl_div8(c, *c->p1_reg16, c->imm2.b.l );
}


void tl_op_DIVBRM(tlcs900_t *c)
{
	*c->p1_reg16 = tl_div8(c, *c->p1_reg16, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_DIVBRR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_div8(c, *c->p1_reg16, *c->p2_reg8 );
}


void tl_op_DIVWRI(tlcs900_t *c)
{
	*c->p1_reg32 = tl_div16(c, *c->p1_reg32, c->imm2.w.l );
}


void tl_op_DIVWRM(tlcs900_t *c)
{
	*c->p1_reg32 = tl_div16(c, *c->p1_reg32, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_DIVWRR(tlcs900_t *c)
{
	*c->p1_reg32 = tl_div16(c, *c->p1_reg32, *c->p2_reg16 );
}


void tl_op_DIVSBRI(tlcs900_t *c)
{
	*c->p1_reg16 = tl_divs8(c, *c->p1_reg16, c->imm2.b.l );
}


void tl_op_DIVSBRM(tlcs900_t *c)
{
	*c->p1_reg16 = tl_divs8(c, *c->p1_reg16, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_DIVSBRR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_divs8(c, *c->p1_reg16, *c->p2_reg8 );
}


void tl_op_DIVSWRI(tlcs900_t *c)
{
	*c->p1_reg32 = tl_divs16(c, *c->p1_reg32, c->imm2.w.l );
}


void tl_op_DIVSWRM(tlcs900_t *c)
{
	*c->p1_reg32 = tl_divs16(c, *c->p1_reg32, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_DIVSWRR(tlcs900_t *c)
{
	*c->p1_reg32 = tl_divs16(c, *c->p1_reg32, *c->p2_reg16 );
}


void tl_op_DJNZB(tlcs900_t *c)
{
	*c->p1_reg8 -= 1;
	if ( *c->p1_reg8 )
	{
		c->pc.d = c->ea2.d;
		c->cycles += 2;
		c->prefetch_clear = true;
	}
}


void tl_op_DJNZW(tlcs900_t *c)
{
	*c->p1_reg16 -= 1;
	if ( *c->p1_reg16 )
	{
		c->pc.d = c->ea2.d;
		c->cycles += 2;
		c->prefetch_clear = true;
	}
}


void tl_op_EI(tlcs900_t *c)
{
	c->sr.b.h = ( c->sr.b.h & 0x8f ) | ( ( c->imm1.b.l & 0x07 ) << 4 );
	c->check_irqs = 1;
	c->irq_inhibit = true;  /* defer interrupt acceptance by 1 instruction */
}


void tl_op_EXBMR(tlcs900_t *c)
{
	uint8_t   i = tl_RDMEM(c, c->ea1.d );

	tl_WRMEM(c, c->ea1.d, *c->p2_reg8 );
	*c->p2_reg8 = i;
}


void tl_op_EXBRR(tlcs900_t *c)
{
	uint8_t   i = *c->p2_reg8;

	*c->p2_reg8 = *c->p1_reg8;
	*c->p1_reg8 = i;
}


void tl_op_EXWMR(tlcs900_t *c)
{
	uint16_t  i = tl_RDMEMW(c, c->ea1.d );

	tl_WRMEMW(c, c->ea1.d, *c->p2_reg16 );
	*c->p2_reg16 = i;
}


void tl_op_EXWRR(tlcs900_t *c)
{
	uint16_t  i = *c->p2_reg16;

	*c->p2_reg16 = *c->p1_reg16;
	*c->p1_reg16 = i;
}


void tl_op_EXTSWR(tlcs900_t *c)
{
	if ( *c->p1_reg16 & 0x0080 )
		*c->p1_reg16 |= 0xff00;
	else
		*c->p1_reg16 &= 0x00ff;
}


void tl_op_EXTSLR(tlcs900_t *c)
{
	if ( *c->p1_reg32 & 0x00008000 )
		*c->p1_reg32 |= 0xffff0000;
	else
		*c->p1_reg32 &= 0x0000ffff;
}


void tl_op_EXTZWR(tlcs900_t *c)
{
	*c->p1_reg16 &= 0x00ff;
}


void tl_op_EXTZLR(tlcs900_t *c)
{
	*c->p1_reg32 &= 0x0000ffff;
}


void tl_op_HALT(tlcs900_t *c)
{
	c->halted = 1;
}


void tl_op_INCBIM(tlcs900_t *c)
{
	uint8_t   cy = c->sr.b.l & FLAG_CF;

	tl_WRMEM(c, c->ea2.d, tl_add8(c, tl_RDMEM(c, c->ea2.d ), c->imm1.b.l ? c->imm1.b.l : 8 ) );
	c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | cy;
}


void tl_op_INCBIR(tlcs900_t *c)
{
	uint8_t   cy = c->sr.b.l & FLAG_CF;

	*c->p2_reg8 = tl_add8(c, *c->p2_reg8, c->imm1.b.l ? c->imm1.b.l : 8 );
	c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | cy;
}


void tl_op_INCWIM(tlcs900_t *c)
{
	uint8_t   cy = c->sr.b.l & FLAG_CF;

	tl_WRMEMW(c, c->ea2.d, tl_add16(c, tl_RDMEMW(c, c->ea2.d ), c->imm1.b.l ? c->imm1.b.l : 8 ) );
	c->sr.b.l = ( c->sr.b.l & ~ FLAG_CF ) | cy;
}


void tl_op_INCWIR(tlcs900_t *c)
{
	*c->p2_reg16 += c->imm1.b.l ? c->imm1.b.l : 8;
}


void tl_op_INCLIR(tlcs900_t *c)
{
	*c->p2_reg32 += c->imm1.b.l ? c->imm1.b.l : 8;
}


void tl_op_INCF(tlcs900_t *c)
{
	/* 0x03 for MAX mode, 0x07 for MIN mode */
	c->sr.b.h = ( c->sr.b.h & 0xf8 ) | ( ( c->sr.b.h + 1 ) & 0x07 );
	c->regbank = c->sr.b.h & 0x03;
}


void tl_op_JPI(tlcs900_t *c)
{
	c->pc.d = c->imm1.d;
	c->prefetch_clear = true;
}


void tl_op_JPM(tlcs900_t *c)
{
	if ( tl_condition_true(c, c->op ) )
	{
		c->pc.d = c->ea2.d;
		c->cycles += 3;
		c->prefetch_clear = true;
	}
}


void tl_op_JR(tlcs900_t *c)
{
	if ( tl_condition_true(c, c->op ) )
	{
		c->pc.d = c->ea2.d;
		c->cycles += 3;
		c->prefetch_clear = true;
	}
}


void tl_op_JRL(tlcs900_t *c)
{
	if ( tl_condition_true(c, c->op ) )
	{
		c->pc.d = c->ea2.d;
		c->cycles += 3;
		c->prefetch_clear = true;
	}
}


void tl_op_LDBMI(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, c->imm2.b.l );
}


void tl_op_LDBMM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_LDBMR(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, *c->p2_reg8 );
}


void tl_op_LDBRI(tlcs900_t *c)
{
	*c->p1_reg8 = c->imm2.b.l;
}


void tl_op_LDBRM(tlcs900_t *c)
{
	*c->p1_reg8 = tl_RDMEM(c, c->ea2.d );
}


void tl_op_LDBRR(tlcs900_t *c)
{
	*c->p1_reg8 = *c->p2_reg8;
}


void tl_op_LDWMI(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, c->imm2.w.l );
}


void tl_op_LDWMM(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_LDWMR(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, *c->p2_reg16 );
}


void tl_op_LDWRI(tlcs900_t *c)
{
	*c->p1_reg16 = c->imm2.w.l;
}


void tl_op_LDWRM(tlcs900_t *c)
{
	*c->p1_reg16 = tl_RDMEMW(c, c->ea2.d );
}


void tl_op_LDWRR(tlcs900_t *c)
{
	*c->p1_reg16 = *c->p2_reg16;
}


void tl_op_LDLRI(tlcs900_t *c)
{
	*c->p1_reg32 = c->imm2.d;
}


void tl_op_LDLRM(tlcs900_t *c)
{
	*c->p1_reg32 = tl_RDMEML(c, c->ea2.d );
}


void tl_op_LDLRR(tlcs900_t *c)
{
	*c->p1_reg32 = *c->p2_reg32;
}


void tl_op_LDLMR(tlcs900_t *c)
{
	tl_WRMEML(c, c->ea1.d, *c->p2_reg32 );
}


void tl_op_LDAW(tlcs900_t *c)
{
	*c->p1_reg16 = c->ea2.w.l;
}


void tl_op_LDAL(tlcs900_t *c)
{
	*c->p1_reg32 = c->ea2.d;
}


void tl_op_LDCBRR(tlcs900_t *c)
{
	*c->p1_reg8 = *c->p2_reg8;
}


void tl_op_LDCWRR(tlcs900_t *c)
{
	*c->p1_reg16 = *c->p2_reg16;
}


void tl_op_LDCLRR(tlcs900_t *c)
{
	*c->p1_reg32 = *c->p2_reg32;
}


void tl_op_LDCFBIM(tlcs900_t *c)
{
	tl_ldcf8(c, c->imm1.b.l, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_LDCFBIR(tlcs900_t *c)
{
	tl_ldcf8(c, c->imm1.b.l, *c->p2_reg8 );
}


void tl_op_LDCFBRM(tlcs900_t *c)
{
	tl_ldcf8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_LDCFBRR(tlcs900_t *c)
{
	tl_ldcf8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_LDCFWIR(tlcs900_t *c)
{
	tl_ldcf16(c, c->imm1.b.l, *c->p2_reg16 );
}


void tl_op_LDCFWRR(tlcs900_t *c)
{
	tl_ldcf16(c, *c->p1_reg8, *c->p2_reg16 );
}


void tl_op_LDD(tlcs900_t *c)
{
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	tl_WRMEM(c, *c->p1_reg32, tl_RDMEM(c, *c->p2_reg32 ) );
	*c->p1_reg32 -= 1;
	*c->p2_reg32 -= 1;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_HF | FLAG_VF | FLAG_NF );
	if ( *bc )
	{
		c->sr.b.l |= FLAG_VF;
	}
}


void tl_op_LDDR(tlcs900_t *c)
{
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	tl_WRMEM(c, *c->p1_reg32, tl_RDMEM(c, *c->p2_reg32 ) );
	*c->p1_reg32 -= 1;
	*c->p2_reg32 -= 1;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_HF | FLAG_VF | FLAG_NF );
	if ( *bc )
	{
		c->sr.b.l |= FLAG_VF;
		c->pc.d -= 2;
		c->cycles += (-1);
		c->prefetch_clear = true;
	}
}


void tl_op_LDDRW(tlcs900_t *c)
{
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	tl_WRMEMW(c, *c->p1_reg32, tl_RDMEMW(c, *c->p2_reg32 ) );
	*c->p1_reg32 -= 2;
	*c->p2_reg32 -= 2;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_HF | FLAG_VF | FLAG_NF );
	if ( *bc )
	{
		c->sr.b.l |= FLAG_VF;
		c->pc.d -= 2;
		c->cycles += (-1);
		c->prefetch_clear = true;
	}
}


void tl_op_LDDW(tlcs900_t *c)
{
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	tl_WRMEMW(c, *c->p1_reg32, tl_RDMEMW(c, *c->p2_reg32 ) );
	*c->p1_reg32 -= 2;
	*c->p2_reg32 -= 2;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_HF | FLAG_VF | FLAG_NF );
	if ( *bc )
	{
		c->sr.b.l |= FLAG_VF;
	}
}


void tl_op_LDF(tlcs900_t *c)
{
	c->sr.b.h = ( c->sr.b.h & 0xf8 ) | ( c->imm1.b.l & 0x07 );
	c->regbank = c->imm1.b.l & 0x03;
}


void tl_op_LDI(tlcs900_t *c)
{
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	tl_WRMEM(c, *c->p1_reg32, tl_RDMEM(c, *c->p2_reg32 ) );
	*c->p1_reg32 += 1;
	*c->p2_reg32 += 1;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_HF | FLAG_VF | FLAG_NF );
	if ( *bc )
	{
		c->sr.b.l |= FLAG_VF;
	}
}


void tl_op_LDIR(tlcs900_t *c)
{
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	tl_WRMEM(c, *c->p1_reg32, tl_RDMEM(c, *c->p2_reg32 ) );
	*c->p1_reg32 += 1;
	*c->p2_reg32 += 1;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_HF | FLAG_VF | FLAG_NF );
	if ( *bc )
	{
		c->sr.b.l |= FLAG_VF;
		c->pc.d -= 2;
		c->cycles += (-1);
		c->prefetch_clear = true;
	}
}


void tl_op_LDIRW(tlcs900_t *c)
{
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	tl_WRMEMW(c, *c->p1_reg32, tl_RDMEMW(c, *c->p2_reg32 ) );
	*c->p1_reg32 += 2;
	*c->p2_reg32 += 2;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_HF | FLAG_VF | FLAG_NF );
	if ( *bc )
	{
		c->sr.b.l |= FLAG_VF;
		c->pc.d -= 2;
		c->cycles += (-1);
		c->prefetch_clear = true;
	}
}


void tl_op_LDIW(tlcs900_t *c)
{
	uint16_t  *bc = tl_get_reg16_current(c, 1 );

	tl_WRMEMW(c, *c->p1_reg32, tl_RDMEMW(c, *c->p2_reg32 ) );
	*c->p1_reg32 += 2;
	*c->p2_reg32 += 2;
	*bc -= 1;
	c->sr.b.l &= ~ ( FLAG_HF | FLAG_VF | FLAG_NF );
	if ( *bc )
	{
		c->sr.b.l |= FLAG_VF;
	}
}


void tl_op_LDX(tlcs900_t *c)
{
	uint8_t   a, b;

	tl_RDOP(c);
	a = tl_RDOP(c);
	tl_RDOP(c);
	b = tl_RDOP(c);
	tl_RDOP(c);
	tl_WRMEM(c, a, b );
}


void tl_op_LINK(tlcs900_t *c)
{
	c->xssp.d -= 4;
	tl_WRMEML(c, c->xssp.d, *c->p1_reg32 );
	*c->p1_reg32 = c->xssp.d;
	c->xssp.d += c->imm2.sw.l;
}


void tl_op_MAX(tlcs900_t *c)
{
	c->sr.b.h |= 0x08;
}


void tl_op_MDEC1(tlcs900_t *c)
{
	if ( ( *c->p2_reg16 & c->imm1.w.l ) == c->imm1.w.l )
		*c->p2_reg16 += c->imm1.w.l;
	else
		*c->p2_reg16 -= 1;
}


void tl_op_MDEC2(tlcs900_t *c)
{
	if ( ( *c->p2_reg16 & c->imm1.w.l ) == c->imm1.w.l )
		*c->p2_reg16 += c->imm1.w.l;
	else
		*c->p2_reg16 -= 2;
}


void tl_op_MDEC4(tlcs900_t *c)
{
	if ( ( *c->p2_reg16 & c->imm1.w.l ) == c->imm1.w.l )
		*c->p2_reg16 += c->imm1.w.l;
	else
		*c->p2_reg16 -= 4;
}


void tl_op_MINC1(tlcs900_t *c)
{
	if ( ( *c->p2_reg16 & c->imm1.w.l ) == c->imm1.w.l )
		*c->p2_reg16 -= c->imm1.w.l;
	else
		*c->p2_reg16 += 1;
}


void tl_op_MINC2(tlcs900_t *c)
{
	if ( ( *c->p2_reg16 & c->imm1.w.l ) == c->imm1.w.l )
		*c->p2_reg16 -= c->imm1.w.l;
	else
		*c->p2_reg16 += 2;
}


void tl_op_MINC4(tlcs900_t *c)
{
	if ( ( *c->p2_reg16 & c->imm1.w.l ) == c->imm1.w.l )
		*c->p2_reg16 -= c->imm1.w.l;
	else
		*c->p2_reg16 += 4;
}


void tl_op_MIRRW(tlcs900_t *c)
{
	uint16_t  r = *c->p1_reg16;
	uint16_t  s = ( r & 0x01 );
	int i;


	for ( i = 0; i < 15; i++ )
	{
		r >>= 1;
		s <<= 1;
		s |= ( r & 0x01 );
	}

	*c->p1_reg16 = s;
}


void tl_op_MULBRI(tlcs900_t *c)
{
	*c->p1_reg16 = ( *c->p1_reg16 & 0xff ) * c->imm2.b.l;
}


void tl_op_MULBRM(tlcs900_t *c)
{
	*c->p1_reg16 = ( *c->p1_reg16 & 0xff ) * tl_RDMEM(c, c->ea2.d );
}


void tl_op_MULBRR(tlcs900_t *c)
{
	*c->p1_reg16 = ( *c->p1_reg16 & 0xff ) * *c->p2_reg8;
}


void tl_op_MULWRI(tlcs900_t *c)
{
	*c->p1_reg32 = ( *c->p1_reg32 & 0xffff ) * c->imm2.w.l;
}


void tl_op_MULWRM(tlcs900_t *c)
{
	*c->p1_reg32 = ( *c->p1_reg32 & 0xffff ) * tl_RDMEMW(c, c->ea2.d );
}


void tl_op_MULWRR(tlcs900_t *c)
{
	*c->p1_reg32 = ( *c->p1_reg32 & 0xffff ) * *c->p2_reg16;
}


void tl_op_MULAR(tlcs900_t *c)
{
	uint32_t  *xde = tl_get_reg32_current(c, 2 );
	uint32_t  *xhl = tl_get_reg32_current(c, 3 );

	*c->p1_reg32 = *c->p1_reg32 + ( ((int16_t)tl_RDMEMW(c, *xde )) * ((int16_t)tl_RDMEMW(c, *xhl )) );
	*xhl -= 2;

	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_VF );
	c->sr.b.l |= ( ( *c->p1_reg32 >> 24 ) & FLAG_SF ) | ( *c->p1_reg32 ? 0 : FLAG_ZF );
}


void tl_op_MULSBRI(tlcs900_t *c)
{
	*c->p1_reg16 = (int8_t)( *c->p1_reg16 & 0xff ) * c->imm2.sb.l;
}


void tl_op_MULSBRM(tlcs900_t *c)
{
	*c->p1_reg16 = (int8_t)( *c->p1_reg16 & 0xff ) * (int8_t)tl_RDMEM(c, c->ea2.d );
}


void tl_op_MULSBRR(tlcs900_t *c)
{
	*c->p1_reg16 = (int8_t)( *c->p1_reg16 & 0xff ) * (int8_t)*c->p2_reg8;
}


void tl_op_MULSWRI(tlcs900_t *c)
{
	*c->p1_reg32 = (int16_t)( *c->p1_reg32 & 0xffff ) * c->imm2.sw.l;
}


void tl_op_MULSWRM(tlcs900_t *c)
{
	*c->p1_reg32 = (int16_t)( *c->p1_reg32 & 0xffff ) * (int16_t)tl_RDMEMW(c, c->ea2.d );
}


void tl_op_MULSWRR(tlcs900_t *c)
{
	*c->p1_reg32 = (int16_t)( *c->p1_reg32 & 0xffff ) * (int16_t)*c->p2_reg16;
}


void tl_op_NEGBR(tlcs900_t *c)
{
	*c->p1_reg8 = tl_sub8(c, 0, *c->p1_reg8 );
}


void tl_op_NEGWR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_sub16(c, 0, *c->p1_reg16 );
}


void tl_op_NOP(tlcs900_t *c)
{
	/* Do nothing */
}


void tl_op_NORMAL(tlcs900_t *c)
{
	c->sr.b.h &= 0x7F;
}


void tl_op_ORBMI(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_or8(c, tl_RDMEM(c, c->ea1.d ), c->imm2.b.l ) );
}


void tl_op_ORBMR(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_or8(c, tl_RDMEM(c, c->ea1.d ), *c->p2_reg8 ) );
}


void tl_op_ORBRI(tlcs900_t *c)
{
	*c->p1_reg8 = tl_or8(c, *c->p1_reg8, c->imm2.b.l );
}


void tl_op_ORBRM(tlcs900_t *c)
{
	*c->p1_reg8 = tl_or8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_ORBRR(tlcs900_t *c)
{
	*c->p1_reg8 = tl_or8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_ORWMI(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_or16(c, tl_RDMEMW(c, c->ea1.d ), c->imm2.w.l ) );
}


void tl_op_ORWMR(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_or16(c, tl_RDMEMW(c, c->ea1.d ), *c->p2_reg16 ) );
}


void tl_op_ORWRI(tlcs900_t *c)
{
	*c->p1_reg16 = tl_or16(c, *c->p1_reg16, c->imm2.w.l );
}


void tl_op_ORWRM(tlcs900_t *c)
{
	*c->p1_reg16 = tl_or16(c, *c->p1_reg16, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_ORWRR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_or16(c, *c->p1_reg16, *c->p2_reg16 );
}


void tl_op_ORLMR(tlcs900_t *c)
{
	tl_WRMEML(c, c->ea1.d, tl_or32(c, tl_RDMEML(c, c->ea1.d ), *c->p2_reg32 ) );
}


void tl_op_ORLRI(tlcs900_t *c)
{
	*c->p1_reg32 = tl_or32(c, *c->p1_reg32, c->imm2.d );
}


void tl_op_ORLRM(tlcs900_t *c)
{
	*c->p1_reg32 = tl_or32(c, *c->p1_reg32, tl_RDMEML(c, c->ea2.d ) );
}


void tl_op_ORLRR(tlcs900_t *c)
{
	*c->p1_reg32 = tl_or32(c, *c->p1_reg32, *c->p2_reg32 );
}


void tl_op_ORCFBIM(tlcs900_t *c)
{
	tl_orcf8(c, c->imm1.b.l, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_ORCFBIR(tlcs900_t *c)
{
	tl_orcf8(c, c->imm1.b.l, *c->p2_reg8 );
}


void tl_op_ORCFBRM(tlcs900_t *c)
{
	tl_orcf8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_ORCFBRR(tlcs900_t *c)
{
	tl_orcf8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_ORCFWIR(tlcs900_t *c)
{
	tl_orcf16(c, c->imm1.b.l, *c->p2_reg16 );
}


void tl_op_ORCFWRR(tlcs900_t *c)
{
	tl_orcf16(c, *c->p1_reg8, *c->p2_reg16 );
}


void tl_op_PAAWR(tlcs900_t *c)
{
	if ( *c->p1_reg16 & 1 )
		*c->p1_reg16 += 1;
}


void tl_op_PAALR(tlcs900_t *c)
{
	if ( *c->p1_reg32 & 1 )
		*c->p1_reg32 += 1;
}


void tl_op_POPBM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_RDMEM(c, c->xssp.d ) );
	c->xssp.d += 1;
}


void tl_op_POPBR(tlcs900_t *c)
{
	*c->p1_reg8 = tl_RDMEM(c, c->xssp.d );
	c->xssp.d += 1;
}


void tl_op_POPWM(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_RDMEMW(c, c->xssp.d ) );
	c->xssp.d += 2;
}


void tl_op_POPWR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_RDMEMW(c, c->xssp.d );
	c->xssp.d += 2;
}


void tl_op_POPWSR(tlcs900_t *c)
{
	tl_op_POPWR(c);
	c->regbank = c->sr.b.h & 0x03;
	c->check_irqs = 1;
}


void tl_op_POPLR(tlcs900_t *c)
{
	*c->p1_reg32 = tl_RDMEML(c, c->xssp.d );
	c->xssp.d += 4;
}


void tl_op_PUSHBI(tlcs900_t *c)
{
	c->xssp.d -= 1;
	tl_WRMEM(c, c->xssp.d, c->imm1.b.l );
}


void tl_op_PUSHBM(tlcs900_t *c)
{
	c->xssp.d -= 1;
	tl_WRMEM(c, c->xssp.d, tl_RDMEM(c, c->ea1.d ) );
}


void tl_op_PUSHBR(tlcs900_t *c)
{
	c->xssp.d -= 1;
	tl_WRMEM(c, c->xssp.d, *c->p1_reg8 );
}


void tl_op_PUSHWI(tlcs900_t *c)
{
	c->xssp.d -= 2;
	tl_WRMEMW(c, c->xssp.d, c->imm1.w.l );
}


void tl_op_PUSHWM(tlcs900_t *c)
{
	c->xssp.d -= 2;
	tl_WRMEMW(c, c->xssp.d, tl_RDMEMW(c, c->ea1.d ) );
}


void tl_op_PUSHWR(tlcs900_t *c)
{
	c->xssp.d -= 2;
	tl_WRMEMW(c, c->xssp.d, *c->p1_reg16 );
}


void tl_op_PUSHLR(tlcs900_t *c)
{
	c->xssp.d -= 4;
	tl_WRMEML(c, c->xssp.d, *c->p1_reg32 );
}


void tl_op_RCF(tlcs900_t *c)
{
	c->sr.b.l &= ~ ( FLAG_HF | FLAG_NF | FLAG_CF );
}


void tl_op_RESBIM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_RDMEM(c, c->ea2.d ) & ~( 1 << ( c->imm1.d & 0x07 ) ) );
}


void tl_op_RESBIR(tlcs900_t *c)
{
	*c->p2_reg8 = *c->p2_reg8 & ~( 1 << ( c->imm1.d & 0x07 ) );
}


void tl_op_RESWIR(tlcs900_t *c)
{
	*c->p2_reg16 = *c->p2_reg16 & ~( 1 << ( c->imm1.d & 0x0f ) );
}


void tl_op_RET(tlcs900_t *c)
{
	c->pc.d = tl_RDMEML(c, c->xssp.d );
	c->xssp.d += 4;
	c->prefetch_clear = true;
}


void tl_op_RETCC(tlcs900_t *c)
{
	if ( tl_condition_true(c, c->op ) )
	{
		c->pc.d = tl_RDMEML(c, c->xssp.d );
		c->xssp.d += 4;
		c->cycles += 8;
		c->prefetch_clear = true;
	}
}


void tl_op_RETD(tlcs900_t *c)
{
	c->pc.d = tl_RDMEML(c, c->xssp.d );
	c->xssp.d += 4 + c->imm1.sw.l;
	c->prefetch_clear = true;
}


void tl_op_RETI(tlcs900_t *c)
{
	c->sr.w.l = tl_RDMEMW(c, c->xssp.d );
	c->xssp.d += 2;
	c->pc.d = tl_RDMEML(c, c->xssp.d );
	c->xssp.d += 4;
	c->regbank = c->sr.b.h & 0x03;
	c->check_irqs = 1;
	c->irq_inhibit = true;  /* defer interrupt acceptance by 1 instruction */
	c->prefetch_clear = true;
}


void tl_op_RLBM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_rl8(c, tl_RDMEM(c, c->ea2.d ), 1 ) );
}


void tl_op_RLWM(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea2.d, tl_rl16(c, tl_RDMEMW(c, c->ea2.d ), 1 ) );
}


void tl_op_RLBIR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_rl8(c, *c->p2_reg8, c->imm1.b.l );
}


void tl_op_RLBRR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_rl8(c, *c->p2_reg8, *c->p1_reg8 );
}


void tl_op_RLWIR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_rl16(c, *c->p2_reg16, c->imm1.b.l );
}


void tl_op_RLWRR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_rl16(c, *c->p2_reg16, *c->p1_reg8 );
}


void tl_op_RLLIR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_rl32(c, *c->p2_reg32, c->imm1.b.l );
}


void tl_op_RLLRR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_rl32(c, *c->p2_reg32, *c->p1_reg8 );
}


void tl_op_RLCBM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_rlc8(c, tl_RDMEM(c, c->ea2.d ), 1 ) );
}


void tl_op_RLCWM(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea2.d, tl_rlc16(c, tl_RDMEMW(c, c->ea2.d ), 1 ) );
}


void tl_op_RLCBIR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_rlc8(c, *c->p2_reg8, c->imm1.b.l );
}


void tl_op_RLCBRR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_rlc8(c, *c->p2_reg8, *c->p1_reg8 );
}


void tl_op_RLCWIR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_rlc16(c, *c->p2_reg16, c->imm1.b.l );
}


void tl_op_RLCWRR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_rlc16(c, *c->p2_reg16, *c->p1_reg8 );
}


void tl_op_RLCLIR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_rlc32(c, *c->p2_reg32, c->imm1.b.l );
}


void tl_op_RLCLRR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_rlc32(c, *c->p2_reg32, *c->p1_reg8 );
}


void tl_op_RLDRM(tlcs900_t *c)
{
	uint8_t   a = *c->p1_reg8 & 0x0f;
	uint8_t   b = tl_RDMEM(c, c->ea2.d );

	*c->p1_reg8 = ( *c->p1_reg8 & 0xf0 ) | ( ( b & 0xf0 ) >> 4 );
	tl_WRMEM(c, c->ea2.d, ( ( b & 0x0f ) << 4 ) | a );
	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF );
	c->sr.b.l |= ( *c->p1_reg8 & FLAG_SF ) | ( *c->p1_reg8 ? 0 : FLAG_ZF );
	tl_parity8(c, *c->p1_reg8 );
}


void tl_op_RRBM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_rr8(c, tl_RDMEM(c, c->ea2.d ), 1 ) );
}


void tl_op_RRWM(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea2.d, tl_rr16(c, tl_RDMEMW(c, c->ea2.d ), 1 ) );
}


void tl_op_RRBIR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_rr8(c, *c->p2_reg8, c->imm1.b.l );
}


void tl_op_RRBRR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_rr8(c, *c->p2_reg8, *c->p1_reg8 );
}


void tl_op_RRWIR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_rr16(c, *c->p2_reg16, c->imm1.b.l );
}


void tl_op_RRWRR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_rr16(c, *c->p2_reg16, *c->p1_reg8 );
}


void tl_op_RRLIR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_rr32(c, *c->p2_reg32, c->imm1.b.l );
}


void tl_op_RRLRR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_rr32(c, *c->p2_reg32, *c->p1_reg8 );
}


void tl_op_RRCBM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_rrc8(c, tl_RDMEM(c, c->ea2.d ), 1 ) );
}


void tl_op_RRCWM(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea2.d, tl_rrc16(c, tl_RDMEMW(c, c->ea2.d ), 1 ) );
}


void tl_op_RRCBIR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_rrc8(c, *c->p2_reg8, c->imm1.b.l );
}


void tl_op_RRCBRR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_rrc8(c, *c->p2_reg8, *c->p1_reg8 );
}


void tl_op_RRCWIR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_rrc16(c, *c->p2_reg16, c->imm1.b.l );
}


void tl_op_RRCWRR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_rrc16(c, *c->p2_reg16, *c->p1_reg8 );
}


void tl_op_RRCLIR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_rrc32(c, *c->p2_reg32, c->imm1.b.l );
}


void tl_op_RRCLRR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_rrc32(c, *c->p2_reg32, *c->p1_reg8 );
}


void tl_op_RRDRM(tlcs900_t *c)
{
	uint8_t   a = *c->p1_reg8 & 0x0f;
	uint8_t   b = tl_RDMEM(c, c->ea2.d );

	*c->p1_reg8 = ( *c->p1_reg8 & 0xf0 ) | ( b & 0x0f );
	tl_WRMEM(c, c->ea2.d, ( ( b & 0xf0 ) >> 4 ) | ( a << 4 ) );
	c->sr.b.l &= ~ ( FLAG_SF | FLAG_ZF | FLAG_HF | FLAG_VF | FLAG_NF | FLAG_CF );
	c->sr.b.l |= ( *c->p1_reg8 & FLAG_SF ) | ( *c->p1_reg8 ? 0 : FLAG_ZF );
	tl_parity8(c, *c->p1_reg8 );
}


void tl_op_SBCBMI(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_sbc8(c, tl_RDMEM(c, c->ea1.d ), c->imm2.b.l ) );
}


void tl_op_SBCBMR(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_sbc8(c, tl_RDMEM(c, c->ea1.d ), *c->p2_reg8 ) );
}


void tl_op_SBCBRI(tlcs900_t *c)
{
	*c->p1_reg8 = tl_sbc8(c, *c->p1_reg8, c->imm2.b.l );
}


void tl_op_SBCBRM(tlcs900_t *c)
{
	*c->p1_reg8 = tl_sbc8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_SBCBRR(tlcs900_t *c)
{
	*c->p1_reg8 = tl_sbc8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_SBCWMI(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_sbc16(c, tl_RDMEMW(c, c->ea1.d ), c->imm2.w.l ) );
}


void tl_op_SBCWMR(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_sbc16(c, tl_RDMEMW(c, c->ea1.d ), *c->p2_reg16 ) );
}


void tl_op_SBCWRI(tlcs900_t *c)
{
	*c->p1_reg16 = tl_sbc16(c, *c->p1_reg16, c->imm2.w.l );
}


void tl_op_SBCWRM(tlcs900_t *c)
{
	*c->p1_reg16 = tl_sbc16(c, *c->p1_reg16, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_SBCWRR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_sbc16(c, *c->p1_reg16, *c->p2_reg16 );
}


void tl_op_SBCLMR(tlcs900_t *c)
{
	tl_WRMEML(c, c->ea1.d, tl_sbc32(c, tl_RDMEML(c, c->ea1.d ), *c->p2_reg32 ) );
}


void tl_op_SBCLRI(tlcs900_t *c)
{
	*c->p1_reg32 = tl_sbc32(c, *c->p1_reg32, c->imm2.d );
}


void tl_op_SBCLRM(tlcs900_t *c)
{
	*c->p1_reg32 = tl_sbc32(c, *c->p1_reg32, tl_RDMEML(c, c->ea2.d ) );
}


void tl_op_SBCLRR(tlcs900_t *c)
{
	*c->p1_reg32 = tl_sbc32(c, *c->p1_reg32, *c->p2_reg32 );
}


void tl_op_SCCBR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_condition_true(c, c->op ) ? 1 : 0;
}


void tl_op_SCCWR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_condition_true(c, c->op ) ? 1 : 0;
}


void tl_op_SCF(tlcs900_t *c)
{
	c->sr.b.l &= ~ ( FLAG_HF | FLAG_NF );
	c->sr.b.l |= FLAG_CF;
}


void tl_op_SETBIM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_RDMEM(c, c->ea2.d ) | ( 1 << ( c->imm1.d & 0x07 ) ) );
}


void tl_op_SETBIR(tlcs900_t *c)
{
	*c->p2_reg8 = *c->p2_reg8 | ( 1 << ( c->imm1.d & 0x07 ) );
}


void tl_op_SETWIR(tlcs900_t *c)
{
	*c->p2_reg16 = *c->p2_reg16 | ( 1 << ( c->imm1.d & 0x0f ) );
}


void tl_op_SLABM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_sla8(c, tl_RDMEM(c, c->ea2.d ), 1 ) );
}


void tl_op_SLAWM(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea2.d, tl_sla16(c, tl_RDMEMW(c, c->ea2.d ), 1 ) );
}


void tl_op_SLABIR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_sla8(c, *c->p2_reg8, c->imm1.b.l );
}


void tl_op_SLABRR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_sla8(c, *c->p2_reg8, *c->p1_reg8 );
}


void tl_op_SLAWIR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_sla16(c, *c->p2_reg16, c->imm1.b.l );
}


void tl_op_SLAWRR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_sla16(c, *c->p2_reg16, *c->p1_reg8 );
}


void tl_op_SLALIR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_sla32(c, *c->p2_reg32, c->imm1.b.l );
}


void tl_op_SLALRR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_sla32(c, *c->p2_reg32, *c->p1_reg8 );
}


void tl_op_SLLBM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_sla8(c, tl_RDMEM(c, c->ea2.d ), 1 ) );
}


void tl_op_SLLWM(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea2.d, tl_sla16(c, tl_RDMEMW(c, c->ea2.d ), 1 ) );
}


void tl_op_SLLBIR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_sla8(c, *c->p2_reg8, c->imm1.b.l );
}


void tl_op_SLLBRR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_sla8(c, *c->p2_reg8, *c->p1_reg8 );
}


void tl_op_SLLWIR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_sla16(c, *c->p2_reg16, c->imm1.b.l );
}


void tl_op_SLLWRR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_sla16(c, *c->p2_reg16, *c->p1_reg8 );
}


void tl_op_SLLLIR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_sla32(c, *c->p2_reg32, c->imm1.b.l );
}


void tl_op_SLLLRR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_sla32(c, *c->p2_reg32, *c->p1_reg8 );
}


void tl_op_SRABM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_sra8(c, tl_RDMEM(c, c->ea2.d ), 1 ) );
}


void tl_op_SRAWM(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea2.d, tl_sra16(c, tl_RDMEMW(c, c->ea2.d ), 1 ) );
}


void tl_op_SRABIR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_sra8(c, *c->p2_reg8, c->imm1.b.l );
}


void tl_op_SRABRR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_sra8(c, *c->p2_reg8, *c->p1_reg8 );
}


void tl_op_SRAWIR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_sra16(c, *c->p2_reg16, c->imm1.b.l );
}


void tl_op_SRAWRR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_sra16(c, *c->p2_reg16, *c->p1_reg8 );
}


void tl_op_SRALIR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_sra32(c, *c->p2_reg32, c->imm1.b.l );
}


void tl_op_SRALRR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_sra32(c, *c->p2_reg32, *c->p1_reg8 );
}


void tl_op_SRLBM(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea2.d, tl_srl8(c, tl_RDMEM(c, c->ea2.d ), 1 ) );
}


void tl_op_SRLWM(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea2.d, tl_srl16(c, tl_RDMEMW(c, c->ea2.d ), 1 ) );
}


void tl_op_SRLBIR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_srl8(c, *c->p2_reg8, c->imm1.b.l );
}


void tl_op_SRLBRR(tlcs900_t *c)
{
	*c->p2_reg8 = tl_srl8(c, *c->p2_reg8, *c->p1_reg8 );
}


void tl_op_SRLWIR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_srl16(c, *c->p2_reg16, c->imm1.b.l );
}


void tl_op_SRLWRR(tlcs900_t *c)
{
	*c->p2_reg16 = tl_srl16(c, *c->p2_reg16, *c->p1_reg8 );
}


void tl_op_SRLLIR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_srl32(c, *c->p2_reg32, c->imm1.b.l );
}


void tl_op_SRLLRR(tlcs900_t *c)
{
	*c->p2_reg32 = tl_srl32(c, *c->p2_reg32, *c->p1_reg8 );
}


void tl_op_STCFBIM(tlcs900_t *c)
{
	if ( c->sr.b.l & FLAG_CF )
		tl_WRMEM(c, c->ea2.d, tl_RDMEM(c, c->ea2.d ) | ( 1 << ( c->imm1.b.l & 0x07 ) ) );
	else
		tl_WRMEM(c, c->ea2.d, tl_RDMEM(c, c->ea2.d ) & ~ ( 1 << ( c->imm1.b.l & 0x07 ) ) );
}


void tl_op_STCFBIR(tlcs900_t *c)
{
	if ( c->sr.b.l & FLAG_CF )
		*c->p2_reg8 |= ( 1 << ( c->imm1.b.l & 0x07 ) );
	else
		*c->p2_reg8 &= ~ ( 1 << ( c->imm1.b.l & 0x07 ) );
}


void tl_op_STCFBRM(tlcs900_t *c)
{
	if ( c->sr.b.l & FLAG_CF )
		tl_WRMEM(c, c->ea2.d, tl_RDMEM(c, c->ea2.d ) | ( 1 << ( *c->p1_reg8 & 0x07 ) ) );
	else
		tl_WRMEM(c, c->ea2.d, tl_RDMEM(c, c->ea2.d ) & ~ ( 1 << ( *c->p1_reg8 & 0x07 ) ) );
}


void tl_op_STCFBRR(tlcs900_t *c)
{
	if ( c->sr.b.l & FLAG_CF )
		*c->p2_reg8 |= ( 1 << ( *c->p1_reg8 & 0x07 ) );
	else
		*c->p2_reg8 &= ~ ( 1 << ( *c->p1_reg8 & 0x07 ) );
}


void tl_op_STCFWIR(tlcs900_t *c)
{
	if ( c->sr.b.l & FLAG_CF )
		*c->p2_reg16 |= ( 1 << ( c->imm1.b.l & 0x0f ) );
	else
		*c->p2_reg16 &= ~ ( 1 << ( c->imm1.b.l & 0x0f ) );
}


void tl_op_STCFWRR(tlcs900_t *c)
{
	if ( c->sr.b.l & FLAG_CF )
		*c->p2_reg16 |= ( 1 << ( *c->p1_reg8 & 0x0f ) );
	else
		*c->p2_reg16 &= ~ ( 1 << ( *c->p1_reg8 & 0x0f ) );
}


void tl_op_SUBBMI(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_sub8(c, tl_RDMEM(c, c->ea1.d ), c->imm2.b.l ) );
}


void tl_op_SUBBMR(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_sub8(c, tl_RDMEM(c, c->ea1.d ), *c->p2_reg8 ) );
}


void tl_op_SUBBRI(tlcs900_t *c)
{
	*c->p1_reg8 = tl_sub8(c, *c->p1_reg8, c->imm2.b.l );
}


void tl_op_SUBBRM(tlcs900_t *c)
{
	*c->p1_reg8 = tl_sub8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_SUBBRR(tlcs900_t *c)
{
	*c->p1_reg8 = tl_sub8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_SUBWMI(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_sub16(c, tl_RDMEMW(c, c->ea1.d ), c->imm2.w.l ) );
}


void tl_op_SUBWMR(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_sub16(c, tl_RDMEMW(c, c->ea1.d ), *c->p2_reg16 ) );
}


void tl_op_SUBWRI(tlcs900_t *c)
{
	*c->p1_reg16 = tl_sub16(c, *c->p1_reg16, c->imm2.w.l );
}


void tl_op_SUBWRM(tlcs900_t *c)
{
	*c->p1_reg16 = tl_sub16(c, *c->p1_reg16, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_SUBWRR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_sub16(c, *c->p1_reg16, *c->p2_reg16 );
}


void tl_op_SUBLMR(tlcs900_t *c)
{
	tl_WRMEML(c, c->ea1.d, tl_sub32(c, tl_RDMEML(c, c->ea1.d ), *c->p2_reg32 ) );
}


void tl_op_SUBLRI(tlcs900_t *c)
{
	*c->p1_reg32 = tl_sub32(c, *c->p1_reg32, c->imm2.d );
}


void tl_op_SUBLRM(tlcs900_t *c)
{
	*c->p1_reg32 = tl_sub32(c, *c->p1_reg32, tl_RDMEML(c, c->ea2.d ) );
}


void tl_op_SUBLRR(tlcs900_t *c)
{
	*c->p1_reg32 = tl_sub32(c, *c->p1_reg32, *c->p2_reg32 );
}


void tl_op_SWI(tlcs900_t *c)
{
	c->xssp.d -= 4;
	tl_WRMEML(c, c->xssp.d, c->pc.d );
	c->xssp.d -= 2;
	tl_WRMEMW(c, c->xssp.d, c->sr.w.l );
	c->pc.d = tl_RDMEML(c, 0x00ffff00 + 4 * c->imm1.b.l );
	c->prefetch_clear = true;
}


void tl_op_SWI900(tlcs900_t *c)
{
	c->xssp.d -= 4;
	tl_WRMEML(c, c->xssp.d, c->pc.d );
	c->xssp.d -= 2;
	tl_WRMEMW(c, c->xssp.d, c->sr.w.l );
	c->pc.d = 0x00008000 + 0x10 * c->imm1.b.l;
	c->prefetch_clear = true;
}


void tl_op_TSETBIM(tlcs900_t *c)
{
	uint8_t   b = 1 << ( c->imm1.b.l & 0x07 );
	uint8_t   a = tl_RDMEM(c, c->ea2.d );

	c->sr.b.l &= ~ ( FLAG_ZF | FLAG_NF );
	c->sr.b.l |= ( ( a & b ) ? 0 : FLAG_ZF ) | FLAG_HF;
	tl_WRMEM(c, c->ea2.d, a | b );
}


void tl_op_TSETBIR(tlcs900_t *c)
{
	uint8_t   b = 1 << ( c->imm1.b.l & 0x07 );

	c->sr.b.l &= ~ ( FLAG_ZF | FLAG_NF );
	c->sr.b.l |= ( ( *c->p2_reg8 & b ) ? 0 : FLAG_ZF ) | FLAG_HF;
	*c->p2_reg8 |= b;
}


void tl_op_TSETWIR(tlcs900_t *c)
{
	uint16_t  b = 1 << ( c->imm1.b.l & 0x0f );

	c->sr.b.l &= ~ ( FLAG_ZF | FLAG_NF );
	c->sr.b.l |= ( ( *c->p2_reg16 & b ) ? 0 : FLAG_ZF ) | FLAG_HF;
	*c->p2_reg16 |= b;
}


void tl_op_UNLK(tlcs900_t *c)
{
	c->xssp.d = *c->p1_reg32;
	*c->p1_reg32 = tl_RDMEML(c, c->xssp.d );
	c->xssp.d += 4;
}


void tl_op_XORBMI(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_xor8(c, tl_RDMEM(c, c->ea1.d ), c->imm2.b.l ) );
}


void tl_op_XORBMR(tlcs900_t *c)
{
	tl_WRMEM(c, c->ea1.d, tl_xor8(c, tl_RDMEM(c, c->ea1.d ), *c->p2_reg8 ) );
}


void tl_op_XORBRI(tlcs900_t *c)
{
	*c->p1_reg8 = tl_xor8(c, *c->p1_reg8, c->imm2.b.l );
}


void tl_op_XORBRM(tlcs900_t *c)
{
	*c->p1_reg8 = tl_xor8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_XORBRR(tlcs900_t *c)
{
	*c->p1_reg8 = tl_xor8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_XORWMI(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_xor16(c, tl_RDMEMW(c, c->ea1.d ), c->imm2.w.l ) );
}


void tl_op_XORWMR(tlcs900_t *c)
{
	tl_WRMEMW(c, c->ea1.d, tl_xor16(c, tl_RDMEMW(c, c->ea1.d ), *c->p2_reg16 ) );
}


void tl_op_XORWRI(tlcs900_t *c)
{
	*c->p1_reg16 = tl_xor16(c, *c->p1_reg16, c->imm2.w.l );
}


void tl_op_XORWRM(tlcs900_t *c)
{
	*c->p1_reg16 = tl_xor16(c, *c->p1_reg16, tl_RDMEMW(c, c->ea2.d ) );
}


void tl_op_XORWRR(tlcs900_t *c)
{
	*c->p1_reg16 = tl_xor16(c, *c->p1_reg16, *c->p2_reg16 );
}


void tl_op_XORLMR(tlcs900_t *c)
{
	tl_WRMEML(c, c->ea1.d, tl_xor32(c, tl_RDMEML(c, c->ea1.d ), *c->p2_reg32 ) );
}


void tl_op_XORLRI(tlcs900_t *c)
{
	*c->p1_reg32 = tl_xor32(c, *c->p1_reg32, c->imm2.d );
}


void tl_op_XORLRM(tlcs900_t *c)
{
	*c->p1_reg32 = tl_xor32(c, *c->p1_reg32, tl_RDMEML(c, c->ea2.d ) );
}


void tl_op_XORLRR(tlcs900_t *c)
{
	*c->p1_reg32 = tl_xor32(c, *c->p1_reg32, *c->p2_reg32 );
}


void tl_op_XORCFBIM(tlcs900_t *c)
{
	tl_xorcf8(c, c->imm1.b.l, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_XORCFBIR(tlcs900_t *c)
{
	tl_xorcf8(c, c->imm1.b.l, *c->p2_reg8 );
}


void tl_op_XORCFBRM(tlcs900_t *c)
{
	tl_xorcf8(c, *c->p1_reg8, tl_RDMEM(c, c->ea2.d ) );
}


void tl_op_XORCFBRR(tlcs900_t *c)
{
	tl_xorcf8(c, *c->p1_reg8, *c->p2_reg8 );
}


void tl_op_XORCFWIR(tlcs900_t *c)
{
	tl_xorcf16(c, c->imm1.b.l, *c->p2_reg16 );
}


void tl_op_XORCFWRR(tlcs900_t *c)
{
	tl_xorcf16(c, *c->p1_reg8, *c->p2_reg16 );
}


void tl_op_ZCF(tlcs900_t *c)
{
	c->sr.b.l &= ~ ( FLAG_NF | FLAG_CF );
	c->sr.b.l |= ( ( c->sr.b.l & FLAG_ZF ) ? 0 : FLAG_CF );
}


