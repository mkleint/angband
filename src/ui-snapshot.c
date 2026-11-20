/**
 * \file ui-snapshot.c
 * \brief Fixed-size snapshot of the main screen, panels and player status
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
#include "cave.h"
#include "cmd-core.h"
#include "game-world.h"
#include "init.h"
#include "player.h"
#include "player-spell.h"
#include "player-timed.h"
#include "ui-menu.h"
#include "ui-snapshot.h"
#include "ui-term.h"
#include "z-color.h"

const uint32_t ui_snapshot_panel_flags[SNAPSHOT_NWINDOW_PANELS] = {
	PW_INVEN, PW_EQUIP, PW_MONLIST
};

/**
 * Width of a column of the spells panel, and of a spell name in it.
 */
#define SPELL_COL_WIDTH 40
#define SPELL_NAME_WIDTH 20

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

static void put_cell(uint16_t *chars, uint8_t *attrs, int x, int y,
		wchar_t c, uint8_t attr)
{
	if (x < 0 || x >= SNAPSHOT_COLS || y < 0 || y >= SNAPSHOT_ROWS) return;
	chars[y * SNAPSHOT_COLS + x] = (c < 0 || c > 0xFFFF) ? '?' : (uint16_t)c;
	attrs[y * SNAPSHOT_COLS + x] = attr;
}

/**
 * Status letter and colour of a spell, as in the game's spell menu.
 */
static char spell_status(const struct class_spell *spell, uint8_t *attr)
{
	uint8_t flags = player->spell_flags[spell->sidx];

	if (spell->slevel >= 99) {
		*attr = COLOUR_L_DARK;
		return '-';
	} else if (flags & PY_SPELL_FORGOTTEN) {
		*attr = COLOUR_YELLOW;
		return 'F';
	} else if (flags & PY_SPELL_LEARNED) {
		*attr = (flags & PY_SPELL_WORKED) ? COLOUR_WHITE : COLOUR_L_GREEN;
		return (flags & PY_SPELL_WORKED) ? 'L' : 'U';
	} else if (spell->slevel <= player->lev) {
		*attr = player->upkeep->new_spells ? COLOUR_L_BLUE : COLOUR_SLATE;
		return player->upkeep->new_spells ? 'S' : 'N';
	}
	*attr = COLOUR_RED;
	return '-';
}

/**
 * Draw the spells panel (layout in ui-snapshot.h) into blank chars/attrs.
 */
static void take_spells(uint16_t *chars, uint8_t *attrs)
{
	const struct class_magic *magic;
	int b, i, n = 0;

	if (!player || !player->class || !player->upkeep || !player->spell_flags
			|| !player->upkeep->inven || !character_dungeon || !cave)
		return;
	magic = &player->class->magic;

	for (b = 0; b < magic->num_books; b++) {
		const struct class_book *book = &magic->books[b];
		char inven = '-';

		for (i = 0; i < z_info->pack_size; i++) {
			const struct object *obj = player->upkeep->inven[i];

			if (obj && obj->tval == book->tval && obj->sval == book->sval) {
				inven = all_letters_nohjkl[i];
				break;
			}
		}

		for (i = 0; i < book->num_spells; i++, n++) {
			const struct class_spell *spell = &book->spells[i];
			int16_t csp = player->csp;
			int fail, x, y, k;
			uint8_t attr;
			char status = spell_status(spell, &attr);
			char head[8], tail[24];
			wchar_t name[SPELL_NAME_WIDTH + 1];
			size_t len;

			if (n >= 2 * SNAPSHOT_ROWS) return;

			/* Fail rate without the penalty for missing mana */
			if (player->csp < spell->smana) player->csp = spell->smana;
			fail = spell_chance(spell->sidx);
			player->csp = csp;

			/* The name may be UTF-8 ("Spear of Orome" with a diaeresis) */
			len = text_mbstowcs(name, spell->name, SPELL_NAME_WIDTH);
			if (len == (size_t)-1) len = 0;
			while (len < SPELL_NAME_WIDTH) name[len++] = L' ';

			strnfmt(head, sizeof(head), "%d%c%c ", b + 1, inven,
				all_letters_nohjkl[i]);
			strnfmt(tail, sizeof(tail), " %2d %3d %3d%% %c", spell->slevel,
				spell->smana, fail, status);

			x = (n / SNAPSHOT_ROWS) * SPELL_COL_WIDTH;
			y = n % SNAPSHOT_ROWS;
			for (k = 0; head[k]; k++)
				put_cell(chars, attrs, x++, y, (unsigned char)head[k], attr);
			for (k = 0; k < SPELL_NAME_WIDTH; k++)
				put_cell(chars, attrs, x++, y, name[k], attr);
			for (k = 0; tail[k]; k++)
				put_cell(chars, attrs, x++, y, (unsigned char)tail[k], attr);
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

	for (p = 0; p < SNAPSHOT_NWINDOW_PANELS; p++) {
		term *sub = NULL;

		for (j = 1; j < ANGBAND_TERM_MAX && !sub; j++) {
			if (angband_term[j]
					&& (window_flag[j] & ui_snapshot_panel_flags[p]))
				sub = angband_term[j];
		}
		copy_term(sub, s->panel_chars[p], s->panel_attrs[p]);
	}
	copy_term(NULL, s->panel_chars[SNAP_PANEL_SPELLS],
		s->panel_attrs[SNAP_PANEL_SPELLS]);
	take_spells(s->panel_chars[SNAP_PANEL_SPELLS],
		s->panel_attrs[SNAP_PANEL_SPELLS]);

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
