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

#include "state.h"
#include "log.h"
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/*
 * Steam Gold Edition EE-AOC.exe, preferred image base 0x400000.
 * Vtables are absolute in that build. If the exe is not at 0x400000,
 * they are shifted by the same delta as the image.
 *
 * A match has EEHumanPlayer and EEComputerPlayer objects on the heap.
 * The menu does not. world+0xB84 is the local slot, 0-based, into the
 * pointer array at world+0x74. The slot named World is a dummy, not a
 * player. +0x9E0 is not the player count. In a 2v2 that filter was 2.
 * Civilization is the ASCII name at player+0x48c. Current epoch is the
 * local tech tree's +0x538, 0-based. Age-up writes that and will not
 * move it backwards.
 */
#define PREFERRED_BASE 0x400000u
#define VT_HUMAN_OFF (0x0083C330u - PREFERRED_BASE)
#define VT_COMPUTER_OFF (0x0083A57Cu - PREFERRED_BASE)
#define VT_WORLD_OFF (0x00841FECu - PREFERRED_BASE)
#define VT_TECH_OFF (0x00846114u - PREFERRED_BASE)
#define WORLD_SLOTS 0x74u
#define WORLD_LOCAL 0xB84u
#define PLAYER_NAME 0x28u
#define PLAYER_TECH 0x9CCu
#define PLAYER_CIV 0x48Cu
#define TECH_EPOCH 0x538u
#define SLOT_COUNT 8

static const char *k_epoch[] = {
    "Prehistoric Age",  "Stone Age",        "Copper Age",
    "Bronze Age",       "Dark Age",         "Middle Ages",
    "Renaissance",      "Imperial Age",     "Industrial Age",
    "Atomic Age - WW1", "Atomic Age - WW2", "Atomic Age - Modern",
    "Digital Age",      "Nano Age",         "Space Age",
};

/* The German client stores the localized name. Always print the English one. */
static const struct {
  const char *name;
  const char *english;
} k_civ[] = {
    {"Assyrian Empire", "Assyrian Empire"},
    {"Assyrisches Reich", "Assyrian Empire"},
    {"Assyrer", "Assyrian Empire"},
    {"Austria", "Austria"},
    {"Österreich", "Austria"},
    {"Oesterreich", "Austria"},
    {"Babylon", "Babylon"},
    {"Babylonier", "Babylon"},
    {"Byzantine Rome", "Byzantine Rome"},
    {"Byzantinisches Reich", "Byzantine Rome"},
    {"Byzantinisches Rom", "Byzantine Rome"},
    {"Byzanz", "Byzantine Rome"},
    {"Carthage", "Carthage"},
    {"Karthago", "Carthage"},
    {"China", "China"},
    {"Classical Greece", "Classical Greece"},
    {"Klassisches Griechenland", "Classical Greece"},
    {"Egypt", "Egypt"},
    {"Ägypten", "Egypt"},
    {"Aegypten", "Egypt"},
    {"England", "England"},
    {"France", "France"},
    {"Frankreich", "France"},
    {"Franks", "Franks"},
    {"Franken", "Franks"},
    {"Germany", "Germany"},
    {"Deutschland", "Germany"},
    {"Great Britain", "Great Britain"},
    {"Großbritannien", "Great Britain"},
    {"Grossbritannien", "Great Britain"},
    {"Greece", "Greece"},
    {"Griechenland", "Greece"},
    {"Antikes Griechenland", "Greece"},
    {"Italy", "Italy"},
    {"Italien", "Italy"},
    {"Japan", "Japan"},
    {"Kingdom of Israel", "Kingdom of Israel"},
    {"Königreich Israel", "Kingdom of Israel"},
    {"Koenigreich Israel", "Kingdom of Israel"},
    {"Kingdom of Italy", "Kingdom of Italy"},
    {"Königreich Italien", "Kingdom of Italy"},
    {"Koenigreich Italien", "Kingdom of Italy"},
    {"Korea", "Korea"},
    {"Novaya Russia", "Novaya Russia"},
    {"Neu-Russland", "Novaya Russia"},
    {"Ottoman Empire", "Ottoman Empire"},
    {"Osmanisches Reich", "Ottoman Empire"},
    {"Rebel Forces", "Rebel Forces"},
    {"Rebellentruppen", "Rebel Forces"},
    {"Rome", "Rome"},
    {"Rom", "Rome"},
    {"Russia", "Russia"},
    {"Russland", "Russia"},
    {"Spain", "Spain"},
    {"Spanien", "Spain"},
    {"United States", "United States"},
    {"Vereinigte Staaten", "United States"},
};

static int g_last_players = -1;
static int g_last_epoch = -1;
static uint64_t g_world;
static int g_world_pid;

