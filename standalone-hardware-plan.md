# SousaVFX standalone unit: hardware development plan

Written 2026-11-10 against the firmware in `SousaVFX/` at commit `640e50f`.

Prices marked **(?)** are ones I could not confirm on a US storefront today. Everything else was checked against a manufacturer or distributor page, but re-check before ordering.

## Summary

- **MCU:** ESP32-S3 (DevKitC-1-N8R8). Single-precision FPU matches the firmware's all-`float` math, native I2S and PDM mic input, two cores (audio on one, render on the other), about $15.
- **Mic:** ICS-43434 I2S MEMS breakout to start, mounted behind the bell flare on a foam suspension. It clips at 120 dB SPL, so stage 1 measures the real level before the mic choice is final. The upgrade is a 130–133 dB PDM mic on the same pins.
- **Power:** USB-C PD power bank (20,000 mAh, 30 W or more) → PD trigger at 15 V → 5 V buck. Firmware power cap drops from 40 W to 25 W.
- **Cost:** about $103 with a 20,000 mAh bank, about $93 with a 10,000 mAh one. Which bank you need depends on one measurement (stage 0), so the under-$100 target is not yet certain.
- **The largest piece of work is not hardware.** The Teensy only renders `VFXParams`. All the show logic (presets, envelopes, modulation, auto-switching) lives in `SousaVFX.rnbopat`, driven by six audio signals and eight MIDI controllers from SousaFX. A standalone unit has to replace all of that from one microphone. See section 6.

## What the firmware does today

These facts drive the hardware choices.

| Fact | Where | Consequence |
|---|---|---|
| 208 pixels in the buffer: 8 strands × 26, with 7 null slots | `coordinate_maps.h:9`, `led_output.h:9` | Plan for 8 × 26, not 8 × 25. |
| The wiring → Fibonacci table is `swapindex[]`. There is no `indexFromCenter[]` in the code; "index from center" is the name of mask type 1 in the RNBO patch. | `coordinate_maps.h:18` | The table ports unchanged as long as strand order is kept. |
| A frame renders only when a serial frame has arrived | `SousaVFX.ino:38` | Frame rate is set by the sender. Standalone needs its own frame timer. |
| All math is single-precision `float` (`f` literals, `sqrtf`, `floorf`) | all headers | A single-precision FPU is enough. No `double` anywhere. |
| The per-LED loop is already one float multiply plus integer LUT math | `pinwheel_mask.h:61-127` | Render cost is small on any FPU part. LED output time dominates. |
| Power cap is 40 W, applied by scaling the buffer before output | `led_output.h:6,29` | FastLED's model puts full white at 208 × 215 mW = 44.7 W, so today's cap almost never engages. |
| `BRIGHTNESS` is 0 and passed to `FastLED.setBrightness()` | `led_output.h:5`, `SousaVFX.ino:30` | Harmless today because output goes through `octo.show()`. It will black out the LEDs once `FastLED.show()` is used. |
| Output is OctoWS2811 DMA, 8 lines in parallel | `led_output.h:14,33-38` | Teensy-only. Must be replaced. |

LED timing sets the frame-rate ceiling. One WS2812B pixel takes 30 µs.

| Layout | Time per frame | Ceiling |
|---|---|---|
| 8 lines × 26, parallel | 0.78 ms + 0.3 ms reset = 1.1 ms | about 900 FPS |
| 4 lines × 52, parallel | 1.9 ms | about 530 FPS |
| 8 lines × 26, sent one after another | 8.6 ms | about 116 FPS, misses the target |
| 1 line × 208 | 6.5 ms | about 150 FPS |

So 120 FPS needs real parallel output or at most four chained lines. Eight strict-parallel lines are not required.

## 1. Microcontroller options

