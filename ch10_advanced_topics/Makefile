# Makefile for Chapter 10: Advanced Topics
#
# Targets:
#   all          - Build all executables
#   clean        - Remove build artifacts
#   test         - Build and run automated tests
#
# All binaries are placed in bin/

CC      = gcc
CFLAGS  = -Wall -Wextra -g -std=c11 -D_GNU_SOURCE
LDFLAGS =

SRCDIR  = src
BINDIR  = bin

# Source files and corresponding binaries
SOURCES = $(wildcard $(SRCDIR)/*.c)
TARGETS = $(patsubst $(SRCDIR)/%.c,$(BINDIR)/%,$(SOURCES))

.PHONY: all clean test

all: $(TARGETS)

$(BINDIR)/%: $(SRCDIR)/%.c | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

$(BINDIR):
	mkdir -p $(BINDIR)

test: $(BINDIR)/test_advanced
	@echo "=========================================="
	@echo " Running automated tests..."
	@echo "=========================================="
	./$(BINDIR)/test_advanced

clean:
	rm -rf $(BINDIR)
