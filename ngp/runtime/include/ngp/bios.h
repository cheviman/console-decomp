/**
 *    Name:        bios.h
 *    Description: the Neo Geo Pocket Color BIOS's boot in C: the console as the BIOS leaves it when it starts the
 *                 cartridge (the hand-over)
 *    Version:     0.1.0
 *    Created:     27-11-2026
 *    Modified:    27-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    What the NGPC BIOS leaves for the program when it jumps to the entry the cartridge's header holds at
 *    20001C, as ngpref --handover measures it on MAME 0.289's ngp.cpp: the TMP95C061's registers, the I/O at
 *    000080-0000BF, the K2GE's registers and palettes, the BIOS's variables in the work RAM that the program and
 *    the BIOS's routines it goes on running read, the RAM's interrupt vectors, and the CPU's registers. The BIOS's
 *    routines the program goes on using (its interrupt handlers, SWI 1, the calls through FFFE00) are not here:
 *    they are translated with the game, from the player's BIOS dump.
 *
 *    MAME starts the BIOS in one of two ways (ngp.cpp's machine_reset), and the BIOS leaves the console
 *    differently after each. From its reset vector, on a console whose NVRAM was not loaded (one never set up),
 *    it sets the ports, the serial channel and the clock, and asks the language and the date. At FF1800 when the
 *    NVRAM was loaded, it leaves the ports as the reset leaves them, and the work RAM and the first 32 bytes of
 *    the I/O are the NVRAM's.
 *
 *    The boot writes through the host's 'write', in the order the BIOS does where the order matters (the K2GE's
 *    colour mode behind its lock at 87F0): the board's ngp_write8 for a game, which reaches the chips as the
 *    BIOS's writes did. It leaves out the BIOS's writes to the sound side's ports (the T6W28's at A0 and A1 and
 *    the Z80's NMI at BA), whose effect is the sound chips' state, not a byte the program reads. What depends
 *    on how long the BIOS ran, and on what the user chose, the host gives.
 */
#ifndef NGP_BIOS_H
#define NGP_BIOS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What the boot takes from the host */
typedef struct ngp_boot
{
	int restart;                     /* the NVRAM was loaded: the BIOS's restart at FF1800 (else its reset) */
	uint16_t ad_frames;              /* 6C18: the frames since the last battery reading, which say when the
	                                    next one comes (a reading every 600): 01BF after the BIOS's logo, 000A
	                                    after its first setup */
	uint8_t language;                /* 6F87 NgpLangMode: 00 Japanese, 01 English */
	uint8_t date[7];                 /* without 'restart': the bytes the BIOS writes at 091-097 for the date the
	                                    user set (BCD year % 100, month, day, hour, minute, second, then 097:
	                                    99 01 01 00 00 00 35 for 1999-01-01 00:00:00) */
} ngp_boot;

/* The CPU's registers as the BIOS leaves them, for the host to start the program with */
typedef struct ngp_boot_cpu
{
	uint32_t pc;                     /* the cartridge's entry */
	uint16_t sr;
	uint32_t xwa[4], xbc[4], xde[4], xhl[4];    /* banks 0-3 */
	uint32_t xix, xiy, xiz, xnsp, xssp;
	uint32_t dmas[4], dmad[4];       /* the micro DMA's sources and destinations */
	uint16_t dmac[4];                /* its counts */
	uint8_t dmam[4];                 /* its modes */
} ngp_boot_cpu;

/* The console as the BIOS leaves it for the cartridge whose header's entry (20001C, 4 bytes) is 'entry':
   the writes through 'write', and the CPU's registers in 'cpu' */
void ngp_bios_boot(const ngp_boot *boot, uint32_t entry, void (*write)(uint32_t address, uint8_t data),
	ngp_boot_cpu *cpu);

#ifdef __cplusplus
}
#endif

#endif
