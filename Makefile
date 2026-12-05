CC := gcc
CFLAGS := -O2 -Wall -Wextra -std=c11 -D_POSIX_C_SOURCE=200809L
SRCS := src/main.c src/log.c src/discord.c src/state.c

.PHONY: all clean

all: ee-discord

ee-discord: $(SRCS)
	$(CC) $(CFLAGS) -o $@ $(SRCS)

clean:
	rm -f ee-discord
