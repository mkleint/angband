/**
 * \file borg-trace.h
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

#ifndef INCLUDED_BORG_TRACE_H
#define INCLUDED_BORG_TRACE_H

/*
 * must be included before ALLOW_BORG to avoid empty compilation unit
 */
#include "../angband.h"

#ifdef ALLOW_BORG

/*
 * Tracing is enabled by setting the BORG_TRACE environment variable to an
 * output path.  A path ending in ".zst" is compressed through an external
 * "zstd" process.
 *
 * File layout (native little-endian):
 *   header:  char magic[4] = "BTRC", uint32 version, uint32 snapshot_bytes,
 *            uint32 rows, uint32 cols, uint32 nstats, uint32 npanels
 *   records: uint32 seq, uint32 life, snapshot (see ui-snapshot.h),
 *            uint16 nkeys, uint16 reserved, uint32 queued_direction,
 *            uint32 keys[nkeys]
 *
 * "life" increments whenever the game turn goes backwards, i.e. a new
 * character was started.  queued_direction is a direction the Borg queued
 * during this decision, supplied only if the game asks for one (0 if none).
 *
 * Version 2 added the inventory, equipment and monster list panels; version 3
 * the spells panel.
 */
#define BORG_TRACE_VERSION 3

extern void borg_trace_decision_begin(void);
extern void borg_trace_decision_end(void);

#endif
#endif
