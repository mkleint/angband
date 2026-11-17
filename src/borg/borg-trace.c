/**
 * \file borg-trace.c
 * \brief Record (screen, status, keys) for every Borg decision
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

#include "borg-trace.h"

#ifdef ALLOW_BORG

#include <time.h>

#include "../ui-snapshot.h"
#include "borg-io.h"

#ifdef _WIN32
#define popen _popen
#define pclose _pclose
#endif

#define TRACE_MAX_KEYS 64
#define TRACE_PROGRESS_EVERY 2000

enum trace_state { TRACE_UNINIT, TRACE_OFF, TRACE_ON };

static enum trace_state state = TRACE_UNINIT;
static FILE *trace_fp;
static bool trace_piped;
static char progress_path[1024];
static struct ui_snapshot snap;
static bool have_snap;
static uint32_t seq;
static uint32_t life;
static int32_t last_turn = -1;
static uint32_t qdir_serial;

static void trace_close(void)
{
	if (!trace_fp) return;
	if (trace_piped)
		pclose(trace_fp);
	else
		fclose(trace_fp);
	trace_fp = NULL;
	state = TRACE_OFF;
}

static void trace_open(void)
{
	const char *path = getenv("BORG_TRACE");
	size_t len;
	uint32_t hdr[6] = { BORG_TRACE_VERSION, SNAPSHOT_BYTES, SNAPSHOT_ROWS,
		SNAPSHOT_COLS, SNAPSHOT_NSTATS, SNAPSHOT_NPANELS };

	state = TRACE_OFF;
	if (!path || !*path) return;

	len = strlen(path);
	if (len > 4 && streq(path + len - 4, ".zst")) {
		char cmd[1200];

		if (strchr(path, '\'')) {
			borg_note("# BORG_TRACE path must not contain quotes");
			return;
		}
		strnfmt(cmd, sizeof(cmd), "zstd -q -3 -c > '%s'", path);
		trace_fp = popen(cmd, "w");
		trace_piped = true;
	} else {
		trace_fp = fopen(path, "wb");
		trace_piped = false;
	}
	if (!trace_fp) {
		borg_note(format("# Unable to open BORG_TRACE '%s'", path));
		return;
	}
	setvbuf(trace_fp, NULL, _IOFBF, 1 << 20);

	fwrite("BTRC", 1, 4, trace_fp);
	fwrite(hdr, sizeof(hdr[0]), N_ELEMENTS(hdr), trace_fp);

	strnfmt(progress_path, sizeof(progress_path), "%s.progress", path);
	atexit(trace_close);
	state = TRACE_ON;
}

static void trace_progress(void)
{
	FILE *fp = fopen(progress_path, "w");

	if (!fp) return;
	fprintf(fp, "time=%ld decisions=%lu life=%lu depth=%d max_depth=%d"
		" clvl=%d\n", (long)time(NULL), (unsigned long)seq,
		(unsigned long)life, snap.stats[SNAP_DEPTH],
		snap.stats[SNAP_MAX_DEPTH], snap.stats[SNAP_LEV]);
	fclose(fp);
}

/*
 * Capture what the Borg is looking at before it thinks.
 */
void borg_trace_decision_begin(void)
{
	if (state == TRACE_UNINIT) trace_open();
	if (state != TRACE_ON) return;

	ui_snapshot_take(&snap);
	(void)borg_peek_queued_direction(&qdir_serial);
	have_snap = true;
}

/*
 * Write the snapshot along with the keys the Borg queued in response.
 */
void borg_trace_decision_end(void)
{
	keycode_t keys[TRACE_MAX_KEYS];
	uint32_t keys32[TRACE_MAX_KEYS];
	uint32_t qdir, serial;
	uint16_t nkeys, reserved = 0;
	int i, n;

	if (state != TRACE_ON || !have_snap) return;
	have_snap = false;

	n = borg_peek_keys(keys, TRACE_MAX_KEYS);
	if (n <= 0) return;

	if (snap.stats[SNAP_TURN] < last_turn) life++;
	last_turn = snap.stats[SNAP_TURN];

	nkeys = (uint16_t)n;
	for (i = 0; i < n; i++) keys32[i] = (uint32_t)keys[i];
	qdir = (uint32_t)borg_peek_queued_direction(&serial);
	if (serial == qdir_serial) qdir = 0;

	fwrite(&seq, 4, 1, trace_fp);
	fwrite(&life, 4, 1, trace_fp);
	ui_snapshot_write(trace_fp, &snap);
	fwrite(&nkeys, 2, 1, trace_fp);
	fwrite(&reserved, 2, 1, trace_fp);
	fwrite(&qdir, 4, 1, trace_fp);
	if (fwrite(keys32, 4, n, trace_fp) != (size_t)n) {
		borg_note("# BORG_TRACE write failed, tracing disabled");
		trace_close();
		return;
	}

	if ((++seq % TRACE_PROGRESS_EVERY) == 0) trace_progress();
}

#endif
