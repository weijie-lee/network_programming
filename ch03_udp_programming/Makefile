# Makefile for Chapter 3: UDP Programming
#
# Targets:
#   all       - Build all executables
#   clean     - Remove build artifacts
#   test      - Build and run automated tests
#
# Output: bin/ directory

CC      = gcc
CFLAGS  = -Wall -Wextra -g -I./include
LDFLAGS =

SRCDIR  = src
BINDIR  = bin
INCDIR  = include

# Source files
PROTO_SRC = $(SRCDIR)/chat_protocol.c

# Standalone executables (no protocol dependency)
STANDALONE = 01_udp_basic_server 02_udp_basic_client 03_udp_boundary_demo

# Chat executables (depend on chat_protocol)
CHAT_BINS  = 04_udp_chat_server 05_udp_chat_client test_udp

# All targets
ALL_BINS = $(addprefix $(BINDIR)/, $(STANDALONE) $(CHAT_BINS))

.PHONY: all clean test

all: $(ALL_BINS)

# Create bin directory
$(BINDIR):
	mkdir -p $(BINDIR)

# Standalone executables: compile directly from their source
$(BINDIR)/01_udp_basic_server: $(SRCDIR)/01_udp_basic_server.c | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

$(BINDIR)/02_udp_basic_client: $(SRCDIR)/02_udp_basic_client.c | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

$(BINDIR)/03_udp_boundary_demo: $(SRCDIR)/03_udp_boundary_demo.c | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

# Chat executables: link with chat_protocol.c
$(BINDIR)/04_udp_chat_server: $(SRCDIR)/04_udp_chat_server.c $(PROTO_SRC) $(INCDIR)/chat_protocol.h | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $(SRCDIR)/04_udp_chat_server.c $(PROTO_SRC) $(LDFLAGS)

$(BINDIR)/05_udp_chat_client: $(SRCDIR)/05_udp_chat_client.c $(PROTO_SRC) $(INCDIR)/chat_protocol.h | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $(SRCDIR)/05_udp_chat_client.c $(PROTO_SRC) $(LDFLAGS)

$(BINDIR)/test_udp: $(SRCDIR)/test_udp.c $(PROTO_SRC) $(INCDIR)/chat_protocol.h | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $(SRCDIR)/test_udp.c $(PROTO_SRC) $(LDFLAGS)

# Run automated tests
test: $(BINDIR)/test_udp $(BINDIR)/04_udp_chat_server
	@echo "Running automated tests..."
	@cd $(BINDIR) && ./test_udp

clean:
	rm -rf $(BINDIR)
