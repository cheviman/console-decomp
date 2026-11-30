/**
 *    Name:        ram.c
 *    Description: the addresses outside the work RAM a game's decompiled C reaches (ngp/ram.h), and the guards
 *                 around it and around the tables' copies of a check's build (NGP_RAM_GUARD)
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The guard is the pages' own protection (VirtualProtect, or mprotect): the access itself stops the program,
 *    whatever its width and wherever it started. The handler prints, flushes C's files (a run's hashes so far) and
 *    ends the process: the C is in the middle of an access, and has nowhere to go back to.
 */
#include "ngp/ram.h"

#include <string.h>

/* (a record or an access past 006FFF reaches the Z80's RAM, as on the bus: ngp/ram.h) */
#ifndef NGP_RAM_GUARD
_Static_assert(offsetof(ngp_machine, sound_ram) == offsetof(ngp_machine, main_ram) + 0x3000,
	"the Z80's RAM follows the work RAM");
_Static_assert(offsetof(ngp_machine, ram_end) == offsetof(ngp_machine, sound_ram) + 0x1000,
	"the board's own bytes follow the Z80's RAM");
#endif

uint32_t ngp_last_function;

uint8_t *ngp_ram_outside(uint32_t address)
{
	static uint32_t place[NGP_RAM_PLACE / 4];

	if (!ngp_board.ram_outside++)
		ngp_board.first_ram_outside = address & 0xFFFFFFu;
	memset(place, 0, sizeof(place));
	return (uint8_t *)place;
}

#ifdef NGP_RAM_GUARD

#include "ngp/console.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <signal.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

#define GUARD_PAGE   0x1000u
#define TABLE_BEFORE 0x10000u        /* closed before a table's copy, */
#define TABLE_AFTER  0x20000u        /* and after it: more than the farthest an index of 16 bits goes, at 32 bits */

_Static_assert(offsetof(ngp_machine, guard_below) % GUARD_PAGE == 0
	&& offsetof(ngp_machine, main_ram) == offsetof(ngp_machine, guard_below) + 0x4000
	&& offsetof(ngp_machine, guard_above) == offsetof(ngp_machine, guard_below) + 0x7000
	&& sizeof(ngp_board.guard_above) % GUARD_PAGE == 0, "the guard is whole pages around the work RAM");

static int guarded;

/* A table's copy: 'low' to 'high' is all of its area, the closed ones too */
typedef struct guarded_table
{
	struct guarded_table *next;
	const char *name;
	uint32_t address;
	size_t size;
	const uint8_t *low, *copy, *high;
} guarded_table;

static guarded_table *tables;

/* An access at 'where' that failed: when it is the guard's, says so and ends the process; else it comes back. (The
   work RAM itself never fails, nor does a read of a table's copy: there, 'where' is the start of an access that
   ends in the guard) */
static void report(const void *where, const char *kind)
{
	const uint8_t *place = (const uint8_t *)where;

	if (!guarded)
		return;
	if (place >= ngp_board.guard_below && place < ngp_board.guard_above + sizeof(ngp_board.guard_above))
	{
		fflush(NULL);
		fprintf(stderr, "The program %s %06" PRIX32 ", outside the work RAM (004000-006FFF)", kind,
			(uint32_t)(place - ngp_board.guard_below));
	}
	else
	{
		const guarded_table *table = tables;

		while (table && (place < table->low || place >= table->high))
			table = table->next;
		if (!table)
			return;
		fflush(NULL);
		fprintf(stderr, "The program %s the byte %ld of the table %s (%06" PRIX32 "), which has %lu,", kind,
			(long)(place - table->copy), table->name, table->address, (unsigned long)table->size);
	}
	fprintf(stderr, " in frame %" PRIu64, ngp_console_frame());
	if (ngp_last_function)
		fprintf(stderr, ", after the function at %06" PRIX32 " started\n", ngp_last_function);
	else
		fprintf(stderr, " (no function traced: the C was not written with --trace-functions)\n");
	fflush(stderr);
	_Exit(3);
}

