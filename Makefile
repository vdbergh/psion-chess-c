# Psion Chess engine in C.
#
#   make              build ./psion (the UCI engine)
#   make check        unit tests of the adapter's chess logic and files
#   make sanitize     the unit tests under the address and undefined-
#                     behaviour sanitizers, in build-sanitize/
#   make integration  UCI and xboard tests against ./psion
#   make ref          build the reference: psion-uci with
#                     validation/reference.patch, in ref/psion-uci
#   make validate     check the port against the reference (docs/uci.md)
#   make equiv        the equivalence check (tests/equiv.py)
#   make quick        the build and make equiv, after a change to the engine
#   make data         regenerate psion_engine/data.c and data.h
#                     from Psion's files
#   make TARGET=windows   psion.exe for Windows, with MinGW-w64 (x86-64,
#                     posix threads); "make check TARGET=windows" runs
#                     the unit tests under Wine
#   make LTO=1        with link-time optimisation (about 6% faster); a
#                     change of LTO needs "make clean" first
#
# psion_engine/ (Lang's engine, translated) is built into a library of its
# own, libpsionengine.a; adapter/ is this project's code.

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
override CFLAGS += -std=gnu99 -Wall
override CXXFLAGS += -std=gnu++11 -Wall

# Link-time optimisation. GCC's objects then need its archiver, which
# passes them through its LTO plugin; clang's ar handles its own.
AR = ar
ifeq ($(LTO),1)
override CFLAGS += -flto
override CXXFLAGS += -flto
override LDFLAGS += -flto
ifeq ($(TARGET),windows)
AR = x86_64-w64-mingw32-gcc-ar-posix
else ifeq ($(shell $(CC) --version 2>/dev/null | grep -ci clang),0)
AR = gcc-ar
endif
endif

# The engine for the UCI program: with the trace hooks (make, moves
# recorded).
ENGINE_FLAGS = -Werror=incompatible-pointer-types

IO_OBJS = $(BUILD)/adapter/host.o
UCI_OBJS = $(BUILD)/adapter/main.o $(BUILD)/adapter/uci.o $(BUILD)/adapter/xboard.o \
	$(BUILD)/adapter/nodes.o $(BUILD)/adapter/chess.o $(BUILD)/adapter/input.o

all: psion$(EXE)

psion$(EXE): $(UCI_OBJS) $(IO_OBJS) $(BUILD)/libpsionengine.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $(UCI_OBJS) $(IO_OBJS) \
		-L$(BUILD) -lpsionengine $(LIBS)

# The engine's code, rewritten by hand from Lang's.
ENGINE_CODE = game board book report words engine movegen sliders evalend evaluate attacks attacked escape rootlist helpers schedule lines ply tables kings pawns repeat makemove plies search setup

$(BUILD)/libpsionengine.a: $(ENGINE_CODE:%=$(BUILD)/psion_engine/%.o) $(BUILD)/psion_engine/data.o
	$(AR) rcs $@ $^

$(BUILD)/psion_engine/%.o: psion_engine/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(ENGINE_FLAGS) -MMD -MP -c -o $@ $<

# The equivalence check (tests/equiv.py, seconds): a UCI session
# searched without timing, every make and info line compared with
# tests/equiv.expected (--strict) and tests/equiv-default.expected (the
# default mode). With BASE=<git revision>, compared make by make
# with that revision's program instead, built in build-base/<revision>
# (a revision that has $$PSION_DETERMINISTIC).
equiv: all
ifdef BASE
	@rm -rf build-base/$(BASE) && mkdir -p build-base/$(BASE)
	git archive $(BASE) | tar -x -C build-base/$(BASE)
	$(MAKE) -s -C build-base/$(BASE) psion$(EXE)
	tests/equiv.py --base "$(abspath build-base/$(BASE)/psion$(EXE))" \
		$(RUN) $(abspath psion$(EXE))
	tests/equiv.py --stateless --base "$(abspath build-base/$(BASE)/psion$(EXE))" \
		$(RUN) $(abspath psion$(EXE))
else
	tests/equiv.py $(RUN) $(abspath psion$(EXE))
	tests/equiv.py --stateless $(RUN) $(abspath psion$(EXE))
endif

# The quick checks for a change to the engine: the build and the
# equivalence check (seconds). make validate and make integration are
# the full ones.
quick: all equiv

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/%.o: %.cpp $(BUILD)/version.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -I$(BUILD) -MMD -MP -c -o $@ $<

# The version for --version: the git description, rewritten only when it
# changes.
VERSION := $(shell git describe --tags --match 'v[0-9]*' --always --dirty 2>/dev/null || echo unknown)
$(BUILD)/version.h: FORCE
	@mkdir -p $(BUILD)
	@echo '#define PSION_VERSION "$(VERSION)"' > $@.tmp
	@cmp -s $@.tmp $@ && rm $@.tmp || mv $@.tmp $@

$(BUILD)/test_chess$(EXE): tests/unit/test_chess.cpp adapter/chess.cpp \
		adapter/chess.h $(BUILD)/libpsionengine.a
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -Iadapter -o $@ tests/unit/test_chess.cpp \
		adapter/chess.cpp -L$(BUILD) -lpsionengine

# The engine's own tests, of cases set up by hand (docs/bugs.md).
$(BUILD)/test_engine$(EXE): tests/unit/test_engine.c \
		$(BUILD)/libpsionengine.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(LDFLAGS) -Ipsion_engine -o $@ \
		tests/unit/test_engine.c -L$(BUILD) -lpsionengine

# The example of docs/api.md: a program using the engine's interface alone.
$(BUILD)/example$(EXE): tests/unit/example.c psion_engine/psion_engine.h \
		$(BUILD)/libpsionengine.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(LDFLAGS) -Ipsion_engine -o $@ \
		tests/unit/example.c -L$(BUILD) -lpsionengine

check: $(BUILD)/test_chess$(EXE) $(BUILD)/test_engine$(EXE) $(BUILD)/example$(EXE)
	cd tests/unit && $(RUN) ../../$(BUILD)/test_chess$(EXE)
	$(RUN) $(BUILD)/test_engine$(EXE)
	$(RUN) $(BUILD)/example$(EXE) | tail -1 | grep -q '^bestmove b5c6 '

# Any error the sanitizers find stops the run with a failure.
SANITIZE = -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
sanitize:
	$(MAKE) BUILD=build-sanitize CFLAGS="-O1 -g $(SANITIZE)" \
		CXXFLAGS="-O1 -g $(SANITIZE)" LDFLAGS="$(SANITIZE)" check

integration: psion$(EXE)
	python3 -I tests/uci_test.py "$(strip $(RUN) $(abspath psion$(EXE)))"
	python3 -I tests/xboard_test.py "$(strip $(RUN) $(abspath psion$(EXE)))"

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

data:
	python3 tools/extract.py
	python3 tools/gendata.py

clean:
	rm -rf build build-windows build-base build-sanitize psion psion.exe

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)

.PHONY: all check sanitize integration ref validate data clean FORCE quick equiv
