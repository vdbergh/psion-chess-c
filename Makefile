# Psion Chess engine in C.
#
#   make              build ./psion (the UCI engine) and build/psion-harness
#   make check        unit tests of the adapter's chess logic and files
#   make integration  UCI tests against ./psion
#   make ref          build the reference: psion-uci with
#                     validation/reference.patch, in ref/psion-uci
#   make validate     check the port against the reference (docs/uci.md)
#   make lift         regenerate engine/lifted.c from Chess2.ovl
#
# engine/ (Lang's engine, translated) is built into a library of its
# own, libpsionengine.a; machine/ and adapter/ are this project's code.

CC ?= cc
CXX ?= c++
CFLAGS ?= -O2 -g
CXXFLAGS ?= -O2 -g
override CFLAGS += -std=gnu99 -Wall -Wno-unused-label
override CXXFLAGS += -std=gnu++11 -Wall
BUILD = build
LIBS = -lpthread

# The engine for the UCI program: with the trace hooks (make, moves
# recorded) and the write watch (analysis).
ENGINE_FLAGS = -DPSION_TRACE -DPSION_WATCH

MACHINE_OBJS = $(BUILD)/machine/machine.o
IO_OBJS = $(BUILD)/adapter/host.o $(BUILD)/adapter/psion_io.o \
	$(BUILD)/adapter/psionmem.o
UCI_OBJS = $(BUILD)/adapter/main.o $(BUILD)/adapter/uci.o \
	$(BUILD)/adapter/nodes.o $(BUILD)/adapter/chess.o \
	$(BUILD)/adapter/psionfiles.o $(BUILD)/adapter/download.o
HARNESS_OBJS = $(BUILD)/adapter/harness.o $(BUILD)/adapter/game.o \
	$(BUILD)/adapter/host.o $(BUILD)/adapter/psionmem.o

all: psion $(BUILD)/psion-harness

psion: $(UCI_OBJS) $(IO_OBJS) $(MACHINE_OBJS) $(BUILD)/libpsionengine.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(UCI_OBJS) $(IO_OBJS) \
		$(MACHINE_OBJS) -L$(BUILD) -lpsionengine $(LIBS)

$(BUILD)/libpsionengine.a: $(BUILD)/engine/lifted.o
	ar rcs $@ $^

$(BUILD)/engine/lifted.o: engine/lifted.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(ENGINE_FLAGS) -MMD -MP -c -o $@ $<

# The harness (validation against psion-uci, see docs/harness.md) links
# its own build of the engine, which reports every memory access.
$(BUILD)/psion-harness: $(HARNESS_OBJS) $(MACHINE_OBJS) $(BUILD)/access/lifted.o
	$(CC) $(CFLAGS) -o $@ $(HARNESS_OBJS) $(MACHINE_OBJS) $(BUILD)/access/lifted.o

$(BUILD)/access/lifted.o: engine/lifted.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -DPSION_TRACE -DPSION_ACCESS -MMD -MP -c -o $@ $<

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/%.o: %.cpp $(BUILD)/version.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -I$(BUILD) -MMD -MP -c -o $@ $<

# The version for --version: the git description, rewritten only when it
# changes.
VERSION := $(shell git describe --tags --always --dirty 2>/dev/null || echo unknown)
$(BUILD)/version.h: FORCE
	@mkdir -p $(BUILD)
	@echo '#define PSION_VERSION "$(VERSION)"' > $@.tmp
	@cmp -s $@.tmp $@ && rm $@.tmp || mv $@.tmp $@

$(BUILD)/test_chess: tests/unit/test_chess.cpp adapter/chess.cpp \
		adapter/psionfiles.cpp adapter/chess.h adapter/psionfiles.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Iadapter -o $@ tests/unit/test_chess.cpp \
		adapter/chess.cpp adapter/psionfiles.cpp

check: $(BUILD)/test_chess
	cd tests/unit && ../../$(BUILD)/test_chess

integration: psion
	python3 -I tests/uci_test.py "$(abspath psion)"

# The reference for the validation: a clone of psion-uci (from
# $(PSION_UCI), by default the one next to this repository) at the
# commit the patch was made for, with validation/reference.patch.
PSION_UCI ?= ../PSION/psion-uci
REFERENCE_COMMIT = 450917ea10bb7231debfc489c3a5afdecc87a83c
ref:
	@if [ ! -d ref/psion-uci ]; then \
		git clone -q $(PSION_UCI) ref/psion-uci && \
		git -C ref/psion-uci checkout -q $(REFERENCE_COMMIT) && \
		git -C ref/psion-uci apply ../../validation/reference.patch; \
	fi
	$(MAKE) -C ref/psion-uci

validate: all
	tests/validate.sh

lift:
	python3 tools/extract.py
	python3 tools/lift.py

clean:
	rm -rf $(BUILD) psion

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)

.PHONY: all check integration ref validate lift clean FORCE
