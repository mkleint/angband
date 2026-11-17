/**
 * \file ui-snapshot.h
 * \brief Fixed-size snapshot of the main screen, sub-window panels and
 * player status
 *
 * Used by external tools (the Borg trace and the headless front end) so that
 * recorded demonstrations and live observations share one binary layout.
 *
 * This work is free software; you can redistribute it and/or modify it
 * under the terms of either:
 *
 * a) the GNU General Public License as published by the Free Software
 *    Foundation, version 2, or
 *
 * b) the "Angband licence":
 *    This software may be copied and distributed for educational, research,
 *    and not for profit purposes provided that this copyright and statement
 *    are included in all such copies.  Other copyrights may also apply.
 */

#ifndef INCLUDED_UI_SNAPSHOT_H
#define INCLUDED_UI_SNAPSHOT_H

#include "angband.h"

#define SNAPSHOT_ROWS 24
#define SNAPSHOT_COLS 80
#define SNAPSHOT_CELLS (SNAPSHOT_ROWS * SNAPSHOT_COLS)

/**
 * Indices into ui_snapshot.stats.
 */
enum {
	SNAP_DEPTH = 0,
	SNAP_MAX_DEPTH,
	SNAP_LEV,
	SNAP_MAX_LEV,
	SNAP_EXP,
	SNAP_MAX_EXP,
	SNAP_CHP,
	SNAP_MHP,
	SNAP_CSP,
	SNAP_MSP,
	SNAP_AU,
	SNAP_TURN,
	SNAP_FOOD,
	SNAP_RACE,
	SNAP_CLASS,
	SNAP_IS_DEAD,
	SNAPSHOT_NSTATS
};

/**
 * Panels: the contents of sub-windows (same size as the main screen), taken
 * from the first sub-window whose window_flag has ui_snapshot_panel_flags[i].
 * A panel is blank if no such window exists.
 */
enum {
	SNAP_PANEL_INVEN = 0,
	SNAP_PANEL_EQUIP,
	SNAP_PANEL_MONLIST,
	SNAPSHOT_NPANELS
};

extern const uint32_t ui_snapshot_panel_flags[SNAPSHOT_NPANELS];

/**
 * Serialized (native little-endian, no padding) as:
 *   int32 stats[SNAPSHOT_NSTATS]
 *   uint16 cursor_x, cursor_y
 *   uint16 chars[SNAPSHOT_CELLS]   (row major; wide chars clamped to 0xFFFF)
 *   uint8  attrs[SNAPSHOT_CELLS]
 *   uint16 panel_chars[SNAPSHOT_NPANELS][SNAPSHOT_CELLS]
 *   uint8  panel_attrs[SNAPSHOT_NPANELS][SNAPSHOT_CELLS]
 */
struct ui_snapshot {
	int32_t stats[SNAPSHOT_NSTATS];
	uint16_t cursor_x, cursor_y;
	uint16_t chars[SNAPSHOT_CELLS];
	uint8_t attrs[SNAPSHOT_CELLS];
	uint16_t panel_chars[SNAPSHOT_NPANELS][SNAPSHOT_CELLS];
	uint8_t panel_attrs[SNAPSHOT_NPANELS][SNAPSHOT_CELLS];
};

#define SNAPSHOT_BYTES (SNAPSHOT_NSTATS * 4 + 2 * 2 \
	+ (1 + SNAPSHOT_NPANELS) * SNAPSHOT_CELLS * 3)

void ui_snapshot_take(struct ui_snapshot *s);
bool ui_snapshot_write(FILE *fp, const struct ui_snapshot *s);

#endif /* INCLUDED_UI_SNAPSHOT_H */
