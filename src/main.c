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

/*
 * Empire Earth Discord presence, Linux.
 * Talks to the desktop client's unix socket. It does not run inside Proton.
 */

#include "discord.h"
#include "log.h"
#include "state.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop;
static pid_t g_child;

static void on_stop(int sig) {
  g_stop = 1;
  if (g_child > 0) {
    kill(g_child, sig);
  }
}

static int spawn_game(char **argv) {
  pid_t pid = fork();
  if (pid < 0) {
    log_line("fork failed");
    return -1;
  }
  if (pid == 0) {
    setpgid(0, 0);
    execvp(argv[0], argv);
    fprintf(stderr, "ee-discord: could not start %s: %s\n", argv[0],
            strerror(errno));
    _exit(127);
  }
  setpgid(pid, pid);
  return (int)pid;
}

/* Steam's helper also has EE-AOC.exe in its command line. Only the process
 * that has the exe mapped is the game. */
static int maps_game(int pid) {
  char path[64];
  FILE *f;
  char line[512];
  int found = 0;
  snprintf(path, sizeof path, "/proc/%d/maps", pid);
  f = fopen(path, "r");
  if (!f) {
    return 0;
  }
  while (fgets(line, sizeof line, f)) {
    if (strstr(line, "EE-AOC.exe")) {
      found = 1;
      break;
    }
  }
  fclose(f);
  return found;
}

static int find_game(void) {
  DIR *proc = opendir("/proc");
  struct dirent *ent;
  int found = 0;
  if (!proc) {
    return 0;
  }
  while ((ent = readdir(proc)) != NULL) {
    int pid;
    if (ent->d_name[0] < '1' || ent->d_name[0] > '9') {
      continue;
    }
    pid = atoi(ent->d_name);
    if (!maps_game(pid)) {
      continue;
    }
    found = pid;
    break;
  }
  closedir(proc);
  return found;
}

static int child_done(int pid) {
  int status;
  pid_t r = waitpid(pid, &status, WNOHANG);
  if (r == 0) {
    return 0;
  }
  if (r < 0) {
    return 1;
  }
  if (WIFEXITED(status)) {
    log_line("game exited %d", WEXITSTATUS(status));
  } else if (WIFSIGNALED(status)) {
    log_line("game killed by signal %d", WTERMSIG(status));
  }
  return 1;
}

/* Discord application id. Not a bot token. */
#define EE_CLIENT_ID "1577645799628603392"

int main(int argc, char **argv) {
  long long started = (long long)time(NULL);
  long long match_started = 0;
  int was_match = 0;
  int game_pid = 0;
  int spawned = 0;

  signal(SIGINT, on_stop);
  signal(SIGTERM, on_stop);
  log_init();

  if (argc > 1) {
    game_pid = spawn_game(argv + 1);
    if (game_pid < 0) {
      return 1;
    }
    spawned = 1;
    g_child = game_pid;
    log_line("started game pid %d", game_pid);
  } else {
    log_line("watching for EE-AOC.exe");
  }

  if (!discord_connect(EE_CLIENT_ID) && spawned) {
    log_line("Discord did not connect. The game still runs.");
  }

  while (!g_stop) {
    int exe = find_game();
    int pid = exe > 0 ? exe : (spawned ? game_pid : 0);
    EeSnapshot snap;
    long long stamp;
    discord_connect(EE_CLIENT_ID);
    if (exe > 0) {
      state_read(exe, &snap);
      if (snap.in_match && !was_match) {
        match_started = (long long)time(NULL);
      }
      if (!snap.in_match) {
        match_started = 0;
      }
      was_match = snap.in_match;
      stamp = (snap.in_match && match_started) ? match_started : started;
      discord_set(&snap, pid, stamp);
    } else if (!spawned) {
      discord_clear(0);
      was_match = 0;
    }
    if (spawned && child_done(game_pid)) {
      break;
    }
    sleep(2);
  }

  discord_clear(game_pid);
  discord_close();
  if (spawned && g_child > 0) {
    kill(-g_child, SIGTERM);
    waitpid(g_child, NULL, 0);
  }
  return 0;
}
