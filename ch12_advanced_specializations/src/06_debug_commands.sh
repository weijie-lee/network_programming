#!/bin/bash
# ================================================================
# 06_debug_commands.sh - Network Debugging Command Reference
#
# A runnable reference script documenting common network debugging
# commands. Each section can be run individually or used as a
# quick-reference guide.
#
# Usage:
#   ./06_debug_commands.sh [section]
#
# Sections: tcpdump, ss, netstat, strace, perf, all
#   If no section given, prints the reference without executing.
# ================================================================

set -e

SECTION="${1:-help}"

# ================================================================
# SECTION 1: tcpdump - Packet capture and analysis
# ================================================================
print_tcpdump() {
    cat << 'TCPDUMP_EOF'
================================================================
  tcpdump - Packet Capture & Analysis
================================================================

# --- Basic capture ---

# Capture on a specific interface
tcpdump -i eth0

# Capture on all interfaces
tcpdump -i any

# Capture with verbose output (show more header details)
tcpdump -v -i any

# Capture N packets then stop
tcpdump -c 100 -i any

# Don't resolve hostnames or port names (faster output)
tcpdump -nn -i any

# --- Saving and reading ---

# Save capture to a pcap file (for Wireshark)
tcpdump -w /tmp/capture.pcap -i any

# Read from a pcap file
tcpdump -r /tmp/capture.pcap

# Rotate capture files (10 files of 100MB each)
tcpdump -w /tmp/cap-%Y%m%d%H%M%S.pcap -G 3600 -W 10 -i any

# --- Filters ---

# Filter by host
tcpdump host 192.168.1.100
tcpdump src host 10.0.0.1
tcpdump dst host 10.0.0.1

# Filter by port
tcpdump port 80
tcpdump src port 8080
tcpdump dst port 443

# Filter by protocol
tcpdump tcp
tcpdump udp
tcpdump icmp

# Combined filters (AND, OR, NOT)
tcpdump 'tcp port 80 and host 192.168.1.1'
tcpdump 'tcp port 80 or tcp port 443'
tcpdump 'not port 22'

# Filter TCP flags
tcpdump 'tcp[tcpflags] & tcp-syn != 0'     # SYN packets
tcpdump 'tcp[tcpflags] & tcp-rst != 0'     # RST packets
tcpdump 'tcp[tcpflags] & tcp-fin != 0'     # FIN packets
tcpdump 'tcp[tcpflags] == tcp-syn'         # SYN only (no ACK)

# Filter by packet size
tcpdump 'greater 1000'                      # Packets > 1000 bytes
tcpdump 'less 100'                          # Packets < 100 bytes

# --- Display options ---

# Show hex + ASCII dump
tcpdump -X -nn -c 5 port 80

# Show ASCII only
tcpdump -A -nn -c 5 port 80

# Show with microsecond timestamps
tcpdump -tt -nn -i any

# --- Practical examples ---

# Debug HTTP traffic on port 8080
tcpdump -A -nn 'tcp port 8080 and (((ip[2:2] - ((ip[0]&0xf)<<2)) - ((tcp[12]&0xf0)>>2)) != 0)'

# Capture DNS queries
tcpdump -nn port 53

# Monitor TCP handshakes
tcpdump -nn 'tcp[tcpflags] & (tcp-syn|tcp-fin) != 0'

TCPDUMP_EOF
}

# ================================================================
# SECTION 2: ss - Socket Statistics (replacement for netstat)
# ================================================================
print_ss() {
    cat << 'SS_EOF'
================================================================
  ss - Socket Statistics
================================================================

# --- Listing connections ---

# All TCP connections (including listening)
ss -ta

# Only listening sockets with process info
ss -tlnp
#   -t  TCP only
#   -l  Listening only
#   -n  Numeric (don't resolve names)
#   -p  Show process using socket

# All UDP sockets
ss -uanp

# All UNIX domain sockets
ss -x

# Summary statistics
ss -s

# --- Filtering by state ---

# Show established connections
ss state established

# Show TIME-WAIT sockets
ss state time-wait

# Show CLOSE-WAIT sockets (potential resource leak!)
ss state close-wait

# Show SYN-RECV (half-open connections)
ss state syn-recv

# --- Filtering by address/port ---

# Connections to destination port 80
ss -t dst :80

# Connections from source port 8080
ss -t src :8080

# Connections to a specific host
ss -t dst 192.168.1.100

# Connections to a specific host and port
ss -t 'dst 192.168.1.100:443'

# --- Extended info ---

# Show internal TCP info (cwnd, rtt, retransmits)
ss -ti

# Show memory usage per socket
ss -tm

# --- Practical examples ---

# Find which process is using port 8080
ss -tlnp | grep :8080

# Count connections per state
ss -t state established | wc -l
ss -t state time-wait | wc -l
ss -t state close-wait | wc -l

# Find all connections from a specific client
ss -tn dst :80 | grep 192.168.1.

SS_EOF
}