| | ESP32-S3 | RP2350 (Pico 2) | Teensy 4.0 |
|---|---|---|---|
| Board | ESP32-S3-DevKitC-1-N8R8 | Raspberry Pi Pico 2 (SC1631) | PJRC Teensy 4.0 |
| Price | about $15 **(?)** (€12.86 on Digi-Key EU) | $5 | $23.80, plus about $10 for a second OctoWS2811 adapter **(?)** |
| CPU | 2 × LX7, 240 MHz | 2 × Cortex-M33, 150 MHz | Cortex-M7, 600 MHz |
| FPU | single precision | single precision | single and double |
| 8 strands in parallel | FastLED I2S driver (`FASTLED_USES_ESP32S3_I2S`), up to 16 lines. RMT has only 4 TX channels. | PIO. FastLED's RP2 driver may send strips one after another (116 FPS). Adafruit NeoPXL8 does true 8-way parallel. | OctoWS2811 works as is. |
| I2S mic input | native I2S and PDM receive | via PIO in the arduino-pico core | native, with the Teensy Audio library (FFT, peak, RMS blocks ready-made) |
| DSP headroom at 120 FPS | large. ESP-DSP has FFT and biquads tuned for the S3. | enough. CMSIS-DSP runs on the M33. | far more than needed |
| Wireless | Wi-Fi, BLE, ESP-NOW | none (Pico 2 W: $7) | none |
| Toolchain | Arduino-ESP32 3.x or PlatformIO. FastLED supported. | arduino-pico (Philhower). FastLED supported. | Teensyduino, the current toolchain |
| Port effort | medium | medium, plus a second LED library | smallest: add audio, keep everything else |
| Main risk | LED driver choice needs a bench check; Wi-Fi activity can disturb LED timing | least-proven path for parallel output plus I2S together | cost; no wireless |

**Recommendation: ESP32-S3.**

- The FPU type matches the code exactly, so the float math ports without rewriting.
- Two cores let the audio task run without ever delaying a frame.
- Native PDM receive keeps the high-AOP mic upgrade to a pin-compatible swap.
- Wireless gives a way to tweak presets and thresholds at a gig without opening the box. Keep the radio off during the show.
- Buy the N8R8 variant. FastLED's I2S example includes the PSRAM header, and I could not confirm whether PSRAM is required, so having it removes the question.

**Fallback: Teensy 4.0.** If the ESP32-S3 LED driver gives trouble at stage 1, a Teensy 4.0 on the existing OctoWS2811 adapter runs today's firmware nearly untouched and adds about $20. It is also the only option with a double-precision FPU, which matters if the RNBO patch is exported to C++ (section 6).

A related board worth knowing: the Adafruit Feather RP2040 SCORPIO (about $15) has 8 level-shifted NeoPixel outputs built in. It has no FPU, so I did not shortlist it, but the current code was tuned for software float and would probably still pass 120 FPS on it.

## 2. Power budget

### LED current

Estimates use FastLED's power model (red 16 mA, green 11 mA, blue 15 mA, idle 1 mA per pixel at 5 V), which is the same model `showLeds()` uses. Real WS2812B current differs by batch, so these are estimates until stage 0.

| Scene | Assumptions | 5 V current | Power |
|---|---|---|---|
| Dark | idle current only | 0.2 A | 1 W |
| Typical | rainbow palette, `volume` 230 (rainbow HSV squares value, so about 0.81), `brightness` 175, three-division mask covering about 40% | 0.9 A | 4.5 W |
| Full disk | same, no mask | 1.8 A | 9 W |
| Full disk, yellow-heavy | yellow lights two channels | 2.4 A | 12 W |
| Full white at 255, FastLED model | | 8.9 A | 45 W |
| Full white at 255, datasheet 60 mA | | 12.5 A | 62 W |

The ESP32-S3 with the radio off adds about 0.1 A.

### Brightness limiting

Set `MAX_POWER_MW` to 25000 (5 A). That is double the heaviest realistic scene, so it should never dim normal content, and it lets every part downstream be sized for 5 A instead of 12.5 A. Keep the existing `calculate_max_brightness_for_power_mW` call. After stage 0, if the measured current is more than about 15% off the model, scale `MAX_POWER_MW` by the measured-to-model ratio so the cap still means a real 5 A.

### Battery

**Choice: a USB-C PD power bank, 20,000 mAh (about 74 Wh), 30 W output or more.**

- Li-ion or Li-polymer cells with BMS, protection, charger and fuel gauge already built in and safety-certified. No pack building, and it charges from any USB-C charger.
- 30 W or more is needed so that it offers a 15 V profile.

Runtime, assuming about 87% in the bank's converter and 92% in the buck (about 59 Wh at the 5 V rail):

