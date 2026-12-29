# MD-16 v3 — USER'S MANUAL

**16-Track Algorithmic Drum Computer, UW Sampler & 10-Voice Polyphonic Synthesizer**
*Structured after the Elektron Machinedrum SPS-1 MKII / SPS-1UW MKII User's Manual (`OS 1.63 + MDX X.11`) for the M-VAVE FM-1*

---

## TABLE OF CONTENTS

1. **Introduction & Conventions in This Manual**
2. **Main Features, Front Panel & Connectors**
3. **The 240×240 Amber-Orange LCD User Interface**
4. **Quick Start**
5. **The Sound Synthesis of MD-16**
6. **MD-16 Kits (64 Kits Across 4 Flash Banks)**
7. **The Track Effects (`FX` / `[ENV]` Page)**
8. **The Stereo Master Effect System (`MST` / `[FX]` Page)**
9. **Low Frequency Oscillators (`RTE` / `[LFO]` Page)**
10. **The Pattern Sequencer**
11. **Song Mode**
12. **Global Settings**
13. **Appendix A: Complete 23-Machine & Factory Kit Reference**
14. **Appendix B: MIDI, USB-MIDI & Firmware Maintenance**
15. **User Wave (SPS-1 UW+ MKII) Sampling & Storage Architecture**

---

## 1. INTRODUCTION & CONVENTIONS IN THIS MANUAL

MD-16 v3 brings the full **Elektron Machinedrum SPS-1 UW+ MKII** (`OS 1.63` + community `MDX X.11`) workflow — 16 algorithmic synthesis tracks, 64-step Parameter Locks, Track & Step Retrigs, Cross-Track LFOs, Control-All with atomic Quick Reset, UW Live Master-Bus Resampling, 10-Voice 12-TET Polyphony, Song Mode, and 64 Kits across 4 CRC32 Flash Banks — onto the pocket-sized **M-VAVE FM-1**.

### Hardware Button Notation

| Button Badge | Physical Control on M-VAVE FM-1 |
| :--- | :--- |
| `[GLO]` | **Dedicated `SHIFT` (`FUNCTION`) Modifier** — hold while pressing another button or turning a knob |
| `[SEL]` `[ENV]` `[LFO]` `[FX]` | 4 Machinedrum Parameter Page tabs (**`SYN`**, **`FX`**, **`RTE`**, **`MST`**). **Re-tap** active tab to flip `TOP A–D ↔ BOT E–H` |
| `[PLAY]` `[REC]` `[SEQ]` `[ARP]` `[HOME]` `[SAVE]` `[EDIT]` | Transport, Play Modes, Pattern/Song, Control-All, Escape/Reload, Save, Machine/Global |
| `[OCT -]` `[OCT +]` | Octave / Step Page / Track / Bank / Micro-Timing / Rotate navigation |
| `[KNOB 1]` `[KNOB 2]` `[KNOB 3]` `[KNOB 4]` | 4 top-right endless encoders (`KNOB 1`–`KNOB 4`) (adaptive acceleration: slow = surgical `±2`, fast = `×5` sweep) |
| `[SELECT]` | Top-left right encoder (`SELECT`) (Track select / Half-Row flip / Step Retrigs / Song Row) |
| `[ALGORITHM]` | Bottom-left right encoder (`ALGORITHM`) (23-Machine browser / `HOME`+turn = Live 16-Kit scroll) |
| `[PRESETS]` | Bottom-left left encoder (`PRESETS`) (Tempo BPM / Fine 0.1 BPM / Swing % / Step Conditional Trig) |
| `[MASTER]` | Top-left analog Master Output Volume pot (`MASTER`, always live) |
| `[01]` … `[16]` | **16 White Piano Keys** (`F3`–`G5`) — Polyphonic swipe steps, Drum Pads, Patterns, Tracks, Mutes |
| `[OP1]`–`[OP6]`, `[PITCH]`, `[GLOBAL]`, `[MONO]`, `[POLY]`, `[F#5 (BLK 11)]` | **11 Black Piano Keys** — printed `OP1`–`OP6`, `PITCH`, `GLOBAL`, `MONO`, `POLY`, plus unlabeled rightmost `F#5` (Performance Macro Rail, or sharps/flats in `POLY` mode) |

