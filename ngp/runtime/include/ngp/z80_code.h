/**
 *    Name:        z80_code.h
 *    Description: the Z80 driver's code in the RAM both CPUs share, for a check's hashes (ngpref --z80-code): which of
 *                 its bytes are there as the program's copy of the driver left them
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    A game's assets have its Z80 driver with zeros in place of its code, which is C, so after the program copies the
 *    driver the decompiled game's RAM has zeros where the original's has code. The extractor says where they are, in
 *    a file of a pair a line, FIRST LAST (the Z80's addresses, hexadecimal, both in it; '#' starts a comment), with
 *    none of the code. Those are the places. On the original's side, a byte in one of them whose last write was by the
 *    program's copy (the instruction at PC) is hashed as 0. Any other write makes it a byte as the others: another
 *    instruction's, the Z80's, the BIOS's, the micro DMA's, an interrupt's push, a controls script's poke. The
 *    copy's other bytes, the driver's data, are hashed as they are. The decompiled side hashes its RAM as it is.
 *
 *    A file with no places (assets that have the code again) changes nothing. What this cannot see: a second copy
 *    that is missing or is made late, when the bytes out of the places are what they were.
 */
#ifndef NGP_Z80_CODE_H
#define NGP_Z80_CODE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NGP_Z80_RAM 0x1000u

/* (zeroed: no option, nothing copied) */
typedef struct ngp_z80_code
{
	int given;                       /* the option */
	uint32_t pc;                     /* the copy's instruction */
	unsigned ranges, bytes;          /* the places, and the bytes in them */
	uint64_t put_back;               /* how many times a byte of the copy's was written by something else */
	uint8_t in[NGP_Z80_RAM];         /* 1: in a place */
	uint8_t copied[NGP_Z80_RAM];     /* 1: the copy wrote it last */
} ngp_z80_code;

/* The option's two arguments, PC (hexadecimal) and the file of the places, in a zeroed 'code': NULL, or what is wrong
   with them (and nothing is taken) */
const char *ngp_z80_code_load(ngp_z80_code *code, const char *pc, const char *path);

/* A byte of the RAM was written ('offset' from its start; past its end, nothing), by the instruction at 'pc' or by
   anything that is none of the TLCS-900/H's (NGP_COPY_NO_PC, ngp/copies.h) */
void ngp_z80_code_write(ngp_z80_code *code, uint32_t pc, uint32_t offset);

/* How many bytes are the copy's now: those hashed as 0 */
unsigned ngp_z80_code_copied(const ngp_z80_code *code);

/* The RAM's 1000h bytes 'ram' in 'out', those bytes 0 */
void ngp_z80_code_take(const ngp_z80_code *code, const uint8_t *ram, uint8_t *out);

#ifdef __cplusplus
}
#endif

#endif