| Average 5 V load | 20,000 mAh | 10,000 mAh |
|---|---|---|
| 5 W (typical scene) | 11 h | 5.5 h |
| 9.5 W (full disk) | 6.2 h | 3.1 h |
| 12.5 W | 4.7 h | 2.4 h |
| 25 W (at the cap, not realistic) | 2.4 h | 1.2 h |

A 10,000 mAh bank meets 2.5 hours only if the measured average stays under about 11 W. The 20,000 mAh bank meets it in every case, at about $10 more and about 200 g more.

Things to check on the bank you buy:

- It offers 15 V over PD (printed on the label as 15 V ⎓ 2 A or more).
- It does not auto-shut-off at the dark-scene load (about 1.5 W).
- Nothing else is plugged into it during a show. Many banks renegotiate and briefly drop output when a second port is used, which reboots the unit.

**Free alternative:** the SmallRig V-mount you already own can feed the same buck from its D-tap (14.8 V nominal). Nothing else changes.

### 5 V regulation

PD trigger board set to 15 V, then a 5 V buck rated 6 A or more with an input range that covers 9–20 V. A potted "12/24 V to 5 V 10 A" converter is the best fit mechanically because it is sealed and vibration-proof.

**Cost-down option:** take 5 V straight from the bank (3 A, 15 W) and set `MAX_POWER_MW` to 12000. That removes the trigger, buck and fuse (about $23). Heavy full-disk scenes would be dimmed by the limiter. Decide after stage 0.

### Fusing

- 3 A blade fuse between the PD trigger and the buck. At 15 V that is 45 W, above the 25 W cap and below the bank's limit.
- 7.5 A blade fuse on the 5 V bus, with all 5 V bus wiring 18 AWG and strand feeds 22 AWG or heavier.
- 1000 µF across the 5 V bus at the distribution point.

## 3. Signal integrity

- **Level shifting:** one 74AHCT245 (SN74AHCT245N), powered from 5 V, DIR tied high, OE tied low, 0.1 µF at its supply pin. It reads 3.3 V as a valid high and all eight channels are used. Do not use BSS138-style bidirectional shifters; they are too slow for 800 kHz.
- **Series resistors:** 100 Ω on each output, placed at the shifter.
- **Shortcut:** the OctoWS2811 adapter is a 74HCT245, 100 Ω resistors and two RJ45 jacks. If the existing strands already plug into one, the ESP32 can drive that board's inputs with eight jumper wires and the LED wiring does not change.
- **Line length:** keep each data line under about 1 m if it is a loose wire. With a ground wire twisted alongside each data line (as CAT6 does), a few metres is fine. Every data line needs its own ground return to the shifter.
- **Power injection:** at most 26 pixels per strand, so one feed at the start of each strand is enough (1.1 A per strand at the firmware cap, 1.6 A absolute worst case). Star-wire the eight feeds from the 5 V bus. Do not daisy-chain power from strand to strand.
- **Grounds:** MCU ground, shifter ground and LED ground meet at the 5 V bus.

## 4. Bill of materials

| # | Part | Part number / source | Price |
|---|---|---|---|
| 1 | ESP32-S3 dev board, 8 MB flash, 8 MB PSRAM | Espressif ESP32-S3-DEVKITC-1-N8R8, Digi-Key | $15 **(?)** |
| 2 | I2S MEMS mic breakout, ICS-43434 | Adafruit 6049, Digi-Key or Adafruit | $5 **(?)** |
| 3 | Octal buffer, DIP-20, with socket | TI SN74AHCT245N, Digi-Key | $2 |
| 4 | Resistors, 100 Ω × 8; capacitors 0.1 µF × 3 | any, Digi-Key | $1 |
| 5 | USB-C PD trigger breakout, HUSB238 | Adafruit 5807, Digi-Key | $5.95 |
| 6 | 5 V buck, 6 A or more, 9–20 V input, potted | generic "12V/24V to 5V 10A" converter, Amazon | $12 **(?)** |
| 7 | USB-C PD power bank, 20,000 mAh, 30 W or more | Anker, INIU or similar, Amazon | $28 **(?)** |
| 8 | Inline blade fuse holders × 2, fuses 3 A and 7.5 A | Amazon or Digi-Key | $5 |
| 9 | Electrolytic capacitor, 1000 µF 10 V, low ESR | any, Digi-Key | $1 |
| 10 | Perfboard, screw terminals, pin headers | Amazon | $6 |
| 11 | Enclosure, ABS, about 100 × 50 × 25 mm | Hammond 1591B series, Digi-Key | $8 **(?)** |
| 12 | Mic isolation: closed-cell foam, silicone grommets, foam windscreen | Amazon | $4 |
| 13 | Wire (18 and 22 AWG silicone), heat shrink, straps | Amazon | $8 |
| 14 | Push button, status LED | any | $1 |
| | **Total** | | **about $103** |