### Exact M-VAVE FM-1 Black-Key Silkscreen Map (Left → Right)

| Black Key | Silkscreen Label | MD-16 Performance Macro |
| :---: | :---: | :--- |
| 1 (`F#3`) | `[OP1]` | Toggle **Mute Mode** (`MUTE`) |
| 2 (`G#3`) | `[OP2]` | Hold + `[01]`–`[16]` = **Control-All Exclude (`EX`)** |
| 3–6 (`A#3`–`F#4`) | `[OP3]` `[OP4]` `[OP5]` `[OP6]` | Select **Step Page 1–4** (`1–16`, `17–32`, `33–48`, `49–64`) |
| 7 (`G#4`) | `[PITCH]` | **Copy Track** (`[GLO]` + `[PITCH]` = Copy Pattern) |
| 8 (`A#4`) | `[GLOBAL]` | **Paste Track** (`[GLO]` + `[GLOBAL]` = Paste Pattern) |
| 9 (`C#5`) | `[MONO]` | **Clear** (`[MONO]`+Step = P-Locks • `[GLO]`+`[MONO]` = Track • `[MONO]`+`[HOME]` = Pattern) |
| 10 (`D#5`) | `[POLY]` | Tap = **Quick Tap-Audition** / Pattern Reload Cue |
| 11 (`F#5`) | `[F#5 (BLK 11)]` | **Bar-End Reload Kit** (`[GLO]` + `[F#5 (BLK 11)]` = Instant Reload) |

> **Combo Rule:** `[GLO]` + `[HOME]` means **hold `[GLO]`**, tap `[HOME]`, then release `[GLO]`.
> **Backlit Menu LEDs:** All **14 panel menu buttons stay brightly backlit ON** so every silkscreen label is easy to read in dim light; whichever button/page/mode is **currently selected turns OFF** to stand out unmistakably.

---

## 2. MAIN FEATURES, FRONT PANEL & CONNECTORS

- **16 Tracks & 23 Live Sound Engines:** `TRX` (8), `EFM` (4), `PI` (2), `GND` (3), `E12` (14 built-in ROM hits), `UW` (`RAM-REC` / `RAM-PLAY` live resampling), plus **MDX X.11** `NFX-UC` (4-voice chord synth), `EFM-XT` (extended melodic FM), and `BCTR` (XOR bit-crushed glitch perc).
- **10-Voice Polyphonic Pool:** Exact 12-TET concert pitch (`A4 = 440 Hz`) across all 27 keys (`±2` octaves).
- **64-Step Sequencer:** 4,096 P-Lock pool, Polyphonic Multi-Key Swipe entry, Multi-Step P-Locking, Track & Step Retrigs (`RTRG`/`RTIM`), Conditional Trigs (`FILL`, probability, `1:2`..`4:4`), Micro-Timing, Track Rotation, Polymetric Lengths (`1–64`), Scale Multipliers (`1× / 2× / 1/2× / 3/4×`), Accents, Slides, Swing, Live Pattern Chaining, and 64-Row Song Mode.
- **Storage:** 4 CRC32 brownout-protected Flash Banks (`A–D`) × 16 Kits × 16 Patterns = **64 Kits & 64 Patterns**.
- **Connectors:** 3.5 mm Headphone/Line Out, built-in speaker, TRS MIDI, BLE MIDI, and USB-C (always use a **USB-A → USB-C data cable** for USB-MIDI & OTA flashing).

---

## 3. THE 240×240 AMBER-ORANGE LCD USER INTERFACE

MD-16 v3 renders an authentic **Elektron Machinedrum amber-orange backlit LCD** with bold pure-black typography, smooth 49-point circular arc gauges, tall stylized dial readouts, and a live 25 fps master oscilloscope:

