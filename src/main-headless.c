/**
 * \file main-headless.c
 * \brief Headless front end for automated play (Borg data collection or an
 * external agent driving the game over pipes)
 *
 * Modes (sub-options after "--"):
 *   -borg     Create a character, start the Borg and keep it playing; on
 *             death the Borg rolls a new character.  Nothing is written to
 *             stdout.  Combine with BORG_TRACE to record demonstrations.
 *             Exits with an error if game time stops passing, so a
 *             supervisor can restart it.
 *   (default) Agent mode.  Every time the game waits for input, a frame is
 *             written to stdout and one command line is read from stdin.
 *   -fixed    Create the default character (Human Warrior) instead of a
 *             random one.
 *   -borgopts Agent mode: set the game options the Borg sets for itself
 *             (borg_reinit_options()), so an agent cloned from Borg traces
 *             sees the same screens and command behaviour (e.g. automatic
 *             pickup, no low-hitpoint warning).
 *   -seed N   Seed Angband's complex RNG deterministically before init_angband()
 *             so repeated runs with the same seed start with the exact same
 *             character, town, stores, and dungeon RNG stream.
 *
 * Agent frame (native little-endian):
 *   char magic[4] = "AFRM", uint32 seq, snapshot (see ui-snapshot.h)
 * Agent commands (one per line):
 *   key <code> [<code> ...]   push keycodes (decimal)
 *   text <string>             push the characters of <string>
 *   quit                      exit without saving
 *
 * Nothing is drawn and timing delays are skipped, so the game runs as fast
 * as the CPU allows.
 *
 * Off-screen sub-windows (inventory, equipment, monster list) are created so
 * that the game keeps them up to date; ui-snapshot.c copies them into the
 * snapshot's panels (and draws the spells panel itself).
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
#include "game-world.h"
#include "init.h"
#include "main.h"
#include "monster.h"
#include "obj-knowledge.h"
#include "option.h"
#include "player.h"
#include "ui-display.h"
#include "ui-snapshot.h"
#include "ui-term.h"
#include "z-rand.h"

#ifdef ALLOW_BORG
#include "borg/borg-oracle.h"
#endif

#ifdef USE_HEADLESS

enum headless_phase {
	PHASE_BIRTH,
	PHASE_START_BORG,
	PHASE_BORG,
	PHASE_AGENT
};

/* Give up if the screen-driven setup makes no progress for this many waits */
#define MAX_SETUP_WAITS 500
/* Give up if the Borg stops this many times */
#define MAX_BORG_RESTARTS 1000
/*
 * Exit if the Borg keeps acting without game time passing (e.g. stuck
 * answering a prompt); the Borg polls for a user abort once per action.
 */
#define MAX_STALLED_POLLS 20000

static enum headless_phase phase = PHASE_BIRTH;
static bool borg_mode = false;
static bool random_birth = true;
static bool random_sent = false;
static bool borg_options = false;
static bool has_seed = false;
static uint32_t rng_seed = 0;
static int setup_waits = 0;
static int borg_restarts = 0;
static uint32_t frame_seq = 0;
static int32_t last_turn = -1;
static int stalled_polls = 0;

static term headless_term;
static term panel_terms[SNAPSHOT_NWINDOW_PANELS];

/**
 * Give sub-window i + 1 the flag of panel i.  Done when the game first waits
 * for a key: textui_init() resets the window flags (without removing their
 * event handlers) before that.
 */
static void ensure_panel_windows(void)
{
	uint32_t flags[ANGBAND_TERM_MAX];
	int i;

	for (i = 0; i < SNAPSHOT_NWINDOW_PANELS; i++) {
		if (window_flag[i + 1] != ui_snapshot_panel_flags[i]) break;
	}
	if (i == SNAPSHOT_NWINDOW_PANELS) return;

	memset(flags, 0, sizeof(flags));
	for (i = 0; i < SNAPSHOT_NWINDOW_PANELS; i++)
		flags[i + 1] = ui_snapshot_panel_flags[i];
	subwindows_set_flags(flags, ANGBAND_TERM_MAX);
}

