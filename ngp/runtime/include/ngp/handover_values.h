/**
 *    Name:        handover_values.h
 *    Description: the console's time and chips at the BIOS's hand-over as text, to compare a boot with the BIOS's
 *    Version:     0.1.0
 *    Created:     29-11-2026
 *    Modified:    29-11-2026
 *    Author:      Sebastian Toyos
 *
 *    license:BSD-3-Clause
 *    ngpref --handover-run writes it from the runtime's chips beside MAME's when the BIOS hands over, and a game that
 *    starts there with no BIOS can write it from its own: where the two files differ, the boot (ngp/bios.h) leaves
 *    something else. The values of ngp_boot_run are among them.
 */
#ifndef NGP_HANDOVER_VALUES_H
#define NGP_HANDOVER_VALUES_H

#include "ngp/t6w28.h"
#include "ngp/tmp95c061.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Writes in 'path', a name and its values a line: the time, the next second, the board's clock, TO3 and flash chip 0,
   every member of the TMP95C061's devices and of the T6W28, and the T6W28's samples made. 1 when it is written */
int ngp_write_handover_values(const char *path, uint64_t time, uint64_t next_second, const ngp_tmp95c061 *chip,
	const ngp_t6w28 *t6w28, uint64_t t6w28_samples);

#ifdef __cplusplus
}
#endif

#endif