- **Top Header:** Transport (`>` Play / `#` Stop), BPM (`144.5`), Bank & Pattern (`A01`), Active Kit (`K01 FLIM*` — `*` indicates unsaved edits), and Mode Badge (`PADS`, `STEP`, `POLY`, `PAT`, `MUTE`, `ALL!`, `LREC`, `FN`).
- **Track & Page Tabs:** Active Track + Engine (`01 KICK TRX-BD`) and 4 rounded Page Tabs (`SYN`, `FX`, `RTE`, `MST`).
- **8 Circular Arc Dials (`TOP A–D` + `BOT E–H`):** All 8 parameters on the current page are visible simultaneously. A bold `2 px` black frame wraps the active half-row currently mapped to `[KNOB 1]`–`[KNOB 4]`.
- **Half-Knob Bridge Bar:** Shows `^ KNOB1-4 -> TOP [A-D]` or `~ KNOB1-4 -> BOT [E-H]` (turns vivid Red during `[GLO]` Control-All or Step P-Locking, displaying `S05 PLK RTG:3 CND:0 MT:0`).
- **16-Step Sequencer Bar:** 4×4 beat-grouped step boxes (Black = Active Trig, Bright Yellow-Gold = Playhead, Top Black bar = Accent, Bottom Red dot = P-Lock, Bottom Black dot = Slide).
- **Footer:** 16-track VU meters + **Live Master Oscilloscope** + Active Flash Bank (`BNK:A`) + Quick Hints (swaps to inverted **Live `FN` Cheat-Sheet** whenever `[GLO]` is held!).

---

## 4. QUICK START

1. **Power On & Play:** Turn `[MASTER]` up and press `[PLAY]` to hear **Aphex Twin — "Flim"** pre-programmed on `A01` (`K01 FLIM`, `144.5 BPM`). Press `[GLO]` + `[SEQ]` then `[PLAY]` for the full 2-part Song Mode loop!
2. **Play Drums Live (`PADS`):** Tap `[01]`–`[16]` to play all 16 tracks live.
3. **Swipe-Paint a Beat (`STEP`):** Tap `[REC]` once (`PADS` → `STEP`). **Swipe your finger across `[01]`–`[16]`** to fill or clear every step polyphonically!
4. **Add P-Locks & Retrigs:** Hold one or more `[01]`–`[16]` steps and turn `[KNOB 1]`–`[KNOB 4]` to lock unique sounds to those steps. Re-tap `[SEL]` to access **`E:RTRG`** & **`F:RTIM`** for instant snare rolls!
5. **Switch Complete Kits Live:** Tap `[GLO]` + `[ENV]` (or hold `[HOME]` + turn `[ALGORITHM]`) to audition all 8 Factory Kits (`K01 FLIM` through `K08 AMBIENT`) while the beat keeps grooving!
6. **Play 10-Voice Chords (`POLY`):** Tap `[REC]` again (or `[GLO]` + `[ARP]`). All 27 keys play chords; `[OCT -]`/`[OCT +]` shift octaves.
7. **Tweak All & Drop Back In:** Hold `[GLO]` + twist `[KNOB 1]`–`[KNOB 4]` (**Control-All**), then press `[GLO]` + `[HOME]` (instant) or `[F#5 (BLK 11)]` (bar-end quantized) to snap right back!

---

## 5. THE SOUND SYNTHESIS OF MD-16

Press `[EDIT]` or turn the **`[ALGORITHM]`** knob forward/backward to browse all **23 Live Sound Engines** with instant audition:

