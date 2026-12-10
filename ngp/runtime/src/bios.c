/**
 *    Name:        bios.c
 *    Description: the Neo Geo Pocket Color BIOS's boot in C (ngp/bios.h)
 *    Version:     0.2.0
 *    Created:     27-11-2026
 *    Modified:    10-12-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    The writes the BIOS makes before it jumps to the cartridge, as ngpref --handover measured them on MAME
 *    0.289's ngp.cpp with the player's BIOS, on its two paths: from its reset, and at its restart at FF1800 when
 *    the NVRAM was loaded (ngp/bios.h says what each leaves). The values come from the hand-over's lists and from
 *    the BIOS's last steps read in its code; the names from Valley Bell's disassembly (spa.asm) where it has them,
 *    else from MAME's. ngpref --boot puts the boot in place of the BIOS at the hand-over and compares it. What the
 *    BIOS's run leaves beyond its writes (ngp_bios_leave) is the host's values, put where the chips keep them.
 */

#include "ngp/bios.h"

#include <string.h>

/* The BIOS's first set of monochrome palettes, 8 colours as 12-bit words: the 16 bytes at FF50B5 of the BIOS, which
   its boot (Bios_LoadPalSet) puts 8 times in 008380-0083FF. ngpref --boot compares them with the BIOS's dump each
   time it runs the boot */
const uint8_t ngp_bios_mono_palette[NGP_BIOS_MONO_PALETTE_SIZE] =
{
	0xFF, 0x0F, 0xDD, 0x0D, 0xBB, 0x0B, 0x99, 0x09, 0x77, 0x07, 0x44, 0x04, 0x33, 0x03, 0x00, 0x00
};

static void write16(void (*write)(uint32_t address, uint8_t data), uint32_t address, uint16_t value)
{
	write(address, (uint8_t)(value & 0xFF));
	write(address + 1, (uint8_t)(value >> 8));
}

