# ncc - a C99 compiler.
#
#   make                  build build/ncc
#   make test             unit, component and system tests
#   make test-unit        unit tests only
#   make test-component   component tests only
#   make test-system      system tests only
#   make test-sanitize    unit and component tests against an ASan/UBSan build
#   make install          install into $(PREFIX)
#   make clean            remove build/

CC       ?= cc
AR       ?= ar
CFLAGS   ?= -O1 -g
LDFLAGS  ?=
PREFIX   ?= /usr/local

STD       := -std=c99
WARN      := -Wall -Wextra -Wpedantic -Wshadow
DEFS      := -D_POSIX_C_SOURCE=200809L -D_DARWIN_C_SOURCE
INCLUDES  := -Isrc
ALL_CFLAGS := $(STD) $(WARN) $(DEFS) $(INCLUDES) $(CFLAGS) -DNCC_PREFIX='"$(PREFIX)"'

BUILD  := build
OBJDIR := $(BUILD)/obj

NCC    := $(BUILD)/ncc
LIBNCC := $(BUILD)/libncc.a

LIB_SRCS := $(filter-out src/main.c,$(wildcard src/*.c src/*/*.c))
LIB_OBJS := $(patsubst src/%.c,$(OBJDIR)/%.o,$(LIB_SRCS))
MAIN_OBJ := $(OBJDIR)/main.o

TESTLIB_SRCS := $(wildcard tests/testlib/*.c)
UNIT_SRCS    := $(wildcard tests/unit/*.c)
COMP_SRCS    := $(wildcard tests/component/*.c)
SYS_SRCS     := $(wildcard tests/system/*.c)

TEST_OBJS := $(patsubst tests/%.c,$(OBJDIR)/tests/%.o,$(TESTLIB_SRCS))
UNIT_OBJS := $(patsubst tests/%.c,$(OBJDIR)/tests/%.o,$(UNIT_SRCS))
COMP_OBJS := $(patsubst tests/%.c,$(OBJDIR)/tests/%.o,$(COMP_SRCS))
SYS_OBJS  := $(patsubst tests/%.c,$(OBJDIR)/tests/%.o,$(SYS_SRCS))

TEST_DEFS := -Itests \
             -DNCC_BIN='"$(CURDIR)/$(NCC)"' \
             -DNCC_SRC_ROOT='"$(CURDIR)"' \
             -DNCC_INCLUDE_DIR='"$(CURDIR)/include"'

.PHONY: all test test-unit test-component test-system test-sanitize clean install help

all: $(NCC)

$(OBJDIR)/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(ALL_CFLAGS) -MMD -MP -c $< -o $@

$(OBJDIR)/tests/%.o: tests/%.c
	@mkdir -p $(@D)
	$(CC) $(ALL_CFLAGS) $(TEST_DEFS) -MMD -MP -c $< -o $@

$(LIBNCC): $(LIB_OBJS)
	@mkdir -p $(@D)
	$(AR) rcs $@ $^

$(NCC): $(MAIN_OBJ) $(LIBNCC)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $(MAIN_OBJ) $(LIBNCC)

$(BUILD)/test-unit: $(TEST_OBJS) $(UNIT_OBJS) $(LIBNCC)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $^

$(BUILD)/test-component: $(TEST_OBJS) $(COMP_OBJS) $(LIBNCC) $(NCC)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $(TEST_OBJS) $(COMP_OBJS) $(LIBNCC)

$(BUILD)/test-system: $(TEST_OBJS) $(SYS_OBJS) $(LIBNCC) $(NCC)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $(TEST_OBJS) $(SYS_OBJS) $(LIBNCC)

test-unit: $(BUILD)/test-unit
	$(BUILD)/test-unit

test-component: $(BUILD)/test-component
	$(BUILD)/test-component

test-system: $(BUILD)/test-system
	$(BUILD)/test-system

test: test-unit test-component test-system

test-sanitize:
	$(MAKE) BUILD=build/asan \
	        CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined" \
	        LDFLAGS="-fsanitize=address,undefined" \
	        test-unit test-component

clean:
	rm -rf $(BUILD)

install: $(NCC)
	install -d $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/include
	install -m 755 $(NCC) $(DESTDIR)$(PREFIX)/bin/ncc
	cp -R include/. $(DESTDIR)$(PREFIX)/include/

help:
	@echo "targets: all test test-unit test-component test-system test-sanitize install clean"

-include $(wildcard $(OBJDIR)/*.d $(OBJDIR)/*/*.d $(OBJDIR)/tests/*.d $(OBJDIR)/tests/*/*.d)
