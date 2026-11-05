<div align="center">

[![Linktree](https://img.shields.io/badge/linktree-1de9b6?logo=linktree&style=flat-square&color=029900)](https://www.sousastep.quest/links/) [![Discord](https://img.shields.io/discord/1044699978993504368?label=Discord&logo=discord&logoColor=5865F2&style=flat-square&color=5865F2)](https://discord.gg/feBwTZt84d) [![Twitch Status](https://img.shields.io/twitch/status/sousastep?label=Twitch&logo=twitch&style=flat-square)](https://www.twitch.tv/sousastep)

</div>

<a href="#studio_microphone-introduction">![rainbow](./media/rainbow.png)</a>

# :studio_microphone: Introduction

This repo contains the visual effects for the LED bell.


<a href="#helicopter-overview">![rainbow](./media/rainbow.png)</a>

# :helicopter: Overview

The LEDs receive RGB data from the [Teensy](https://www.pjrc.com/store/teensy40.html) microcontroller via the [OctoWS2811](https://www.pjrc.com/store/octo28_adaptor.html) adapter.

The Teensy runs `SousaVFX.ino` to receive parameter values via USB, which can come from either a Mac running `SousaVFX-maxteensy.maxproj`, or a Raspberry Pi running [SousaFX-rnbo.rnbopat](https://github.com/Sousastep/sousaFX-rpi-scripts). These parameters are processed to calculate the RGB values for each LED.

```cpp
struct VFXParams {
  uint8_t brightness = 80;
  uint8_t radiusCutoff = 255;
  uint8_t divisionHi = 3;
  uint8_t divisionLo = 0;
  uint8_t divisionWidth = 127;
  uint8_t divisionCurve = 127;
  uint8_t rotation = 0;
  uint8_t fadeIn = 255;
  uint8_t fadeOut = 255;
  uint8_t peakPos = 127;
  uint8_t pattern = 0;
  uint8_t gradientOffset = 0;
  uint8_t maskType = 0;
  // Palette knobs, in FastLED's rainbow HSV
  uint8_t hueBase = 0;
  uint8_t hueSpan = 255;
  uint8_t volume = 230;
  uint8_t volumeSwing = 50;
  uint8_t saturation = 240;
} params;
```

The Teensy generates a 16-entry palette from the five palette knobs: the hue sweeps `hueSpan` from `hueBase` while the value swings by `volumeSwing` around `volume`. Colors come from FastLED's [rainbow HSV](https://github.com/FastLED/FastLED/wiki/FastLED-HSV-Colors) map, which keeps yellow bright, and changes to the knobs fade smoothly.

These parameter values are provided by `SousaVFX.rnbopat`, which handles the presets, envelopes, modulation, and auto-switching logic. This logic is run by data from `SousaFX-rnbo.rnbopat`, which sends the following:

audio:
- Main Phasor
- Post-phase-locked-loop phasor
- Crossfade envelope with no transient helper
- Main Lowpass Filter Frequency Modulation
- Dry tuba + time effects envelope
- Drum + drum loop envelope

midi:
- Is tuba playing
- Is tuba soloing
- Main looper status
- Drum looper status
- Is bumper drumming enabled
- Is looper stutter enabled
- Drumkit randomization bang

The FPS maxes out around 260.

<a href="#control_knobs-hardware">![rainbow](./media/rainbow.png)</a>

# :control_knobs: Hardware

https://edu.sousastep.quest/content/tutorials/LED-sousa-bell.html#materials


<a href="#house_with_garden-repositories">![rainbow](./media/rainbow.png)</a>

# :house_with_garden: Repositories

- [SousaFX-rnbo](https://github.com/Sousastep/SousaFX-rnbo):                audio effects
- [SousaFX-rnbo-docs](https://github.com/Sousastep/SousaFX-rnbo-docs):      documentation
- [sousaFX-rpi-scripts](https://github.com/Sousastep/sousaFX-rpi-scripts):  raspberry pi scripts
- [sousaVFX-teensy](https://github.com/Sousastep/sousaVFX-teensy):          visual effects
- [SousaPlayback-rnbo](https://github.com/Sousastep/SousaPlayback-rnbo):    ableton project
- [sousa_fx_generator](https://github.com/Sousastep/sousa_fx_generator):    rnbo codebox~ generator