Notes on the total:

- A USB-C to C cable usually comes with the bank. Add about $7 if you want a right-angle one.
- With a 10,000 mAh bank (about $18 **(?)**) the total is about $93.
- With the direct-5 V cost-down (no items 5, 6, 8) it is about $80.
- With the V-mount you already own instead of item 7 it is about $75.
- Generic ESP32-S3 N16R8 boards on Amazon run about $7–9 each in multi-packs **(?)**, with less reliable quality.

**Mic upgrade if stage 1 shows clipping** (not in the total):

| Part | AOP | Interface | Price and availability |
|---|---|---|---|
| TDK EV_T5838-FX2 flex board | 133 dB | PDM | about $30–45 **(?)**. Digi-Key lists a 54-week lead time, so check stock. |
| Infineon EVALIM69D130FLEXKITTOBO1 (five mics) | 130 dB | PDM | about $45–60 **(?)**. Stock varies by region. |
| SparkFun BOB-19389 (SPH8878LR5H-1) | 134 dB, from memory of the datasheet **(?)** | analog | $8.95. Needs its onboard preamp gain cut and an external I2S ADC, so it is the last resort. |

## 5. Wiring and mounting

```
 USB-C PD power bank (30 W+, 20,000 mAh)
        │  USB-C cable, strain-relieved at both ends
        ▼
 ┌──────────────┐ 15 V  ┌──────┐   ┌───────────────┐ 5 V ┌────────┐
 │ HUSB238 PD   ├───────┤ 3 A  ├───┤ buck 15V→5V   ├─────┤ 7.5 A  ├──┐
 │ trigger @15V │       │ fuse │   │ ≥6 A, potted  │     │ fuse   │  │
 └──────┬───────┘       └──────┘   └──────┬────────┘     └────────┘  │
        │ GND                             │ GND                      │
        └─────────────────────────────────┴───────────┐              │
                                                      │              │
   ═══════════════ GND bus ═══════════════════════════╪══            │
   ═══════════════ 5 V bus ═══════════════════════════╪══════════════┘
        │        │         │                  ║ 1000 µF across the bus
        │        │         └── 8 × strand feed (5 V + GND, 22 AWG, star)
        │        │
        │   ┌────┴──────────────┐
        │   │ 74AHCT245         │   100 Ω each
        │   │ VCC=5V  DIR=5V    │B1 ──/\/\── strand 0 data (26 px)
        │   │ OE=GND            │B2 ──/\/\── strand 1 data
        │   │                   │ …
        │   │ A1…A8             │B8 ──/\/\── strand 7 data
        │   └──▲────────────────┘
        │      │ 3.3 V logic
   ┌────┴──────┴───────────────────┐
   │ ESP32-S3-DevKitC-1            │
   │ 5V pin  ◄── 5 V bus           │
   │ GPIO 4,5,6,7,15,16,17,18 ─► A1…A8
   │ GPIO 12 ─► mic BCLK           │       ┌──────────────────┐
   │ GPIO 11 ─► mic LRCL (WS)      ├───────┤ ICS-43434 mic    │
   │ GPIO 13 ◄─ mic DOUT           │ 5-wire│ 3V, GND, SEL=GND │
   │ 3V3, GND ─► mic               │ ≤30 cm│ in foam cradle   │
   │ GPIO 9  ◄─ mode button to GND │       └──────────────────┘
   │ GPIO 48 = onboard RGB status  │
   └───────────────────────────────┘
```

