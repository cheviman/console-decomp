/**
 *    Name:        data_assets.c
 *    Description: a Neo Geo Pocket Color game's data loaded from its assets: the named pieces and the index of
 *                 their addresses (ngp/data_assets.h)
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The Mega Drive's (megadrive/runtime/src/data_assets.c, TMNT's runtime/src/assets.c), in the TMP95C061's order.
 *    The files are the game's extractor's (its tools/data_assets.py), in FOLDER/pieces:
 *      pieces.txt    a piece a line: its name, the address the program has it at (hex), the file it is in
 *      code.txt      a code place a line: its name, its address (what a piece's ref may name besides a piece);
 *                    it may be missing, in which case there are no code places
 *      FILE.txt      each piece's section, [NAME], and its bytes as typed items, one kind a line:
 *                      u8 0x0A ...   u16 0x1234 ...   u32 0x00010000 ...   (lowest byte first, as the TMP95C061)
 *                      ref NAME[+0xNN] ...   the address of a piece or of a code place: 4 bytes
 *                      ref24 NAME[+0xNN] ... the same in 3 bytes
 *                      ref16 NAME[+0xNN] ... the low word of one in 200000-20FFFF: 2 bytes
 *                      dist16 NAME FROM      how far NAME is from FROM, 0 to FFFF: 2 bytes (each may have its +0xNN)
 *                      hex 0011AABB...       bytes as they are
 *                      text "..."            characters, \xNN for any byte
 *                    and comments ('#') and blank lines
 *      follows.txt   a pair of pieces a line, SECOND FIRST: what reads FIRST goes on into SECOND, which must start
 *                    where FIRST ends; it may be missing, in which case none are checked
 *    Every piece the index names must have its section; no two pieces may share a byte. An address or a distance that
 *    does not fit its item is refused, never cut.
 */
#include "ngp/data_assets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROBLEM_SIZE 1400   /* (a path, and what is wrong there) */
#define PATH_SIZE    1024
#define LOW_WORDS    0x200000   /* where the addresses ref16 has the low word of are (64 KB) */

typedef struct
{
	char *name;
	uint32_t address;
	char *group;            /* the file it is in */
	uint8_t *data;
	size_t size;
	int read;               /* its file gave its section */
} piece;

typedef struct
{
	const char *name;
	uint32_t address;
	piece *of;              /* the piece of the name (NULL: a code place) */
} named_address;

typedef struct
{
	uint8_t *data;
	size_t size, capacity;
} writer;

static char problem[PROBLEM_SIZE];
static piece *pieces;               /* sorted by address once loaded */
static size_t piece_count;
static named_address *names;        /* the pieces' and the code places', sorted by name */
static size_t name_count;
static char *texts[2];              /* the index's and the code's files, which the names point into */
static int loaded;

/* ---- files ---- */

static char *read_file(const char *path, size_t *size)
{
	FILE *file = fopen(path, "rb");
	char *text;
	long length;

	if (!file)
		return NULL;
	if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) < 0 || fseek(file, 0, SEEK_SET) != 0)
	{
		fclose(file);
		return NULL;
	}
	text = malloc((size_t)length + 1u);
	if (text && fread(text, 1, (size_t)length, file) != (size_t)length)
	{
		free(text);
		text = NULL;
	}
	fclose(file);
	if (text)
	{
		text[length] = '\0';
		if (size)
			*size = (size_t)length;
	}
	return text;
}

/* The next line of 'text' at '*at', cut there (its '\r' too), or NULL at the end */
static char *next_line(char **at)
{
	char *line = *at, *end;

	if (!*line)
		return NULL;
	end = strchr(line, '\n');
	if (end)
	{
		*end = '\0';
		*at = end + 1;
	}
	else
		*at = line + strlen(line);
	if (*line && line[strlen(line) - 1] == '\r')
		line[strlen(line) - 1] = '\0';
	return line;
}

static char *skip_spaces(char *text)
{
	while (*text == ' ' || *text == '\t')
		text++;
	return text;
}

