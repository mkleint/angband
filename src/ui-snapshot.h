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
 * Panels, each the size of the main screen.
 *
 * The first SNAPSHOT_NWINDOW_PANELS are the contents of sub-windows, taken
 * from the first sub-window whose window_flag has ui_snapshot_panel_flags[i].
 * Such a panel is blank if no such window exists.
 *
 * The spells panel is drawn from the game state (the game has no spell
 * window): every spell of the player's class in book order, rows 0-23 of
 * columns 0-39, then of columns 40-79, each entry
 *   "%d%c%c %-20.20s %2d %3d %3d%% %c"
 * that is: book number (1-based, class book order), inventory letter of that
 * book or '-' if it is not carried, spell letter in the book's menu, name,
 * level, mana, fail rate as if there were enough mana (the mana penalty is
 * left out; everything else, e.g. a necromancer on a lit grid, is in),
 * status: L learned, U learned but untried, S learnable now, N level reached
 * but no new spell slot, F forgotten, - level too high. Colours follow the
 * game's spell menu. Blank for classes without spells.
 */
enum {
	SNAP_PANEL_INVEN = 0,
	SNAP_PANEL_EQUIP,
	SNAP_PANEL_MONLIST,
	SNAPSHOT_NWINDOW_PANELS,
	SNAP_PANEL_SPELLS = SNAPSHOT_NWINDOW_PANELS,
	SNAPSHOT_NPANELS
};

extern const uint32_t ui_snapshot_panel_flags[SNAPSHOT_NWINDOW_PANELS];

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
