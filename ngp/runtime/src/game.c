/**
 *    Name:        game.c
 *    Description: what a Neo Geo Pocket Color game's decompiled C calls (ngp/game.h): the waits, where the time
 *                 passes and the interrupts are taken; the SR's changes; the object loop's call and an object's
 *                 end; the program's restart; LDC's control registers; the faults
 *    Version:     0.3.0
 *    Created:     29-11-2026
 *    Modified:    10-12-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The interrupt taken is tmp95c061.cpp's tlcs900_check_irqs (MAME 0.289) with the runtime chip's choice
 *    (ngp_tmp95c061_pending), as ngp/program.c takes it for the function form: the SR's IFF set to the level
 *    the chip gives, the handler the BIOS's vector names called as a C function, and the SR put back when it
 *    comes back (its RETI). The C has no stack for the PC and the SR the CPU pushes: the handler's C returns to
 *    the code it interrupted, and the SR is kept here. Interrupts are checked where MAME's core would check them
 *    first after the time passed or the SR changed: after a wait's step, in HALT, after EI and a write of the SR.
 *
 *    The program's data is the game's assets (ngp/data_assets.h: FOLDER/pieces, the pieces its extractor writes),
 *    loaded once (ngp_game_load_data): a table the C reads by name (table.c's registry) is a copy of the piece of
 *    its name and of the pieces that follow it without a gap; an address the program works out or keeps is
 *    resolved through the index of the pieces (data_at); and the board serves the cartridge's and the BIOS's
 *    spaces from them, for the C's reads through the bus (hooks.data_at), with no dump plugged in. The save area
 *    and the flash's IDs stay the board's. The BIOS's four tables the program reads are not the assets': the game's
 *    table.c defines them (ngp_code_tables, by names), and a read inside one is served from them first.
 */

#include "ngp/game.h"

#include "ngp/console.h"
#include "ngp/data_assets.h"

#include <setjmp.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

ngp_game_host ngp_game;
uint64_t ngp_game_interrupts, ngp_game_steps, ngp_game_objects_ended;
uint64_t ngp_game_power_off_frame;

/* The program left its path: the host's fault ends the run, and if it does not, this ends the process */
static NGP_NORETURN void stop(const char *what, uint32_t address)
{
	if (ngp_game.fault)
		ngp_game.fault(what, address);
	fflush(NULL);
	fprintf(stderr, "The program left its path (%s, at %06X), and the host did not end the run\n", what,
		(unsigned)address);
	fflush(stderr);
	_Exit(3);
}

/* MAME's m_check_irqs as the core sets it (EI, RETI, a write of the SR); the chip has its own */
static int check_irqs;

static void (*find(uint32_t address))(void)
{
	unsigned low = 0, high = ngp_game_code_count;

	address &= 0xFFFFFFu;
	while (low < high)
	{
		const unsigned middle = (low + high) / 2;
		if (ngp_game_code[middle].address < address)
			low = middle + 1;
		else
			high = middle;
	}
	if (low < ngp_game_code_count && ngp_game_code[low].address == address)
		return ngp_game_code[low].function;
	return NULL;
}

/* The handler at the BIOS's vector, run as the CPU runs it: the SR's IFF to 'level' (or kept, for the NMI),
   and the SR put back when it returns */
static void run_handler(uint32_t vector, int level)
{
	const uint32_t saved = sr_rest;
	const uint32_t address = DATA32(0xFFFF00u + vector) & 0xFFFFFFu;
	void (*handler)(void) = find(address);

	if (!handler)
	{
		ngp_game.fault("an interrupt's handler no function starts at", address);
		return;
	}
	uint32_t kept[16];
	unsigned index;

	/* (the handler pushes the registers it uses and pops them before its RETI: the ones the C keeps as global
	   variables come back here) */
	for (index = 0; index < ngp_game_scratch_count && index < 16; index++)
		kept[index] = *ngp_game_scratch[index];
	if (level != NGP_TMP95C061_KEEP_IFF)
		sr_rest = (sr_rest & 0x8FFFu) | ((uint32_t)level << 12);
	handler();
	for (index = 0; index < ngp_game_scratch_count && index < 16; index++)
		*ngp_game_scratch[index] = kept[index];
	sr_rest = saved;                      /* RETI */
	check_irqs = 1;
}

/* ---- the program's data ---- */

#ifndef NGP_RAM_GUARD
#define MAX_TABLE 0x10000u   /* the bytes of a table's copy, at most */
#endif

static const uint8_t no_data = 0;

/* The BIOS's tables the game defines (ngp_code_tables): the bytes of each, as the BIOS has them, built from its values
   the first time a read is inside it. A game with none has the weak default of no table (or, with MSVC, the one the
   linker puts in its place): the runtime's tests */
