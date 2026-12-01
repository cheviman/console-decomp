/**
 *    Name:        sound_cpu.h
 *    Description: runs a Neo Geo Pocket Color game's decompiled Z80 sound program on the console's time, with the
 *                 timing model's rules (sound_cpu.c)
 *    Version:     0.2.0
 *    Created:     29-11-2026
 *    Modified:    30-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    Time is the console's master clock (a TLCS-900/H cycle, 6.144 MHz); the Z80 runs at half of it. The host
 *    calls these as the TLCS-900/H's writes and timer 3 reach the Z80 (ngp/machine.h's hooks), and ngp_sound_run
 *    whenever its time moves on; the program reaches the console through the host's functions, at the time its
 *    block starts (ngp_sound_now).
 */
#ifndef NGP_SOUND_CPU_H
#define NGP_SOUND_CPU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ngp_sound_host
{
	void (*psg_write)(uint64_t time, unsigned offset, uint8_t data);    /* 4000-4001: the T6W28 */
	uint8_t (*comm_read)(void);              /* the Z80 reads 8000 */
	void (*comm_write)(uint8_t data);        /* the Z80 writes 8000 */
	void (*int5)(int state);                 /* 1: a write to C000; 0: a write to a port */
	void (*trace)(uint16_t address, uint64_t time);   /* (optional) a function started (sound_trace) */
	/* the program left its path, at 'address' ('what' has its time): the run ends there, and it does not return.
	   If it does, or is none, the process ends (status 3) */
	void (*fault)(const char *what, uint32_t address);
} ngp_sound_host;

/* The game's sound program's ways in (its decompiled C) */
void SoundReset(void);
void SoundIRQ(void);
void SoundNMI(void);
void SoundMainLoop(void);
void sound_registers_push(void);            /* the registers its functions share, kept around a handler */
void sound_registers_pop(void);

void ngp_sound_attach(uint64_t time, const ngp_sound_host *host);
void ngp_sound_run(uint64_t time);           /* the program, while the console lets it, up to 'time' */
void ngp_sound_start(uint64_t time);         /* 0000B9 = 55: the Z80 starts from its reset, its IRQ cleared */
void ngp_sound_stop(uint64_t time);          /* 0000B9 = AA */
void ngp_sound_nmi(uint64_t time);           /* 0000BA: its handler runs at once, between two turns */
void ngp_sound_irq(uint64_t time);           /* timer 3's output rose: the Z80's IRQ raised, and taken as the NMI is */

uint64_t ngp_sound_now(void);                /* when the block running does what it does */
uint64_t ngp_sound_cycles(void);             /* the Z80's cycles so far */

#ifdef __cplusplus
}
#endif

#endif