/* The next word of '*at', cut there, or NULL */
static char *next_word(char **at)
{
	char *word = skip_spaces(*at), *end;

	if (!*word)
		return NULL;
	end = word;
	while (*end && *end != ' ' && *end != '\t')
		end++;
	if (*end)
		*end++ = '\0';
	*at = end;
	return word;
}

/* ---- names ---- */

static int by_name(const void *first, const void *second)
{
	return strcmp(((const named_address *)first)->name, ((const named_address *)second)->name);
}

static int by_address(const void *first, const void *second)
{
	const uint32_t a = ((const piece *)first)->address, b = ((const piece *)second)->address;

	return a < b ? -1 : a > b;
}

static const named_address *named(const char *name)
{
	named_address key;

	key.name = name;
	return bsearch(&key, names, name_count, sizeof(*names), by_name);
}

/* The address 'text' names (NAME or NAME+0xNN), or -1 */
static int64_t address_of(char *text)
{
	char *plus = strchr(text, '+');
	const named_address *found;
	unsigned long offset = 0;

	if (plus)
	{
		char *end;

		/* (strtoul takes spaces and signs) */
		if (plus[1] != '0' || plus[2] != 'x')
			return -1;
		offset = strtoul(plus + 1, &end, 16);
		if (end == plus + 2 || *end)
			return -1;
		*plus = '\0';
	}
	found = named(text);
	if (plus)
		*plus = '+';
	return found ? (int64_t)found->address + (int64_t)offset : -1;
}

/* ---- the items ---- */

static int put(writer *into, uint32_t value, int bytes)
{
	if (into->size + (size_t)bytes > into->capacity)
	{
		size_t capacity = into->capacity ? into->capacity * 2u : 256u;
		uint8_t *data;

		while (capacity < into->size + (size_t)bytes)
			capacity *= 2u;
		data = realloc(into->data, capacity);
		if (!data)
			return 0;
		into->data = data;
		into->capacity = capacity;
	}
	for (int at = 0; at < bytes; at++)
		into->data[into->size++] = (uint8_t)(value >> (8 * at));
	return 1;
}

/* A pointer item's names, the rest of the line at 'at' (ref, ref24, ref16 or dist16), in 'bytes' bytes each */
static int read_names(writer *into, char *at, const char *kind, int bytes, const char *where)
{
	const int distance = strcmp(kind, "dist16") == 0;
	const int64_t limit = (int64_t)1 << (8 * bytes);
	int64_t first = 0;
	unsigned count = 0;
	char *word;

	while ((word = next_word(&at)) != NULL)
	{
		const int64_t address = address_of(word);
		int64_t value = address;

		if (address < 0)
		{
			snprintf(problem, sizeof(problem), "%s: no piece or code place is named %s", where, word);
			return 0;
		}
		count++;
		if (distance && count == 1)
		{
			first = address;
			continue;
		}
		if (distance && count > 2)
			break;
		if (distance)
			value = first - address;
		else if (strcmp(kind, "ref16") == 0)
			value = address - LOW_WORDS;
		if (value < 0 || value >= limit)
		{
			snprintf(problem, sizeof(problem), distance ? "%s: %s is too far, or past the other, for a %s"
				: "%s: %s is at no address of a %s", where, word, kind);
			return 0;
		}
		if (!put(into, (uint32_t)value, bytes))
			return 0;
	}
	if (distance ? count != 2 : count == 0)
	{
		snprintf(problem, sizeof(problem), distance ? "%s: a %s is not of two names" : "%s: a %s has no name", where,
			kind);
		return 0;
	}
	return 1;
}

static int hex_digit(int character)
{
	if (character >= '0' && character <= '9')
		return character - '0';
	if (character >= 'A' && character <= 'F')
		return character - 'A' + 10;
	if (character >= 'a' && character <= 'f')
		return character - 'a' + 10;
	return -1;
}

