# Chapter 7: I/O Multiplexing - select & poll
# Makefile

CC       = gcc
CFLAGS   = -Wall -Wextra -g -std=c11 -D_POSIX_C_SOURCE=200809L
LDFLAGS  =

SRCDIR   = src
BINDIR   = bin

# Source files and corresponding binaries
SOURCES  = $(wildcard $(SRCDIR)/*.c)
TARGETS  = $(patsubst $(SRCDIR)/%.c,$(BINDIR)/%,$(SOURCES))

.PHONY: all clean test

all: $(TARGETS)

$(BINDIR)/%: $(SRCDIR)/%.c | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

$(BINDIR):
	mkdir -p $(BINDIR)

test: all
	@echo "Running automated tests..."
	@./$(BINDIR)/test_select_poll

clean:
	rm -rf $(BINDIR)

# Individual targets for convenience
.PHONY: nonblock select-stdin select-echo poll-echo chat-server chat-client

nonblock: $(BINDIR)/01_nonblocking_demo
	./$(BINDIR)/01_nonblocking_demo

select-stdin: $(BINDIR)/02_select_stdin
	./$(BINDIR)/02_select_stdin

select-echo: $(BINDIR)/03_select_echo_server
	./$(BINDIR)/03_select_echo_server

poll-echo: $(BINDIR)/04_poll_echo_server
	./$(BINDIR)/04_poll_echo_server

chat-server: $(BINDIR)/05_select_chat_server
	./$(BINDIR)/05_select_chat_server

chat-client: $(BINDIR)/06_chat_client
	./$(BINDIR)/06_chat_client
