CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c23 -pedantic -Wall -Wextra -Werror -Iinclude -MMD -MP
LDFLAGS ?=

# Target CPU baseline (N-03), chosen from the compiler's target, so a cross compiler
# (CC=aarch64-linux-gnu-gcc) gets the right one. Override with `make MARCH=...`.
TARGET_ARCH_NAME := $(firstword $(subst -, ,$(shell $(CC) -dumpmachine)))
ifeq ($(TARGET_ARCH_NAME),x86_64)
MARCH   ?= x86-64-v2
else ifeq ($(TARGET_ARCH_NAME),aarch64)
MARCH   ?= armv8.2-a
endif
ifeq ($(strip $(MARCH)),)
$(error unsupported target architecture '$(TARGET_ARCH_NAME)' ($(CC) -dumpmachine); set MARCH=...)
endif
override CFLAGS += -march=$(MARCH) -mtune=generic

# Build flags required for every build (also when CFLAGS / LDFLAGS come from the
# environment, e.g. `export LDFLAGS='-Wl,-O1 -pie'`); duplicates are harmless.
override CFLAGS  += -fstack-protector-strong -fpic -fpie -D_LARGEFILE_SOURCE -D_FILE_OFFSET_BITS=64
override LDFLAGS += -Wl,-O1 -pie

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

.PHONY: all test smoke docker clean

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $^

$(OBJDIR)/%.o: src/%.c | $(OBJDIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(TESTDIR)/test_%: tests/test_%.c $(LIB_OBJ) | $(TESTDIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(filter %.c %.o,$^)

-include $(OBJ:.o=.d) $(TBIN:=.d)

test: $(TBIN)
	@for t in $(TBIN); do echo "== $$t"; ./$$t || exit 1; done

smoke: $(BIN)
	./tests/smoke.sh $(BIN)

# SPEC §8 `docker run ...` rows; IMAGE needs a libc compatible with the build host.
docker: $(BIN)
	./tests/docker.sh $(BIN) $(IMAGE)

$(OBJDIR) $(TESTDIR):
	mkdir -p $@

clean:
	rm -rf bin
