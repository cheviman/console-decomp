/**
 *    Name:        program.c
 *    Description: a Neo Geo Pocket Color game's program as C functions: ngp/program.h
 *    Version:     0.1.0
 *    Created:     28-11-2026
 *    Modified:    28-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The interrupt taken here is tmp95c061.cpp's tlcs900_check_irqs (MAME 0.289) with the runtime chip's choice
 *    (ngp_tmp95c061_pending): the same as ngpref's translated run takes it (translated.hxx).
 */

#include "ngp/program.h"

#include <setjmp.h>
#include <stddef.h>
#include <stdlib.h>

ngp_program_host ngp_program;
int ngp_program_tail;
uint64_t ngp_program_interrupts, ngp_program_steps, ngp_program_stepped, ngp_program_unwound;
uint32_t ngp_program_stepped_first;

/* The entry for 'address' whose bytes the RAM holds (or the only one, for code that is not in RAM) */
static ngp_function find(uint32_t address)
{
	unsigned low = 0, high = ngp_program_entry_count;

	address &= 0xFFFFFFu;
	while (low < high)
	{
		const unsigned middle = (low + high) / 2;
		if (ngp_program_entries[middle].address < address)
			low = middle + 1;
		else
			high = middle;
	}
	for (; low < ngp_program_entry_count && ngp_program_entries[low].address == address; low++)
	{
		const ngp_entry *entry = &ngp_program_entries[low];
		unsigned offset;

		if (!entry->bytes)
			return entry->function;
		for (offset = 0; offset < entry->length; offset++)
			if (ngp_program.peek(address + offset) != entry->bytes[offset])
				break;
		if (offset == entry->length)
			return entry->function;
	}
	return NULL;
}

/* The calls running, each with the stack pointer it started with: a call the program leaves by moving the
   stack pointer above that (Sonic Pocket Adventure's objects end with LD XSP,(4016) and a jump back into the
   loop that called them) is over, and its C comes back at once (longjmp): whoever made it goes on where the
   program does. Deeper calls than CALLS are not kept (a program that leaves one of those is not followed) */
#define CALLS 1024

static struct
{
	uint32_t sp;
	jmp_buf back;
} calls[CALLS];
static int depth;

/* Before a tail call: the outermost call the stack pointer has left comes back */
static void leave_dead_calls(tlcs900_t *c)
{
	int index;

	for (index = 1; index < depth && index < CALLS; index++)    /* (the first, the program itself, never ends) */
		if (c->xssp.d > calls[index].sp)
		{
			ngp_program_unwound++;
			depth = index;
			longjmp(calls[index].back, 1);
		}
}

void ngp_run(tlcs900_t *c, ngp_function function)
{
	const int mine = depth;

	if (mine < CALLS)
	{
		calls[mine].sp = c->xssp.d;
		if (setjmp(calls[mine].back))
			return;                    /* left by the program: the caller goes on where it is now */
	}
	depth = mine + 1;
	function(c);
	while (ngp_program_tail)
	{
		ngp_program_tail = 0;
		leave_dead_calls(c);
		function = find(c->pc.d);
		if (!function)
		{
			ngp_program.fault("a jump to an address no function starts at", c->pc.d & 0xFFFFFFu);
			depth = mine;
			return;
		}
		function(c);
	}
	depth = mine;
}

void ngp_call(tlcs900_t *c)
{
	const ngp_function function = find(c->pc.d);

	if (!function)
	{
		ngp_program.fault("a call to an address no function starts at", c->pc.d & 0xFFFFFFu);
		return;
	}
	ngp_run(c, function);
}

/* A call that came back elsewhere returned to an address the program pushed for itself (the BIOS's SWI 1 pushes
   the system call's address and its own way back, and returns into them): the program goes on there, function
   by function, until it comes back where the call was to come back */