- **`TRX` (8 Analog-Modeled 808/909):** `TRX-BD`, `TRX-SD`, `TRX-CH`, `TRX-OH`, `TRX-CP`, `TRX-TM`, `TRX-CB`, `TRX-RS`
- **`EFM` (5 FM Percussion & Melodic):** `EFM-BD`, `EFM-SD`, `EFM-HH`, `EFM-PR`, plus X.11 **`EFM-XT`** (pitch envelope + harmonic ratio + feedback)
- **`PI` (2 Physical Modeling):** `PI-MOD` (dual high-Q modal resonator), `PI-KS` (4-string Karplus-Strong plucked string)
- **`GND` (3 Utility / Wavetable):** `GND-SN` (**8-Wave Morphing Poly Synth**: Sine → Tri → Saw → Square → FM Bell → Choir → Glass → Organ), `GND-NS` (bandpass + S&H bit-noise), `GND-IM` (analog impulse/ring)
- **`X.11` Signature Engines:** **`NFX-UC`** (4-note supersaw chord synth with 12 chord voicings: Unison, 5th, Oct, Maj, Min, Maj7, Min7, Dom7, Sus4, Dim, Aug, Min9!), **`BCTR`** (XOR bit-crushed ring-mod glitch percussion)
- **`E12` & `UW` Sampling:** `E12-RM` (14 built-in 12-bit drum hits, `SMPL >= 64` reverses!), **`RAM-RC`** (live internal master-bus sampler), **`RAM-PL`** (pitch/slice/reverse playback of your live capture!)

---

## 6. MD-16 KITS (64 KITS ACROSS 4 FLASH BANKS)

Each Flash Bank (`A–D`) stores **16 independent Kits (`K01–K16`)**.

| Action | Button / Knob Combo |
| :--- | :--- |
| **Next Kit Live (`K01→K16`)** | `[GLO]` + `[ENV]` |
| **Scroll Kits Forward / Backward Live** | Hold `[HOME]` + Turn `[ALGORITHM]` |
| **Save RAM Kit Snapshot (Reload Anchor)** | `[SAVE]` (clears `*` dirty flag) |
| **Save Active Bank (`A–D`, all 16 Kits) to Flash** | `[GLO]` + `[SAVE]` |
| **Switch Flash Bank (`A–D`)** | `[GLO]` + `[OCT -]` / `[OCT +]` (or `[GLO]` + `[01]`–`[04]` in `PAT`) |
| **Immediate Atomic Reload Kit (Undo Tweaks)** | `[GLO]` + `[HOME]` or `[GLO]` + `[F#5 (BLK 11)]` |
| **Bar-End Quantized Reload Kit** | `[F#5 (BLK 11)]` |
| **Copy / Paste Active Track** | `[PITCH]` (Copy) • `[GLOBAL]` (Paste) |
| **Mute Mode (16-Track Matrix)** | `[OP1]` → tap `[01]`–`[16]` |
| **Solo Track (X.06 Solo Mode)** | In `MUTE` mode: `[GLO]` + `[01]`–`[16]` (tap again to un-solo!) |
| **Control-All Exclude Lock (`EX`)** | Hold `[OP2]` + tap `[01]`–`[16]` |
| **Set Track Choke Group (`0–3`)** | `[LFO]` (`RTE` page) → BOT Row → `H:CHOK` (`[KNOB 4]`) |

---

## 7. THE TRACK EFFECTS (`FX` / `[ENV]` PAGE)

Press `[ENV]` for **TOP Row (`A–D`)**; re-tap `[ENV]` for **BOT Row (`E–H`)**:

| Dial | Parameter | Range & Function |
| :---: | :--- | :--- |
| **`A:DIST`** | Overdrive / Saturation | Clean at `0` → brutal `48×` industrial overdrive at `127` |
| **`B:DECM`** | Sample-Rate & Bit Crush | Clean at `0` → `64×` lo-fi decimation & 3-bit crunch at `127` |
| **`C:FLTF`** | Bipolar SVF Filter Cutoff | `0–61` = Lowpass (`40 Hz–17 kHz`) • `62–66` = Bypass • `67–127` = Highpass |
| **`D:SEND`** | Master FX Send Level | Sends post-FX track audio to `ECHO` / `RBOX` (balanced by `G:SPLT`) |
| **`E:FLTW`** | Filter Resonance (`Q`) | Smooth `0.7` up to screaming acid `Q = 24` |
| **`F:EQ-F`** | 1-Band Peaking EQ Freq | Sweeps `80 Hz–10 kHz` |
| **`G:EQ-G`** | 1-Band Peaking EQ Gain | Center `64` = Flat bypass; left = cut, right = punchy peaking boost |
| **`H:AM-D`** | AM Ring-Mod Depth & Freq | Turn `[KNOB 4]` = Ring-Mod Depth • **`[GLO]` + `[KNOB 4]`** = **AM Frequency (`20 Hz–4 kHz`)**! |

