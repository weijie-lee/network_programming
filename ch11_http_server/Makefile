# Makefile for Chapter 11: HTTP Protocol & Web Server
#
# Targets:
#   all       - build everything
#   clean     - remove build artifacts
#   test      - build and run automated tests

CC      = gcc
CFLAGS  = -Wall -Wextra -g -I./include
LDFLAGS =

SRCDIR  = src
INCDIR  = include
BINDIR  = bin

# Shared library sources (linked into multiple programs)
LIB_SRCS = $(SRCDIR)/http_parser.c $(SRCDIR)/http_response.c
LIB_OBJS = $(BINDIR)/http_parser.o $(BINDIR)/http_response.o

# Programs
TARGETS = \
	$(BINDIR)/01_http_parser_demo \
	$(BINDIR)/02_simple_http_server \
	$(BINDIR)/03_http_server_epoll \
	$(BINDIR)/04_http_client \
	$(BINDIR)/test_http

.PHONY: all clean test

all: $(BINDIR) $(TARGETS)

$(BINDIR):
	mkdir -p $(BINDIR)

# Compile shared objects
$(BINDIR)/http_parser.o: $(SRCDIR)/http_parser.c $(INCDIR)/http_parser.h | $(BINDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BINDIR)/http_response.o: $(SRCDIR)/http_response.c $(INCDIR)/http_response.h | $(BINDIR)
	$(CC) $(CFLAGS) -c $< -o $@

# 01 - HTTP parser demo
$(BINDIR)/01_http_parser_demo: $(SRCDIR)/01_http_parser_demo.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) $< $(LIB_OBJS) -o $@ $(LDFLAGS)

# 02 - Simple blocking HTTP server
$(BINDIR)/02_simple_http_server: $(SRCDIR)/02_simple_http_server.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) $< $(LIB_OBJS) -o $@ $(LDFLAGS)

# 03 - Epoll-based HTTP server (main project)
$(BINDIR)/03_http_server_epoll: $(SRCDIR)/03_http_server_epoll.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) $< $(LIB_OBJS) -o $@ $(LDFLAGS)

# 04 - HTTP client
$(BINDIR)/04_http_client: $(SRCDIR)/04_http_client.c | $(BINDIR)
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

# Test suite
$(BINDIR)/test_http: $(SRCDIR)/test_http.c | $(BINDIR)
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

# Run tests (requires the epoll server to be built first)
test: $(BINDIR)/03_http_server_epoll $(BINDIR)/test_http
	@echo "Running test suite..."
	@cd $(CURDIR) && $(BINDIR)/test_http $(BINDIR)/03_http_server_epoll ./www

clean:
	rm -rf $(BINDIR)
