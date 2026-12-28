# Builds julius.elf. Use build.sh in the root directory to create a complete disc image.
JULIUS = ../julius/src
BUILD = ../build/obj

SOURCES = $(shell find $(JULIUS) -name '*.c' -not -path '*/platform/*' -not -name backtrace.c -not -name screenshot.c)
EE_OBJS = $(patsubst $(JULIUS)/%.c,$(BUILD)/julius/%.o,$(SOURCES)) \
	$(patsubst src/%.c,$(BUILD)/ps2/%.o,$(wildcard src/*.c)) $(BUILD)/ps2/crash_handler.o $(BUILD)/gskit/gsInit.o \
	$(BUILD)/libsd_irx.o $(BUILD)/audsrv_irx.o

EE_BIN = ../build/julius.elf
EE_OPTFLAGS = -O2
EE_DBGINFOFLAGS =
EE_CFLAGS = -std=gnu11 -fno-strict-aliasing -MMD
EE_INCS = -I$(JULIUS) -Isrc -I$(PS2SDK)/sbv/include -I$(GSKIT)/include
EE_LDFLAGS = -L$(GSKIT)/lib -L$(PS2SDK)/sbv/lib -Wl,--defsym=_stack_size=262144 -s
EE_LIBS = -lgskit -ldmakit -laudsrv -lpad -lmc -lcdvd -lpatches -ldebug -lm

all: $(EE_BIN)

$(BUILD)/julius/%.o: $(JULIUS)/%.c
	@mkdir -p $(@D)
	$(EE_C_COMPILE) -c $< -o $@

$(BUILD)/ps2/%.o: src/%.c
	@mkdir -p $(@D)
	$(EE_C_COMPILE) -c $< -o $@

$(BUILD)/ps2/crash_handler.o: src/crash_handler.S
	@mkdir -p $(@D)
	$(EE_C_COMPILE) -c $< -o $@

# Replaces the version in libgskit, see the comment in the file
$(BUILD)/gskit/gsInit.o: gskit/gsInit.c
	@mkdir -p $(@D)
	$(EE_C_COMPILE) -DF_gsKit_init_screen=1 -fno-delayed-branch -Wa,-O0 -c $< -o $@

$(BUILD)/%_irx.c: $(PS2SDK)/iop/irx/%.irx
	@mkdir -p $(@D)
	bin2c $< $@ $*_irx

$(BUILD)/%_irx.o: $(BUILD)/%_irx.c
	$(EE_C_COMPILE) -c $< -o $@

-include $(EE_OBJS:.o=.d)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