---

## 8. THE STEREO MASTER EFFECT SYSTEM (`MST` / `[FX]` PAGE)

Press `[FX]` for **TOP Row (`A–D`)**; re-tap `[FX]` for **BOT Row (`E–H`)**; hold **`[GLO]` + `[KNOB 1]`–`[KNOB 4]`** on `MST` for the **4 Secondary Master Controls**!

| Row | `[KNOB 1]` | `[KNOB 2]` | `[KNOB 3]` | `[KNOB 4]` |
| :--- | :--- | :--- | :--- | :--- |
| **TOP (`A–D`)** | `A:ETIM` (Echo Delay Time) | `B:E-FB` (Echo Feedback `0–1.35`) | `C:RDEC` (Reverb Decay `0–0.975`) | `D:RLEV` (Reverb Return Level) |
| **BOT (`E–H`)** | `E:EFLT` (Echo Tape LPF) | `F:ELVL` (Echo Return Level) | `G:DTHR` (Dynamix Threshold) | `H:DCMP` (Dynamix Ratio `1:1–16:1`) |
| **`[GLO]` + Knob** | **Master EQ Low Shelf (X.11)** | **Master EQ High Shelf** | **RBOX Gate Threshold** | **Dynamix Makeup Gain (`1×–3×`)** |

---

## 9. LOW FREQUENCY OSCILLATORS (`RTE` / `[LFO]` PAGE)

Every track has an independent **block-rate (689 Hz) LFO** that can modulate its own track **or cross-modulate any other track (`T01–T16`)**:

- **TOP Row (`A–D`):** `A:VOL` (Track Level), `B:PAN` (Stereo Pan), **`C:LSPD`** (LFO Speed `0–127`), **`D:LDPT`** (Bipolar Depth: `64`=Off, `65–127`=`+`, `0–63`=`-`)
- **BOT Row (`E–H`):**
  - **`E:LDST`** (`[KNOB 1]`): Target Parameter (`PTC`, `DEC`, `MOD`, `TON`, `DST`, `DCM`, `FLT`, `SND`, `VOL`, `PAN`, `FLW`, `AMD`). **Hold `[GLO]` + `[KNOB 1]`** to route LFO **Cross-Track (`T01–T16`)**!
  - **`F:LWAV`** (`[KNOB 2]`): 6 Waveforms (`TRI`, `SAW`, `SQR`, `EXP`, `RMP`, `S&H`)
  - **`G:SPLT`** (`[KNOB 3]`): Send Balance (`0`=100% Echo ↔ `15`=100% Reverb)
  - **`H:CHOK`** (`[KNOB 4]`): Choke Group (`0`=Off, `1–3`=Exclusive Choke Group)
- **Trigger Mode (`[GLO]` + `[LFO]`):** Cycles **`FREE`** (free-running) → **`TRIG`** (resets phase on every step) → **`HOLD`** (latches sample-and-hold value on every step).

---

## 10. THE PATTERN SEQUENCER

