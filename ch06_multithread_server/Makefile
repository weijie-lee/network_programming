# Makefile for Chapter 6: Multi-thread Concurrent Server
#
# Targets:
#   all              - Build everything
#   01_thread_basics - Thread creation and basics demo
#   02_race_condition - Race condition demonstration
#   03_producer_consumer - Producer-consumer with bounded buffer
#   04_threadpool_echo_server - Thread pool echo server
#   05_chat_server   - Thread pool chat room server
#   06_chat_client   - Chat client
#   test_threadpool   - Automated tests
#   clean            - Remove all build artifacts
#   test             - Build and run automated tests

CC      = gcc
CFLAGS  = -Wall -Wextra -g -I$(INCDIR)
LDFLAGS = -lpthread

SRCDIR  = src
INCDIR  = include
BINDIR  = bin

# Ensure bin directory exists
$(shell mkdir -p $(BINDIR))

# Thread pool object (shared by multiple targets)
POOL_OBJ = $(BINDIR)/thread_pool.o

# All targets
TARGETS = $(BINDIR)/01_thread_basics \
          $(BINDIR)/02_race_condition \
          $(BINDIR)/03_producer_consumer \
          $(BINDIR)/04_threadpool_echo_server \
          $(BINDIR)/05_chat_server \
          $(BINDIR)/06_chat_client \
          $(BINDIR)/test_threadpool

.PHONY: all clean test

all: $(TARGETS)

# Compile the shared thread pool object
$(POOL_OBJ): $(SRCDIR)/thread_pool.c $(INCDIR)/thread_pool.h
	$(CC) $(CFLAGS) -c -o $@ $<

# 01 - Thread basics (standalone, no thread pool dependency)
$(BINDIR)/01_thread_basics: $(SRCDIR)/01_thread_basics.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

# 02 - Race condition (standalone)
$(BINDIR)/02_race_condition: $(SRCDIR)/02_race_condition.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

# 03 - Producer-consumer (standalone)
$(BINDIR)/03_producer_consumer: $(SRCDIR)/03_producer_consumer.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

# 04 - Thread pool echo server (depends on thread_pool)
$(BINDIR)/04_threadpool_echo_server: $(SRCDIR)/04_threadpool_echo_server.c $(POOL_OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# 05 - Chat server (depends on thread_pool)
$(BINDIR)/05_chat_server: $(SRCDIR)/05_chat_server.c $(POOL_OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# 06 - Chat client (standalone, uses pthreads for reader thread)
$(BINDIR)/06_chat_client: $(SRCDIR)/06_chat_client.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

# Automated tests (depends on thread_pool)
$(BINDIR)/test_threadpool: $(SRCDIR)/test_threadpool.c $(POOL_OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

# Run tests (build first, then execute)
test: all
	@echo "===== Running Automated Tests ====="
	@cd $(BINDIR) && ./test_threadpool

# Clean all build artifacts
clean:
	rm -rf $(BINDIR)