void ngp_bios_boot(const ngp_boot *boot, uint32_t entry, void (*write)(uint32_t address, uint8_t data),
	ngp_boot_cpu *cpu)
{
	/* The TMP95C061's registers */

	/* The memory controller's chip selects and areas */
	write(0x00003C, 0x20); /* MSAR0 */
	write(0x00003D, 0xFF); /* MAMR0 */
	write(0x00003E, 0x80); /* MSAR1 */
	write(0x00003F, 0x7F); /* MAMR1 */
	write(0x00005C, 0xFF); /* MSAR2 */
	write(0x00005D, 0xFF); /* MAMR2 */
	write(0x00005E, 0xFF); /* MSAR3 */
	write(0x00005F, 0xFF); /* MAMR3 */
	write(0x000068, 0x17); /* B0CS */
	write(0x000069, 0x17); /* B1CS */
	write(0x00006A, 0x03); /* B2CS */
	write(0x00006B, 0x03); /* B3CS */
	write(0x00006C, 0x02); /* BEXCS */

	/* The ports, on the first boot only: at its restart the BIOS leaves them as the reset does */
	if (!boot->restart)
	{
		write(0x000001, 0x00); /* P1 */
		write(0x000004, 0x00); /* P1CR */
		write(0x000006, 0xFF); /* P2 */
		write(0x000009, 0xFF); /* P2FC */
		write(0x00000D, 0x08); /* P5 */
		write(0x000010, 0x34); /* P5CR */
		write(0x000011, 0x3C); /* P5FC */
		write(0x000013, 0xFF); /* P7 */
		write(0x000015, 0x3F); /* P6FC */
		write(0x000016, 0x00); /* P7CR */
		write(0x000017, 0x00); /* P7FC */
		write(0x000018, 0x3F); /* P8 */
		write(0x00001A, 0x2D); /* P8CR */
		write(0x00001B, 0x01); /* P8FC */
		write(0x00001E, 0x03); /* PA */
		write(0x00001F, 0xB2); /* PB */
		write(0x00002C, 0x0C); /* PACR */
		write(0x00002D, 0x0C); /* PAFC */
		write(0x00002E, 0x4C); /* PBCR */
		write(0x00002F, 0x4C); /* PBFC */
	}

	/* The 8-bit timers */
	write(0x000020, 0x80); /* TRUN */
	write(0x000022, 0x01); /* TREG0 */
	write(0x000023, 0x90); /* TREG1 */
	write(0x000024, 0x03); /* T01MOD */
	write(0x000025, 0xFC); /* TFFCR */
	write(0x000026, 0x90); /* TREG2 */
	write(0x000027, 0x62); /* TREG3 */
	write(0x000028, 0x04); /* T23MOD */

	/* The 16-bit timers 4 and 5 */
	write(0x000038, 0x30); /* T4MOD */
	write(0x000048, 0x30); /* T5MOD */

	/* The serial channel */
	write(0x000051, 0x20); /* SC0CR */
	write(0x000052, 0x69); /* SC0MOD */
	write(0x000053, 0x15); /* BR0CR */

	/* The A/D */
	write(0x00006D, 0x04); /* ADMOD */

	/* The watchdog */
	write(0x00006E, 0xF0); /* WatchdogCtrl */
	write(0x00006F, 0x4E); /* WatchdogTimer */

	/* The interrupt levels and the micro DMA's start vectors */
	write(0x000070, 0x0A); /* RTCIntLvl */
	write(0x000071, 0xDC); /* VBLZ80IntLvl */
	write(0x000072, 0x00); /* Int7IntLvl */
	write(0x000073, 0x00); /* Timer01IntLvl */
	write(0x000074, 0x00); /* Timer23IntLvl */
	write(0x000077, 0x00); /* INTES0 */
	write(0x000079, 0x00); /* DMA01EndIntLvl */
	write(0x00007A, 0x00); /* DMA23EndIntLvl */
	write(0x00007B, 0x04); /* IIMC */

	/* The I/O */
	write(0x000080, 0x00); /* I/O 80 */
	if (!boot->restart)
	{
		write(0x000090, 0xE0); /* I/O 90 */
		write(0x000091, boot->date[0]); /* Year */
		write(0x000092, boot->date[1]); /* Month */
		write(0x000093, boot->date[2]); /* Day */
		write(0x000094, boot->date[3]); /* Hour */
		write(0x000095, boot->date[4]); /* Minute */
		write(0x000096, boot->date[5]); /* Second */
		write(0x000097, boot->date[6]); /* I/O 97: the byte the BIOS writes with the date */
		write(0x000098, 0x00); /* I/O 98 */
		write(0x000099, 0x00); /* I/O 99 */
		write(0x00009A, 0x00); /* I/O 9A */
		write(0x00009B, 0x00); /* I/O 9B */
	}
	write(0x0000B2, 0x01); /* COMMState */
	write(0x0000B3, 0x04); /* I/O B3: bit 2 lets the power button raise the NMI */
	write(0x0000B4, 0x0A); /* I/O B4 */
	write(0x0000B5, 0x00); /* I/O B5 */
	write(0x0000B6, 0x05); /* Power Down/Start */
	write(0x0000B7, 0x00); /* Unknown */
	write(0x0000B8, 0xAA); /* PSGEnable: the sound chip off */
	write(0x0000B9, 0xAA); /* Z80Enable: the Z80 stopped */
	/* The BIOS's writes to the T6W28's ports (A0 PSG_NoiseR, A1 PSG_ToneL: FF, on the first boot only) and to the
	   Z80's NMI (BA Z80TriggerNMI) are left out, as their effect is the sound chips' state, not a byte the program
	   reads */
	write(0x0000BC, 0xFC); /* Z80Comm */

	/* The K2GE's registers and palettes */
	write(0x008000, 0xC0); /* VDPIntCtrlReg */
	write(0x008002, 0x00); /* VDPWindowOrgX */
	write(0x008003, 0x00); /* VDPWindowOrgY */
	write(0x008004, 0x00); /* VDPWindowSizeX */
	write(0x008005, 0x00); /* VDPWindowSizeY */
	write(0x008012, 0x00); /* VDPWindowColor */
	write(0x008020, 0x00); /* VDPSprScrollX */
	write(0x008021, 0x00); /* VDPSprScrollY */
	write(0x008030, 0x00); /* VDPScrollPrio */
	write(0x008032, 0x00); /* VDPPlane1_PosX */
	write(0x008033, 0x00); /* VDPPlane1_PosY */
	write(0x008034, 0x00); /* VDPPlane2_PosX */
	write(0x008035, 0x00); /* VDPPlane2_PosY */
	write(0x008101, 0x00); /* VDPSprPalMono */
	write(0x008102, 0x04); /* SPPLT02 */
	write(0x008103, 0x07); /* SPPLT03 */
	write(0x008105, 0x07); /* SPPLT11 */
	write(0x008106, 0x07); /* SPPLT12 */
	write(0x008107, 0x00); /* SPPLT13 */
	write(0x008109, 0x07); /* VDPScr1PalMono */
	write(0x00810A, 0x07); /* SC1PLT02 */
	write(0x00810B, 0x07); /* SC1PLT03 */
	if (!boot->restart)
	{
		write(0x00810D, 0x00); /* SC1PLT11 */
		write(0x00810E, 0x02); /* SC1PLT12 */
		write(0x00810F, 0x06); /* SC1PLT13 */
	}
	write(0x008111, 0x00); /* VDPScr2PalMono */
	write(0x008112, 0x00); /* SC2PLT02 */
	write(0x008113, 0x00); /* SC2PLT03 */
	if (!boot->restart)
	{
		write(0x008115, 0x07); /* SC2PLT11 */
		write(0x008116, 0x07); /* SC2PLT12 */
		write(0x008117, 0x07); /* SC2PLT13 */
	}
	write(0x008118, 0x80); /* VDPBGColor */

	/* The colour palettes 008200-00837F: the BIOS clears colours 1-3 of each of its 48 palettes */
	{
		uint32_t palette;

		for (palette = 0x008200; palette < 0x008380; palette += 8)
		{
			uint32_t offset;

			for (offset = 2; offset < 8; offset++)
			{
				write(palette + offset, 0x00);
			}
		}
	}

	/* 008380-0083FF: 8 times the same 16 bytes, the BIOS's table at FF50B5 (ngp_bios_mono_palette) */
	{
		uint32_t palette;
		uint32_t index;

		for (palette = 0; palette < 8; palette++)
		{
			for (index = 0; index < NGP_BIOS_MONO_PALETTE_SIZE; index++)
			{
				write(0x008380 + palette * 16 + index, ngp_bios_mono_palette[index]);
			}
		}
	}

	write(0x008400, 0xFF); /* LED Control */
	write(0x008402, 0x00); /* LEDFREG */
	write(0x0087E0, 0x47); /* RESET */
	write(0x0087F0, 0xAA); /* K2GE 7F0: AA opens the lock of MODE */
	write(0x0087E2, 0x00); /* MODE: the colour mode */
	write(0x0087F0, 0x55); /* K2GE 7F0: 55 closes it */
	write(0x0087F2, 0x00); /* K2GE 7F2 */
	write(0x0087F4, 0x80); /* K2GE 7F4 */

	/* The work RAM */
	/* The cartridge's entry, which the BIOS keeps there and jumps to */
	write16(write, 0x006C00, (uint16_t)(entry & 0xFFFF));
	write16(write, 0x006C02, (uint16_t)(entry >> 16));
	/* VBLANK: the frames with no key held, cleared when one is; at 8CA0 (ten minutes) the automatic power off */
	write16(write, 0x006C16, 0x0000);
	write16(write, 0x006C18, boot->ad_frames); /* VBLANK: the frames since the last battery reading */
	write16(write, 0x006C1A, 0x0258); /* the frames between battery readings (600) */
	write(0x006C20, 0x00); /* the power button's count */
	write(0x006C21, 0x02); /* the power button's I/O B1 as last read */
	write(0x006C24, 0x0A); /* the A/D's interrupt level, copied to INTE0AD */
	write(0x006C25, 0xDC); /* first boot's setup: summed with the setup's bytes, checked at shutdown */
	write(0x006C26, 0x00); /* read by SWI 1's routine */
	write(0x006C27, 0x00); /* first boot's setup: summed, checked at shutdown */
	write(0x006C28, 0x00); /* read by the game */
	write(0x006C29, 0x00); /* first boot's setup: summed, checked at shutdown */
	write(0x006C2A, 0x00); /* first boot's setup: summed, checked at shutdown */
	write(0x006C2B, 0x00); /* first boot's setup: summed, checked at shutdown */
	write(0x006C58, 0x03); /* byte_6C58: read by the game's WRITE_FLASH_RAM */
	write(0x006C59, 0x00); /* byte_6C59: read by the game's WRITE_FLASH_RAM and by the BIOS */
	write(0x006C5F, 0x00); /* the pad's I/O B0 as last read, from which BIOS_Joypad is made */
	write(0x006C7C, 0xA5); /* first boot's setup: checked at FF192C (A55A: the console has been set up) */
	write(0x006C7D, 0x5A);
	write(0x006DA2, 0x00); /* bit 7 checked: the routine returns when it is clear */
	write(0x006E80, 0x00); /* VBLANK: FF there skips the low-battery check */
	write(0x006F80, 0xFF); /* the battery's reading (the A/D's result) */
	write(0x006F81, 0x03);
	write(0x006F83, 0x40); /* byte_6F83: bit 3 stops the battery readings */
	write(0x006F85, 0x00); /* User_Shutdown: bits 6 and 7 checked by VBLANK */
	write(0x006F87, boot->language); /* NgpLangMode: 00 Japanese, 01 English */
	write(0x006F89, 0x00); /* bit 7 set while an A/D conversion runs */
	write(0x006F8A, 0x00); /* bit 7 checked */
	write(0x006F91, 0x10); /* NgpOSMode: 00 NGP, 10 NGP Color */
	write(0x006F94, 0x00); /* first boot's setup: summed, checked at shutdown */

	/* The RAM's interrupt vectors, BIOSIntVectors: the 18 set to the BIOS's RETI at FF23DF, as its routine at
	   FF239D does */
	{
		uint32_t index;

		for (index = 0; index < 18; index++)
		{
			write(0x006FB8 + index * 4, 0xDF);
			write(0x006FB8 + index * 4 + 1, 0x23);
			write(0x006FB8 + index * 4 + 2, 0xFF);
			write(0x006FB8 + index * 4 + 3, 0x00);
		}
	}

	/* The CPU's registers */
	memset(cpu, 0, sizeof(*cpu));
	cpu->pc = entry;
	cpu->sr = 0xF842; /* the system mode, IFF 7, MAX, register bank 0 */
	cpu->xhl[3] = 0x5040; /* left by the BIOS's earlier routines */
	cpu->xix = 0x00FF23C3; /* the BIOS's table of VBLANK handlers, from its last routine, FF23B4 */
	cpu->xiy = 0x00FF23DF; /* the RETI it put in every vector, FF239D */
	cpu->xiz = 0x6480; /* left by the BIOS's earlier routines */
	cpu->xssp = 0x6C00; /* the stack under the entry it keeps at 6C00 */
}