static int pread_all(int fd, void *dst, size_t n, uint64_t addr) {
  char *p = dst;
  while (n) {
    ssize_t got = pread(fd, p, n, (off_t)addr);
    if (got < 0) {
      return 0;
    }
    if (got == 0) {
      return 0;
    }
    p += got;
    n -= (size_t)got;
    addr += (uint64_t)got;
  }
  return 1;
}

static int read_u32(int fd, uint64_t addr, uint32_t *out) {
  return pread_all(fd, out, 4, addr);
}

static uint32_t image_base(int pid) {
  char path[64];
  FILE *f;
  char line[512];
  uint32_t base = PREFERRED_BASE;
  snprintf(path, sizeof path, "/proc/%d/maps", pid);
  f = fopen(path, "r");
  if (!f) {
    return base;
  }
  while (fgets(line, sizeof line, f)) {
    unsigned long start;
    if (!strstr(line, "EE-AOC.exe")) {
      continue;
    }
    if (sscanf(line, "%lx-", &start) == 1) {
      base = (uint32_t)start;
      break;
    }
  }
  fclose(f);
  return base;
}

static int region_ok(const char *line) {
  char perms[8];
  if (sscanf(line, "%*x-%*x %7s", perms) != 1) {
    return 0;
  }
  if (perms[0] != 'r' || perms[1] != 'w') {
    return 0;
  }
  if (strstr(line, "EE-AOC.exe") || strstr(line, "[stack]") ||
      strstr(line, "[vvar]") || strstr(line, "[vdso]") ||
      strstr(line, "[vsyscall]")) {
    return 0;
  }
  /* File-backed mappings are not the heap. Anonymous lines have no path. */
  if (strchr(line, '/')) {
    return 0;
  }
  return 1;
}

static int wide_to_utf8(const unsigned char *buf, size_t n, char *out,
                        size_t cap) {
  size_t i = 0;
  size_t j = 0;
  int chars = 0;
  if (cap < 2) {
    return 0;
  }
  while (i + 1 < n && chars < 40) {
    unsigned w = (unsigned)buf[i] | ((unsigned)buf[i + 1] << 8);
    i += 2;
    if (w == 0) {
      break;
    }
    if (w < 32 || (w > 126 && w < 0xC0) || w > 0xFF) {
      return 0;
    }
    if (w < 0x80) {
      if (j + 1 >= cap) {
        return 0;
      }
      out[j++] = (char)w;
    } else {
      if (j + 2 >= cap) {
        return 0;
      }
      out[j++] = (char)(0xC0 | (w >> 6));
      out[j++] = (char)(0x80 | (w & 0x3F));
    }
    chars++;
  }
  out[j] = 0;
  return chars >= 3 && chars <= 40;
}

/* Lowercase ASCII, with ä/ö/ü/ß written as ae/oe/ue/ss. */
static int fold_name(const char *src, char *dst, size_t cap) {
  size_t n = 0;
  if (cap < 2) {
    return 0;
  }
  while (*src) {
    unsigned char c = (unsigned char)*src;
    const char *rep = NULL;
    if (c < 0x80) {
      if (c >= 'A' && c <= 'Z') {
        c = (unsigned char)(c - 'A' + 'a');
      }
      if (n + 1 >= cap) {
        return 0;
      }
      dst[n++] = (char)c;
      src++;
      continue;
    }
    if ((c & 0xE0) == 0xC0 && (unsigned char)src[1] >= 0x80) {
      unsigned u = ((unsigned)(c & 0x1F) << 6) | ((unsigned char)src[1] & 0x3F);
      if (u == 0xE4 || u == 0xC4) {
        rep = "ae";
      } else if (u == 0xF6 || u == 0xD6) {
        rep = "oe";
      } else if (u == 0xFC || u == 0xDC) {
        rep = "ue";
      } else if (u == 0xDF) {
        rep = "ss";
      }
      if (rep) {
        while (*rep) {
          if (n + 1 >= cap) {
            return 0;
          }
          dst[n++] = *rep++;
        }
        src += 2;
        continue;
      }
    }
    return 0;
  }
  dst[n] = 0;
  return n > 0;
}

static int same_name(const char *a, const char *b) {
  char fa[64];
  char fb[64];
  if (!fold_name(a, fa, sizeof fa) || !fold_name(b, fb, sizeof fb)) {
    return 0;
  }
  return strcmp(fa, fb) == 0;
}

static const char *match_civ(const char *name) {
  size_t i;
  for (i = 0; i < sizeof k_civ / sizeof k_civ[0]; i++) {
    if (same_name(name, k_civ[i].name)) {
      return k_civ[i].english;
    }
  }
  return NULL;
}

