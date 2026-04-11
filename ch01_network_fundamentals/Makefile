# Makefile for Chapter 1: Network Fundamentals
#
# Usage:
#   make          - Build all programs
#   make all      - Same as above
#   make clean    - Remove all built binaries
#   make test     - Build and run the test suite
#   make run-all  - Build and run all demos sequentially
#
# Each source file is standalone and has its own main().

CC      = gcc
CFLAGS  = -Wall -Wextra -g
LDFLAGS =

# Directories
SRCDIR  = src
BINDIR  = bin

# Source files and corresponding binaries
SOURCES = $(wildcard $(SRCDIR)/*.c)
TARGETS = $(patsubst $(SRCDIR)/%.c,$(BINDIR)/%,$(SOURCES))

# Default target: build all
.PHONY: all clean test run-all

all: $(BINDIR) $(TARGETS)

# Create bin directory if it doesn't exist
$(BINDIR):
	mkdir -p $(BINDIR)

# Pattern rule: compile each .c file to a binary in bin/
$(BINDIR)/%: $(SRCDIR)/%.c | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

# Clean all built files
clean:
	rm -rf $(BINDIR)

# Build and run the automated test suite
test: $(BINDIR)/test_chapter1
	@echo "========================================"
	@echo "  Running Chapter 1 Tests"
	@echo "========================================"
	@./$(BINDIR)/test_chapter1

# Build and run all demos
run-all: all
	@echo ""
	@echo "========================================"
	@echo "  [1/5] Endianness Detection"
	@echo "========================================"
	./$(BINDIR)/01_endianness_detect
	@echo ""
	@echo "========================================"
	@echo "  [2/5] Byte Order Conversion"
	@echo "========================================"
	./$(BINDIR)/02_htons_htonl_impl
	@echo ""
	@echo "========================================"
	@echo "  [3/5] IP Address Operations"
	@echo "========================================"
	./$(BINDIR)/03_ip_address_ops
	@echo ""
	@echo "========================================"
	@echo "  [4/5] DNS Resolver"
	@echo "========================================"
	./$(BINDIR)/04_dns_resolver
	@echo ""
	@echo "========================================"
	@echo "  [5/5] TCP States Demo"
	@echo "========================================"
	@echo "  (Skipped in batch run - run manually: ./$(BINDIR)/05_tcp_states_demo)"
	@echo ""
	@echo "========================================"
	@echo "  Running Tests"
	@echo "========================================"
	./$(BINDIR)/test_chapter1