| Feature | Exact Hardware Control |
| :--- | :--- |
| **Play / Stop** | `[PLAY]` |
| **Cycle Play Mode (`PADS → STEP → POLY`)** | `[REC]` (or `[GLO]` + `[ARP]` direct to `POLY`) |
| **Live Record Overdub (`LREC`)** | `[GLO]` + `[REC]` → tap pads while playing! |
| **Polyphonic Swipe Step Entry** | In `STEP` mode, swipe across `[01]`–`[16]` |
| **Multi-Step Parameter Locks** | Hold 1 or more `[01]`–`[16]` + turn `[KNOB 1]`–`[KNOB 4]` |
| **Track & Step Retrigs (`RTRG` / `RTIM`)** | Re-tap `[SEL]` (`SYN` BOT Row): `[KNOB 1]`=`E:RTRG` (`OFF`, `x2`..`x16`), `[KNOB 2]`=`F:RTIM` (`1T`..`16T`). Hold step(s) + turn for per-step rolls! |
| **Step Retrig / Cond / Micro-Timing Shortcut** | Hold Step + `[SELECT]` (`RTRG`), `[PRESETS]` (`COND` 0–11), `[OCT -]`/`[OCT +]` (Micro-Timing `-24..+24`) |
| **X.11 `FILL` Condition Trigger** | Hold `[GLO]` + `[PLAY]` while playing! |
| **Accent / Slide / Swing Step Grids** | `[GLO]` + `[FX]` cycles `TRIGS → ACCENT → SLIDE → SWING` |
| **Swing Amount (`50%–80%`)** | In `SWING` grid: `[GLO]` + `[PRESETS]` (or `[KNOB 3]` in Global) |
| **Pattern Length (`16 / 32 / 48 / 64`)** | `[GLO]` + `[SEL]` |
| **Polymetric Track Length & Scale (`1×..3/4×`)** | `[GLO]` + `[EDIT]` (Global) → `[KNOB 1]`=Track Length (`1–64`), `[KNOB 2]`=Scale (`1×/2×/1/2×/3/4×`) |
| **Rotate Active Track Steps (`← / →`)** | Hold `[REC]` + `[OCT -]` or `[OCT +]` (moves trigs + accents + slides + P-Locks!) |
| **Step Pages 1–4 (`1–16` .. `49–64`)** | `[OP3]`–`[OP6]` (or `[OCT -]`/`[OCT +]` in `STEP` mode) |
| **Copy / Paste Active Pattern** | `[GLO]` + `[PITCH]` (Copy) • `[GLO]` + `[GLOBAL]` (Paste) |
| **Clear Step P-Locks / Track / Whole Pattern** | Hold `[MONO]` + White Key (P-Locks) • `[GLO]` + `[MONO]` (Track) • Hold `[MONO]` + `[HOME]` (Entire Pattern) |
| **Pattern Select & Live Pattern Chaining** | `[SEQ]` (`PAT` mode) → tap `[01]`–`[16]` to jump (stopped) or chain (playing) |

---

## 11. SONG MODE (`[GLO]` + `[SEQ]`)

1. Press **`[GLO]` + `[SEQ]`** to enter Song Mode (pre-loaded with Flim `A01 × 2 → A02 × 2 → LOOP`).
2. **Add a Row:** Tap `[01]`–`[16]` to append Pattern `01–16` (captures current length & mute mask).
3. **Select Row:** Turn `[SELECT]` (or `[GLO]` + `[OCT -]`/`[OCT +]`).
4. **Edit Selected Row:** Turn **`[KNOB 1]`** for **Repeats (`1–64`)**, **`[KNOB 2]`** for **Length (`1–64`)**.
5. **Clear Song:** Tap **`[MONO]`** while in Song Mode.
6. **Exit Song Mode:** Press **`[HOME]`**.

---

## 12. GLOBAL SETTINGS (`[GLO]` + `[EDIT]`)

Displays active Flash Bank (`A–D`), Tempo (`BPM`), Active Track Polymetric Length, Scale Multiplier, Swing %, and P-Lock Pool usage (`xxxx / 4096`):
- **`[KNOB 1]`:** Active Track Polymetric Length (`1–64` steps)
- **`[KNOB 2]`:** Pattern Scale Multiplier (`1X`, `2X`, `1/2X`, `3/4X`)
- **`[KNOB 3]`:** Pattern Swing Amount (`50%–80%`)
- **`[KNOB 4]`:** Pattern Accent Level (`0–127`)
- **`[PRESETS]`:** Tempo (`1.0 BPM` or `[GLO]` + `[PRESETS]` = `0.1 BPM`)

