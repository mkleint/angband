/**
 * \file ui-snapshot.c
 * \brief Fixed-size snapshot of the main screen and player status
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

#include "angband.h"
#include "game-world.h"
#include "player.h"
#include "player-timed.h"
#include "ui-snapshot.h"
#include "ui-term.h"

const uint32_t ui_snapshot_panel_flags[SNAPSHOT_NPANELS] = {
	PW_INVEN, PW_EQUIP, PW_MONLIST
};

/**
 * Copy a term's requested contents; cells outside the term stay blank.
 */
static void copy_term(const term *t, uint16_t *chars, uint8_t *attrs)
{
	int x, y;

	for (y = 0; y < SNAPSHOT_CELLS; y++) chars[y] = ' ';
	if (!t || !t->scr) return;

	for (y = 0; y < MIN(t->hgt, SNAPSHOT_ROWS); y++) {
		for (x = 0; x < MIN(t->wid, SNAPSHOT_COLS); x++) {
			wchar_t c = t->scr->c[y][x];
			int i = y * SNAPSHOT_COLS + x;

			chars[i] = (c < 0 || c > 0xFFFF) ? '?' : (uint16_t)c;
			attrs[i] = (uint8_t)t->scr->a[y][x];
		}
	}
}

/**
 * Capture the main term's and the panels' requested contents and the
 * player's status.
 */
void ui_snapshot_take(struct ui_snapshot *s)
{
	term *t = angband_term[0] ? angband_term[0] : Term;
	int p, j;

	memset(s, 0, sizeof(*s));
	copy_term(t, s->chars, s->attrs);
	if (t && t->scr) {
		s->cursor_x = (uint16_t)t->scr->cx;
		s->cursor_y = (uint16_t)t->scr->cy;
	}

	for (p = 0; p < SNAPSHOT_NPANELS; p++) {
		term *sub = NULL;

		for (j = 1; j < ANGBAND_TERM_MAX && !sub; j++) {
			if (angband_term[j]
					&& (window_flag[j] & ui_snapshot_panel_flags[p]))
				sub = angband_term[j];
		}
		copy_term(sub, s->panel_chars[p], s->panel_attrs[p]);
	}

	if (player) {
		s->stats[SNAP_DEPTH] = player->depth;
		s->stats[SNAP_MAX_DEPTH] = player->max_depth;
		s->stats[SNAP_LEV] = player->lev;
		s->stats[SNAP_MAX_LEV] = player->max_lev;
		s->stats[SNAP_EXP] = player->exp;
		s->stats[SNAP_MAX_EXP] = player->max_exp;
		s->stats[SNAP_CHP] = player->chp;
		s->stats[SNAP_MHP] = player->mhp;
		s->stats[SNAP_CSP] = player->csp;
		s->stats[SNAP_MSP] = player->msp;
		s->stats[SNAP_AU] = player->au;
		s->stats[SNAP_TURN] = turn;
		s->stats[SNAP_FOOD] = player->timed ? player->timed[TMD_FOOD] : 0;
		s->stats[SNAP_RACE] = player->race ? (int32_t)player->race->ridx : -1;
		s->stats[SNAP_CLASS] = player->class ? (int32_t)player->class->cidx : -1;
		s->stats[SNAP_IS_DEAD] = player->is_dead ? 1 : 0;
	}
}

/**
 * Write a snapshot in the layout documented in ui-snapshot.h.
 */
bool ui_snapshot_write(FILE *fp, const struct ui_snapshot *s)
{
	return fwrite(s->stats, sizeof(s->stats[0]), SNAPSHOT_NSTATS, fp)
			== SNAPSHOT_NSTATS
		&& fwrite(&s->cursor_x, 2, 1, fp) == 1
		&& fwrite(&s->cursor_y, 2, 1, fp) == 1
		&& fwrite(s->chars, 2, SNAPSHOT_CELLS, fp) == SNAPSHOT_CELLS
		&& fwrite(s->attrs, 1, SNAPSHOT_CELLS, fp) == SNAPSHOT_CELLS
		&& fwrite(s->panel_chars, 2, SNAPSHOT_NPANELS * SNAPSHOT_CELLS, fp)
			== SNAPSHOT_NPANELS * SNAPSHOT_CELLS
		&& fwrite(s->panel_attrs, 1, SNAPSHOT_NPANELS * SNAPSHOT_CELLS, fp)
			== SNAPSHOT_NPANELS * SNAPSHOT_CELLS;
}
