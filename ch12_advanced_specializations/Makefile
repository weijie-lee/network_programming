# ============================================================
# Makefile - Chapter 12: Advanced Specializations
# ============================================================
#
# Targets:
#   all           - Build all programs
#   mini_ping     - ICMP ping (requires root or CAP_NET_RAW)
#   packet_sniffer- Packet sniffer (requires root or CAP_NET_RAW)
#   rpc_server    - RPC server demo
#   rpc_client    - RPC client demo
#   tlv_demo      - TLV encoding/decoding demo
#   test          - Build and run automated tests
#   clean         - Remove built files
#
# Note: mini_ping and packet_sniffer require root privileges
#       or CAP_NET_RAW capability to run.
# ============================================================

CC       = gcc
CFLAGS   = -Wall -Wextra -g -std=c11 -D_GNU_SOURCE
LDFLAGS  =
INCLUDES = -I./include

SRCDIR   = src
BINDIR   = bin
INCDIR   = include

# Shared sources
TLV_SRC  = $(SRCDIR)/tlv.c
RPC_SRC  = $(SRCDIR)/rpc.c

# Targets
TARGETS  = $(BINDIR)/mini_ping       \
           $(BINDIR)/packet_sniffer  \
           $(BINDIR)/rpc_server      \
           $(BINDIR)/rpc_client      \
           $(BINDIR)/tlv_demo        \
           $(BINDIR)/test_chapter12

.PHONY: all clean test mini_ping packet_sniffer rpc_server rpc_client tlv_demo

all: $(TARGETS)
	@echo ""
	@echo "Build complete. Binaries in $(BINDIR)/"
	@echo ""
	@echo "NOTE: mini_ping and packet_sniffer require root or CAP_NET_RAW:"
	@echo "  sudo $(BINDIR)/mini_ping 8.8.8.8"
	@echo "  sudo $(BINDIR)/packet_sniffer -p tcp -c 10"
	@echo ""

# ---- Directory creation ----
$(BINDIR):
	mkdir -p $(BINDIR)

# ---- Direction 2: Raw Socket & Protocol Analysis ----

mini_ping: $(BINDIR)/mini_ping

$(BINDIR)/mini_ping: $(SRCDIR)/01_mini_ping.c | $(BINDIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $<
	@echo "Built: $@ (requires root or CAP_NET_RAW)"

packet_sniffer: $(BINDIR)/packet_sniffer

$(BINDIR)/packet_sniffer: $(SRCDIR)/02_packet_sniffer.c | $(BINDIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $<
	@echo "Built: $@ (requires root or CAP_NET_RAW)"

# ---- Direction 3: Serialization & RPC ----

rpc_server: $(BINDIR)/rpc_server

$(BINDIR)/rpc_server: $(SRCDIR)/03_rpc_server.c $(RPC_SRC) $(TLV_SRC) | $(BINDIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $(SRCDIR)/03_rpc_server.c $(RPC_SRC)
	@echo "Built: $@"

rpc_client: $(BINDIR)/rpc_client

$(BINDIR)/rpc_client: $(SRCDIR)/04_rpc_client.c $(RPC_SRC) $(TLV_SRC) | $(BINDIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $(SRCDIR)/04_rpc_client.c $(RPC_SRC)
	@echo "Built: $@"

tlv_demo: $(BINDIR)/tlv_demo

$(BINDIR)/tlv_demo: $(SRCDIR)/05_tlv_demo.c $(TLV_SRC) | $(BINDIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $(SRCDIR)/05_tlv_demo.c $(TLV_SRC)
	@echo "Built: $@"

# ---- Tests ----

$(BINDIR)/test_chapter12: $(SRCDIR)/test_chapter12.c $(TLV_SRC) $(RPC_SRC) | $(BINDIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $(SRCDIR)/test_chapter12.c $(TLV_SRC) $(RPC_SRC)
	@echo "Built: $@"

test: $(BINDIR)/test_chapter12
	@echo ""
	@echo "Running Chapter 12 tests..."
	@echo ""
	@$(BINDIR)/test_chapter12

# ---- Debug script ----

debug-ref:
	@chmod +x $(SRCDIR)/06_debug_commands.sh
	@$(SRCDIR)/06_debug_commands.sh all

# ---- Clean ----

clean:
	rm -rf $(BINDIR)
	@echo "Cleaned."
