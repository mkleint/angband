/**
 * \file borg-oracle.h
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

#ifndef INCLUDED_BORG_ORACLE_H
#define INCLUDED_BORG_ORACLE_H

#include "../angband.h"

#ifdef ALLOW_BORG

#include "../ui-event.h"

#define BORG_ORACLE_MAX_KEYS 64

enum borg_oracle_status {
	BORG_ORACLE_OK = 0,     /* Normal decision from borg_think() */
	BORG_ORACLE_PROMPT = 1, /* Mid-prompt screen; returned safe recovery key */
	BORG_ORACLE_SKIP = 2    /* Dead, resting/repeating, init failed, or no keys */
};

/*
 * True while borg_oracle_query() is initializing or thinking; suppresses
 * borg_note()/borg_warning() screen & message-log side effects.
 */
extern bool borg_oracle_active;

/*
 * Query the Borg for its recommended key sequence on the current state without
 * advancing game time, perturbing Angband's RNG, or mutating the screen.
 * When reset_burst is true (start of a new DAgger expert takeover burst after
 * student-driven steps), clears stale anti-bounce/leaving/fleeing/shop goals
 * and expired monster/object tracking so the Borg acts cleanly from the
 * current visible state.
 */
extern enum borg_oracle_status borg_oracle_query(
	bool reset_burst, keycode_t *keys, int max_keys, int *nkeys, keycode_t *qdir);

#endif /* ALLOW_BORG */
#endif /* INCLUDED_BORG_ORACLE_H */
