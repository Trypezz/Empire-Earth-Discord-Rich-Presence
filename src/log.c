#include "log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static FILE *g_file;

static void exe_dir(char *out, size_t cap) {
  char path[512];
  ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
  if (n < 0) {
    out[0] = 0;
    return;
  }
  path[n] = 0;
  char *slash = strrchr(path, '/');
  if (!slash) {
    out[0] = 0;
    return;
  }
  slash[1] = 0;
  snprintf(out, cap, "%s", path);
}

void log_init(void) {
  char dir[512];
  char path[600];
  exe_dir(dir, sizeof dir);
  if (!dir[0]) {
    return;
  }
  snprintf(path, sizeof path, "%see-discord.log", dir);
  g_file = fopen(path, "a");
}

void log_line(const char *fmt, ...) {
  char msg[768];
  char line[896];
  time_t now = time(NULL);
  struct tm tm;
  va_list ap;

  va_start(ap, fmt);
  vsnprintf(msg, sizeof msg, fmt, ap);
  va_end(ap);

  localtime_r(&now, &tm);
  snprintf(line, sizeof line, "%04d-%02d-%02d %02d:%02d:%02d %s\n", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
           tm.tm_hour, tm.tm_min, tm.tm_sec, msg);
  fputs(line, stderr);
  if (g_file) {
    fputs(line, g_file);
    fflush(g_file);
  }
}
