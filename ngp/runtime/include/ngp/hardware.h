/**
 *    Name:        hardware.h
 *    Description: the console's hardware as a Neo Geo Pocket Color game's decompiled C reaches it: what the
 *                 functions that do the game's work call. This is the interface; src/hardware.c is the Pocket's
 *                 side of it, and a port to another machine writes its own
 *    Version:     0.1.0
 *    Created:     14-12-2026
 *    Modified:    14-12-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The functions of a game that are only hardware are not here: the generation puts their bodies in files of the
 *    Pocket's side (pocket_video.c and the like), and a port writes its own under the same names.
 *
 *    A place of the video memory is still the Pocket's address (16 bits): the game keeps such places in its RAM,
 *    and works out the next column and row from them. A call that reads or writes there takes no time and takes no
 *    interrupt. A build for the checks (NGP_HARDWARE_CHECK) stops where such a call's address is not in its region.
 */
#ifndef NGP_HARDWARE_H
#define NGP_HARDWARE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- video ---- */

/* The scroll planes' tile maps (9000 the first plane's, 9800 the second's): an entry is a tile number, its
   palette and its flips, a word. A pair is two entries side by side, the left one in the low half */
uint32_t video_map_get(uint32_t cell);
void video_map_put(uint32_t cell, uint32_t entry);
void video_map_put_pair(uint32_t cell, uint32_t entries);
/* One word (a line of eight pixels) of the tile patterns (A000-BFFF, 16 bytes a tile) */
void video_tiles_put(uint32_t place, uint32_t pixels);
/* The sprites' X offset, as the console has it (the program reads it back) */
uint32_t video_sprite_offset_x(void);
/* Which scroll plane is in front: bit 7 clear the first, set the second */
void video_planes_order(uint32_t order);
/* The background's colour register (bit 7 and not bit 6 turn it on, bits 0-2 its colour), and the background's and
   the outside of the window's first colour (12 bits, 0BGR) */
void video_backdrop_select(uint32_t value);
void video_backdrop_colour(uint32_t colour);
void video_outside_colour(uint32_t colour);
/* The colour of the outside of the window (bits 0-2), and the picture's negative (bit 7) */
void video_window_colour(uint32_t value);
/* The line effects' timer, which counts the screen's lines: stopped; its clock (0: the lines); and how many lines
   to its next interrupt, which the program's handler takes (Timer0Callback) */
void video_raster_stop(void);
void video_raster_clock(uint32_t mode);
void video_raster_lines(uint32_t lines);

/* ---- sound ---- */

void sound_driver_stop(void);                    /* the sound CPU and the sound chip off */
void sound_driver_start(void);                   /* and on: the driver runs from its start */
uint32_t sound_comm_read(void);                  /* the byte the two CPUs pass */
void sound_comm_write(uint32_t value);
void sound_nmi(void);                            /* the sound CPU's interrupt: there is a command in that byte */
uint32_t sound_done_count(void);                 /* the driver's count of the commands it carried out */

/* ---- input ---- */

uint32_t input_buttons(void);                    /* the joypad as the VBlank left it (BIOS_Joypad) */
uint32_t input_state_flags(void);                /* the system's state byte beside it (SysStateFlags) */

/* ---- the system ---- */

void watchdog_clear(void);
/* What the BIOS keeps for the program: a shutdown it asks for and the program's answer to it, the language and the
   console's mode (10h and above: a colour console) */
uint32_t system_shutdown_requested(void);
void system_shutdown_set(uint32_t value);
uint32_t system_answer(void);
void system_answer_set(uint32_t value);
uint32_t system_language(void);
uint32_t system_os_mode(void);
/* The routine the program's next system call (SYSTEM_CALL) goes to */
void system_call_select(uint32_t routine);

/* ---- the save memory ---- */

uint32_t save_read(uint32_t address);            /* a byte of the save blocks, or of a buffer in the work RAM */

/* ---- the interrupts and the time ---- */

void irq_off(void);                              /* EI 7: only the NMI */
void irq_on(void);                               /* EI 0: every one */
void irq_point(void);                            /* where a pending interrupt is taken */
void irq_return(void);                           /* a system call's RETI put the SR back */
void irq_restored(void);                         /* the SR put back by the program */
void frame_wait(void);                           /* the program waits, and the time passes */

#ifdef __cplusplus
}
#endif

#endif