#if defined(_MSC_VER)
const ngp_code_table ngp_no_code_tables[1] = { { NULL, 0, 0, 0, NULL, NULL } };
const size_t ngp_no_code_table_count = 0;
#pragma comment(linker, "/alternatename:ngp_code_tables=ngp_no_code_tables")
#pragma comment(linker, "/alternatename:ngp_code_table_count=ngp_no_code_table_count")
#elif defined(__GNUC__)
__attribute__((weak)) const ngp_code_table ngp_code_tables[1] = { { NULL, 0, 0, 0, NULL, NULL } };
__attribute__((weak)) const size_t ngp_code_table_count = 0;
#endif

static uint8_t **code_bytes;

/* The byte of a table of the game's code at an address of the BIOS's space, or NULL: none holds it */
static const uint8_t *code_table_at(uint32_t address)
{
	for (size_t index = 0; index < ngp_code_table_count; index++)
	{
		const ngp_code_table *table = &ngp_code_tables[index];
		const size_t length = (size_t)table->size * table->count;

		if (address < table->address || address - table->address >= length)
			continue;
		if (!code_bytes)
			code_bytes = calloc(ngp_code_table_count, sizeof(*code_bytes));
		if (!code_bytes)
			return NULL;
		if (!code_bytes[index])
		{
			uint8_t *bytes = malloc(length);

			if (!bytes || (table->size != 1 && table->size != 2 && table->size != 4))
			{
				free(bytes);
				return NULL;
			}
			for (size_t element = 0; element < table->count; element++)
			{
				const uint32_t value = table->routines ? ngp_game_code[table->routines[element]].address
					: table->size == 4 ? ((const uint32_t *)table->values)[element]
					: table->size == 2 ? ((const uint16_t *)table->values)[element] : ((const uint8_t *)table->values)[element];

				for (unsigned byte = 0; byte < table->size; byte++)
					bytes[element * table->size + byte] = (uint8_t)(value >> (8u * byte));
			}
			code_bytes[index] = bytes;
		}
		return code_bytes[index] + (address - table->address);
	}
	return NULL;
}

/* The place of a byte of the cartridge's or the BIOS's space in the assets (the board's hooks.data_at); the BIOS's
   tables of the game's code first */
static const uint8_t *assets_at(uint32_t address)
{
	const uint8_t *found;

	address &= 0xFFFFFFu;
	if (address >= 0xFF0000u && (found = code_table_at(address)) != NULL)
		return found;
	return ngp_assets_data_at(address);
}

/* The program reads a byte the assets do not have: the run ends, with the function that started last in what is
   said (when the C was written with --trace-functions) */
static void no_piece(const char *how, uint32_t address)
{
	static char what[128];

	if (ngp_last_function)
		snprintf(what, sizeof(what), "a read %swhere the game's assets have no byte, after the function at %06X started",
			how, (unsigned)ngp_last_function);
	else
		snprintf(what, sizeof(what), "a read %swhere the game's assets have no byte (no function traced)", how);
	ngp_game.fault(what, address);
}

static void missing_read(uint32_t address)
{
	no_piece("over the bus ", address);
}

static uint32_t running(void)
{
	return ngp_last_function;
}

const uint8_t *data_at(uint32_t address)
{
	const uint8_t *found;

	address &= 0xFFFFFFu;
	if (address >= 0x200000u && address < 0x400000u)
		found = ngp_cartridge_place(address - 0x200000u);
	else if (address >= 0x800000u && address < 0xA00000u)
		found = ngp_cartridge_place(address - 0x800000u + 0x200000u);
	else if (address >= 0xFF0000u && (found = code_table_at(address)) != NULL)
		;
	else
		found = ngp_assets_data_at(address);
	if (found)
		return found;
	no_piece("", address);
	return &no_data;
}

/* A table's copy, or NULL */
static const void *table_copy(const game_table *table)
{
#ifdef NGP_RAM_GUARD
	/* (its piece alone, and a closed page after its last byte) */
	size_t size = 0;
	const uint8_t *bytes = ngp_assets_piece(table->name, NULL, &size);

	return ngp_ram_guard_table(table->name, table->address, bytes, size);
#else
	const size_t length = ngp_assets_run(table->address, MAX_TABLE);
	uint8_t *copy = malloc(length + 4u);

	if (!copy)
		return NULL;
	for (size_t offset = 0; offset < length; offset++)
		copy[offset] = *ngp_assets_data_at(table->address + (uint32_t)offset);
	/* (4 bytes of zeros past it: a wider read of its last element) */
	memset(copy + length, 0, 4);
	return copy;
#endif
}