/**
 * True if any row of the main screen contains the given ASCII text.
 */
static bool screen_has(const char *needle)
{
	term *t = angband_term[0];
	char row[SNAPSHOT_COLS + 1];
	int x, y;

	for (y = 0; y < t->hgt; y++) {
		int w = MIN(t->wid, SNAPSHOT_COLS);

		for (x = 0; x < w; x++) {
			wchar_t c = t->scr->c[y][x];
			row[x] = (c > 0 && c < 128) ? (char)c : '?';
		}
		row[w] = '\0';
		if (strstr(row, needle)) return true;
	}
	return false;
}

static void push(keycode_t k)
{
	Term_keypress(k, 0);
}

static void setup_failed(const char *what)
{
	int y;
	term *t = angband_term[0];

	fprintf(stderr, "headless: %s; screen was:\n", what);
	for (y = 0; y < t->hgt; y++) {
		int x;

		for (x = 0; x < t->wid; x++) {
			wchar_t c = t->scr->c[y][x];
			fputc((c > 0 && c < 128) ? (char)c : '?', stderr);
		}
		fputc('\n', stderr);
	}
	quit("headless setup failed");
}

/**
 * Answer the birth screens until the character is in the dungeon.
 */
static void drive_birth(void)
{
	if (++setup_waits > MAX_SETUP_WAITS)
		setup_failed("character creation did not finish");

	if (screen_has("Accept character history")) {
		push('y');
	} else if (screen_has("Enter a name")) {
		push(KC_ENTER);
	} else if (screen_has("select your character traits")) {
		if (random_birth && !random_sent) {
			random_sent = true;
			push('@');
		} else {
			push(KC_ENTER);
		}
	} else if (screen_has("-more-") || screen_has("Press any key")
			|| screen_has("any other key to continue")) {
		push(' ');
	} else {
		push(KC_ENTER);
	}
}

/**
 * Open the Borg command prompt and start the Borg.
 */
static void drive_borg_start(void)
{
	if (++setup_waits > MAX_SETUP_WAITS)
		setup_failed("could not start the Borg");

	if (screen_has("Borg command")) {
		push('z');
		phase = PHASE_BORG;
	} else if (screen_has("use the borg commands?")) {
		push('y');
	} else if (screen_has("-more-")) {
		push(' ');
	} else {
		push(ESCAPE);
		push(KTRL('Z'));
	}
}

/**
 * The options borg_reinit_options() sets (options this version lacks are
 * ignored by option_set()).
 */
static void set_borg_options(void)
{
	option_set("rogue_like_commands", false);
	/* Keep auto_more on in agent mode: AngbandEnv pushes multi-key sequences
	 * at once, and auto_more=false lets msg_flush()/anykey() eat keys mid-command
	 * (e.g. eating 'b' out of "{<item>borg ignore<Enter>d<item>"). */
	option_set("auto_more", true);
	option_set("pickup_always", true);
	option_set("pickup_detail", false);
	option_set("use_old_target", false);
	option_set("pickup_inven", true);
	option_set("show_piles", false);
	option_set("show_labels", false);
	option_set("show_flavors", false);
	option_set("easy_open", false);
	option_set("easy_alter", false);
	player->opts.hitpoint_warn = 0;
}

/**
 * Write a fixed 54-byte read-only "TLMT" binary telemetry frame for Phase 4B
 * RL scoring without mutating game state, RNG, or the screen.
 */