Pin choices avoid the strapping pins (0, 3, 45, 46), USB (19, 20) and the PSRAM pins (35–37). Check the 5 V pin behaviour on your board revision before powering from the bus and USB at the same time.

### Enclosure and mounting

- **Electronics box:** small ABS box strapped to a bell brace or the back of the LED disk, not hard-bolted to brass. A layer of foam between box and horn keeps it from buzzing. All wires leave through grommets with a strain-relief loop inside.
- **Power bank:** about 350–450 g, so keep it off the bell. A pouch on the body of the horn or on the player's belt, with a 1 m cable, keeps the weight where it does not change the balance. Tape or strap the USB-C plug at both ends. USB-C retention is the weakest mechanical link in this design.
- **Connectors:** keep the existing strand connectors. Avoid bare Dupont jumpers in the final build; solder to the perfboard or use screw terminals.
- **Moisture:** conformal-coat the perfboard if this is played outdoors. Put a thin foam windscreen over the mic port.

### Microphone: clipping, placement, isolation

- **Why it matters:** a digital MEMS mic has no gain control. It clips inside the capsule, and nothing in firmware can recover it. The ICS-43434's digital full scale is 120 dB SPL.
- **Expected level:** I estimate 120–130 dB peaks in the bell mouth at fortissimo and 10–20 dB less behind the flare. This is an estimate from general brass figures, not a measurement of your horn. Low frequencies wrap around the bell, so the reduction behind the flare is smaller for fundamentals than for overtones.
- **Placement:** start with the mic on or next to the electronics box behind the bell flare, port facing away from the bell axis. Do not put it inside the bell.
- **Acoustic attenuation:** if it still clips, cover the port with layers of tape or a PTFE membrane, or put the mic in a small sealed pod with a pinhole. These cut level before the capsule, which is the only place it helps. The amount is unpredictable, so measure it.
- **Vibration isolation:** MEMS capsules have very little moving mass, so they pick up far less mechanical vibration than electrets, but the board still needs decoupling. Suspend the breakout in closed-cell foam or on silicone grommets, and connect it with thin silicone wire with a slack loop so the cable does not carry vibration. In firmware, high-pass at about 35 Hz and run onset detection on mid and high bands so valve clunks and handling noise do not trigger it.
- **Clip detection:** firmware counts samples above 98% of full scale and shows it on the status LED in test mode.

## 6. Firmware port plan

### Moving off OctoWS2811

| File | Change |
|---|---|
| `SousaVFX.ino:1,4` | Remove `#include <OctoWS2811.h>` and `#define USE_OCTOWS2811`. Add `#define FASTLED_USES_ESP32S3_I2S` before the FastLED include. |
| `led_output.h:8-14` | Remove `config`, `displayMemory`, `drawingMemory` and the `octo` object (`DMAMEM` is Teensy-only). Add eight `FastLED.addLeds<WS2812B, pin, GRB>(leds + n * 26, 26)` calls. |
| `led_output.h:5` and `SousaVFX.ino:30` | Set `BRIGHTNESS` to 255. At 0 the LEDs will stay dark once `FastLED.show()` is the output path. |
| `led_output.h:26-39` `showLeds()` | Keep the power-limit lines. Replace the `octo.setPixel` loop and `octo.show()` with `FastLED.show()`. |
| `led_output.h:16-24` `test()` | Rewrite with `leds[i]` and `FastLED.show()`. |
| `led_output.h:6` | `MAX_POWER_MW` 25000. |
| `SousaVFX.ino:31` | Remove `octo.begin()`. |

`coordinate_maps.h`, `easing.h`, `palette_blend.h`, `patterns.h` and `pinwheel_mask.h` should compile unchanged. `swapindex[]` stays valid because the buffer is still eight consecutive runs of 26 in the same strand order.

If the I2S driver misbehaves, the fallback is RMT with four data lines of 52 pixels (join strand pairs end to start). The buffer order still does not change.

### Main loop

`SousaVFX.ino:35-52` renders only when `newData` is set by a serial frame. Change it to:

- Render on the `frameInterval` timer alone.
- Fill `params` from a new director module (below) every frame.
- Keep `recvCOBSFrames()` in `serial_params.h` as an override: if a valid frame arrived in the last second, use it instead of the director. The Max patch can then drive the new hardware for side-by-side comparison with the Teensy, and for designing looks.