void ngp_returned(tlcs900_t *c, uint32_t expected, uint32_t at)
{
	unsigned rounds = 0;

	while ((c->pc.d & 0xFFFFFFu) != expected)
	{
		const ngp_function function = find(c->pc.d);

		if (++rounds > 1000000u)
		{
			ngp_program.fault("a call that never comes back", at);
			return;
		}
		if (function)
		{
			ngp_run(c, function);
			continue;
		}
		/* No function starts there: the instruction alone, if the host has the program an instruction at a
		   time, until a function's start or the way back */
		if (!ngp_program.instruction)
		{
			ngp_program.fault("a call came back to an address no function starts at", at);
			return;
		}
		if (!ngp_program_stepped_first)
			ngp_program_stepped_first = c->pc.d & 0xFFFFFFu;
		ngp_program_stepped++;
		ngp_begin(c);
		if (!ngp_program.instruction(c))
		{
			ngp_program.fault("an instruction with no translation", c->pc.d & 0xFFFFFFu);
			return;
		}
	}
}

/* tlcs900_check_irqs: the interrupt the chip chooses, taken; 1 when one was */
static int take_interrupt(tlcs900_t *c)
{
	ngp_tmp95c061_irq irq;

	if (!ngp_tmp95c061_pending(ngp_program.chip, (c->sr.b.h >> 4) & 7, &irq))
		return 0;
	c->xssp.d -= 4;
	tl_WRMEML(c, c->xssp.d, c->pc.d);
	c->xssp.d -= 2;
	tl_WRMEMW(c, c->xssp.d, c->sr.w.l);
	if (irq.level != NGP_TMP95C061_KEEP_IFF)
		c->sr.b.h = (uint8_t)((c->sr.b.h & 0x8F) | (irq.level << 4));
	c->pc.d = tl_RDMEML(c, 0xFFFF00u + irq.vector);
	ngp_tmp95c061_acknowledge(ngp_program.chip, &irq);
	c->prefetch_clear = true;
	c->halted = 0;
	ngp_program_interrupts++;
	return 1;
}

/* MAME's execute_run before an instruction, again after each handler comes back: the shadow of an EI or a RETI
   lets one instruction run first */
void ngp_check(tlcs900_t *c)
{
	for (;;)
	{
		const uint32_t at = c->pc.d;

		if (!c->check_irqs && !ngp_program.chip->check_irqs)
		{
			c->irq_inhibit = false;
			return;
		}
		if (c->irq_inhibit)
		{
			c->irq_inhibit = false;
			return;
		}
		c->check_irqs = 0;
		if (!take_interrupt(c))
		{
			ngp_program.chip->check_irqs = 0;
			return;
		}
		ngp_program.chip->check_irqs = 0;
		ngp_call(c);
		ngp_returned(c, at & 0xFFFFFFu, at & 0xFFFFFFu);
	}
}

void ngp_frame_wait(tlcs900_t *c)
{
	(void)c;
	ngp_program_steps++;
	ngp_program.step();
}

/* MAME's core in HALT goes round its loop doing nothing but the check before an instruction: with frame timing
   each round with nothing to check is a step of the time */
void ngp_halt(tlcs900_t *c)
{
	while (c->halted)
	{
		if (c->check_irqs || ngp_program.chip->check_irqs)
		{
			ngp_check(c);
			continue;
		}
		ngp_program_steps++;
		ngp_program.step();
	}
}

void ngp_dma(tlcs900_t *c)
{
	ngp_tmp95c061 *chip = ngp_program.chip;
	unsigned channel;

	for (channel = 0; channel < 4; channel++)
	{
		chip->dmas[channel] = c->dmas[channel].d;
		chip->dmad[channel] = c->dmad[channel].d;
		chip->dmac[channel] = c->dmac[channel].w.l;
		chip->dmam[channel] = c->dmam[channel].b.l;
	}
	ngp_tmp95c061_dma(chip, (c->sr.b.h >> 4) & 7);
	for (channel = 0; channel < 4; channel++)
	{
		c->dmas[channel].d = chip->dmas[channel];
		c->dmad[channel].d = chip->dmad[channel];
		c->dmac[channel].w.l = chip->dmac[channel];
		c->dmam[channel].b.l = chip->dmam[channel];
	}
}