static void write_telemetry_frame(void)
{
	uint16_t uniques_killed = 0;
	uint16_t max_unique_depth = 0;
	uint32_t unique_depth_sum = 0;
	int16_t res_level[13];
	uint32_t prot_flags = 0;
	int16_t speed = 0;
	int16_t num_blows = 0;
	int16_t ac = 0;
	int16_t cur_light = 0;
	uint16_t known_runes = 0;
	int8_t lf_danger = -1;
	int8_t lf_stuff = -1;
	int i;

	memset(res_level, 0, sizeof(res_level));

	if (character_dungeon && player) {
		if (r_info && z_info) {
			for (i = 1; i < z_info->r_max; i++) {
				const struct monster_race *race = &r_info[i];
				if (rf_has(race->flags, RF_UNIQUE) && race->max_num == 0) {
					uniques_killed++;
					if ((uint16_t)race->level > max_unique_depth) {
						max_unique_depth = (uint16_t)race->level;
					}
					unique_depth_sum += (uint32_t)race->level;
				}
			}
		}

		for (i = 0; i < 13 && i < ELEM_MAX; i++) {
			res_level[i] = (int16_t)player->state.el_info[i].res_level;
		}

		if (of_has(player->state.flags, OF_FREE_ACT))    prot_flags |= (1u << 0);
		if (of_has(player->state.flags, OF_SEE_INVIS))   prot_flags |= (1u << 1);
		if (of_has(player->state.flags, OF_PROT_CONF))   prot_flags |= (1u << 2);
		if (of_has(player->state.flags, OF_PROT_BLIND))  prot_flags |= (1u << 3);
		if (of_has(player->state.flags, OF_PROT_FEAR))   prot_flags |= (1u << 4);
		if (of_has(player->state.flags, OF_PROT_STUN))   prot_flags |= (1u << 5);
		if (of_has(player->state.flags, OF_HOLD_LIFE))   prot_flags |= (1u << 6);
		if (of_has(player->state.flags, OF_TELEPATHY))   prot_flags |= (1u << 7);
		if (of_has(player->state.flags, OF_SLOW_DIGEST)) prot_flags |= (1u << 8);
		if (of_has(player->state.flags, OF_REGEN))       prot_flags |= (1u << 9);
		if (of_has(player->state.flags, OF_NO_FUEL))     prot_flags |= (1u << 10);
		if (of_has(player->state.flags, OF_SUST_STR))    prot_flags |= (1u << 11);
		if (of_has(player->state.flags, OF_SUST_INT))    prot_flags |= (1u << 12);
		if (of_has(player->state.flags, OF_SUST_WIS))    prot_flags |= (1u << 13);
		if (of_has(player->state.flags, OF_SUST_DEX))    prot_flags |= (1u << 14);
		if (of_has(player->state.flags, OF_SUST_CON))    prot_flags |= (1u << 15);
		if (of_has(player->state.flags, OF_FEATHER))     prot_flags |= (1u << 16);
		if (of_has(player->state.flags, OF_TRAP_IMMUNE)) prot_flags |= (1u << 17);
		if (player->state.heavy_wield)                   prot_flags |= (1u << 18);
		if (player->state.cumber_armor)                  prot_flags |= (1u << 19);

		speed = (int16_t)(player->state.speed - 110);
		num_blows = (int16_t)player->state.num_blows;
		ac = (int16_t)(player->state.ac + player->state.to_a);
		cur_light = (int16_t)player->state.cur_light;

		{
			int rmax = max_runes();
			for (i = 0; i < rmax; i++) {
				if (player_knows_rune(player, (size_t)i)) {
					known_runes++;
				}
			}
		}

		if (player->depth > 0 && cave && OPT(player, birth_feelings)) {
			uint16_t obj_feeling = cave->feeling / 10;
			uint16_t mon_feeling = cave->feeling - (10 * obj_feeling);
			if (mon_feeling >= 1 && mon_feeling <= 9) {
				lf_danger = (int8_t)(10 - mon_feeling);
			}
			if (z_info && cave->feeling_squares >= z_info->feeling_need) {
				if (obj_feeling == 0) {
					lf_stuff = 0;
				} else if (obj_feeling == 1) {
					lf_stuff = 10; /* '$' special feeling */
				} else if (obj_feeling <= 10) {
					lf_stuff = (int8_t)(11 - obj_feeling);
				}
			}
		}
	}

	fwrite("TLMT", 1, 4, stdout);
	fwrite(&uniques_killed, 2, 1, stdout);
	fwrite(&max_unique_depth, 2, 1, stdout);
	fwrite(&unique_depth_sum, 4, 1, stdout);
	fwrite(res_level, 2, 13, stdout);
	fwrite(&prot_flags, 4, 1, stdout);
	fwrite(&speed, 2, 1, stdout);
	fwrite(&num_blows, 2, 1, stdout);
	fwrite(&ac, 2, 1, stdout);
	fwrite(&cur_light, 2, 1, stdout);
	fwrite(&known_runes, 2, 1, stdout);
	fwrite(&lf_danger, 1, 1, stdout);
	fwrite(&lf_stuff, 1, 1, stdout);
	fflush(stdout);
}

