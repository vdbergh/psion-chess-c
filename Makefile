# Psion Chess engine in C.
#
#   make              build ./psion (the UCI engine)
#   make harness      build build/psion-harness (for the validation; it
#                     compiles the engine a second time, with the access
#                     hook)
#   make check        unit tests of the adapter's chess logic and files
#   make integration  UCI tests against ./psion
#   make ref          build the reference: psion-uci with
#                     validation/reference.patch, in ref/psion-uci
#   make validate     check the port against the reference (docs/uci.md)
#   make datamap      the map of the engine's data (docs/data.md): the
#                     program with the tracer of every access (in
#                     build-datamap), a UCI session, the report
#   make lift         regenerate engine/lifted.c, engine/data.c and
#                     adapter/psion_data.c from Psion's files
#   make TARGET=windows   psion.exe for Windows, with MinGW-w64 (x86-64,
#                     posix threads); "make check TARGET=windows" runs
#                     the unit tests under Wine
#
# engine/ (Lang's engine, translated) is built into a library of its
# own, libpsionengine.a; machine/ and adapter/ are this project's code.

TARGET ?= native
ifeq ($(TARGET),windows)
CC = x86_64-w64-mingw32-gcc-posix
CXX = x86_64-w64-mingw32-g++-posix
BUILD = build-windows
EXE = .exe
RUN = wine
# Statically linked, so that no MinGW DLLs are needed.
override LDFLAGS += -static
LIBS =
else
CC ?= cc
CXX ?= c++
BUILD = build
EXE =
RUN =
LIBS = -lpthread
endif
CFLAGS ?= -O2 -g
CXXFLAGS ?= -O2 -g
override CFLAGS += -std=gnu99 -Wall -Wno-unused-label
override CXXFLAGS += -std=gnu++11 -Wall

# The engine for the UCI program: with the trace hooks (make, moves
# recorded).
ENGINE_FLAGS = -DPSION_TRACE

MACHINE_OBJS = $(BUILD)/machine/machine.o
IO_OBJS = $(BUILD)/adapter/host.o $(BUILD)/adapter/psion_io.o \
	$(BUILD)/adapter/psionmem.o
IO_OBJS += $(BUILD)/adapter/psion_data.o $(TRACER_OBJS)
UCI_OBJS = $(BUILD)/adapter/main.o $(BUILD)/adapter/uci.o \
	$(BUILD)/adapter/nodes.o $(BUILD)/adapter/chess.o
HARNESS_OBJS = $(BUILD)/adapter/harness.o $(BUILD)/adapter/game.o \
	$(BUILD)/adapter/host.o $(BUILD)/adapter/psionmem.o \
	$(BUILD)/adapter/psion_data.o $(BUILD)/engine/data.o

all: psion$(EXE)

harness: $(BUILD)/psion-harness$(EXE)

psion$(EXE): $(UCI_OBJS) $(IO_OBJS) $(MACHINE_OBJS) $(BUILD)/libpsionengine.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(UCI_OBJS) $(IO_OBJS) \
		$(MACHINE_OBJS) -L$(BUILD) -lpsionengine $(LIBS)

# The engine's code: the lifted routines, and those rewritten by hand.
ENGINE_CODE = lifted game board book display analysis views movegen sliders evalend evaluate attacks attacked escape rootlist helpers schedule lines ply tables kings pawns repeat makemove plies search setup

$(BUILD)/libpsionengine.a: $(ENGINE_CODE:%=$(BUILD)/engine/%.o) $(BUILD)/engine/data.o
	ar rcs $@ $^

$(BUILD)/engine/%.o: engine/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(ENGINE_FLAGS) -MMD -MP -c -o $@ $<

