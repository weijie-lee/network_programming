# Chapter 5: Multi-process Concurrent Server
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
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<

$(BINDIR):
	mkdir -p $(BINDIR)

test: all
	@echo "=== Running automated test ==="
	./$(BINDIR)/test_multiprocess

clean:
	rm -rf $(BINDIR)
