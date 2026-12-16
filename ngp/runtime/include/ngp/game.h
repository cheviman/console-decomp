/**
 *    Name:        game.h
 *    Description: what a Neo Geo Pocket Color game's decompiled C (console-decomp's tlcs900/emit.py, through
 *                 arcade-decomp's decompiler) reads, writes and calls: the memories by address, the console's
 *                 bus, the pointers within a page, the runtime's effects and the core's helpers
 *    Version:     0.3.0
 *    Created:     29-11-2026
 *    Modified:    10-12-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The work RAM (004000-006FFF) is the board's (ngp/machine.h): a variable is an lvalue over its bytes,
 *    RAM8/RAM16/RAM32 at its address, the lowest byte first as the TLCS-900/H keeps them (so the host must be
 *    little-endian, as every platform the ports build for is); ngp/ram.h says what an address outside it does.
 *    AS and AT read a part of a variable as its own width: AS16(x) its first two bytes, AT8(x, 1) its second. The cartridge's and the BIOS's data are the
 *    game's assets, loaded as it starts (ngp_game_load_data): a table by its name, any other place by its address
 *    through the index of the pieces (DATA8..., data_at); the cartridge's save area is the board's, read over its
 *    bus. Neither a cartridge nor a BIOS dump is read; the BIOS's four tables the program reads (the system calls'
 *    routines, the interrupts' vectors, the levels' registers, a system call's return) are the game's C, by names
 *    (ngp_code_tables), and the assets have nothing of the BIOS's space. Every other address (the TMP95C061's registers,
 *    the board's I/O, the Z80's RAM, the K2GE, an address the code works out) goes over the board's bus,
 *    ngp_read8 and ngp_write8, a word or a long a byte at a time, the lowest address first, as MAME's 8-bit space
 *    splits them: those reads and writes do things. LINKED, PAGE_ADD and IN_PAGE are the original's pointers
 *    moved within their 64 KB or 256-byte page.
 *
 *    The effects are the runtime's (game.c): the program's waits (a frame wait, HALT), where the time passes
 *    and the interrupts come; the SR's changes the core checks the interrupts after (EI, LDF, POP SR, a system
 *    call's RETI); an object's end, which comes back out of the object loop's call; and the jumps and calls
 *    through a register to code no scenario went to, which stop the program.
 */
#ifndef NGP_GAME_H
#define NGP_GAME_H

#include "ngp/copies.h"
#include "ngp/hardware.h"                        /* the hardware's interface */
#include "ngp/machine.h"
#include "ngp/ram.h"                             /* ram_at */
#include "ngp/tlcs900_lifted.h"
#include "ngp/tmp95c061.h"

#include <setjmp.h>                              /* ngp_restart_point */
#include <stddef.h>
#include <stdint.h>

/* Before what a function that never comes back returns (void). The call is still made: the compiler only takes it
   that nothing after it runs */
#ifdef _MSC_VER
#define NGP_NORETURN __declspec(noreturn)
#else
#define NGP_NORETURN __attribute__((noreturn))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- memory by address (the work RAM's is ngp/ram.h's ram_at) ---- */

/* The program's data: the byte at an address of the cartridge's space or of the BIOS's, as the game loaded it
   from its assets (ngp/data_assets.h: the piece that holds it, through the index of the pieces' addresses), or,
   in the cartridge's save area and at the flash's IDs, what the board holds there now (ngp_cartridge_place). The
   address is what the program works out or keeps in its state, its identity; a byte no piece holds stops the
   program (game.c). A table symbols.txt names is read by its name instead (TABLE8..., the registry below) */
const uint8_t *data_at(uint32_t address);

static inline uint32_t data8(uint32_t address)
{
	return *data_at(address);
}

static inline uint32_t data16(uint32_t address)
{
	return data8(address) | (data8(address + 1) << 8);
}

static inline uint32_t data32(uint32_t address)
{
	return data16(address) | (data16(address + 2) << 16);
}

#define RAM8(address)   (*(uint8_t *)ram_at(address))
#define RAM16(address)  (*(uint16_t *)(void *)ram_at(address))
#define RAM32(address)  (*(uint32_t *)(void *)ram_at(address))
#define RAM8S(address)  (*(int8_t *)(void *)ram_at(address))       /* (a signed variable's) */
#define RAM16S(address) (*(int16_t *)(void *)ram_at(address))
#define RAM32S(address) (*(int32_t *)(void *)ram_at(address))
#define DATA8(address)   ((uint8_t)data8(address))
#define DATA16(address)  ((uint16_t)data16(address))
#define DATA32(address)  data32(address)
#define DATA8S(address)  ((int8_t)data8(address))
#define DATA16S(address) ((int16_t)data16(address))
#define DATA32S(address) ((int32_t)data32(address))

/* The tables the program reads by name (the game's table.c: game_tables): each one's pointer, which the runtime
   sets as the game starts to a copy of the piece of that name and of the pieces that follow it without a gap
   (ngp_game_load_data). NAME is its first element (or its elements, NAME[i]: C reads the copy, and nothing looks at
   where it ends, so that is only for an index known to be inside the table). TABLE8(NAME, offset) is the byte at
   'offset' bytes from its start, read by its address (data_at) and not from the copy: past the table it is the
   program's byte there, or the program stops. With NGP_RAM_GUARD the copy is its own piece alone, and the first byte
   read past it stops the program (ngp/ram.h) */
