/**
 *    Name:        bios.h
 *    Description: the Neo Geo Pocket Color BIOS's boot in C: the console as the BIOS leaves it when it starts the
 *                 cartridge (the hand-over)
 *    Version:     0.2.0
 *    Created:     27-11-2026
 *    Modified:    10-12-2026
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
 *    on how long the BIOS ran, and on what the user chose, the host gives (ngp_boot): some of it the boot writes
 *    (6C18, 6F87, the date), and the rest, no write of the boot's, is how the BIOS's run leaves the chips
 *    (ngp_boot_run), which ngp_bios_leave puts in them after the boot. A host that runs the real BIOS and puts
 *    only the boot's writes in place of its writes (ngpref --boot) has the chips as it left them.
 */
#ifndef NGP_BIOS_H
#define NGP_BIOS_H

#include "ngp/machine.h"
#include "ngp/t6w28.h"
#include "ngp/tmp95c061.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* How the BIOS's run leaves the console at the hand-over, which its writes do not say: how long it ran, what its
   8-bit timers' flip-flops and the T6W28 were doing. A host gives what it measured there (ngpref's chips at the
   hand-over, for the cartridge and the path) */
typedef struct ngp_boot_run
{
	uint64_t time;                   /* the hand-over, in master clocks from power on: where the beam is says
	                                    whether it is in VBLANK (the K2GE's status, INT4) */
	uint64_t next_second;            /* when the real-time clock's next second comes, likewise */
	ngp_clock clock;                 /* the real-time clock then (with 'restart'; else the date set below) */
	uint32_t timer_pre;              /* the TMP95C061's prescaler, which says when its timers and the Z80's IRQ
	                                    (timer 3, TO3) step */
	uint8_t to1, to3;                /* its outputs TO1 and TO3 (TO3 on port A too) */
	uint8_t timer3_request;          /* 1: timer 3's interrupt requested and not taken (its level is 0) */
	ngp_t6w28 t6w28;                 /* the T6W28 as the BIOS's Z80 driver leaves it: a game's driver may not write
	                                    all of it before it sounds, and a voice with no volume goes on counting */
	uint64_t t6w28_samples;          /* the samples it had made then, from time 0, when its stream was last brought
	                                    up to date: its next run starts there (ngp/t6w28.h: where the runs start
	                                    matters) */
} ngp_boot_run;

/* The palette that the boot puts in 008380-0083FF, 8 times: the BIOS's first set of monochrome palettes, 8 colours
   (12-bit, little-endian words 0FFF 0DDD 0BBB 0999 0777 0444 0333 0000, white to black) that the BIOS has at FF50B5
   and its Bios_LoadPalSet copies there. The boot has them as constants (ngp_bios_mono_palette), so the host gives
   nothing and needs no BIOS dump. ngpref --boot checks them against its dump's 16 bytes at
   NGP_BIOS_MONO_PALETTE every time it runs the boot */
#define NGP_BIOS_MONO_PALETTE      0xFF50B5u
#define NGP_BIOS_MONO_PALETTE_SIZE 16u
extern const uint8_t ngp_bios_mono_palette[NGP_BIOS_MONO_PALETTE_SIZE];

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
	ngp_boot_run run;                /* what ngp_bios_leave puts in the chips (ngp_bios_boot does not read it) */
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

/* After ngp_bios_boot, through the board and with its writes in the chips: the rest of what the BIOS's run leaves
   (boot->run), put in the TMP95C061's devices 'chip' (with the micro DMA's registers of 'cpu'), in the K2GE's
   16 KB 'k2ge' and in the board (the clock, port A's TO3). The time and the T6W28 are the host's to start its
   console and its sound side with (run.time, run.next_second, run.t6w28, run.t6w28_samples) */
void ngp_bios_leave(const ngp_boot *boot, const ngp_boot_cpu *cpu, ngp_tmp95c061 *chip, uint8_t *k2ge);

#ifdef __cplusplus
}
#endif

#endif