### Fixed-point or FPU

**Use the FPU and keep the code as it is.** Every float in the firmware is single precision, which is what the ESP32-S3 accelerates. Do not convert to fixed-point. The smootherstep LUT and the integer easing in `applyPinwheelMask()` can stay; they cost nothing. Use `float` for the audio DSP as well. The one rule: never let a `double` in (unsuffixed literals, `sin()` instead of `sinf()`), because doubles are software-emulated on the S3.

### Audio analysis: new `audio_analysis.h`

Runs as a task pinned to core 0. The render loop stays on core 1 and reads a small struct of results.

- **Input:** I2S, 16 kHz, 32-bit slots, 64-sample blocks. That gives a 4 ms update, faster than the frame rate.
- **Conditioning:** DC block and 35 Hz high-pass. Clip counter.
- **Bands:** three biquad band-passes (about 40–250 Hz, 250 Hz–2 kHz, 2–7 kHz), each with an envelope follower (about 5 ms attack, 150 ms release). Biquads are cheaper and lower-latency than an FFT for this.
- **Brightness measure:** ratio of mid plus high to low energy. Optionally a 512-point FFT every 8 ms for a spectral centroid.
- **Onsets:** rise in log energy of the mid and high bands against an adaptive threshold, with a 60 ms refractory period.
- **Level normalisation:** slow peak tracker (about 10 s decay) so the envelopes come out 0–1 whatever the room. Noise gate below that.
- **Playing gate:** envelope above threshold for 220 ms, matching the "has tuba been playing for at least 220 ms?" logic in the patch.

### What replaces each external input

`SousaVFX.rnbopat` takes these from SousaFX. Each needs a mic-derived stand-in or a decision to drop it.

| RNBO input | Standalone replacement | Confidence |
|---|---|---|
| `in~ 5` tuba envelope | low plus mid band envelope | good |
| `in~ 4` LPF frequency mod | brightness measure (horn timbre brightens with volume) | fair; different character |
| `in~ 6` drum envelope | high-band onset envelope. Without drums nearby this follows tuba articulation. | fair |
| `in~ 1` main phasor, `in~ 2` subdivision phasor | free-running phasor, with rate from a tap-tempo button or an onset-interval estimate | weak. There is no looper clock to lock to. |
| `in~ 3` dry/wet mix | constant | n/a |
| MIDI: tuba playing | playing gate | good |
| MIDI: tuba soloing, looper states, bumper drumming, stutter, drum-kit randomise bang | no acoustic equivalent. Replace with phrase logic: silence starts the idle behaviour ("bang every 90 seconds while idle"), a new phrase after silence picks a new preset. | needs your design input |

### Show logic: new `director.h`

Two routes. Pick one after a short spike on each.

1. **Hand-port to C++.** Rewrite the patch's preset store, the three-envelope modulation routing (radius cutoff, width, curve, brightness), the division rules (no Fibonacci counts, no 4), the 700 ms transitions and the fade-out before a preset change. Full control, no dependency, but it is a re-implementation and will drift from the patch.
2. **RNBO C++ export.** Export `SousaVFX.rnbopat` as C++, compile it into the firmware, and feed its six signal inlets and MIDI inlets from `audio_analysis.h`. Behaviour stays identical and the patch remains the single source of truth. I have not verified that the RNBO runtime builds and performs acceptably on an ESP32-S3; it defaults to double-precision math, which the S3 emulates. If this route matters to you, the Teensy 4.0 fallback becomes more attractive, since it has a double-precision FPU.

## 7. Build and test sequence

### Stage 0: measure the existing rig (no new parts)

- Put a DC meter on the 5 V feed of the current sculpture and run typical presets at brightness 175.
- **Check:** average and peak current. This settles the bank size, the 25 W cap and whether the direct-5 V cost-down is possible.

### Stage 1: breadboard

Parts: ESP32-S3, mic breakout, 74AHCT245, one strand, bench or USB power.

1. Port `led_output.h` and drive one strand, then all eight.
   - **Check:** colours and order are right; `test()` walks every pixel; no flicker with the radio off.
2. Time the frame with `micros()` and a scope or logic analyser on one data line.
   - **Check:** 120 FPS or better with all eight lines. Record render time and output time separately.