static int read_item(writer *into, char *line, const char *where)
{
	char *at = line, *kind = next_word(&at), *word;
	int bytes = 0;

	if (strcmp(kind, "u8") == 0)
		bytes = 1;
	else if (strcmp(kind, "u16") == 0)
		bytes = 2;
	else if (strcmp(kind, "u32") == 0)
		bytes = 4;
	if (bytes)
	{
		while ((word = next_word(&at)) != NULL)
		{
			char *end;
			const unsigned long value = strtoul(word, &end, 16);

			if (*end || (bytes < 4 && value >> (8 * bytes)))
			{
				snprintf(problem, sizeof(problem), "%s: '%s' is no %s", where, word, kind);
				return 0;
			}
			if (!put(into, (uint32_t)value, bytes))
				return 0;
		}
		return 1;
	}
	if (strcmp(kind, "ref") == 0)
		return read_names(into, at, kind, 4, where);
	if (strcmp(kind, "ref24") == 0)
		return read_names(into, at, kind, 3, where);
	if (strcmp(kind, "ref16") == 0 || strcmp(kind, "dist16") == 0)
		return read_names(into, at, kind, 2, where);
	if (strcmp(kind, "hex") == 0)
	{
		const char *digits = skip_spaces(at);

		for (; digits[0] && digits[0] != ' '; digits += 2)
		{
			const int high = hex_digit(digits[0]), low = digits[1] ? hex_digit(digits[1]) : -1;

			if (high < 0 || low < 0)
			{
				snprintf(problem, sizeof(problem), "%s: the bytes of a hex item are no pairs of hex digits", where);
				return 0;
			}
			if (!put(into, (uint32_t)(high << 4 | low), 1))
				return 0;
		}
		return 1;
	}
	if (strcmp(kind, "text") == 0)
	{
		char *first = strchr(at, '"'), *last = strrchr(at, '"');

		if (!first || last == first)
		{
			snprintf(problem, sizeof(problem), "%s: a text item is no quoted text", where);
			return 0;
		}
		for (const char *character = first + 1; character < last; character++)
		{
			uint32_t value = (uint8_t)*character;

			if (*character == '\\')
			{
				const int high = hex_digit(character[2]), low = hex_digit(character[3]);

				if (character[1] != 'x' || high < 0 || low < 0)
				{
					snprintf(problem, sizeof(problem), "%s: a text's '\\' is no \\xNN", where);
					return 0;
				}
				value = (uint32_t)(high << 4 | low);
				character += 3;
			}
			if (!put(into, value, 1))
				return 0;
		}
		return 1;
	}
	snprintf(problem, sizeof(problem), "%s: '%s' is no item of a piece", where, kind);
	return 0;
}

/* ---- the files ---- */

static void free_all(void)
{
	for (size_t index = 0; index < piece_count; index++)
		free(pieces[index].data);
	free(pieces);
	free(names);
	free(texts[0]);
	free(texts[1]);
	pieces = NULL;
	piece_count = 0;
	names = NULL;
	name_count = 0;
	texts[0] = NULL;
	texts[1] = NULL;
	loaded = 0;
}