typedef struct
{
	const char *name;
	uint32_t address;                            /* where the program has it: which piece of the assets it is */
	const void **data;
} game_table;

extern const game_table game_tables[];
extern const size_t game_table_count;

/* The BIOS's tables the program reads after the BIOS hands over to it (BiosCallTable, BiosVectors, BiosIntLvRegs,
   SysCallRetAddr): the game's table.c defines each one as an array of C values, every element a name (a routine's
   NAME_ADDRESS, a register's name, a variable's NAME_ADDRESS), as wide as the BIOS has it. data_at (so DATA8..32 and
   TABLE8..32) and the board's reads of the BIOS's space serve a byte inside one of them from it, little-endian, built
   once; every other byte of the BIOS's space is no program's data. 'size' is the width of an element in bytes (1, 2 or
   4), 'values' the array of that many bits' integers. A table of routines (the vectors, the system calls) has instead
   'routines': each element the number of a row of ngp_game_code, whose address is the element's value (the row of a
   BIOS entry the C has no function for has none). A game that has none defines none (a weak default of 0) */
typedef struct
{
	const char *name;
	uint32_t address;                            /* where the BIOS has it */
	unsigned size;
	size_t count;
	const void *values;
	const uint16_t *routines;                    /* or NULL: 'values' */
} ngp_code_table;

extern const ngp_code_table ngp_code_tables[];
extern const size_t ngp_code_table_count;

/* (the table's address by its name: NAME itself is a macro over the copy) */
#define TABLE8(table, offset)  data8(table##_ADDRESS + (uint32_t)(offset))
#define TABLE16(table, offset) data16(table##_ADDRESS + (uint32_t)(offset))
#define TABLE32(table, offset) data32(table##_ADDRESS + (uint32_t)(offset))

/* Loads the game's data from FOLDER (its assets: FOLDER/pieces, ngp/data_assets.h) and sets every table of the
   registry, and has the board serve the cartridge's and the BIOS's spaces from them (ngp_game_board_data), with
   no dump plugged in: NULL, or what failed */
const char *ngp_game_load_data(const char *folder);

/* The board's hooks for that (a host that clears them calls it again): data_at, 'missing', which ends the run by the
   host's fault, and 'running' (the function that started last, when the C was written with --trace-functions) */
void ngp_game_board_data(void);

#define AS8(x)          (*(uint8_t *)(void *)&(x))
#define AS16(x)         (*(uint16_t *)(void *)&(x))
#define AS32(x)         (*(uint32_t *)(void *)&(x))
#define AT8(x, offset)  (*(uint8_t *)((uint8_t *)(void *)&(x) + (offset)))
#define AT16(x, offset) (*(uint16_t *)(void *)((uint8_t *)(void *)&(x) + (offset)))
#define AT32(x, offset) (*(uint32_t *)(void *)((uint8_t *)(void *)&(x) + (offset)))

#define LINKED(base, link)     ((((uint32_t)(base)) & 0xFFFF0000u) | (uint16_t)(link))
#define PAGE_ADD(base, offset) ((((uint32_t)(base)) & 0xFFFF0000u) | (uint16_t)((uint32_t)(base) + (uint32_t)(offset)))
#define IN_PAGE(base, low)     ((((uint32_t)(base)) & 0xFFFFFF00u) | (uint8_t)(low))

/* ---- the console's bus ---- */

static inline uint32_t ngp_read16(uint32_t address)
{
	const uint32_t low = ngp_read8(address);
	return low | ((uint32_t)ngp_read8(address + 1) << 8);
}

static inline uint32_t ngp_read32(uint32_t address)
{
	const uint32_t low = ngp_read16(address);
	return low | (ngp_read16(address + 2) << 16);
}

static inline void ngp_write16(uint32_t address, uint32_t data)
{
	ngp_write8(address, (uint8_t)data);
	ngp_write8(address + 1, (uint8_t)(data >> 8));
}

static inline void ngp_write32(uint32_t address, uint32_t data)
{
	ngp_write16(address, (uint16_t)data);
	ngp_write16(address + 2, (uint16_t)(data >> 16));
}

/* ---- the game's code by address (its table.c) ---- */

typedef struct
{
	uint32_t address;
	void (*function)(void);
} ngp_code_entry;

extern const ngp_code_entry ngp_game_code[];     /* the interrupts' handlers and the objects' routines */
extern const unsigned ngp_game_code_count;
void ngp_game_entry(const uint32_t *hand_over);  /* the function the BIOS hands over to */
extern uint32_t *const ngp_game_scratch[];       /* the registers the objects' routines leave to each other, */
extern const unsigned ngp_game_scratch_count;    /* which an interrupt's handler puts back as it ends */

/* ---- the host's side (game.c) ---- */

