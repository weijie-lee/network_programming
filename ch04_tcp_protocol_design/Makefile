# Chapter 4: TCP Sticky Packets & Protocol Design
# ------------------------------------------------

CC       = gcc
CFLAGS   = -Wall -Wextra -g -Iinclude
SRCDIR   = src
BINDIR   = bin

# Protocol library object
PROTO_OBJ = $(BINDIR)/protocol.o

# Targets
TARGETS = $(BINDIR)/sticky_packet_demo     \
          $(BINDIR)/protocol_echo_server    \
          $(BINDIR)/protocol_echo_client    \
          $(BINDIR)/file_transfer_server    \
          $(BINDIR)/file_transfer_client    \
          $(BINDIR)/test_protocol

.PHONY: all clean

all: $(BINDIR) $(TARGETS)

$(BINDIR):
	mkdir -p $(BINDIR)

# ---- Protocol library object ----
$(PROTO_OBJ): $(SRCDIR)/protocol.c include/protocol.h | $(BINDIR)
	$(CC) $(CFLAGS) -c $(SRCDIR)/protocol.c -o $(PROTO_OBJ)

# ---- 01: Sticky packet demo (standalone, no protocol lib) ----
$(BINDIR)/sticky_packet_demo: $(SRCDIR)/01_sticky_packet_demo.c | $(BINDIR)
	$(CC) $(CFLAGS) $(SRCDIR)/01_sticky_packet_demo.c -o $@

# ---- 02: Protocol echo server ----
$(BINDIR)/protocol_echo_server: $(SRCDIR)/02_protocol_echo_server.c $(PROTO_OBJ) | $(BINDIR)
	$(CC) $(CFLAGS) $(SRCDIR)/02_protocol_echo_server.c $(PROTO_OBJ) -o $@

# ---- 03: Protocol echo client ----
$(BINDIR)/protocol_echo_client: $(SRCDIR)/03_protocol_echo_client.c $(PROTO_OBJ) | $(BINDIR)
	$(CC) $(CFLAGS) $(SRCDIR)/03_protocol_echo_client.c $(PROTO_OBJ) -o $@

# ---- 04: File transfer server ----
$(BINDIR)/file_transfer_server: $(SRCDIR)/04_file_transfer_server.c $(PROTO_OBJ) | $(BINDIR)
	$(CC) $(CFLAGS) $(SRCDIR)/04_file_transfer_server.c $(PROTO_OBJ) -o $@

# ---- 05: File transfer client ----
$(BINDIR)/file_transfer_client: $(SRCDIR)/05_file_transfer_client.c $(PROTO_OBJ) | $(BINDIR)
	$(CC) $(CFLAGS) $(SRCDIR)/05_file_transfer_client.c $(PROTO_OBJ) -o $@

# ---- Automated tests ----
$(BINDIR)/test_protocol: $(SRCDIR)/test_protocol.c $(PROTO_OBJ) | $(BINDIR)
	$(CC) $(CFLAGS) $(SRCDIR)/test_protocol.c $(PROTO_OBJ) -o $@

clean:
	rm -rf $(BINDIR)
