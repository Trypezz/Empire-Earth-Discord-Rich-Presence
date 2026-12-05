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

#include "discord.h"
#include "log.h"
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define OP_HANDSHAKE 0
#define OP_FRAME 1
#define OP_CLOSE 2
#define OP_PING 3
#define OP_PONG 4

static int g_fd = -1;
static unsigned g_nonce;
static int g_sent;
static char g_sent_details[EE_LINE_MAX];
static char g_sent_state[EE_LINE_MAX];
static char g_sent_image[32];
static long long g_last_send;

static int write_all(const void *buf, size_t n) {
  const char *p = buf;
  while (n) {
    ssize_t wrote = write(g_fd, p, n);
    if (wrote < 0) {
      if (errno == EINTR) {
        continue;
      }
      return 0;
    }
    if (wrote == 0) {
      return 0;
    }
    p += wrote;
    n -= (size_t)wrote;
  }
  return 1;
}

static int write_frame(uint32_t op, const char *json) {
  uint32_t hdr[2];
  uint32_t len = (uint32_t)strlen(json);
  hdr[0] = op;
  hdr[1] = len;
  if (!write_all(hdr, 8)) {
    return 0;
  }
  if (len && !write_all(json, len)) {
    return 0;
  }
  return 1;
}

static int read_exact(void *buf, size_t n, int timeout_ms) {
  char *p = buf;
  while (n) {
    struct pollfd pfd;
    pfd.fd = g_fd;
    pfd.events = POLLIN;
    int pr = poll(&pfd, 1, timeout_ms);
    if (pr <= 0) {
      return 0;
    }
    ssize_t got = read(g_fd, p, n);
    if (got < 0) {
      if (errno == EINTR) {
        continue;
      }
      return 0;
    }
    if (got == 0) {
      return 0;
    }
    p += got;
    n -= (size_t)got;
  }
  return 1;
}

