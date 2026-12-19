/**
 * \file borg-oracle.c
 * \brief On-demand read-only Borg oracle for DAgger supervision
 *
 * This work is free software; you can redistribute it and/or modify it
 * under the terms of either:
 *
 * a) the GNU General Public License as published by the Free Software
 *    Foundation, version 2, or
 *
 * b) the "Angband License":
 *    This software may be copied and distributed for educational, research,
 *    and not for profit purposes provided that this copyright and statement
 *    are included in all such copies.  Other copyrights may also apply.
 */

#include "borg-oracle.h"

#ifdef ALLOW_BORG

#include "../cmd-core.h"
#include "../game-world.h"
#include "../option.h"
#include "../player.h"
#include "../player-timed.h"
#include "../ui-input.h"
#include "../ui-term.h"
#include "../z-rand.h"

#include "borg.h"
#include "borg-flow-kill.h"
#include "borg-flow-take.h"
#include "borg-init.h"
#include "borg-io.h"
#include "borg-messages.h"
#include "borg-think.h"
#include "borg-trait.h"

#define BORG_ORACLE_MAX_THINK_ITERS 50

bool borg_oracle_active = false;

static struct chunk *last_oracle_cave = NULL;
static int last_oracle_depth = -999;
static int32_t last_oracle_turn = -1;

static bool oracle_ensure_init(void)
{
	bool saved_cheat_live;
	uint32_t saved_redraw;

	if (borg_initialized && !game_closed) return true;

	if (borg_initialized) {
		borg_free();
	}

	last_oracle_cave = NULL;
	last_oracle_depth = -999;
	last_oracle_turn = -1;

	/* Prevent borg_init() from drawing from Angband's game RNG. */
	if (!borg_rand_local) {
		borg_rand_local = 0x5EED1234u;
	}

	saved_cheat_live = OPT(player, cheat_live);
	saved_redraw = player->upkeep->redraw;

	Term_save();
	borg_init();
	Term_load();

	player->upkeep->redraw = saved_redraw;
	option_set("cheat_live", saved_cheat_live);
	borg.status.cheat_death = false;
	borg.status.active = false;
	borg_update_entrypoint(false);

	if (borg_init_failure) {
		borg_initialized = false;
		borg_free();
		return false;
	}

	return true;
}