---

## 13. APPENDIX A: COMPLETE 23-MACHINE & 8-KIT REFERENCE

### 8 Pre-Loaded Factory Kits (`K01–K08`) + 8 User Kits (`K09–K16`)
- **`K01 FLIM`** — Aphex Twin IDM (tight drums, `GND-SN` Rhodes/Bell lead, dreamy harmony, pure sine sub, lush `RBOX` + `ECHO`)
- **`K02 MD-909`** — Detroit / Berlin Techno (driven 909 BD, snappy SD, `NFX-UC` stab, punchy `DYNAMIX`)
- **`K03 MD-808`** — Deep Electro / Miami Bass (booming long 808 BD, cowbell, bright electro lead)
- **`K04 DUB-X11`** — Dub Techno (`NFX-UC` Min7 & Min9 chords, dusty `E12`, dub `ECHO` feedback `88`)
- **`K05 IND-FM`** — Industrial Warehouse FM (`EFM-BD`, `EFM-SD`, `EFM-HH`, `EFM-XT` metallic clang)
- **`K06 GLITCH`** — Circuit-Bent (`BCTR` XOR bit-crushed percussion, `GND-NS` S&H noise, gated `RBOX`)
- **`K07 ACID`** — Acid / Rave (screaming `FLTW` saw/square basslines + `NFX-UC` rave stab)
- **`K08 AMBIENT`** — Ambient / Pluck (`PI-KS` strings, `PI-MODAL` bells, 6 s pads, cavernous `RBOX`)
- **`K09 USER` – `K16 USER`** — 8 clean User Kits ready to build & save!

### Wide-Range Machine Ceilings (`SYN` Row 1 `A–D`)
- **`TRX-BD`:** `PTCH` `28–320 Hz` • `DEC` `45 ms–3.2 s` • `SWP` `0–12×` • `CLCK` drive `1–5.5×`
- **`TRX-SD`:** `PTCH` `90–780 Hz` • `DEC` `40 ms–2.4 s` • `SNAP` snare wire • `TONE` `0.6–13.5 kHz`
- **`TRX-CH / OH`:** `PTCH` `140–2.4 kHz` • `DEC` `15 ms–3.8 s` • `METL` 6-osc mix • `HPF` `1.2–15 kHz`
- **`TRX-CP`:** `TONE` `350–8.5 kHz` • `DEC` `60 ms–3.0 s` • `SPAC` `3–45 ms` • `BRST` `3–8` bursts
- **`TRX-TM / CB / RS`:** Wide-range pitch (`38–2.4 kHz`), long decays (`0.9–3.0 s`), harmonic drive
- **`EFM-BD / SD / HH / PR / XT`:** FM index `0–42`, feedback `0–2.2`, decays up to `4.5 s`
- **`PI-MOD / PI-KS`:** 12-TET MIDI, material ratio `1–5.5`, decays up to `5.5 s`
- **`GND-SN`:** 12-TET MIDI, decay `40 ms–6.0 s`, 8-Wave Morph, LPF `80–15 kHz`
- **`NFX-UC` (X.11):** 12-TET root, decay `40 ms–5.5 s`, 12 chord voicings (`C:CHRD`), detune + LPF (`D:DETN`)
- **`BCTR` (X.11):** `40–3.2 kHz`, decay `15 ms–2.8 s`, ring-mod (`C:RING`), S&H + XOR bit-fold (`D:CRSH`)
- **`E12-RM` / `RAM-RC` / `RAM-PL`:** 14 built-in drum ROM hits + live `22.05 kHz` μ-law master-bus resampling, `0.2×–7×` pitch, start slice & reverse!

---

## 14. APPENDIX B: MIDI, USB-MIDI & FIRMWARE MAINTENANCE

