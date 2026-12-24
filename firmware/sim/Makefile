# esp-pedal desktop simulator - builds on Linux and macOS with cc/gcc/clang.
CC      ?= cc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Wshadow -Wno-unused-parameter
LDLIBS   = -lm
OUT      = out

.PHONY: all run clean plot
all: sim_main

sim_main: sim_main.c ../sdk/esp_pedal_sdk.h ../effects/fx_overdrive.c ../effects/fx_delay.c ../effects/fx_tuner.c
	$(CC) $(CFLAGS) -o $@ sim_main.c $(LDLIBS)

run: sim_main
	./sim_main | tee $(OUT)/sim_run.log

# regenerate the blog figure (needs python3 + numpy + matplotlib)
plot: run
	python3 plot_results.py

clean:

	rm -f sim_main
	rm -rf $(OUT)
