/**
 *    Name:        copies.c
 *    Description: the pieces of its code a program copies into the work RAM (ngp/copies.h)
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 */
#include "ngp/copies.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RAM_FIRST 0x4000u
#define RAM_SIZE  0x3000u

ngp_copies ngp_code_copies;

static uint64_t hash64(uint64_t hash, uint64_t value)
{
	unsigned index;

	for (index = 0; index < 8; index++)
		hash = (hash ^ (uint8_t)(value >> (8 * index))) * 0x100000001b3ull;
	return hash;
}

/* A whole argument as a number in 'base': 1, or 0 when it is none, or is more than 24 bits */
static int number(const char *text, int base, uint32_t *value)
{
	char *end;
	unsigned long found;

	/* (strtoul takes spaces and signs, and stops at what is no digit) */
	if (!((*text >= '0' && *text <= '9')
		|| (base == 16 && ((*text >= 'A' && *text <= 'F') || (*text >= 'a' && *text <= 'f')))))
		return 0;
	found = strtoul(text, &end, base);
	if (*end || found > 0xFFFFFFul)
		return 0;
	*value = (uint32_t)found;
	return 1;
}

const char *ngp_copies_add(ngp_copies *copies, const char *pc_text, const char *to_text, const char *length_text)
{
	ngp_copy copy;
	unsigned index;

	if (!number(pc_text, 16, &copy.pc) || !number(to_text, 16, &copy.to) || !number(length_text, 10, &copy.length))
		return "takes an instruction's address and a place (hexadecimal) and a number of bytes (decimal)";
	if (copy.to < RAM_FIRST || copy.length == 0 || copy.length > RAM_SIZE
		|| copy.to - RAM_FIRST > RAM_SIZE - copy.length)
		return "takes a place and a number of bytes in the work RAM (4000-6FFF)";
	for (index = 0; index < copies->count; index++)
		if (copies->copy[index].pc == copy.pc)
			return "was given two copies by one instruction";
	if (copies->count == NGP_COPIES)
		return "was given more copies than it takes (8)";
	copies->copy[copies->count++] = copy;
	return NULL;
}

void ngp_copies_start(ngp_copies *copies)
{
	copies->total = copies->order = 0;
	copies->kinds = 0;
}

const char *ngp_copies_made(ngp_copies *copies, uint32_t to, uint32_t length)
{
	unsigned index, at;

	for (index = 0; index < copies->count; index++)
		if (copies->copy[index].to == to && copies->copy[index].length == length)
			break;
	if (copies->count && index == copies->count)
		return "a copy of code that --copied-code does not give";
	for (at = 0; at < copies->kinds; at++)
		if (copies->made[at].to > to || (copies->made[at].to == to && copies->made[at].length >= length))
			break;
	if (at == copies->kinds || copies->made[at].to != to || copies->made[at].length != length)
	{
		if (copies->kinds == NGP_COPIES)
			return "more different copies of code than there is room for (8)";
		for (index = copies->kinds; index > at; index--)
			copies->made[index] = copies->made[index - 1];
		copies->made[at].to = to;
		copies->made[at].length = length;
		copies->made[at].times = 0;
		copies->kinds++;
	}
	copies->made[at].times++;
	copies->total++;
	copies->order = hash64(copies->order, (uint64_t)to << 32 | length);
	return NULL;
}

uint64_t ngp_copies_hash(const ngp_copies *copies, uint64_t hash)
{
	if (!copies->count)
		return hash;
	return hash64(hash64(hash, copies->total), copies->order);
}

void ngp_copies_made_text(const ngp_copies *copies, char *text, size_t size)
{
	size_t used = 0;
	uint64_t bytes = 0;
	unsigned index;

	if (!copies->total)
	{
		snprintf(text, size, "none");
		return;
	}
	for (index = 0; index < copies->kinds && used < size; index++)
	{
		used += (size_t)snprintf(text + used, size - used, "%s%04X (%u) %" PRIu64, index ? ", " : "",
			(unsigned)copies->made[index].to, (unsigned)copies->made[index].length, copies->made[index].times);
		bytes += copies->made[index].times * copies->made[index].length;
	}
	if (used < size)
		snprintf(text + used, size - used, ": %" PRIu64 " copies, %" PRIu64 " bytes, order %016" PRIx64,
			copies->total, bytes, copies->order);
}

void ngp_copies_option_text(const ngp_copies *copies, char *text, size_t size)
{
	size_t used = 0;
	unsigned index;

	if (!copies->count)
	{
		snprintf(text, size, "not given");
		return;
	}
	for (index = 0; index < copies->count && used < size; index++)
		used += (size_t)snprintf(text + used, size - used, "%s%06X to %04X (%u)", index ? ", " : "",
			(unsigned)copies->copy[index].pc, (unsigned)copies->copy[index].to, (unsigned)copies->copy[index].length);
}

/* ---- the reference's ---- */

static void unlike(ngp_copy_marks *marks, uint32_t address)
{
	if (!marks->unlike++)
		marks->first_unlike = address;
}

void ngp_copy_marks_write(ngp_copy_marks *marks, ngp_copies *copies, uint32_t pc, uint32_t address)
{
	uint8_t *by;
	unsigned index;

	address &= 0xFFFFFFu;
	if (!copies->count || address < RAM_FIRST || address - RAM_FIRST >= RAM_SIZE)
		return;
	by = &marks->by[address - RAM_FIRST];
	for (index = 0; index < copies->count; index++)
		if (copies->copy[index].pc == pc)
			break;
	if (index < copies->count)
	{
		const ngp_copy *copy = &copies->copy[index];

		/* (the first byte starts a copy: the one before it must have been a whole one) */
		if (address == copy->to)
		{
			if (marks->next[index])
				unlike(marks, address);
			marks->next[index] = 0;
		}
		if (address - copy->to < copy->length && address - copy->to == marks->next[index])
		{
			*by = (uint8_t)(index + 1);
			if (++marks->next[index] == copy->length)
			{
				marks->next[index] = 0;
				marks->times[index]++;
				if (ngp_copies_made(copies, copy->to, copy->length))
					unlike(marks, address);      /* (the option's own copies always have room) */
			}
			return;
		}
		unlike(marks, address);
	}
	if (*by)
	{
		marks->put_back[*by - 1]++;
		*by = 0;
	}
}

unsigned ngp_copy_marks_bytes(const ngp_copy_marks *marks)
{
	unsigned bytes = 0, index;

	for (index = 0; index < RAM_SIZE; index++)
		bytes += marks->by[index] != 0;
	return bytes;
}

void ngp_copy_marks_take(const ngp_copy_marks *marks, const uint8_t *ram, uint8_t *out)
{
	unsigned index;

	for (index = 0; index < RAM_SIZE; index++)
		out[index] = marks->by[index] ? 0 : ram[index];
}
