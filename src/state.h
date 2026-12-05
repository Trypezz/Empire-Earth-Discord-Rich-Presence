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

#ifndef EE_DISCORD_STATE_H
#define EE_DISCORD_STATE_H

#define EE_LINE_MAX 128

typedef struct {
  int readable; /* 1 if the game process could be read */
  int in_match; /* 1 if player objects are present */
  int players;  /* 1..8, or -1 */
  int epoch;    /* 1..15, or 0 if unknown */
  char details[EE_LINE_MAX];
  char state_line[EE_LINE_MAX];
  char small_image[32];
} EeSnapshot;

/* pid is the EE-AOC.exe process, or 0 if it is not running. */
void state_read(int pid, EeSnapshot *out);

#endif
