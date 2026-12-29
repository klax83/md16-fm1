# MD-16 — 16-Track Machinedrum-Inspired Firmware for M-VAVE FM-1

Portable, zero-allocation C11 drum synthesizer firmware designed for the **M-VAVE FM-1** (`JieLi AC791N` via `m-vave/fm1_open`) with a native test/WAV/profiler suite and browser simulator.

## Directory Layout
```text
md16/
├── Makefile                 # Native C11 test/WAV/profiler + Emscripten WASM build
├── hal/
│   ├── fm1_hal.h            # Platform-neutral HAL contract (AC791N / WASM / Native)
│   ├── hal_ac791n.c         # JieLi AC791N hardware HAL skeleton (Milestone 3)
│   ├── hal_wasm.c           # Emscripten / WASI browser AudioWorklet bridge
│   └── hal_native.c         # Host test harness HAL
├── dsp/
│   ├── dsp_types.h          # _Static_assert-verified IPC, LFO, TrackDSP, UwRecState
│   ├── dsp_math.h           # sin_fast, tanh_fast, xorshift32, Cytomic SVF, u-law
│   ├── e12_rom.h / .c       # 14 classic 8-bit u-law E12 drum ROM hits + 1 KB LUT
│   ├── dsp_machines.h / .c  # TRX(8), EFM(4), PI(2), GND(3), E12, UW RAM-REC/PLAY
│   ├── dsp_fx.h / .c        # Track FX + RHYTHM ECHO (48KB) + RBOX (16KB) + DYNAMIX
│   └── dsp_engine.h / .c    # Core 1 block processor, 12-voice stealer, 16 Cross-LFOs
├── seq/
│   ├── seq_types.h          # _Static_assert-verified Kit (512B), Pattern (416B), SongRow
│   ├── plock.h / .c         # 4,096-node intrusive singly-linked sparse P-Lock pool
│   └── kit.h / .c           # Factory 16-track kit, Ctrl-All + P-Lock islands, RELOAD KIT
├── storage/
│   └── bank_flash.h / .c    # 36 KB A/B ping-pong Flash bank header + IEEE CRC32
├── tests/
│   └── test_md16.c          # Unit/stress tests, 4-bar demo WAV renderer & profiler
├── web/
│   └── index.html           # Interactive 240x240 TFT + 27-key + 4-knob browser simulator
├── bin/
│   └── md16-dev             # Project CLI tool (build, test, demo, sim, status, man)
└── man/
    └── md16-dev.1           # Complete roff manual page
```

## Quick Start
```bash
md16-dev test      # Compile C11 core (-Wall -Wextra -Werror), run all tests & render WAV
md16-dev sim       # Launch interactive browser simulator (http://127.0.0.1:8791)
md16-dev status    # Show toolchain readiness & build artifacts
md16-dev man       # Open manual page
```