# ================================================================
# SECTION 3: netstat (legacy, prefer ss)
# ================================================================
print_netstat() {
    cat << 'NETSTAT_EOF'
================================================================
  netstat - Network Statistics (legacy - prefer ss)
================================================================

# All TCP connections with process info
netstat -tnp

# Listening sockets
netstat -tlnp

# All connections with state
netstat -an

# Network interface statistics
netstat -i

# Routing table
netstat -r

# Protocol statistics (TCP retransmits, errors, etc.)
netstat -s

# Count connections by state
netstat -ant | awk '{print $6}' | sort | uniq -c | sort -rn

NETSTAT_EOF
}

# ================================================================
# SECTION 4: strace - System Call Tracing
# ================================================================
print_strace() {
    cat << 'STRACE_EOF'
================================================================
  strace - System Call Tracing
================================================================

# --- Basic usage ---

# Trace all system calls of a program
strace ./my_server

# Trace only network-related calls
strace -e trace=network ./my_server

# Trace specific system calls
strace -e trace=socket,bind,listen,accept,connect,read,write,close ./my_server

# Trace file-related calls
strace -e trace=file ./my_server

# --- Attaching to running process ---

# Attach to PID (requires root or ptrace permission)
strace -p 12345

# Attach and trace only network calls
strace -e trace=network -p 12345

# --- Timing ---

# Show wall-clock time for each call
strace -t ./my_server          # HH:MM:SS
strace -tt ./my_server         # HH:MM:SS.usec
strace -ttt ./my_server        # Unix timestamp.usec

# Show time spent in each call
strace -T ./my_server

# --- Output formatting ---

# Longer string arguments (default is 32 chars)
strace -s 1024 ./my_server

# Show hex dump of read/write data
strace -e trace=read,write -x ./my_server

# Follow child processes (fork/clone)
strace -f ./my_server

# --- Statistics ---

# Summarize system call counts and times
strace -c ./my_server

# Summary with per-call details
strace -C ./my_server

# --- Practical examples ---

# Debug: "why is my server stuck?"
strace -p $(pidof my_server)
# Look for: blocking read(), accept(), poll(), epoll_wait()

# Debug: "why can't my server bind?"
strace -e bind ./my_server
# Look for: bind() = -1 EADDRINUSE

# Debug: "what data is being sent/received?"
strace -e trace=sendto,recvfrom -s 4096 -x ./my_server

# Debug: "why is connect() slow?"
strace -e connect -T ./my_client
# Look for: connect() time in <time_spent>

STRACE_EOF
}

# ================================================================
# SECTION 5: perf - Performance Profiling
# ================================================================
print_perf() {
    cat << 'PERF_EOF'
================================================================
  perf - Performance Profiling
================================================================

# --- Basic statistics ---

# Count hardware events (cycles, instructions, cache misses)
perf stat ./my_server

# Stat a running process for 10 seconds
perf stat -p 12345 -- sleep 10

# Specific events
perf stat -e cycles,instructions,cache-misses,context-switches ./my_server

# --- CPU profiling ---

# Record profile data (Ctrl+C to stop)
perf record -g ./my_server

# Record from running process for 30 seconds
perf record -g -p 12345 -- sleep 30

# View report (interactive TUI)
perf report

# View report as text
perf report --stdio

# --- Flame graphs (with Brendan Gregg's tools) ---

# Record with dwarf call graphs (more accurate)
perf record -g --call-graph dwarf -p 12345 -- sleep 30

# Generate flame graph (requires FlameGraph tools)
# perf script | stackcollapse-perf.pl | flamegraph.pl > flame.svg

# --- Practical analysis ---

# Find CPU hotspots
perf top                         # Live top-like view
perf top -p 12345                # For specific process

# Count context switches
perf stat -e context-switches ./my_server

# Trace specific events
perf trace -e sendto,recvfrom -p 12345

PERF_EOF
}

# ================================================================
# Main dispatcher
# ================================================================
case "$SECTION" in
    tcpdump)
        print_tcpdump
        ;;
    ss)
        print_ss
        ;;
    netstat)
        print_netstat
        ;;
    strace)
        print_strace
        ;;
    perf)
        print_perf
        ;;
    all)
        print_tcpdump
        echo ""
        print_ss
        echo ""
        print_netstat
        echo ""
        print_strace
        echo ""
        print_perf
        ;;
    help|*)
        echo "Network Debugging Command Reference"
        echo "===================================="
        echo ""
        echo "Usage: $0 [section]"
        echo ""
        echo "Sections:"
        echo "  tcpdump  - Packet capture and analysis"
        echo "  ss       - Socket statistics (modern)"
        echo "  netstat  - Network statistics (legacy)"
        echo "  strace   - System call tracing"
        echo "  perf     - Performance profiling"
        echo "  all      - Show all sections"
        echo "  help     - This help message"
        echo ""
        echo "Example:"
        echo "  $0 tcpdump    # Show tcpdump reference"
        echo "  $0 all        # Show entire reference"
        ;;
esac
