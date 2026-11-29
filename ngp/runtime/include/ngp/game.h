/**
 *    Name:        game.h
 *    Description: what a Neo Geo Pocket Color game's decompiled C (console-decomp's tlcs900/emit.py, through
 *                 arcade-decomp's decompiler) reads, writes and calls: the memories by address, the console's
 *                 bus, the pointers within a page, the runtime's effects and the core's helpers
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The work RAM (004000-006FFF) is the board's (ngp/machine.h): a variable is an lvalue over its bytes,
 *    RAM8/RAM16/RAM32 at its address, the lowest byte first as the TLCS-900/H keeps them (so the host must be
 *    little-endian, as every platform the ports build for is). AS and AT read a part of a variable as its own
 *    width: AS16(x) its first two bytes, AT8(x, 1) its second byte. The cartridge's and the BIOS's data are the
 *    game's assets, loaded as it starts (ngp_game_load_data): a table by its name, any other place by its address
 *    through the index of the pieces (DATA8..., data_at); the cartridge's save area is the board's, read over its
 *    bus. Neither a cartridge nor a BIOS dump is read. Every other address (the TMP95C061's registers,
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

#include "ngp/machine.h"
#include "ngp/tlcs900_lifted.h"
#include "ngp/tmp95c061.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- memory by address ---- */

static inline uint8_t *ram_at(uint32_t address)
{
	return &ngp_board.main_ram[(address & 0xFFFFFFu) - 0x4000u];
}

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
   (ngp_game_load_data). NAME is its first element (or its elements, NAME[i]); TABLE8(NAME, offset) a byte at
   'offset' bytes into it, read at another width than its elements' */
typedef struct
{
	const char *name;
	uint32_t address;                            /* where the program has it: which piece of the assets it is */
	const void **data;
} game_table;

extern const game_table game_tables[];
extern const size_t game_table_count;

static inline uint32_t table8(const void *data, uint32_t offset)
{
	return ((const uint8_t *)data)[offset];
}

static inline uint32_t table16(const void *data, uint32_t offset)
{
	return table8(data, offset) | table8(data, offset + 1u) << 8;
}

static inline uint32_t table32(const void *data, uint32_t offset)
{
	return table16(data, offset) | table16(data, offset + 2u) << 16;
}

/* (the table's pointer by its name: NAME itself is a macro over it) */
#define TABLE8(table, offset)  table8(table##_data, (uint32_t)(offset))
#define TABLE16(table, offset) table16(table##_data, (uint32_t)(offset))
#define TABLE32(table, offset) table32(table##_data, (uint32_t)(offset))

/* Loads the game's data from FOLDER (its assets: FOLDER/pieces, ngp/data_assets.h) and sets every table of the
   registry, and has the board serve the cartridge's and the BIOS's spaces from them (ngp_hooks.data_at), with
   no dump plugged in: NULL, or what failed */
const char *ngp_game_load_data(const char *folder);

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
} ngp_game_host;

extern ngp_game_host ngp_game;
/* the counts: interrupts taken, waits' steps, objects ended */
extern uint64_t ngp_game_interrupts, ngp_game_steps, ngp_game_objects_ended;

/* ---- the runtime's effects (game.c) ---- */

void call_code(uint32_t address);                /* the object loop's call of the object's routine */

/* The SR's bits but the flags (the IFF, the RFP, the system mode, F's bits 3 and 5), and F''s bits 3 and 5:
   the program's context, which the runtime's interrupts share */
extern uint32_t sr_rest, f_alt_rest;
/* XIZ (the object running), XIY (which the objects' routines leave to each other) and the SP of the functions
   whose stack stays in memory: the other registers the whole program shares, which the host sets from the
   hand-over (the game's table.c defines them) */
extern uint32_t xiz, xiy, memory_sp;

void ngp_frame_wait(void);
void ngp_halt(void);
void ngp_object_end(void);
void ngp_swi(unsigned number, uint32_t next);
void ngp_ei(unsigned level);                     /* EI (the C sets the IFF): the check comes after the next instruction */
void ngp_check(void);                             /* that check (MAME's before an instruction) */
void ngp_reti(void);                              /* a system call's RETI put the SR back: likewise */
void ngp_sr_written(void);
void ngp_unknown_call(uint32_t address, uint32_t at);
void unreachable(void);
void ngp_trace_function(uint32_t address);       /* (a build for the checks) */                         /* a switch's index no scenario gave: stops the program */
void ngp_invalid_jump(uint32_t address);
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
