/**
 *    Name:        copies.h
 *    Description: the pieces of its code a program copies into the work RAM, for a check's state hash
 *                 (--copied-code): the copies made, and in the reference which bytes they left there
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    A decompiled game has that code as C and not its bytes, so where the original copies them (an LDIR) the C calls
 *    ngp_code_copied (ngp/game.h), which leaves zeros there. --copied-code PC TO LENGTH, again for each copy, gives
 *    the state's hash of the original and of the C the same meaning, with every byte in it:
 *    - the original (MAME's core): a byte whose last write was that copy's (by the instruction at PC, in the
 *      LENGTH bytes from TO) is hashed as 0. Any other write makes it a byte as the others: another instruction's,
 *      the BIOS's, the micro DMA's, an interrupt's push, a controls script's poke (ngp_copy_marks).
 *    - the C: its bytes as they are, zeros until something writes there.
 *    - both: then how many copies have been made and a hash of which, in order (ngp_copies_hash). The zeros alone
 *      do not say that a copy was made: the bytes may be 0 already (a copy where there was one is).
 *    Without the option the hash has none of it, in any of them. All three programs take the option by this code.
 */
#ifndef NGP_COPIES_H
#define NGP_COPIES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NGP_COPIES       8             /* at most, of each */
#define NGP_COPIES_TEXT  512           /* what a text takes, at most */
#define NGP_COPY_NO_PC   0xFFFFFFFFu   /* a write that is no instruction's */

/* A copy as the option gives it */
typedef struct ngp_copy
{
	uint32_t pc;                     /* the instruction that makes it */
	uint32_t to, length;             /* where, upwards from 'to', and how many bytes */
} ngp_copy;

/* (zeroed: no option, no copies) */
typedef struct ngp_copies
{
	unsigned count;                  /* the option's */
	ngp_copy copy[NGP_COPIES];
	uint64_t total;                  /* the copies made: how many, the hash of which and in what order, */
	uint64_t order;
	unsigned kinds;                  /* and how many of each place and length, in the order of those */
	struct { uint32_t to, length; uint64_t times; } made[NGP_COPIES];
} ngp_copies;

/* The run's: ngp_code_copied counts here the C's copies, and the reference the original's */
extern ngp_copies ngp_code_copies;

/* Adds the copy of an option's three arguments, PC and TO hexadecimal addresses, LENGTH a decimal number of bytes:
   NULL, or what is wrong with them (and nothing is added) */
const char *ngp_copies_add(ngp_copies *copies, const char *pc, const char *to, const char *length);

/* A run starts: no copy made yet (the option stays) */
void ngp_copies_start(ngp_copies *copies);

/* A whole copy of 'length' bytes to 'to' was made: NULL, or what is wrong (the option is given and has no such copy;
   more different ones than there is room for), and then it is not counted */
const char *ngp_copies_made(ngp_copies *copies, uint32_t to, uint32_t length);

/* The state's hash, gone on with the copies made when the option is given (else as it is) */
uint64_t ngp_copies_hash(const ngp_copies *copies, uint64_t hash);

/* For the end of a run, the same text from the same copies: "6E00 (98) 1, 6E00 (115) 4: 5 copies, 558 bytes, order
   0123456789abcdef", or "none" */
void ngp_copies_made_text(const ngp_copies *copies, char *text, size_t size);

/* And the option: "3F1F54 to 6E00 (115), ...", or "not given" */
void ngp_copies_option_text(const ngp_copies *copies, char *text, size_t size);

/* ---- the reference's: whose the last write of each byte was ---- */

/* (zeroed: none copied) */
typedef struct ngp_copy_marks
{
	uint8_t by[0x3000];              /* 004000-006FFF: which copy of the option wrote it last (1 the first), or 0 */
	uint32_t next[NGP_COPIES];       /* how many bytes of each copy the one under way has made */
	uint64_t times[NGP_COPIES];      /* each one's whole copies, */
	uint64_t put_back[NGP_COPIES];   /* and how many times a byte it had left was written by something else */
	uint64_t unlike;                 /* writes of the work RAM by those instructions that are not the option's copies
	                                    (elsewhere, or out of order), and the first one's address: the option is wrong */
	uint32_t first_unlike;
} ngp_copy_marks;

/* A byte of the work RAM (004000-006FFF; another address does nothing) was written, by the instruction at 'pc' or by
   none (NGP_COPY_NO_PC): marks it, and counts the copy in 'copies' when it was its last byte */
void ngp_copy_marks_write(ngp_copy_marks *marks, ngp_copies *copies, uint32_t pc, uint32_t address);

/* How many bytes are copies' now: those hashed as 0 */
unsigned ngp_copy_marks_bytes(const ngp_copy_marks *marks);

/* The work RAM's 3000h bytes 'ram' in 'out', those bytes 0 */
void ngp_copy_marks_take(const ngp_copy_marks *marks, const uint8_t *ram, uint8_t *out);

#ifdef __cplusplus
}
#endif

#endif