3. Feed `VFXParams` from the Max patch over USB serial.
   - **Check:** looks match the Teensy side by side, including mask types 0 and 1 and a slow palette fade.
4. Bring up I2S and log peak level in dBFS (dB SPL is dBFS + 120 for this mic).
   - **Check:** hold the mic at the planned position while playing fortissimo. Zero clipped samples is a pass. Try inside the bell once to learn the margin.
5. Run the band envelopes and onset detector and print them.
   - **Check:** the playing gate follows your playing; tapping the horn or pressing valves does not fire onsets.

### Stage 2: prototype on the horn

Parts: add PD trigger, buck, fuses, the power bank and the mic suspension. Perfboard, not yet boxed.

1. Before connecting any LEDs, confirm the trigger outputs 15 V and the buck outputs 5.0–5.2 V.
2. Run a full-white test frame briefly.
   - **Check:** 5 V bus current stays at or under 5 A and the limiter engages. Voltage at the far end of a strand stays above 4.5 V. The buck is warm, not hot, after 10 minutes at 5 A.
3. Mount on the sousaphone and play at full volume.
   - **Check:** clip counter stays at zero. No onset triggers from marching or handling. If it clips, add attenuation or move the mic, then order the high-AOP mic if needed.
4. Confirm frame rate again with audio running.
   - **Check:** 120 FPS or better, and audio-to-light delay feels immediate (target under 20 ms).

### Stage 3: final build

1. Box it, add strain relief, coat the board, fix the bank cable.
2. Shake test: shake and tap every connector while it runs.
   - **Check:** no resets, no flicker.
3. Runtime test: full charge, typical show presets at brightness 175, playing or with recorded audio.
   - **Check:** 2.5 hours or more. Log the time it actually dies.
4. One full rehearsal before a gig.

## 8. Risks and open questions

### Risks

- **Mic clipping.** The SPL figures here are estimates. If the planned position clips and attenuation is not enough, the high-AOP boards are expensive and one has a year-long listed lead time. Stage 1 step 4 should happen early for that reason.
- **Show logic without SousaFX.** A mic cannot know looper state, solo state or the tempo clock. The standalone unit will behave differently from the current show however the port is done.
- **Hearing other instruments.** In a band, the mic hears drums and neighbours as well as your horn. That may be good (it replaces the drum envelope) or bad.
- **ESP32-S3 LED driver.** The I2S parallel driver is newer than OctoWS2811, and I could not confirm its PSRAM requirement or how FastLED's RMT driver handles 8 strips on 4 channels. The four-line fallback and the Teensy 4.0 fallback cover this.
- **Budget.** About $103 with the 20,000 mAh bank. Several prices are unconfirmed.
- **Power bank behaviour.** Auto-shut-off at light load and output drops on renegotiation vary by model.
- **USB-C plug retention** under marching vibration.

### Questions for you

1. Is this a conversion of the existing sculpture or a second unit? It decides whether the OctoWS2811 adapter and connectors can be reused.
2. How do the strands connect today: CAT6 into the adapter's RJ45 jacks, or something else? How long are the runs?
3. Where exactly do the LEDs sit relative to the bell, and where could a box and a mic go? A photo would settle the mounting section.
4. Which route for the show logic: hand-port, or try the RNBO C++ export?
5. With no looper or MIDI state, what should drive preset switching: phrase and silence detection, a button, or a fixed rotation?
6. Does tempo sync matter standalone, and is a tap-tempo button acceptable?
7. Will it be played solo or in a band? Should it react to drums it overhears?
8. Outdoor or parade use, and in rain?
9. Is weight on the horn a concern, or is a belt-worn bank fine?
10. Is the "under $100" target strict, given that the V-mount you own would cover the battery for free?
11. Do you want wireless control (phone or laptop) for tweaking at a gig, or should the radio stay off entirely?
12. The README links to a Teensy 4.0 but the code comments and your note say 3.2. Which is in the current build?

## Sources