enum borg_oracle_status borg_oracle_query(
	bool reset_burst, keycode_t *keys, int max_keys, int *nkeys, keycode_t *qdir)
{
	bool saved_rand_quick;
	uint32_t saved_rand_value;
	uint32_t saved_redraw;
	struct loc cursor;
	struct keypress pkey = { EVT_KBRD, 0, 0 };
	uint8_t t_a = 0;
	char sbuf[16];
	bool in_store_screen;
	bool store_prompt;
	bool level_changed;
	uint32_t qdir_serial = 0;
	uint32_t serial = 0;
	bool thought = false;
	int iter, n, i;
	enum borg_oracle_status status = BORG_ORACLE_SKIP;

	if (nkeys) *nkeys = 0;
	if (qdir) *qdir = 0;

	if (!character_dungeon || !player || player->is_dead
			|| player->upkeep->resting || cmd_get_nrepeats() > 0) {
		return BORG_ORACLE_SKIP;
	}

	if (max_keys > BORG_ORACLE_MAX_KEYS) max_keys = BORG_ORACLE_MAX_KEYS;

	saved_rand_quick = Rand_quick;
	saved_rand_value = Rand_value;
	saved_redraw = player->upkeep->redraw;
	borg_oracle_active = true;

	if (!oracle_ensure_init()) {
		goto cleanup;
	}

	/* Run Borg thinking on its own local RNG so game RNG stays untouched. */
	Rand_quick = true;
	Rand_value = borg_rand_local;

	Term_locate(&cursor.x, &cursor.y);
	borg_notice_player();
	/*
	 * Sync timed flags that borg_notice_player() only sets on and relies on
	 * borg-messages.c to clear; in oracle mode the student may advance turns
	 * past expiration without the Borg seeing the wear-off message.
	 */
	borg.temp.prot_from_evil = (player->timed[TMD_PROTEVIL] != 0);
	borg.temp.fast           = (player->timed[TMD_FAST] != 0);
	borg.temp.sprint         = (player->timed[TMD_SPRINT] != 0);
	borg.temp.terror         = (player->timed[TMD_TERROR] != 0);
	borg.temp.stone_skin     = (player->timed[TMD_STONESKIN] != 0);
	borg.temp.slow           = (player->timed[TMD_SLOW] != 0);
	borg.fake.fast           = false;
	if (!player->timed[TMD_SINVIS]) {
		borg.see_inv = 0;
	}
	borg_flush();
	borg.status.cancel = false;
	borg.status.save = false;
	borg.status.failure = false;
	borg.targeting = false;
	if (borg.trait[BI_CDEPTH] >= 1) {
		borg.in_shop = false;
	}

	/*
	 * Detect level changes that occurred behind the Borg's back (e.g., L1->L2->L1
	 * while the student drove). On a new burst after student-driven steps on the
	 * same level, clear stale goals/monsters/objects so the Borg re-plans cleanly
	 * from the current visible state, while preserving antibounce_count across
	 * closely spaced bursts so the Borg can still break its own 2-tile bounces.
	 */
	level_changed = (last_oracle_cave != NULL)
		&& (cave != last_oracle_cave || player->depth != last_oracle_depth);
	if (reset_burst || level_changed) {
		bool long_gap = (last_oracle_turn < 0) || (turn - last_oracle_turn > 200);
		borg.goal.type = 0;
		borg.goal.shop = -1;
		borg.goal.ware = -1;
		borg.goal.item = -1;
		if (level_changed || long_gap) {
			borg.antibounce_count = 1;
			borg.goal.leaving = false;
			borg.goal.fleeing = false;
			borg.goal.fleeing_lunal = false;
			borg.goal.fleeing_munchkin = false;
			borg.goal.fleeing_to_town = false;
			borg.goal.rising = false;
			borg.goal.ignoring = false;
			borg.time.level = borg.time.now;
		}
		if (level_changed) {
			/* Force borg_update() to run its full level-change reset. */
			borg.status.old_depth = -1;
		} else if (last_oracle_turn < 0 || turn - last_oracle_turn > 20) {
			/* Monsters/objects shifted while student drove; borg_update() re-scans screen. */
			for (i = 1; i < borg_takes_nxt; i++)
				borg_delete_take(i);
			borg_takes_cnt = 0;
			borg_takes_nxt = 1;
			for (i = 1; i < borg_kills_nxt; i++)
				borg_delete_kill(i);
			borg_kills_cnt = 0;
			borg_kills_nxt = 1;
		}
	}
	last_oracle_cave = cave;
	last_oracle_depth = player->depth;
	last_oracle_turn = turn;

	in_store_screen = (0 == borg_what_text(1, 3, 4, &t_a, sbuf))
		&& (streq(sbuf, "Stor") || streq(sbuf, "Home"));
	store_prompt = in_store_screen && (cursor.y == 0);

	if (!inkey_flag && (!in_store_screen || store_prompt)) {
		/*
		 * Mid-command prompt (e.g. item/direction/quantity/Y-N prompt).
		 * Ask Borg's prompt handler first, falling back to ESCAPE.
		 */
		if (borg_get_messages(&pkey, cursor) && pkey.code != 0) {
			if (keys && max_keys > 0) keys[0] = pkey.code;
		} else {
			if (keys && max_keys > 0) keys[0] = ESCAPE;
		}
		if (nkeys && max_keys > 0) *nkeys = 1;
		borg_parse(NULL);
		borg_flush();
		status = BORG_ORACLE_PROMPT;
		goto cleanup_rng;
	}

	/*
	 * Parse any Row-0 game message into borg_parse() before thinking.
	 * Note: when inkey_flag is true, borg_get_messages() returns true with
	 * key=' ' solely to clear Row 0 in normal Borg play; in oracle mode we
	 * consume the parsed message and proceed straight into borg_think().
	 */
	(void)borg_get_messages(&pkey, cursor);
	borg_parse(NULL);
	borg.dont_react = false;

	(void)borg_peek_queued_direction(&qdir_serial);

	/* Guard screen against any internal do_cmd_redraw() inside borg_think(). */
	Term_save();
	for (iter = 0; iter < BORG_ORACLE_MAX_THINK_ITERS; iter++) {
		borg.status.save = false;
		if (borg_think()) {
			thought = true;
			break;
		}
	}
	Term_load();

	if (thought) {
		n = borg_peek_keys(keys, max_keys);
		if (n > 0) {
			keycode_t qd = borg_peek_queued_direction(&serial);
			if (serial == qdir_serial) qd = 0;
			if (nkeys) *nkeys = n;
			if (qdir) *qdir = qd;
			status = BORG_ORACLE_OK;
		}
	}

	borg_flush();

cleanup_rng:
	borg_rand_local = Rand_value;
cleanup:
	player->upkeep->redraw = saved_redraw;
	Rand_quick = saved_rand_quick;
	Rand_value = saved_rand_value;
	borg_oracle_active = false;
	return status;
}

#endif /* ALLOW_BORG */