#define INTET32      4       /* the TMP95C061's int_reg of timers 2 and 3 */
#define K2GE_STATUS  0x010   /* the K2GE's status: bit 6 in VBLANK */

void ngp_bios_leave(const ngp_boot *boot, const ngp_boot_cpu *cpu, ngp_tmp95c061 *chip, uint8_t *k2ge)
{
	const ngp_boot_run *run = &boot->run;
	const int vblank = run->time % NGP_FRAME_CLOCKS / NGP_LINE_CLOCKS >= NGP_VBLANK_LINE;
	unsigned channel;

	if (boot->restart)
		ngp_board.clock = run->clock;
	chip->timer_pre = run->timer_pre;
	chip->to1 = run->to1;
	chip->to3 = run->to3;
	ngp_board.old_to3 = run->to3;
	if (run->timer3_request)
		chip->int_reg[INTET32] |= 0x80;
	if (vblank)
	{
		chip->level[NGP_TMP95C061_INT4] = 1;
		k2ge[K2GE_STATUS] |= 0x40;
	}
	for (channel = 0; channel < 4; channel++)
	{
		chip->dmas[channel] = cpu->dmas[channel];
		chip->dmad[channel] = cpu->dmad[channel];
		chip->dmac[channel] = cpu->dmac[channel];
		chip->dmam[channel] = cpu->dmam[channel];
	}
	chip->check_irqs = 0;
}