#ifdef _WIN32

static LONG CALLBACK handler(EXCEPTION_POINTERS *exception)
{
	const EXCEPTION_RECORD *record = exception->ExceptionRecord;

	if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
		report((const void *)record->ExceptionInformation[1], record->ExceptionInformation[0] == 1 ? "writes" : "reads");
	return EXCEPTION_CONTINUE_SEARCH;
}

static int close_pages(void *start, size_t size)
{
	DWORD before;

	return VirtualProtect(start, size, PAGE_NOACCESS, &before) != 0;
}

static uint8_t *closed_area(size_t size)
{
	return (uint8_t *)VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS);
}

static int open_pages(void *start, size_t size)
{
	return VirtualAlloc(start, size, MEM_COMMIT, PAGE_READWRITE) != NULL;
}

static int only_read(void *start, size_t size)
{
	DWORD before;

	return VirtualProtect(start, size, PAGE_READONLY, &before) != 0;
}

static int take_faults(void)
{
	SYSTEM_INFO system;

	GetSystemInfo(&system);
	return system.dwPageSize == GUARD_PAGE && AddVectoredExceptionHandler(1, handler) != NULL;
}

#else

static void handler(int number, siginfo_t *information, void *context)
{
	(void)context;
	report(information->si_addr, "reaches");
	signal(number, SIG_DFL);        /* (another fault: the access comes again, and ends the process as ever) */
}

static int close_pages(void *start, size_t size)
{
	return mprotect(start, size, PROT_NONE) == 0;
}

static uint8_t *closed_area(size_t size)
{
	void *area = mmap(NULL, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	return area == MAP_FAILED ? NULL : (uint8_t *)area;
}

static int open_pages(void *start, size_t size)
{
	return mprotect(start, size, PROT_READ | PROT_WRITE) == 0;
}

static int only_read(void *start, size_t size)
{
	return mprotect(start, size, PROT_READ) == 0;
}

static int take_faults(void)
{
	struct sigaction action;

	memset(&action, 0, sizeof(action));
	action.sa_sigaction = handler;
	action.sa_flags = SA_SIGINFO;
	return sysconf(_SC_PAGESIZE) == (long)GUARD_PAGE && sigaction(SIGSEGV, &action, NULL) == 0
		&& sigaction(SIGBUS, &action, NULL) == 0;
}

#endif

const char *ngp_ram_guard(void)
{
	if (guarded)
		return NULL;
	if (!take_faults())
		return "the work RAM's guard needs pages of 4 KB, and the faults of the process";
	if (!close_pages(ngp_board.guard_below, sizeof(ngp_board.guard_below))
		|| !close_pages(ngp_board.guard_above, sizeof(ngp_board.guard_above)))
		return "the work RAM's guard could not be closed";
	guarded = 1;
	return NULL;
}

int ngp_ram_guarded(void)
{
	return guarded;
}

const void *ngp_ram_guard_table(const char *name, uint32_t address, const uint8_t *bytes, size_t size)
{
	const size_t open = (size + GUARD_PAGE - 1u) / GUARD_PAGE * GUARD_PAGE;
	guarded_table *table = malloc(sizeof(*table));
	uint8_t *area = closed_area(TABLE_BEFORE + open + TABLE_AFTER), *copy;

	/* (what a failure leaves stays until the process ends: the game does not start) */
	if (!table || !area || (open && !open_pages(area + TABLE_BEFORE, open)))
		return NULL;
	copy = area + TABLE_BEFORE + open - size;
	if (open)
	{
		memcpy(copy, bytes, size);
		if (!only_read(area + TABLE_BEFORE, open))
			return NULL;
	}
	table->name = name;
	table->address = address;
	table->size = size;
	table->low = area;
	table->copy = copy;
	table->high = area + TABLE_BEFORE + open + TABLE_AFTER;
	table->next = tables;
	tables = table;
	return copy;
}

#else

const char *ngp_ram_guard(void)
{
	return NULL;
}

int ngp_ram_guarded(void)
{
	return 0;
}

#endif
