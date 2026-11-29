/**
 *    Name:        data_assets.h
 *    Description: a Neo Geo Pocket Color game's data as the game loads it from its assets: named pieces, and the
 *                 index of the addresses the program keeps (src/data_assets.c)
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The pieces are the game's extractor's (its tools/data_assets.py): FOLDER/pieces/pieces.txt gives each piece's
 *    name, the address the program has it at and the file it is in; the files give each one's bytes as typed items
 *    under [NAME]; code.txt (if there is one) the code places their refs name. The address of a piece is its
 *    identity: what the program keeps in its state (a pointer in RAM, an address in the code) is resolved through
 *    the index of the pieces, never through a cartridge or a BIOS dump. The Mega Drive's md/data_assets.h, with the
 *    TMP95C061's order: a word's and a long's lowest byte first.
 */
#ifndef NGP_DATA_ASSETS_H
#define NGP_DATA_ASSETS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Reads FOLDER/pieces: NULL, or what failed */
const char *ngp_assets_load(const char *folder);

/* Whether the assets are loaded */
int ngp_assets_loaded(void);

/* The byte at 'address' in the piece that holds it, or NULL where no piece has one */
const uint8_t *ngp_assets_data_at(uint32_t address);

/* The piece named 'name': its bytes, its address and its size, or NULL */
const uint8_t *ngp_assets_piece(const char *name, uint32_t *address, size_t *size);

/* The bytes from 'address' on that the pieces hold without a gap, at most 'most' */
size_t ngp_assets_run(uint32_t address, size_t most);

/* The pieces loaded, and the bytes they hold */
size_t ngp_assets_count(size_t *bytes);

#ifdef __cplusplus
}
#endif

#endif