/* Every table of the registry: a copy of the piece of its name and of the pieces that follow it without a gap (with
   NGP_RAM_GUARD, of its piece alone). NULL, or what failed */
static const char *load_tables(void)
{
	static char problem[200];

	for (size_t index = 0; index < game_table_count; index++)
	{
		const game_table *table = &game_tables[index];
		uint32_t address;

		if (!ngp_assets_piece(table->name, &address, NULL))
		{
			snprintf(problem, sizeof(problem), "the program's table %s is no piece of its assets", table->name);
			return problem;
		}
		if (address != table->address)
		{
			snprintf(problem, sizeof(problem), "the program's table %s is at %06X in the C and at %06X in its assets",
				table->name, (unsigned)table->address, (unsigned)address);
			return problem;
		}
		*table->data = table_copy(table);
		if (!*table->data)
		{
			snprintf(problem, sizeof(problem), "no memory for the program's table %s", table->name);
			return problem;
		}
	}
	return NULL;
}

const char *ngp_game_load_data(const char *folder)
{
	const char *problem = ngp_assets_loaded() ? NULL : ngp_assets_load(folder);

	if (!problem)
		problem = load_tables();
	if (problem)
		return problem;
	ngp_game_board_data();
	return NULL;
}

void ngp_game_board_data(void)
{
	ngp_board.hooks.data_at = assets_at;
	ngp_board.hooks.missing = missing_read;
	ngp_board.hooks.running = running;
}

/* tlcs900_check_irqs, as long as one is pending: 1 when one was taken */
static int take_interrupts(void)
{
	int taken = 0;

	while (check_irqs || ngp_game.chip->check_irqs)
	{
		ngp_tmp95c061_irq irq;

		check_irqs = 0;
		if (!ngp_tmp95c061_pending(ngp_game.chip, (sr_rest >> 12) & 7, &irq))
		{
			ngp_game.chip->check_irqs = 0;
			break;
		}
		ngp_game.chip->check_irqs = 0;
		ngp_tmp95c061_acknowledge(ngp_game.chip, &irq);
		ngp_game_interrupts++;
		taken = 1;
		run_handler(irq.vector, irq.level);
	}
	return taken;
}

void ngp_frame_wait(void)
{
	ngp_game_steps++;
	ngp_game.step();
	take_interrupts();
}

/* MAME's core in HALT goes round its loop doing nothing but the check before an instruction: each round with
   nothing taken is a step of the time */
void ngp_halt(void)
{
	for (;;)
	{
		if ((check_irqs || ngp_game.chip->check_irqs) && take_interrupts())
			return;
		ngp_game_steps++;
		ngp_game.step();
	}
}

void ngp_swi(unsigned number, uint32_t next)
{
	(void)next;
	run_handler(4u * number, NGP_TMP95C061_KEEP_IFF);
}

/* EI (the C has set the SR's IFF): MAME's core lets the next instruction run before it checks (its shadow), and
   the C has ngp_check() after that one */
void ngp_ei(unsigned level)
{
	(void)level;
	check_irqs = 1;
}

void ngp_check(void)
{
	take_interrupts();
}

void ngp_reti(void)
{
	check_irqs = 1;
}

void ngp_sr_written(void)
{
	check_irqs = 1;
	take_interrupts();
}

/* The object loop's call of the object's routine; an object's end (ngp_object_end) comes back out of it */
static jmp_buf object_loop;
static int in_object;

void call_code(uint32_t address)
{
	void (*routine)(void) = find(address);

	if (!routine)
	{
		ngp_game.fault("an object's routine no function starts at", address);
		return;
	}
	if (in_object)
	{
		ngp_game.fault("the object loop's call inside an object's routine", address);
		return;
	}
	in_object = 1;
	if (!setjmp(object_loop))
		routine();
	in_object = 0;
}

void ngp_object_end(void)
{
	if (!in_object)
	{
		ngp_game.fault("an object's end outside the object loop's call", 0);
		return;
	}
	ngp_game_objects_ended++;
	longjmp(object_loop, 1);
}

/* The program's restart: out of the object loop's call and of every function down to the entry's mark, which runs
   the entry again (the CPU's SP set back drops the same: the stack the program was in is never popped) */
jmp_buf ngp_restart_point;
uint64_t ngp_game_restarts;
static int restart_marked;

void ngp_restart_marked(void)
{
	restart_marked = 1;
}

NGP_NORETURN void ngp_restart(void)
{
	if (!restart_marked)
		stop("the program's restart with no entry's mark (ngp_restart_point)", 0);
	ngp_game_restarts++;
	in_object = 0;
	longjmp(ngp_restart_point, 1);
}

void ngp_unknown_call(uint32_t address, uint32_t at)
{
	(void)at;
	ngp_game.fault("a call through a register to code no scenario reached", address);
}