typedef struct
{
	ngp_tmp95c061 *chip;                         /* the TMP95C061's devices: the interrupts' choice, the DMA */
	void (*step)(void);                          /* a step of a wait: the time passes */
	void (*fault)(const char *what, uint32_t address);    /* the program left its path: it does not return */
	void (*trace)(uint32_t address);             /* (optional) a function started (decompile --trace-functions) */
	void (*power_off)(void);                     /* the console went off: the run ends, and it does not return */
} ngp_game_host;

extern ngp_game_host ngp_game;
/* the counts: interrupts taken, waits' steps, objects ended */
extern uint64_t ngp_game_interrupts, ngp_game_steps, ngp_game_objects_ended;
/* the frame the console went off in, which was running and whose end never comes (0: it did not). A host that runs a
   game again sets it to 0 */
extern uint64_t ngp_game_power_off_frame;

/* (a check of the check) The C's copy of code number 'number' (1 the first; 0 none) goes wrong: it is not made, or
   with 'late' it is made after the end of the frame. 'gone_wrong' says that it came to that. The host calls
   ngp_game_frame_ended after each frame's end (its hashes taken) */
typedef struct
{
	uint64_t number, calls;
	int late, gone_wrong;
	uint32_t to, length;                         /* the late one, while it waits (length 0: none does) */
} ngp_wrong_copy;

extern ngp_wrong_copy ngp_game_wrong_copy;
void ngp_game_frame_ended(void);

/* Takes its two arguments, a number from 1 on, and "missing" or "late": 1, or 0 when they are others */
int ngp_game_take_wrong_copy(const char *number, const char *how);

/* ---- the runtime's effects (game.c) ---- */

void call_code(uint32_t address);                /* the object loop's call of the object's routine */

/* The SR's bits but the flags (the IFF, the RFP, the system mode, F's bits 3 and 5), and F''s bits 3 and 5:
   the program's context, which the runtime's interrupts share */
extern uint32_t sr_rest, f_alt_rest;
/* The SP of the functions whose stack stays in memory, which the host sets from the hand-over (the game's table.c
   defines it); and XIZ, the object running, which the game's C keeps in its own type: its address, set and read
   through the functions table.c gives */
extern uint32_t memory_sp;
void ngp_game_set_object(uint32_t address);
uint32_t ngp_game_object(void);

void ngp_frame_wait(void);
void ngp_halt(void);
void ngp_object_end(void);
/* The program's restart: the SP set back to where the entry left it and a jump to the entry (Sonic Pocket Adventure's
   A + B + Option, CheckGameReset). The runtime comes back out of every function the program is in, to the mark the
   entry (the game's table.c) sets with setjmp(ngp_restart_point), which runs the entry again (what the entry takes
   of the registers is the generation's to settle: Sonic Pocket Adventure's only pushes XHL3 into RAM it clears) */
extern jmp_buf ngp_restart_point;
extern uint64_t ngp_game_restarts;               /* the count of them */
void ngp_restart_marked(void);                   /* the entry's mark is set: ngp_restart can go back to it */
NGP_NORETURN void ngp_restart(void);
void ngp_swi(unsigned number, uint32_t next);
void ngp_ei(unsigned level);                     /* EI (the C sets the IFF): the check comes after the next instruction */
void ngp_check(void);                             /* that check (MAME's before an instruction) */
void ngp_reti(void);                              /* a system call's RETI put the SR back: likewise */
void ngp_sr_written(void);
/* Where the program copies a piece of its code to the work RAM: the C has that code as functions, and none of its
   bytes. Leaves 'length' zeros at 'to' and counts the copy (ngp/copies.h), with no time and nothing on the bus. A
   place that is not all in the work RAM stops the program, and so does a copy --copied-code does not give */
void ngp_code_copied(uint32_t to, uint32_t length);
void ngp_unknown_call(uint32_t address, uint32_t at);
void ngp_trace_function(uint32_t address);       /* (a build for the checks) */

/* These three never come back, in any build. The first two end the run through the host's fault; if there is none, or
   it comes back, the process ends there, with status 3. A switch's index that no scenario gave: */
NGP_NORETURN void ngp_invalid_jump(uint32_t address);
/* the same, at the end of a function that returns a value and ends in a switch over such an index: */
NGP_NORETURN void ngp_unreachable(void);
/* and the console goes off (the BIOS's shutdown and its sleep), which is the host's: */
NGP_NORETURN void ngp_power_off(void);

/* The name the decompiler's writer prints for ngp_unreachable. C23's stddef.h has a macro of that name, which tells
   the compiler that it is never reached, so that nothing would stop there: this takes its place (the stddef.h
   that has it is the one above, and defines it once). In C++ it is no macro, but a name of std's */
#ifndef __cplusplus
#undef unreachable
#define unreachable() ngp_unreachable()
#endif

uint32_t ngp_control_read8(unsigned number);
uint32_t ngp_control_read16(unsigned number);
uint32_t ngp_control_read32(unsigned number);
void ngp_control_write8(unsigned number, uint32_t value);
void ngp_control_write16(unsigned number, uint32_t value);
void ngp_control_write32(unsigned number, uint32_t value);

#ifdef __cplusplus
}
#endif

#endif