/**
 * Write one observation frame and apply one command from stdin.
 * Optional "oracle" or "telemetry" queries before the command reply with an
 * "ORCL" / "TLMT" binary frame without advancing game state.
 */
static void drive_agent(void)
{
	struct ui_snapshot snap;
	char line[4096];
	char *rest;

	ui_snapshot_take(&snap);
	fwrite("AFRM", 1, 4, stdout);
	fwrite(&frame_seq, 4, 1, stdout);
	ui_snapshot_write(stdout, &snap);
	fflush(stdout);
	frame_seq++;

	for (;;) {
		if (!fgets(line, sizeof(line), stdin)) quit(NULL);
		line[strcspn(line, "\r\n")] = '\0';

		if (streq(line, "telemetry")) {
			write_telemetry_frame();
			continue;
		}

		if (streq(line, "oracle") || streq(line, "oracle_reset")) {
			bool reset_burst = streq(line, "oracle_reset");
			uint16_t status = 2; /* SKIP */
			uint16_t nkeys = 0;
			uint32_t qdir32 = 0;
			uint32_t keys32[64];
#ifdef ALLOW_BORG
			keycode_t keys[BORG_ORACLE_MAX_KEYS];
			keycode_t qdir = 0;
			int n = 0, i;
			enum borg_oracle_status st = borg_oracle_query(
				reset_burst, keys, BORG_ORACLE_MAX_KEYS, &n, &qdir);
			status = (uint16_t)st;
			if (n > 0 && n <= 64) {
				nkeys = (uint16_t)n;
				for (i = 0; i < n; i++) keys32[i] = (uint32_t)keys[i];
			}
			qdir32 = (uint32_t)qdir;
#endif
			fwrite("ORCL", 1, 4, stdout);
			fwrite(&status, 2, 1, stdout);
			fwrite(&nkeys, 2, 1, stdout);
			fwrite(&qdir32, 4, 1, stdout);
			if (nkeys > 0) fwrite(keys32, 4, nkeys, stdout);
			fflush(stdout);
			continue;
		}

		if (prefix(line, "key ")) {
			char *tok = strtok(line + 4, " ");

			while (tok) {
				long code = strtol(tok, NULL, 10);

				if (code > 0) push((keycode_t)code);
				tok = strtok(NULL, " ");
			}
			break;
		} else if (prefix(line, "text ")) {
			for (rest = line + 5; *rest; rest++)
				push((keycode_t)(unsigned char)*rest);
			break;
		} else if (streq(line, "quit")) {
			quit(NULL);
		} else {
			fprintf(stderr, "headless: unknown command '%s'\n", line);
			break;
		}
	}
}

