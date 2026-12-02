/**
 *    Name:        z80_code.c
 *    Description: the Z80 driver's code in the shared RAM, for a check's hashes (ngp/z80_code.h)
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 */
#include "ngp/z80_code.h"

#include <stdio.h>
#include <string.h>

static char problem[96];

/* The hexadecimal number at '*at', of 'digits' digits at most, and '*at' past it: 1, or 0 when there is none, or it
   is longer */
static int number(const char **at, unsigned digits, uint32_t *value)
{
	unsigned count = 0;

	*value = 0;
	for (;; (*at)++, count++)
	{
		const char character = **at;
		unsigned digit;

		if (character >= '0' && character <= '9')
			digit = (unsigned)(character - '0');
		else if (character >= 'A' && character <= 'F')
			digit = (unsigned)(character - 'A') + 10u;
		else if (character >= 'a' && character <= 'f')
			digit = (unsigned)(character - 'a') + 10u;
		else
			break;
		if (count == digits)
			return 0;
		*value = *value << 4 | digit;
	}
	return count != 0;
}

static void skip_spaces(const char **at)
{
	while (**at == ' ' || **at == '\t')
		(*at)++;
}

/* A line of the file, after the places already taken ('next' is past the last one): 1 when it is right */
static int take_line(ngp_z80_code *code, const char *line, uint32_t *next)
{
	uint32_t first, last;
	const char *at = line;

	skip_spaces(&at);
	if (!*at || *at == '#')
		return 1;
	if (!number(&at, 4, &first) || (*at != ' ' && *at != '\t'))
		return 0;
	skip_spaces(&at);
	if (!number(&at, 4, &last))
		return 0;
	skip_spaces(&at);
	if (*at || first < *next || last < first || last >= NGP_Z80_RAM)
		return 0;
	memset(&code->in[first], 1, last - first + 1u);
	code->ranges++;
	code->bytes += last - first + 1u;
	*next = last + 1u;
	return 1;
}

const char *ngp_z80_code_load(ngp_z80_code *code, const char *pc, const char *path)
{
	static ngp_z80_code found;
	char line[128];
	uint32_t next = 0;
	unsigned count = 0;
	FILE *file;

	memset(&found, 0, sizeof(found));
	if (code->given)
		return "is given twice";
	if (!number(&pc, 6, &found.pc) || *pc)
		return "takes an instruction's address, in hexadecimal, and a file";
	file = fopen(path, "r");
	if (!file)
		return "takes a file that can be read";
	while (fgets(line, sizeof(line), file))
	{
		const size_t length = strlen(line);
		const int whole = length && line[length - 1] == '\n';

		count++;
		/* (a line with no end is the file's last one, or one that is too long) */
		line[strcspn(line, "\r\n")] = '\0';
		if ((!whole && !feof(file)) || !take_line(&found, line, &next))
		{
			fclose(file);
			snprintf(problem, sizeof(problem), "has a file whose line %u is no FIRST LAST in order (0000-0FFF)", count);
			return problem;
		}
	}
	if (ferror(file))
	{
		fclose(file);
		return "takes a file that can be read";
	}
	fclose(file);
	found.given = 1;
	*code = found;
	return NULL;
}

void ngp_z80_code_write(ngp_z80_code *code, uint32_t pc, uint32_t offset)
{
	if (!code->given || offset >= NGP_Z80_RAM)
		return;
	if (pc == code->pc && code->in[offset])
		code->copied[offset] = 1;
	else if (code->copied[offset])
	{
		code->copied[offset] = 0;
		code->put_back++;
	}
}

unsigned ngp_z80_code_copied(const ngp_z80_code *code)
{
	unsigned bytes = 0, index;

	for (index = 0; index < NGP_Z80_RAM; index++)
		bytes += code->copied[index];
	return bytes;
}

void ngp_z80_code_take(const ngp_z80_code *code, const uint8_t *ram, uint8_t *out)
{
	unsigned index;

	for (index = 0; index < NGP_Z80_RAM; index++)
		out[index] = code->copied[index] ? 0 : ram[index];
}
