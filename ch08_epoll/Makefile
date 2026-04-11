# Chapter 8: epoll - Makefile
# Compiles all source files to bin/ directory

CC      = gcc
CFLAGS  = -Wall -Wextra -g -std=c11 -D_GNU_SOURCE
LDFLAGS =

SRCDIR  = src
BINDIR  = bin

# Source files and corresponding binaries
SOURCES = $(wildcard $(SRCDIR)/*.c)
TARGETS = $(patsubst $(SRCDIR)/%.c,$(BINDIR)/%,$(SOURCES))

.PHONY: all clean test

all: $(BINDIR) $(TARGETS)

$(BINDIR):
	mkdir -p $(BINDIR)

$(BINDIR)/%: $(SRCDIR)/%.c | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

test: all
	@echo "Running automated tests..."
	@./$(BINDIR)/test_epoll

clean:
	rm -rf $(BINDIR)