# The harness (validation against psion-uci, see docs/harness.md) links
# its own build of the engine, which reports every memory access.
ACCESS_OBJS = $(ENGINE_CODE:%=$(BUILD)/access/%.o)
$(BUILD)/psion-harness$(EXE): $(HARNESS_OBJS) $(MACHINE_OBJS) $(ACCESS_OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(HARNESS_OBJS) $(MACHINE_OBJS) $(ACCESS_OBJS)

$(BUILD)/access/%.o: engine/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -DPSION_TRACE -DPSION_ACCESS -MMD -MP -c -o $@ $<

# The UCI program with each routine rewritten by hand checked against its
# lifted version at every call (tools/lift.py, HANDWRITTEN).
CHECK_OBJS = $(ENGINE_CODE:%=$(BUILD)/check/%.o) $(BUILD)/engine/data.o
$(BUILD)/psion-check$(EXE): $(UCI_OBJS) $(IO_OBJS) $(MACHINE_OBJS) $(CHECK_OBJS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(UCI_OBJS) $(IO_OBJS) \
		$(MACHINE_OBJS) $(CHECK_OBJS) $(LIBS)

$(BUILD)/check/%.o: engine/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(ENGINE_FLAGS) -DPSION_CHECK_HANDWRITTEN -DPSION_ACCESS -MMD -MP -c -o $@ $<

handcheck: $(BUILD)/psion-check$(EXE)
	tests/handcheck.sh "$(strip $(RUN) $(abspath $(BUILD)/psion-check$(EXE)))"

# The searches recorded by make validate (RECORDINGS: its "replay"
# directory, by default the latest), replayed with the hand-written
# routines and with their lifted versions only, compared make by make
# (seconds; the lifted logs are kept with the recordings).
RECORDINGS ?= $(shell ls -dt $${TMPDIR:-/tmp}/psion-validate.*/replay 2>/dev/null | head -1)
handdiff: harness
	tests/handdiff.sh "$(RECORDINGS)"

# The node counts of a few searches to a fixed depth, against
# tests/nodes.expected (seconds).
nodes: all
	tests/nodes.py $(RUN) $(abspath psion$(EXE))

# The equivalence check (tests/equiv.py, seconds): a UCI session
# searched without timing, every make and info line compared with
# tests/equiv.expected. With BASE=<git revision>, compared make by make
# with that revision's program instead, built in build-base/<revision>
# (a revision that has $$PSION_DETERMINISTIC).
equiv: all
ifdef BASE
	@rm -rf build-base/$(BASE) && mkdir -p build-base/$(BASE)
	git archive $(BASE) | tar -x -C build-base/$(BASE)
	$(MAKE) -s -C build-base/$(BASE) psion$(EXE)
	tests/equiv.py --base "$(abspath build-base/$(BASE)/psion$(EXE))" \
		$(RUN) $(abspath psion$(EXE))
else
	tests/equiv.py $(RUN) $(abspath psion$(EXE))
endif

# The quick checks for a change to the hand-written engine: the build,
# the check of each call, whole recorded searches, the node counts and
# the equivalence check (under a minute). make validate and make
# integration are the full ones.
quick: all handcheck handdiff nodes equiv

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

$(BUILD)/test_chess$(EXE): tests/unit/test_chess.cpp adapter/chess.cpp \
		adapter/chess.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -Iadapter -o $@ tests/unit/test_chess.cpp \
		adapter/chess.cpp

check: $(BUILD)/test_chess$(EXE)
	cd tests/unit && $(RUN) ../../$(BUILD)/test_chess$(EXE)

integration: psion$(EXE)
	python3 -I tests/uci_test.py "$(strip $(RUN) $(abspath psion$(EXE)))"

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

validate: all harness
	tests/validate.sh

lift:
	python3 tools/extract.py
	python3 tools/lift.py
	python3 tools/gendata.py

clean:
	rm -rf build build-windows build-datamap build-base psion psion.exe

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)

# The map of the data (docs/data.md, tools/datamap.py): the program
# built with -DPSION_ACCESS_SITES and adapter/tracer.c in its own build
# directory, a UCI session under the tracer, and the report (in
# build-datamap/report.txt; tools/datamap.py queries the trace further).
DATAMAP = build-datamap
datamap:
	$(MAKE) BUILD=$(DATAMAP) CFLAGS="-O1 -g -DPSION_ACCESS_SITES" \
		CXXFLAGS="-O1 -g -DPSION_ACCESS_SITES" \
		TRACER_OBJS=$(DATAMAP)/adapter/tracer.o $(DATAMAP)/psion
	python3 tools/datamap.py record $(DATAMAP)/psion $(DATAMAP)/trace.txt
	python3 tools/datamap.py report $(DATAMAP)/psion $(DATAMAP)/trace.txt \
		> $(DATAMAP)/report.txt
	@echo "report in $(DATAMAP)/report.txt"

$(BUILD)/psion: $(UCI_OBJS) $(IO_OBJS) $(MACHINE_OBJS) $(BUILD)/libpsionengine.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(UCI_OBJS) $(IO_OBJS) \
		$(MACHINE_OBJS) -L$(BUILD) -lpsionengine $(LIBS)

.PHONY: all harness check integration ref validate handcheck lift clean FORCE handdiff quick nodes datamap equiv