static int slot_kind(int fd, uint32_t ptr, uint32_t vt_human,
                     uint32_t vt_computer) {
  uint32_t vt = 0;
  if (ptr < 0x10000) {
    return 0;
  }
  if (!read_u32(fd, ptr, &vt)) {
    return -1;
  }
  if (vt == vt_human || vt == vt_computer) {
    return 1;
  }
  return -1;
}

static int world_score(int fd, uint64_t world, uint32_t vt_human,
                       uint32_t vt_computer) {
  int i;
  int good = 0;
  for (i = 0; i < SLOT_COUNT; i++) {
    uint32_t ptr = 0;
    int kind;
    if (!read_u32(fd, world + WORLD_SLOTS + (uint32_t)i * 4, &ptr)) {
      return -1;
    }
    if (ptr == 0) {
      continue;
    }
    kind = slot_kind(fd, ptr, vt_human, vt_computer);
    if (kind < 0) {
      return -1;
    }
    good++;
  }
  return good;
}

static uint64_t find_world(int fd, int pid, uint32_t vt_world,
                           uint32_t vt_human, uint32_t vt_computer) {
  char path[64];
  FILE *maps;
  char line[512];
  uint32_t vt = 0;

  if (g_world && g_world_pid == pid && read_u32(fd, g_world, &vt) &&
      vt == vt_world && world_score(fd, g_world, vt_human, vt_computer) >= 0) {
    return g_world;
  }
  g_world = 0;
  g_world_pid = pid;
  snprintf(path, sizeof path, "/proc/%d/maps", pid);
  maps = fopen(path, "r");
  if (!maps) {
    return 0;
  }
  while (fgets(line, sizeof line, maps)) {
    unsigned long start, end;
    uint64_t cursor;
    if (!region_ok(line) || sscanf(line, "%lx-%lx", &start, &end) != 2 ||
        end <= start) {
      continue;
    }
    if (end - start > 64ul * 1024ul * 1024ul) {
      continue;
    }
    for (cursor = start; cursor + 4 <= end; cursor += 4096) {
      unsigned char page[4096];
      size_t want = 4096;
      size_t i;
      if (cursor + want > end) {
        want = (size_t)(end - cursor);
      }
      if (!pread_all(fd, page, want, cursor)) {
        continue;
      }
      for (i = 0; i + 4 <= want; i += 4) {
        uint32_t v;
        memcpy(&v, page + i, 4);
        if (v == vt_world &&
            world_score(fd, cursor + i, vt_human, vt_computer) >= 0) {
          g_world = cursor + i;
          fclose(maps);
          return g_world;
        }
      }
    }
  }
  fclose(maps);
  return 0;
}

static const char *epoch_name(int epoch) {
  if (epoch < 1 || epoch > 15) {
    return NULL;
  }
  return k_epoch[epoch - 1];
}

static int read_epoch(int fd, uint32_t player, uint32_t vt_tech) {
  uint32_t tech = 0;
  uint32_t vt = 0;
  uint32_t epoch = 0;
  if (!read_u32(fd, (uint64_t)player + PLAYER_TECH, &tech) || tech < 0x10000) {
    return 0;
  }
  if (!read_u32(fd, tech, &vt) || vt != vt_tech) {
    return 0;
  }
  if (!read_u32(fd, (uint64_t)tech + TECH_EPOCH, &epoch) || epoch > 14) {
    return 0;
  }
  return (int)epoch + 1;
}

static int ascii_name(const unsigned char *buf, size_t n, char *out,
                      size_t cap) {
  size_t i = 0;
  size_t j = 0;
  int chars = 0;
  if (cap < 2) {
    return 0;
  }
  while (i < n && chars < 40) {
    unsigned char c = buf[i++];
    if (c == 0) {
      break;
    }
    if (c < 32 || (c > 126 && c < 0xC0)) {
      return 0;
    }
    if (c < 0x80) {
      if (j + 1 >= cap) {
        return 0;
      }
      out[j++] = (char)c;
    } else {
      if (j + 2 >= cap) {
        return 0;
      }
      out[j++] = (char)(0xC0 | (c >> 6));
      out[j++] = (char)(0x80 | (c & 0x3F));
    }
    chars++;
  }
  out[j] = 0;
  return chars >= 3 && chars <= 40;
}

static int is_world_slot(int fd, uint32_t player) {
  uint32_t ptr = 0;
  unsigned char buf[32];
  char name[32];
  if (!read_u32(fd, (uint64_t)player + PLAYER_NAME, &ptr) || ptr < 0x10000) {
    return 0;
  }
  if (!pread_all(fd, buf, sizeof buf, ptr)) {
    return 0;
  }
  if (!ascii_name(buf, sizeof buf, name, sizeof name)) {
    return 0;
  }
  return same_name(name, "World");
}

