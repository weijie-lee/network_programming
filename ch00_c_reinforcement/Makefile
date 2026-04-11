# =============================================================================
# Makefile — Chapter 0 Capstone: Command-Line Contact Book
# =============================================================================
# Builds:
#   1. bin/contact_book      — interactive CLI  (src/main.c + src/contact.c)
#   2. bin/test_contact       — automated tests  (src/test_contact.c + src/contact.c)
#   3. bin/01_pointer_basics  — standalone experiment files (01_*.c … 07_*.c)
#      bin/02_struct_alignment
#      bin/03_memory_management
#      … etc.
# =============================================================================

# ---- Toolchain & flags -----------------------------------------------------
CC       = gcc
CFLAGS   = -Wall -Wextra -g -std=c11 -I$(INCDIR)
LDFLAGS  =

# ---- Directory layout -------------------------------------------------------
SRCDIR   = src
INCDIR   = include
BINDIR   = bin
OBJDIR   = obj

# ---- Contact book objects ----------------------------------------------------
CONTACT_OBJ  = $(OBJDIR)/contact.o
MAIN_OBJ     = $(OBJDIR)/main.o
TEST_OBJ     = $(OBJDIR)/test_contact.o

CONTACT_BOOK = $(BINDIR)/contact_book
TEST_BINARY  = $(BINDIR)/test_contact

# ---- Discover experiment source files (01_*.c through 07_*.c) ---------------
EXPERIMENT_SRCS = $(wildcard $(SRCDIR)/0[1-7]_*.c)
EXPERIMENT_BINS = $(patsubst $(SRCDIR)/%.c,$(BINDIR)/%,$(EXPERIMENT_SRCS))

# ---- Default target: build everything ----------------------------------------
all: $(CONTACT_BOOK) $(TEST_BINARY) $(EXPERIMENT_BINS)

# ---- Create output directories -----------------------------------------------
$(BINDIR) $(OBJDIR):
	@mkdir -p $@

# ---- Contact book: link main + contact library --------------------------------
$(CONTACT_BOOK): $(MAIN_OBJ) $(CONTACT_OBJ) | $(BINDIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^
	@echo "  [LINK] $@"

# ---- Test binary: link test + contact library ----------------------------------
$(TEST_BINARY): $(TEST_OBJ) $(CONTACT_OBJ) | $(BINDIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^
	@echo "  [LINK] $@"

# ---- Pattern rule: compile any src/*.c to obj/*.o ------------------------------
$(OBJDIR)/%.o: $(SRCDIR)/%.c | $(OBJDIR)
	$(CC) $(CFLAGS) -c -o $@ $<
	@echo "  [CC]   $<"

# ---- Experiment files: each is a self-contained single-file program ------------
$(BINDIR)/%: $(SRCDIR)/%.c | $(BINDIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<
	@echo "  [CC]   $< -> $@"

# ---- Convenience targets ------------------------------------------------------
.PHONY: all clean test run

test: $(TEST_BINARY)
	@echo "=== Running tests ==="
	./$(TEST_BINARY)

run: $(CONTACT_BOOK)
	./$(CONTACT_BOOK)

clean:
	rm -rf $(OBJDIR) $(BINDIR)
	@echo "  [CLEAN] done"
