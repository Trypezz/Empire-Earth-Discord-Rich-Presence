#ifndef EE_DISCORD_STATE_H
#define EE_DISCORD_STATE_H

#define EE_LINE_MAX 128

typedef struct {
  int readable;   /* 1 if the game process could be read */
  int in_match;   /* 1 if player objects are present */
  int players;    /* 1..8, or -1 */
  int epoch;      /* 1..15, or 0 if unknown */
  char details[EE_LINE_MAX];
  char state_line[EE_LINE_MAX];
  char small_image[32];
} EeSnapshot;

/* pid is the EE-AOC.exe process, or 0 if it is not running. */
void state_read(int pid, EeSnapshot *out);

#endif
