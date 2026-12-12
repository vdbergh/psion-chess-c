# Psion Chess engine in C.
#
#   make          build build/psion-harness
#   make lift     regenerate engine/lifted.c from Chess2.ovl
#
# engine/ (Lang's engine, translated) is built into a library of its
# own, libpsionengine.a; machine/ and adapter/ are this project's code.

CC ?= cc
CFLAGS ?= -O2 -g
override CFLAGS += -std=gnu99 -Wall -Wno-unused-label -DPSION_TRACE
BUILD = build

ENGINE_OBJS = $(BUILD)/engine/lifted.o
MACHINE_OBJS = $(BUILD)/machine/machine.o
ADAPTER_OBJS = $(BUILD)/adapter/host.o $(BUILD)/adapter/harness.o $(BUILD)/adapter/game.o \
	$(BUILD)/adapter/psionfiles.o

all: $(BUILD)/libpsionengine.a $(BUILD)/psion-harness

$(BUILD)/libpsionengine.a: $(ENGINE_OBJS)
	ar rcs $@ $^

# The harness reports every memory access of the engine (-DPSION_ACCESS),
# so it links its own build of it.
$(BUILD)/psion-harness: $(ADAPTER_OBJS) $(MACHINE_OBJS) $(BUILD)/access/lifted.o
	$(CC) $(CFLAGS) -o $@ $(ADAPTER_OBJS) $(MACHINE_OBJS) $(BUILD)/access/lifted.o

$(BUILD)/access/lifted.o: engine/lifted.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -DPSION_ACCESS -MMD -MP -c -o $@ $<

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

lift:
	python3 tools/extract.py
	python3 tools/lift.py

clean:
	rm -rf $(BUILD)

-include $(wildcard $(BUILD)/*/*.d)

.PHONY: all lift clean
