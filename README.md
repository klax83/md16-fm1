# MD-16 v3 — Custom 16-Track Algorithmic Drum Computer & Sampler Firmware for M-VAVE FM-1

**MD-16 v3** is an independent, open-source custom firmware for the pocket **M-VAVE FM-1** (`JieLi AC7911B` dual-core DSP/MCU), inspired by the classic **SPS-1 UW+ MKII** (`OS 1.63` / `X.11`) workflow. It packs 16 algorithmic synthesis tracks, a 64-step Parameter-Lock sequencer, a 10-voice polyphonic synth engine, live USB-C/Bluetooth RAM sampling, and a 16-slot ROM sample bank — paired with an interactive **USB-C WebMIDI Coach & ROM Sample Injector**.

## Highlights

- **Vintage Red Backlit LCD UI + Boot Intro Flash:** High-contrast zero-blue warm crimson-red RGB565 palette (`#D81000` / `#E81C00` / `#000000` ink) with a 1.2-second power-on boot splash and sweeping 16-block progress bar.
- **23 Synthesis & Utility Machines across 16 Tracks:**
  - `TRX` (BD, SD, CH, OH, CP, TM, CB, RS), `EFM` (BD, SD, HH, PR, XT), `PI` (MOD, KS), `GND` (SN, NS, IM), `E12-RM` (16-slot ROM sample playback), `RAM-RC` / `RAM-PL` (live internal resampling & **USB-C / Bluetooth Audio IN** sampling), `CTR-AL`, `CTR-8P`, `CTR-FX`, `M-MIDI`, `NFX-UC`, `BCTR`.
- **10-Voice Zero-Buzz Polyphony (`POLY 10V`):** Shared post-sum track FX and Chebyshev-optimized `GND-SN` oscillator running cleanly inside the `44.1 kHz` / 128-sample Core 1 audio ISR.
- **Full 13-Parameter Master FX Bus:** `RHYTHM ECHO`, `GATEBOX REVERB` (`REV DMP`, `REV GAT`), `EQ` (`EQ LOW`, `EQ HIGH`), and `DYNAMIX` compressor (`COMP MK`).
- **64-Step P-Lock Sequencer & Performance Tools:**
  - 4,096-node sparse intrusive P-Lock pool, `CTRL-ALL` with P-Lock island immunity, atomic `RELOAD KIT`, Song Mode, Pattern Chaining, **Euclidean Rhythm Generator** (`0–16`), **24-PPQN MIDI Clock Out + Start/Stop**, **±3% DJ Tempo Nudge**, **Custom 8-Char Kit Naming**, Double-Tap `HOME` Master Panic, and `GLO + OP1` Unmute All.
- **Full USB-MIDI I/O + Live USB-C/Bluetooth Audio Sampling:**
  - **MIDI IN:** Notes, 24-PPQN Clock/Start/Stop, Real-time CC routing (`CC 1/74` Filter, `CC 7` Vol, `CC 10` Pan, `CC 16–23` Active Track Knobs 1–8, `CC 71` Reso Q, `CC 91` Master Rev, `CC 94` Master Echo), and bidirectional SysEx (`0xF0 0x7D 0x4D 0x44 ...`).
  - **USB-C / BT Audio IN → `RAM-RC`:** Set `RAM-RC` Knob 4 (`MODE`) `>= 64` (`USB`) to sample live external audio straight from your phone or computer into `RAM-PL`.
- **Interactive Physical FM-1 Coach & ROM Sample Injector:**
  - Standalone HTTPS WebMIDI app (works directly **USB-C to USB-C** on iPhone via **WebMIDI Browser**, or desktop Chrome/Edge): **[https://klax83.github.io/md16-fm1/](https://klax83.github.io/md16-fm1/)**
  - Source in [`md16/web/index.html`](md16/web/index.html) (published via [`docs/index.html`](docs/index.html)) and native Swift/CoreMIDI iOS wrapper in [`md16/ios/`](md16/ios/) (unsigned `.ipa` built via GitHub Actions).

## Quick Start (Prebuilt Firmware)

1. Download [`md16/build/MD16_FM1_v3.fwsc`](md16/build/MD16_FM1_v3.fwsc) (targets the `FM-1_8160001` bootloader via [`m-vave/fm1_open`](https://github.com/m-vave/fm1_open)).
2. Flash to your M-VAVE FM-1 over USB using the community `fm1_ota.py` tool (`fm1_ota.py flash MD16_FM1_v3.fwsc`).
3. Plug your FM-1 into your iPhone or computer via USB-C and open **[https://klax83.github.io/md16-fm1/](https://klax83.github.io/md16-fm1/)** (in **WebMIDI Browser** on iOS or Chrome/Edge on desktop).

## Building & Testing Locally

```bash
# Run the full host C11 DSP / Sequencer / UI / Flash test suite
make -C md16 test
```

## Repository Layout

- [`md16/dsp/`](md16/dsp/) — Core 1 real-time DSP synthesis engines, 10-voice poly engine, Master FX, and E12 ROM bank
- [`md16/seq/`](md16/seq/) — 64-step sequencer, sparse P-Lock pool, kit manager, MIDI/SysEx router
- [`md16/ui/`](md16/ui/) — 240×240 RGB565 partial-DMA TFT renderer, boot splash, 27-key input map
- [`md16/hal/`](md16/hal/) — JieLi AC7911B hardware abstraction (`md16_fm1_entry.c`, `hal_ac791n.c`) & native host test HAL
- [`md16/storage/`](md16/storage/) — Dual-slot A/B flash persistence with IEEE CRC32 brownout recovery
- [`md16/web/`](md16/web/) & [`docs/`](docs/) — Standalone WebMIDI Interactive Physical FM-1 Coach & ROM Sample Injector
- [`md16/ios/`](md16/ios/) — Native SwiftUI + CoreMIDI iOS wrapper (`.github/workflows/build-ios-ipa.yml`)
- [`md16/tests/`](md16/tests/) — Host verification suite (`make -C md16 test`)
- [`md16/MD16_V3_USERS_MANUAL.pdf`](md16/MD16_V3_USERS_MANUAL.pdf) & [`md16/MD16_V3_TE_FIELD_GUIDE.pdf`](md16/MD16_V3_TE_FIELD_GUIDE.pdf) — Full v3 manuals & quick-reference field guide

## License & Disclaimer

- MD-16 source code is released under the [MIT License](LICENSE).
- Built for the community [`m-vave/fm1_open`](https://github.com/m-vave/fm1_open) hardware platform.
- *Elektron* and *Machinedrum* are registered trademarks of Elektron Music Machines MAV AB. *M-VAVE* is a trademark of its respective owner. This project is an independent, non-commercial, open-source community firmware and is not affiliated with or endorsed by Elektron or M-VAVE.