static void read_civ(int fd, uint32_t player, char *civ, size_t civ_cap) {
  uint32_t ptr = 0;
  unsigned char buf[96];
  char name[48];
  const char *known = NULL;
  civ[0] = 0;
  if (!read_u32(fd, (uint64_t)player + PLAYER_CIV, &ptr) || ptr < 0x10000) {
    return;
  }
  if (!pread_all(fd, buf, sizeof buf, ptr)) {
    return;
  }
  if (ascii_name(buf, sizeof buf, name, sizeof name) ||
      wide_to_utf8(buf, sizeof buf, name, sizeof name)) {
    known = match_civ(name);
  }
  if (known) {
    snprintf(civ, civ_cap, "%s", known);
  }
}

void state_read(int pid, EeSnapshot *out) {
  int fd;
  uint32_t base;
  uint32_t vt_human, vt_computer, vt_world, vt_tech;
  uint64_t world;
  uint32_t local_index = 0;
  uint32_t slots[SLOT_COUNT];
  int players = 0;
  int local_slot = -1;
  int epoch = 0;
  char civ[64];
  const char *age;
  int i;

  memset(out, 0, sizeof *out);
  out->players = -1;
  civ[0] = 0;
  if (pid <= 0) {
    snprintf(out->details, sizeof out->details, "Playing");
    return;
  }
  {
    char mem[64];
    snprintf(mem, sizeof mem, "/proc/%d/mem", pid);
    fd = open(mem, O_RDONLY);
  }
  if (fd < 0) {
    log_line("cannot read game memory");
    snprintf(out->details, sizeof out->details, "Playing");
    return;
  }
  base = image_base(pid);
  vt_human = base + VT_HUMAN_OFF;
  vt_computer = base + VT_COMPUTER_OFF;
  vt_world = base + VT_WORLD_OFF;
  vt_tech = base + VT_TECH_OFF;
  world = find_world(fd, pid, vt_world, vt_human, vt_computer);
  out->readable = 1;
  if (!world) {
    close(fd);
    snprintf(out->details, sizeof out->details, "In the menu");
    return;
  }
  read_u32(fd, world + WORLD_LOCAL, &local_index);
  for (i = 0; i < SLOT_COUNT; i++) {
    uint32_t ptr = 0;
    uint32_t vt = 0;
    slots[i] = 0;
    if (!read_u32(fd, world + WORLD_SLOTS + (uint32_t)i * 4, &ptr) ||
        ptr < 0x10000) {
      continue;
    }
    if (!read_u32(fd, ptr, &vt) || (vt != vt_human && vt != vt_computer)) {
      continue;
    }
    slots[i] = ptr;
    /* The dummy is named World. A 2v2 has one of those and four players. */
    if (is_world_slot(fd, ptr) && i != (int)local_index) {
      continue;
    }
    players++;
  }
  /* world+0xB84 is already the slot index. The local player is not the active
   * flag. */
  if (local_index < SLOT_COUNT && slots[local_index]) {
    local_slot = (int)local_index;
  }
  if (players < 1) {
    close(fd);
    snprintf(out->details, sizeof out->details, "In the menu");
    return;
  }
  if (local_slot >= 0) {
    epoch = read_epoch(fd, slots[local_slot], vt_tech);
    read_civ(fd, slots[local_slot], civ, sizeof civ);
  }
  close(fd);

  if (players != g_last_players || epoch != g_last_epoch) {
    log_line("match players=%d epoch=%d civ=%s local_index=%u", players, epoch,
             civ[0] ? civ : "-", local_index);
    g_last_players = players;
    g_last_epoch = epoch;
  }
  out->in_match = 1;
  out->players = players;
  out->epoch = epoch;
  age = epoch_name(epoch);
  if (civ[0] && age) {
    snprintf(out->details, sizeof out->details, "Plays as %s, in the %s", civ,
             age);
  } else if (age) {
    snprintf(out->details, sizeof out->details,
             "No Civilization yet. Current Age: %s", age);
  } else if (civ[0]) {
    snprintf(out->details, sizeof out->details, "Current Civilization: %s",
             civ);
  } else {
    snprintf(out->details, sizeof out->details, "In a match");
  }
  snprintf(out->state_line, sizeof out->state_line, "%d %s", players,
           players == 1 ? "player" : "players in this match");
  if (epoch >= 1 && epoch <= 15) {
    snprintf(out->small_image, sizeof out->small_image, "epoch_%02d", epoch);
  }
}
