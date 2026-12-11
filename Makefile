CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c23 -pedantic -Wall -Wextra -Werror -Iinclude -MMD -MP
LDFLAGS ?=

# All build output lives under bin/ (git-ignored):
#   bin/container-helper   the program
#   bin/obj/*.o            object files
#   bin/test/test_*        test programs
BIN     := bin/container-helper
OBJDIR  := bin/obj
TESTDIR := bin/test

SRC     := $(wildcard src/*.c)
OBJ     := $(SRC:src/%.c=$(OBJDIR)/%.o)

LIB_SRC := $(filter-out src/main.c,$(SRC))
LIB_OBJ := $(LIB_SRC:src/%.c=$(OBJDIR)/%.o)
TESTS   := $(wildcard tests/test_*.c)
TBIN    := $(TESTS:tests/%.c=$(TESTDIR)/%)

.PHONY: all test smoke clean

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $^

$(OBJDIR)/%.o: src/%.c | $(OBJDIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(TESTDIR)/test_%: tests/test_%.c $(LIB_OBJ) | $(TESTDIR)
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.o,$^)

-include $(OBJ:.o=.d) $(TBIN:=.d)

test: $(TBIN)
	@for t in $(TBIN); do echo "== $$t"; ./$$t || exit 1; done

smoke: $(BIN)
	./tests/smoke.sh $(BIN)

$(OBJDIR) $(TESTDIR):
	mkdir -p $@

clean:
	rm -rf bin
