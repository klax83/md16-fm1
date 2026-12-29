# MD-16 Portable Build System (Native C11 Test/WAV/Profiler + Optional WASM)
CC      := gcc
EMCC    := emcc
CFLAGS  := -std=c11 -O2 -fno-jump-tables -DFM1_HOST_TEST -Wall -Wextra -Werror -I. -Ihal -Idsp -Iseq -Iui -Istorage
LDFLAGS := -lm

CORE_SRCS := \
	dsp/e12_rom.c \
	dsp/dsp_machines.c \
	dsp/dsp_fx.c \
	dsp/dsp_engine.c \
	seq/plock.c \
	seq/kit.c \
	seq/midi_router.c \
	seq/sequencer.c \
	ui/ui_views.c \
	ui/input_map.c \
	storage/bank_flash.c \
	app_main.c

BUILD_DIR := build
TEST_BIN  := $(BUILD_DIR)/test_md16

.PHONY: all test wasm clean

all: test

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(TEST_BIN): $(CORE_SRCS) hal/hal_native.c tests/test_md16.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

test: $(TEST_BIN)
	./$(TEST_BIN)

wasm: $(CORE_SRCS) hal/hal_wasm.c | $(BUILD_DIR)
	$(EMCC) -O3 -std=c11 -I. -Ihal -Idsp -Iseq -Iui -Istorage $^ -o $(BUILD_DIR)/md16.js \
		-s EXPORTED_FUNCTIONS='["_md16_wasm_init","_md16_wasm_render_128","_md16_wasm_fb_ptr","_md16_wasm_play_toggle","_md16_wasm_select_track","_md16_wasm_toggle_step","_md16_wasm_knob","_md16_wasm_ctrl_all","_md16_wasm_reload_kit","_md16_wasm_cycle_page","_md16_wasm_get_step_mask","_md16_wasm_get_param","_md16_wasm_get_playhead"]' \
		-s EXPORTED_RUNTIME_METHODS='["HEAP16","HEAPU8"]' \
		-s ALLOW_MEMORY_GROWTH=0 -s INITIAL_MEMORY=16777216

clean:
	rm -rf $(BUILD_DIR)
