/*
 * Empire Earth Discord Rich Presence
 * Copyright (C) 2026 Trypezz
 *
 * This file is part of Empire Earth Discord Rich Presence.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * See the LICENSE file for the full text.
 */

#ifndef EE_DISCORD_DISCORD_H
#define EE_DISCORD_DISCORD_H

#include "state.h"

/* Connect to the local Discord client. Returns 0 on success. */
int discord_connect(const char *client_id);

/* Send snap. Repeats are ignored. A changed line waits out Discord's limit. */
void discord_set(const EeSnapshot *snap, int pid, long long started);

/* Remove the status. Safe to call if Discord is not connected. */
void discord_clear(int pid);

void discord_close(void);

#endif