static int read_index(const char *folder)
{
	char path[PATH_SIZE], *at, *line;
	size_t capacity = 0, code_count = 0;

	snprintf(path, sizeof(path), "%s/pieces/pieces.txt", folder);
	if ((texts[0] = read_file(path, NULL)) == NULL)
	{
		snprintf(problem, sizeof(problem), "%s cannot be read", path);
		return 0;
	}
	for (at = texts[0]; (line = next_line(&at)) != NULL;)
	{
		char *words = line, *name = next_word(&words), *address = next_word(&words), *group = next_word(&words);

		if (!name || *name == '#')
			continue;
		if (!address || !group)
		{
			snprintf(problem, sizeof(problem), "%s: '%s' has no address and file", path, name);
			return 0;
		}
		if (piece_count == capacity)
		{
			piece *more;

			capacity = capacity ? capacity * 2u : 1024u;
			if ((more = realloc(pieces, capacity * sizeof(*pieces))) == NULL)
				return 0;
			pieces = more;
		}
		memset(&pieces[piece_count], 0, sizeof(*pieces));
		pieces[piece_count].name = name;
		pieces[piece_count].address = (uint32_t)strtoul(address, NULL, 16);
		pieces[piece_count].group = group;
		piece_count++;
	}
	snprintf(path, sizeof(path), "%s/pieces/code.txt", folder);
	texts[1] = read_file(path, NULL);
	if (texts[1])
	{
		for (at = texts[1]; *at; at++)
			code_count += *at == '\n';
	}
	qsort(pieces, piece_count, sizeof(*pieces), by_address);
	if ((names = malloc((piece_count + code_count + 1u) * sizeof(*names))) == NULL)
		return 0;
	for (size_t index = 0; index < piece_count; index++)
	{
		names[name_count].name = pieces[index].name;
		names[name_count].address = pieces[index].address;
		names[name_count++].of = &pieces[index];
	}
	if (texts[1])
	{
		for (at = texts[1]; (line = next_line(&at)) != NULL;)
		{
			char *words = line, *name = next_word(&words), *address = next_word(&words);

			if (!name || *name == '#')
				continue;
			if (!address)
			{
				snprintf(problem, sizeof(problem), "%s: '%s' has no address", path, name);
				return 0;
			}
			names[name_count].name = name;
			names[name_count].address = (uint32_t)strtoul(address, NULL, 16);
			names[name_count++].of = NULL;
		}
	}
	qsort(names, name_count, sizeof(*names), by_name);
	for (size_t index = 1; index < name_count; index++)
		if (strcmp(names[index - 1].name, names[index].name) == 0)
		{
			snprintf(problem, sizeof(problem), "the data's index names two places %s", names[index].name);
			return 0;
		}
	return 1;
}

static int end_section(piece *current, writer *into)
{
	if (!current)
		return 1;
	current->data = into->data ? into->data : malloc(1);
	current->size = into->size;
	current->read = 1;
	memset(into, 0, sizeof(*into));
	return current->data != NULL;
}

static int read_group(const char *folder, const char *group)
{
	char path[PATH_SIZE], where[PATH_SIZE + 96], *text, *at, *line;
	piece *current = NULL;
	writer into = { 0 };
	unsigned number = 0;
	int ok = 1;

	snprintf(path, sizeof(path), "%s/pieces/%s.txt", folder, group);
	if ((text = read_file(path, NULL)) == NULL)
	{
		snprintf(problem, sizeof(problem), "%s cannot be read", path);
		return 0;
	}
	for (at = text; ok && (line = next_line(&at)) != NULL;)
	{
		char *item = skip_spaces(line);

		number++;
		if (!*item || *item == '#')
			continue;
		if (*item == '[')
		{
			char *end = strchr(item, ']');
			const named_address *found;

			if (!end_section(current, &into))
				ok = 0;
			if (end)
				*end = '\0';
			found = named(item + 1);
			if (!found || !found->of || strcmp(found->of->group, group) != 0)
			{
				snprintf(problem, sizeof(problem), "%s, line %u: the data's index has no piece %s in this file",
					path, number, item + 1);
				ok = 0;
			}
			else if (found->of->read)
			{
				snprintf(problem, sizeof(problem), "%s, line %u: a second section of %s", path, number, item + 1);
				ok = 0;
			}
			else
				current = found->of;
			continue;
		}
		if (!current)
		{
			snprintf(problem, sizeof(problem), "%s, line %u: an item before the first piece", path, number);
			ok = 0;
			continue;
		}
		snprintf(where, sizeof(where), "%s, line %u", path, number);
		ok = read_item(&into, item, where);
	}
	if (ok)
		ok = end_section(current, &into);
	free(into.data);
	free(text);
	return ok;
}