- [ESP32-S3-DevKitC-1-N8R8, Digi-Key](https://www.digikey.fi/en/products/detail/espressif-systems/ESP32-S3-DEVKITC-1-N8R8/15295894)
- [Adafruit HUSB238 USB-C PD breakout, 5807](https://www.adafruit.com/product/5807)
- [Adafruit ICS-43434 I2S mic breakout, The Pi Hut listing](https://thepihut.com/products/adafruit-i2s-mems-microphone-breakout-ics-43434)
- [TDK T5838 product page](https://invensense.tdk.com/products/digital/t5838/)
- [TDK EV_T5838-FX2, Digi-Key](https://www.digikey.co.uk/en/products/detail/tdk-invensense/EV-T5838-FX2/16903856)
- [Infineon EVALIM69D130FLEXKITTOBO1, Digi-Key](https://www.digikey.com.au/en/products/detail/infineon-technologies/EVALIM69D130FLEXKITTOBO1/8638920)
- [SparkFun SPH8878LR5H-1 breakout, BOB-19389](https://www.sparkfun.com/products/19389)
- [FastLED ESP32-S3 I2S demo](https://fastled.io/docs/db/de9/_esp32_s3_i2_s_demo_8ino_source.html)
- [FastLED 3.9.9 release note: 16-way parallel on ESP32-S3](https://redlib.hackliberty.org/r/FastLED/comments/1htm0th/fastled_399_released_16_way_parallel_for_esp32s3)
- [PJRC Teensy price, Black Friday 2024 page](https://pjrc.com/store/blackfriday2024.html)
- [Raspberry Pi Pico 2 launch price](https://www.cnx-software.com/2024/08/08/raspberry-pi-pico-2-raspberry-pi-rp2350-dual-core-risc-v-or-arm-cortex-m33-microcontroller/)
- [Pololu D36V50F5](https://www.pololu.com/product/4091) (checked and rejected on price, $39.95)

## Prompt

Fable 5.2 - Low:

I would like a hardware development plan for a cheaper, self-contained version of my
audio-reactive LED sculpture, SousaVFX. The firmware is in the attached folder —
read it before recommending hardware, since the port has to preserve what it does.
Write the plan to a md file.

CURRENT SETUP
- Teensy 3.2 + OctoWS2811 adapter driving 8 strands × 25 WS2812B (200 LEDs),
  arranged as a Fibonacci spiral (geometry in coordinate_maps.h, wiring↔Fibonacci
  mapping in swapindex.txt / indexFromCenter[]).
- Powered by a SmallRig V-mount battery.
- Audio currently comes from a Mac / Raspberry Pi over USB serial.
- The Teensy 3.2 has no FPU, so the code uses software float math.
- 260 FPS

GOAL
Build one unit that run fully standalone (no Pi or Mac) with an
onboard mic doing the audio analysis, that runs at at least 120 FPS.

CONSTRAINTS
- Target cost: under $100 per unit for electronics + battery, excluding LEDs.
- Runtime: at least 2.5 hours at typical brightness, which is about 175 out of 255.
- Use: mounted on a sousaphone in live performance
- The mic sits near a sousaphone bell, so expect very
  high SPL. Address clipping, mic choice/AOP, placement, and
  isolation from mechanical vibration.
- Parts should be available from Digi-Key / Amazon  in USA.

DELIVERABLES
1. 2–3 microcontroller options (e.g. ESP32-S3, RP2040/RP2350, others you think fit),
   compared on: parallel LED output for 8 strands at 200 LEDs, FPU/DSP headroom
   for FFT + rendering at [target] fps, I2S input, cost, toolchain. Recommend one.
2. Power budget: realistic vs worst-case LED current, brightness limiting,
   battery choice (cell type, capacity, BMS, charging), 5 V regulation, fusing.
3. Signal integrity: 3.3 V→5 V level shifting, data line lengths, injection points.
4. BOM with part numbers, approximate prices, and a total. Mark any price
   or availability you are not confident about.
5. Wiring diagram (text or ASCII is fine) and enclosure/mounting notes.
6. Firmware port plan: what changes moving off OctoWS2811, what audio analysis
   (bands, onset, envelope) replaces the external audio, and whether to move to
   fixed-point or use the new FPU. Point to specific files/functions.
7. Build and test sequence: breadboard → prototype → final, with a check at each
   stage (current draw, frame rate, mic clipping at full volume, runtime test).
8. Risks and open questions — list anything you need from me rather than guessing.