static int try_socket(const char *path) {
  int fd;
  struct sockaddr_un addr;

  if (!path || strlen(path) >= sizeof addr.sun_path) {
    return -1;
  }
  fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) {
    return -1;
  }
  memset(&addr, 0, sizeof addr);
  addr.sun_family = AF_UNIX;
  snprintf(addr.sun_path, sizeof addr.sun_path, "%s", path);
  if (connect(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

static int open_ipc(void) {
  const char *runtime = getenv("XDG_RUNTIME_DIR");
  char path[128];
  int i;

  for (i = 0; i < 10; i++) {
    if (runtime && runtime[0]) {
      snprintf(path, sizeof path, "%s/discord-ipc-%d", runtime, i);
      g_fd = try_socket(path);
      if (g_fd >= 0) {
        log_line("Discord socket %s", path);
        return 1;
      }
    }
    snprintf(path, sizeof path, "/tmp/discord-ipc-%d", i);
    g_fd = try_socket(path);
    if (g_fd >= 0) {
      log_line("Discord socket %s", path);
      return 1;
    }
  }
  return 0;
}

int discord_connect(const char *client_id) {
  char json[96];
  uint32_t hdr[2];
  char payload[2048];

  if (g_fd >= 0) {
    return 1;
  }
  if (!client_id || !client_id[0]) {
    return 0;
  }
  if (!open_ipc()) {
    log_line("Discord socket not found. Is the desktop app running?");
    return 0;
  }
  snprintf(json, sizeof json, "{\"v\":1,\"client_id\":\"%s\"}", client_id);
  if (!write_frame(OP_HANDSHAKE, json)) {
    log_line("Discord handshake write failed");
    discord_close();
    return 0;
  }
  if (!read_exact(hdr, 8, 2000) || hdr[1] > sizeof payload ||
      (hdr[1] && !read_exact(payload, hdr[1], 2000))) {
    log_line("Discord handshake read failed");
    discord_close();
    return 0;
  }
  if (hdr[0] == OP_CLOSE) {
    log_line("Discord rejected the handshake. The built-in application id was "
             "refused.");
    discord_close();
    return 0;
  }
  log_line("Discord connected");
  return 1;
}

static void pump(void) {
  struct pollfd pfd;
  if (g_fd < 0) {
    return;
  }
  pfd.fd = g_fd;
  pfd.events = POLLIN;
  if (poll(&pfd, 1, 0) <= 0) {
    return;
  }
  uint32_t hdr[2];
  char payload[2048];
  if (!read_exact(hdr, 8, 200) || hdr[1] > sizeof payload ||
      (hdr[1] && !read_exact(payload, hdr[1], 200))) {
    return;
  }
  if (hdr[0] == OP_PING) {
    uint32_t out[2];
    out[0] = OP_PONG;
    out[1] = hdr[1];
    write_all(out, 8);
    if (hdr[1]) {
      write_all(payload, hdr[1]);
    }
  }
}

static void json_escape(char *dst, size_t cap, const char *src) {
  size_t i;
  size_t j = 0;
  if (cap == 0) {
    return;
  }
  for (i = 0; src && src[i] && j + 2 < cap; i++) {
    unsigned char c = (unsigned char)src[i];
    if (c < 0x20) {
      continue;
    }
    if (c == '"' || c == '\\') {
      dst[j++] = '\\';
    }
    dst[j++] = (char)c;
  }
  dst[j] = 0;
}

void discord_set(const EeSnapshot *snap, int pid, long long started) {
  char details[EE_LINE_MAX * 2];
  char state[EE_LINE_MAX * 2];
  char image[64];
  char json[768];
  int n;
  long long now;

  if (!snap || g_fd < 0) {
    return;
  }
  if (g_sent && strcmp(g_sent_details, snap->details) == 0 &&
      strcmp(g_sent_state, snap->state_line) == 0 &&
      strcmp(g_sent_image, snap->small_image) == 0) {
    return;
  }
  now = (long long)time(NULL);
  if (g_sent && now - g_last_send < 15) {
    return;
  }
  pump();
  json_escape(details, sizeof details, snap->details);
  json_escape(state, sizeof state, snap->state_line);
  json_escape(image, sizeof image, snap->small_image);
  g_nonce++;
  if (state[0] && image[0]) {
    n = snprintf(
        json, sizeof json,
        "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"%u\",\"args\":{\"pid\":%d,"
        "\"activity\":{"
        "\"details\":\"%s\",\"state\":\"%s\",\"timestamps\":{\"start\":%lld},"
        "\"assets\":{\"large_image\":\"logo\",\"large_text\":\"Empire Earth: "
        "The Art of Conquest\","
        "\"small_image\":\"%s\",\"small_text\":\"%s\"}}}}",
        g_nonce, pid > 0 ? pid : (int)getpid(), details, state, started, image,
        details);
  } else if (state[0]) {
    n = snprintf(
        json, sizeof json,
        "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"%u\",\"args\":{\"pid\":%d,"
        "\"activity\":{"
        "\"details\":\"%s\",\"state\":\"%s\",\"timestamps\":{\"start\":%lld},"
        "\"assets\":{\"large_image\":\"logo\",\"large_text\":\"Empire Earth: "
        "The Art of Conquest\"}}}}",
        g_nonce, pid > 0 ? pid : (int)getpid(), details, state, started);
  } else if (image[0]) {
    n = snprintf(json, sizeof json,
                 "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"%u\",\"args\":{\"pid\":"
                 "%d,\"activity\":{"
                 "\"details\":\"%s\",\"timestamps\":{\"start\":%lld},"
                 "\"assets\":{\"large_image\":\"logo\",\"large_text\":\"Empire "
                 "Earth: The Art of Conquest\","
                 "\"small_image\":\"%s\",\"small_text\":\"%s\"}}}}",
                 g_nonce, pid > 0 ? pid : (int)getpid(), details, started,
                 image, details);
  } else {
    n = snprintf(json, sizeof json,
                 "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"%u\",\"args\":{\"pid\":"
                 "%d,\"activity\":{"
                 "\"details\":\"%s\",\"timestamps\":{\"start\":%lld},"
                 "\"assets\":{\"large_image\":\"logo\",\"large_text\":\"Empire "
                 "Earth: The Art of Conquest\"}}}}",
                 g_nonce, pid > 0 ? pid : (int)getpid(), details, started);
  }
  if (n < 0 || n >= (int)sizeof json) {
    return;
  }
  if (!write_frame(OP_FRAME, json)) {
    log_line("presence update failed");
    discord_close();
    return;
  }
  snprintf(g_sent_details, sizeof g_sent_details, "%s", snap->details);
  snprintf(g_sent_state, sizeof g_sent_state, "%s", snap->state_line);
  snprintf(g_sent_image, sizeof g_sent_image, "%s", snap->small_image);
  g_sent = 1;
  g_last_send = now;
  log_line("presence: %s%s%s", snap->details, snap->state_line[0] ? " | " : "",
           snap->state_line);
}

void discord_clear(int pid) {
  char json[192];
  if (g_fd < 0 || !g_sent) {
    return;
  }
  g_nonce++;
  snprintf(json, sizeof json,
           "{\"cmd\":\"SET_ACTIVITY\",\"nonce\":\"%u\",\"args\":{\"pid\":%d}}",
           g_nonce, pid > 0 ? pid : (int)getpid());
  write_frame(OP_FRAME, json);
  g_sent = 0;
  log_line("presence cleared");
}

void discord_close(void) {
  if (g_fd >= 0) {
    close(g_fd);
    g_fd = -1;
  }
  g_sent = 0;
}