/* The pieces are loaded: the ones that must come right after another do */
static int check_follows(const char *folder)
{
	char path[PATH_SIZE], *text, *at, *line;
	int ok = 1;

	snprintf(path, sizeof(path), "%s/pieces/follows.txt", folder);
	if ((text = read_file(path, NULL)) == NULL)
		return 1;
	for (at = text; ok && (line = next_line(&at)) != NULL;)
	{
		char *words = line, *second = next_word(&words), *first = next_word(&words);
		const named_address *of_second, *of_first;

		if (!second || *second == '#')
			continue;
		if (!first || next_word(&words))
		{
			snprintf(problem, sizeof(problem), "%s: the line of %s is not of two pieces", path, second);
			ok = 0;
			break;
		}
		of_second = named(second);
		of_first = named(first);
		if (!of_second || !of_second->of || !of_first || !of_first->of)
		{
			snprintf(problem, sizeof(problem), "%s: %s is no piece", path,
				of_second && of_second->of ? first : second);
			ok = 0;
		}
		else if (of_first->address + of_first->of->size != of_second->address)
		{
			snprintf(problem, sizeof(problem), "the data's piece %s does not come right after %s", second, first);
			ok = 0;
		}
	}
	free(text);
	return ok;
}

/* ---- the program's data ---- */

static const piece *piece_at(uint32_t address)
{
	size_t low = 0, high = piece_count;

	while (low < high)
	{
		const size_t middle = (low + high) / 2;

		if (pieces[middle].address <= address)
			low = middle + 1;
		else
			high = middle;
	}
	if (low == 0)
		return NULL;
	return address - pieces[low - 1].address < pieces[low - 1].size ? &pieces[low - 1] : NULL;
}

const uint8_t *ngp_assets_data_at(uint32_t address)
{
	const piece *found = piece_at(address);

	return found ? found->data + (address - found->address) : NULL;
}

const uint8_t *ngp_assets_piece(const char *name, uint32_t *address, size_t *size)
{
	const named_address *found = named(name);

	if (!found || !found->of)
		return NULL;
	if (address)
		*address = found->of->address;
	if (size)
		*size = found->of->size;
	return found->of->data;
}

size_t ngp_assets_run(uint32_t address, size_t most)
{
	size_t length = 0;
	const piece *found = piece_at(address);

	while (found && length < most)
	{
		const size_t left = found->size - (address + length - found->address);

		length += left < most - length ? left : most - length;
		found = (found + 1 < pieces + piece_count && found[1].address == address + length) ? found + 1 : NULL;
	}
	return length;
}

size_t ngp_assets_count(size_t *bytes)
{
	size_t total = 0;

	for (size_t index = 0; index < piece_count; index++)
		total += pieces[index].size;
	if (bytes)
		*bytes = total;
	return piece_count;
}

int ngp_assets_loaded(void)
{
	return loaded;
}

const char *ngp_assets_load(const char *folder)
{
	free_all();
	if (!read_index(folder))
	{
		free_all();
		return problem[0] ? problem : "no memory for the data's index";
	}
	for (size_t index = 0; index < piece_count; index++)
	{
		size_t earlier = 0;

		while (earlier < index && strcmp(pieces[earlier].group, pieces[index].group) != 0)
			earlier++;
		if (earlier == index && !read_group(folder, pieces[index].group))
		{
			free_all();
			return problem[0] ? problem : "no memory for the data's pieces";
		}
	}
	for (size_t index = 0; index < piece_count; index++)
	{
		piece *each = &pieces[index];

		if (!each->read)
		{
			snprintf(problem, sizeof(problem), "the data's piece %s is in no section of %s/pieces/%s.txt", each->name,
				folder, each->group);
			free_all();
			return problem;
		}
		if (index + 1 < piece_count && each->address + each->size > pieces[index + 1].address)
		{
			snprintf(problem, sizeof(problem), "the data's pieces %s and %s share the bytes at %06X", each->name,
				pieces[index + 1].name, (unsigned)pieces[index + 1].address);
			free_all();
			return problem;
		}
	}
	if (!check_follows(folder))
	{
		free_all();
		return problem;
	}
	loaded = 1;
	return NULL;
}
