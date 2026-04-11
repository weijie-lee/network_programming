# Makefile for Chapter 9: Reactor Pattern & Network Library Design

CC       = gcc
CFLAGS   = -Wall -Wextra -g -Iinclude
LDFLAGS  = -pthread

SRCDIR   = src
INCDIR   = include
BINDIR   = bin

# Library source files (compiled into object files, linked with each program)
LIB_SRCS = $(SRCDIR)/buffer.c \
           $(SRCDIR)/channel.c \
           $(SRCDIR)/event_loop.c \
           $(SRCDIR)/tcp_connection.c \
           $(SRCDIR)/tcp_server.c

LIB_OBJS = $(LIB_SRCS:.c=.o)

# Programs that use the library
REACTOR_PROGS = $(BINDIR)/03_reactor_echo_server \
                $(BINDIR)/04_echo_client \
                $(BINDIR)/test_reactor

# Standalone programs (no library needed)
STANDALONE_PROGS = $(BINDIR)/01_eventfd_demo \
                   $(BINDIR)/02_timerfd_demo

ALL_PROGS = $(STANDALONE_PROGS) $(REACTOR_PROGS)

.PHONY: all clean test

all: $(BINDIR) $(ALL_PROGS)

$(BINDIR):
	mkdir -p $(BINDIR)

# ---- Library object files ----

$(SRCDIR)/%.o: $(SRCDIR)/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

# ---- Standalone demos (no library) ----

$(BINDIR)/01_eventfd_demo: $(SRCDIR)/01_eventfd_demo.c | $(BINDIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<

$(BINDIR)/02_timerfd_demo: $(SRCDIR)/02_timerfd_demo.c | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $<

# ---- Programs linked with the mini-reactor library ----

$(BINDIR)/03_reactor_echo_server: $(SRCDIR)/03_reactor_echo_server.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LIB_OBJS)

$(BINDIR)/04_echo_client: $(SRCDIR)/04_echo_client.c | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $<

$(BINDIR)/test_reactor: $(SRCDIR)/test_reactor.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LIB_OBJS)

# ---- Convenience targets ----

test: $(BINDIR)/test_reactor
	@echo "=== Running tests ==="
	./$(BINDIR)/test_reactor

clean:
	rm -f $(SRCDIR)/*.o
	rm -rf $(BINDIR)