static errr headless_event(bool wait)
{
	/* Polls (e.g. the Borg checking for a user abort) never get input */
	if (!wait) {
		if (phase == PHASE_BORG) {
			if (turn != last_turn) {
				last_turn = turn;
				stalled_polls = 0;
			} else if (++stalled_polls > MAX_STALLED_POLLS) {
				quit("headless: game time stopped advancing; the Borg is stuck");
			}
		}
		return 0;
	}

#ifdef ALLOW_BORG
	/* Never emit a recursive AFRM frame while answering an oracle query. */
	if (borg_oracle_active) {
		push(' ');
		return 0;
	}
#endif

	ensure_panel_windows();

	switch (phase) {
		case PHASE_BIRTH:
			if (character_dungeon) {
				phase = borg_mode ? PHASE_START_BORG : PHASE_AGENT;
				setup_waits = 0;
				if (!borg_mode && borg_options) set_borg_options();
				return headless_event(wait);
			}
			drive_birth();
			break;
		case PHASE_START_BORG:
			drive_borg_start();
			break;
		case PHASE_BORG:
			/* The Borg stopped and the game wants input; restart it */
			if (++borg_restarts > MAX_BORG_RESTARTS)
				quit("headless: the Borg stopped too often");
			fprintf(stderr, "headless: restarting the Borg (%d)\n",
				borg_restarts);
			phase = PHASE_START_BORG;
			setup_waits = 0;
			drive_borg_start();
			break;
		case PHASE_AGENT:
			drive_agent();
			break;
	}
	return 0;
}

static errr term_xtra_headless(int n, int v)
{
	switch (n) {
		case TERM_XTRA_EVENT: return headless_event(v != 0);
		case TERM_XTRA_DELAY: return 0;
		default: return 0;
	}
}

static errr term_xtra_panel(int n, int v)
{
	return 0;
}

static errr term_curs_headless(int x, int y)
{
	return 0;
}

static errr term_wipe_headless(int x, int y, int n)
{
	return 0;
}

static errr term_text_headless(int x, int y, int n, int a, const wchar_t *s)
{
	return 0;
}

const char help_headless[] =
	"Headless automation, subopts -borg (Borg plays forever), -fixed (default character), -borgopts (agent uses the Borg's options), -seed N (deterministic RNG seed)";

errr init_headless(int argc, char *argv[])
{
	int i;

	for (i = 1; i < argc; i++) {
		if (streq(argv[i], "-borg")) {
			borg_mode = true;
			continue;
		}
		if (streq(argv[i], "-fixed")) {
			random_birth = false;
			continue;
		}
		if (streq(argv[i], "-borgopts")) {
			borg_options = true;
			continue;
		}
		if (streq(argv[i], "-seed") && i + 1 < argc) {
			char *end = NULL;
			const char *arg = argv[++i];
			unsigned long s = strtoul(arg, &end, 0);

			if (!arg[0] || !end || *end != '\0')
				quit_fmt("init-headless: bad -seed '%s'", arg);
			has_seed = true;
			rng_seed = (uint32_t)s;
			continue;
		}
		fprintf(stderr, "init-headless: bad argument '%s'\n", argv[i]);
	}

	if (has_seed) {
		/* Mark complex RNG active so Rand_init() in init_angband() keeps this seed. */
		Rand_quick = false;
		Rand_state_init(rng_seed);
	}

#ifndef ALLOW_BORG
	if (borg_mode) quit("headless: this build does not include the Borg");
#endif

	/* Continuous play: the Borg rolls a new character after death */
	if (borg_mode) screensaver = true;

	term_init(&headless_term, SNAPSHOT_COLS, SNAPSHOT_ROWS, 256);
	headless_term.xtra_hook = term_xtra_headless;
	headless_term.curs_hook = term_curs_headless;
	headless_term.wipe_hook = term_wipe_headless;
	headless_term.text_hook = term_text_headless;
	angband_term[0] = &headless_term;

	for (i = 0; i < SNAPSHOT_NWINDOW_PANELS; i++) {
		term *t = &panel_terms[i];

		term_init(t, SNAPSHOT_COLS, SNAPSHOT_ROWS, 0);
		t->xtra_hook = term_xtra_panel;
		t->curs_hook = term_curs_headless;
		t->wipe_hook = term_wipe_headless;
		t->text_hook = term_text_headless;
		angband_term[i + 1] = t;
	}
	Term_activate(&headless_term);

	return 0;
}

#endif /* USE_HEADLESS */
