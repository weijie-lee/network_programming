CC = gcc
CFLAGS = -Wall -Wextra -g

all: udp_blast

udp_blast: udp_blast.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f udp_blast