/* ---- the copies of code ---- */

ngp_wrong_copy ngp_game_wrong_copy;

static void make_copy(uint32_t to, uint32_t length)
{
	const char *problem;

	memset(&ngp_board.main_ram[to - 0x4000u], 0, length);
	problem = ngp_copies_made(&ngp_code_copies, to, length);
	if (problem)
		ngp_game.fault(problem, to);
}

void ngp_code_copied(uint32_t to, uint32_t length)
{
	ngp_wrong_copy *wrong = &ngp_game_wrong_copy;

	to &= 0xFFFFFFu;
	if (to < 0x4000u || length == 0 || length > 0x3000u || to - 0x4000u > 0x3000u - length)
	{
		ngp_game.fault("a copy of code outside the work RAM", to);
		return;
	}
	if (++wrong->calls == wrong->number)
	{
		wrong->gone_wrong = 1;
		if (wrong->late)
		{
			wrong->to = to;
			wrong->length = length;
		}
		return;
	}
	make_copy(to, length);
}

void ngp_game_frame_ended(void)
{
	const uint32_t length = ngp_game_wrong_copy.length;

	if (length)
	{
		ngp_game_wrong_copy.length = 0;
		make_copy(ngp_game_wrong_copy.to, length);
	}
}

int ngp_game_take_wrong_copy(const char *number, const char *how)
{
	char *end;
	const unsigned long long found = *number >= '1' && *number <= '9' ? strtoull(number, &end, 10) : 0;

	if (!found || *end || (strcmp(how, "missing") && strcmp(how, "late")))
		return 0;
	ngp_game_wrong_copy.number = found;
	ngp_game_wrong_copy.late = !strcmp(how, "late");
	return 1;
}

void ngp_trace_function(uint32_t address)
{
	ngp_last_function = address;
	if (ngp_game.trace)
		ngp_game.trace(address);
}

/* The end of a function that returns a value and ends in a switch over a jump through a register's targets:
   only a target no scenario went to gets here */
NGP_NORETURN void ngp_unreachable(void)
{
	stop("a jump through a register to a target no scenario went to", 0);
}

NGP_NORETURN void ngp_invalid_jump(uint32_t address)
{
	stop("a jump through a register to code no scenario reached", address);
}

NGP_NORETURN void ngp_power_off(void)
{
	ngp_game_power_off_frame = ngp_console_frame();
	if (ngp_game.power_off)
		ngp_game.power_off();
	stop("the console went off", 0);
}

/* LDC's control registers, as MAME's core numbers them: DMAS0-3 at 00-0C, DMAD0-3 at 10-1C (32 bits), DMAC0-3
   at 20-2C (16 bits), DMAM0-3 at 22-2E (8 bits) */
uint32_t ngp_control_read32(unsigned number)
{
	if (number < 0x10u && !(number & 3))
		return ngp_game.chip->dmas[number >> 2];
	if (number < 0x20u && !(number & 3))
		return ngp_game.chip->dmad[(number - 0x10u) >> 2];
	ngp_game.fault("a read of a control register the runtime does not have", number);
	return 0;
}

uint32_t ngp_control_read16(unsigned number)
{
	if (number >= 0x20u && number < 0x30u && !(number & 3))
		return ngp_game.chip->dmac[(number - 0x20u) >> 2];
	ngp_game.fault("a read of a control register the runtime does not have", number);
	return 0;
}

uint32_t ngp_control_read8(unsigned number)
{
	if (number >= 0x20u && number < 0x30u && (number & 3) == 2)
		return ngp_game.chip->dmam[(number - 0x22u) >> 2];
	ngp_game.fault("a read of a control register the runtime does not have", number);
	return 0;
}

void ngp_control_write32(unsigned number, uint32_t value)
{
	if (number < 0x10u && !(number & 3))
		ngp_game.chip->dmas[number >> 2] = value;
	else if (number < 0x20u && !(number & 3))
		ngp_game.chip->dmad[(number - 0x10u) >> 2] = value;
	else
		ngp_game.fault("a write of a control register the runtime does not have", number);
}

void ngp_control_write16(unsigned number, uint32_t value)
{
	if (number >= 0x20u && number < 0x30u && !(number & 3))
		ngp_game.chip->dmac[(number - 0x20u) >> 2] = (uint16_t)value;
	else
		ngp_game.fault("a write of a control register the runtime does not have", number);
}

void ngp_control_write8(unsigned number, uint32_t value)
{
	if (number >= 0x20u && number < 0x30u && (number & 3) == 2)
		ngp_game.chip->dmam[(number - 0x22u) >> 2] = (uint8_t)value;
	else
		ngp_game.fault("a write of a control register the runtime does not have", number);
}