- **USB-MIDI Device Name:** `FM1 Community MIDI 1` (`3654:7756`)
- **Incoming MIDI Clock:** Syncs cleanly to external 24-PPQN MIDI Clock (`0xF8`) + Start/Stop (`0xFA`/`0xFC`).
- **Incoming MIDI Notes:**
  - In **`PADS` / `STEP`** mode: MIDI Notes `36–51` (`C2–D#3`) trigger Tracks `01–16` live.
  - In **`POLY`** mode: Any MIDI Note (`0–127`) plays the active track polyphonically (6 voices) with incoming velocity!
- **USB Cable Requirement:** Always use a **USB-A → USB-C data cable** plugged into a direct USB port.
- **OTA Reflash Command:** `python3 -u md16/tools/fm1-re/tools/fm1_ota.py flash md16/build/MD16_FM1_v3.fwsc`

---

## 15. USER WAVE (SPS-1 UW+ MKII) SAMPLING & STORAGE ARCHITECTURE

MD-16 v3 models the **Elektron Machinedrum SPS-1 UW+ MKII** User Wave (`UW+`) sampling workflow within the M-VAVE FM-1's hardware:

### RAM Machines (`RAM-RC` & `RAM-PL` — Live Internal Resampling)
1. **Assign `RAM-RC` (`RAM Record`):** Select any track (e.g., Track 15) and dial **`RAM-RC`** with the `[ALGORITHM]` knob.
   - `A:LEN` sets capture length (`2,048` to `12,288` samples @ `22.05 kHz` 8-bit μ-law with 2-pole `9 kHz` anti-aliasing LPF ≈ up to `0.56 s`).
   - Trigger the `RAM-RC` track (live pad tap or sequencer step) while your groove is playing to capture the live master bus (including `ECHO`, `RBOX`, and `DYNAMIX`!).
2. **Assign `RAM-PL` (`RAM Play` — Authentic UW+ Slicer):** Select another track (e.g., Track 16) and dial **`RAM-PL`** with `[ALGORITHM]`.
   - **`A:PTCH`:** Playback speed/pitch (`0.2×` slow-mo to `7.0×` chipmunk).
   - **`B:DEC`:** Amplitude decay (`35 ms–4.0 s`).
   - **`C:STRT`:** Slice start offset (`0–127` across the captured buffer).
   - **`D:END`:** Slice end offset (`0–127`). **Authentic SPS-1 UW+ MKII Auto-Reverse:** whenever **`STRT > END`**, playback automatically runs **backwards** from `STRT` down to `END`!
   - **Pro UW+ Trick:** Place `RAM-PL` triggers across 16 steps and **P-Lock `C:STRT` & `D:END`** per step (plus `E:RTRG` / `F:RTIM` rolls on `SYN` BOT Row and `B:DECM` bit-rate reduction on `FX` Row 1) to chop, stutter, and reverse your own live beat on the fly!

### ROM Machine (`E12-RM`) & `+Drive` Bank Architecture
- **`E12-RM`:** 14 built-in 12-bit-style ROM percussion hits (`BD, SD, HT, LT, CP, RS, CB, CH, OH, RC, CC, SH, TR, CL`). Set `A:SMPL >= 64` for instant **Reverse** playback, `B:PTCH` for `0.2×–7.0×` tuning, `C:STRT` for transient slicing, and `D:DEC` for decay.
- **4-Bank `+Drive` Snapshot Architecture (`A–D`):** Press `[GLO]` + `[OCT -]` / `[OCT +]` (or `[GLO]` + `[01]`–`[04]` in `PAT` mode) to switch across **4 complete Flash Banks** (`64 Kits`, `64 Patterns`, `Songs`, and `16,384` total P-Lock slots across banks), each protected by IEEE CRC32 dual-slot brownout recovery.
- **Hardware Note vs. SPS-1 UW+ MKII:** Because the M-VAVE FM-1 has no physical audio-input jack (output-only `CS4344` DAC), live sampling (`RAM-RC`) captures the internal stereo master bus rather than external line-in audio.

