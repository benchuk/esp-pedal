# esp-pedal Mac/Linux simulator build.
# Needs only a C compiler (clang from Xcode Command Line Tools on macOS, gcc/clang on Linux).
CC      ?= cc
UNAME   := $(shell uname -s)
FW      := ..
SRC     := src
WARN    := -Wall -Wextra -Wpedantic -Wshadow -Werror
CFLAGS  := -std=c11 -O2 -fPIC $(WARN) -D_DEFAULT_SOURCE -fvisibility=hidden -I$(FW)/sdk -I$(FW)/meters -Isrc
LDLIBS  := -lm -lpthread

ifeq ($(UNAME),Darwin)
  LIB := libesp_pedal.dylib
  SHARED := -dynamiclib -install_name @rpath/libesp_pedal.dylib
else
  LIB := libesp_pedal.so
  SHARED := -shared
endif

BUILD := build
FX := fx_overdrive fx_fuzz fx_octave_fuzz fx_echo fx_flanger fx_optical_vibe
OBJS := $(addprefix $(BUILD)/,$(addsuffix .o,$(FX))) $(BUILD)/dsp_meters.o $(BUILD)/ep_sim_engine.o

.PHONY: all clean test
all: $(LIB) ep_sim_cli

$(BUILD):
	mkdir -p $(BUILD)

# Overdrive is Ben's original effect from firmware/effects (compiled from a copy in src/).
# Each effect exports "ep_effect_descriptor"; rename it per translation unit.
$(BUILD)/fx_%.o: $(FW)/effects/fx_%.c $(FW)/sdk/esp_pedal_sdk.h | $(BUILD)
	$(CC) $(CFLAGS) -Dep_effect_descriptor=ep_fx_$* -c $< -o $@

$(BUILD)/dsp_meters.o: $(FW)/meters/dsp_meters.c $(FW)/meters/dsp_meters.h | $(BUILD)
	$(CC) $(CFLAGS) -fvisibility=default -c $< -o $@

$(BUILD)/ep_sim_engine.o: $(SRC)/ep_sim_engine.c $(SRC)/ep_sim_api.h | $(BUILD)
	$(CC) $(CFLAGS) -fvisibility=default -c $< -o $@

$(LIB): $(OBJS)
	$(CC) $(SHARED) -o $@ $(OBJS) $(LDLIBS)

ep_sim_cli: $(SRC)/ep_sim_cli.c $(LIB)
	$(CC) -std=c11 -O2 $(WARN) -D_DEFAULT_SOURCE -o $@ $(SRC)/ep_sim_cli.c -L. -lesp_pedal $(LDLIBS) -Wl,-rpath,@loader_path -Wl,-rpath,'$$ORIGIN' 2>/dev/null || \
	$(CC) -std=c11 -O2 $(WARN) -D_DEFAULT_SOURCE -o $@ $(SRC)/ep_sim_cli.c $(LIB) $(LDLIBS)

test: all
	python3 tests/test_engine.py

clean:
	rm -rf $(BUILD) libesp_pedal.dylib libesp_pedal.so ep_sim_cli
