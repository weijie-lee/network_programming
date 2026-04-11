# Makefile for ch02_socket_api
#
# Usage:
#   make          - Build all programs
#   make clean    - Remove all binaries
#   make test     - Build and run automated tests

CC      = gcc
CFLAGS  = -Wall -Wextra -g
SRCDIR  = src
BINDIR  = bin

# Source files and corresponding binaries
SRCS    = $(wildcard $(SRCDIR)/*.c)
BINS    = $(patsubst $(SRCDIR)/%.c,$(BINDIR)/%,$(SRCS))

.PHONY: all clean test

all: $(BINS)

$(BINDIR)/%: $(SRCDIR)/%.c | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $<

$(BINDIR):
	mkdir -p $(BINDIR)

test: $(BINDIR)/test_echo
	@echo "=== Running automated tests ==="
	@./$(BINDIR)/test_echo

clean:
	rm -f $(BINDIR)/*
