#pragma once

//
// The palette is generated on the Teensy from five knobs in params rather than
// picked from a fixed list. Across the 16 palette entries the hue sweeps
// hueSpan from hueBase while lightness swings by one sine period, so a
// full-circle span loops seamlessly.
//
// Fades happen on the knobs themselves, in OKLCH: a hueBase change rotates the
// whole palette the short way round, a hueSpan change widens or narrows the
// sweep, and chroma stays up mid-fade instead of passing through RGB grey.
//
CRGBPalette16 currentPalette;

// Hues in turns (0..1 = 0..360 degrees), lightness 0..1, chroma 0..maxChroma.
struct PaletteKnobs {
  float hueBase;
  float hueSpan;
  float lightness;
  float lightSwing;
  float chroma;
};
PaletteKnobs currentKnobs;
PaletteKnobs knobVelocity;

// Roughly the time to cover 60% of a change; a change settles in about 3x this.
constexpr float paletteSmoothSeconds = 0.3f;
unsigned long previousBlendMicros = 0;
bool paletteSettled = false;

PaletteKnobs targetKnobs() {
  return {
      params.hueBase * (1.0f / 256.0f),  // 256 would be a full turn back to 0
      params.hueSpan * paramNorm,        // 255 is a full turn, so the palette loops
      params.lightness * paramNorm,
      params.lightSwing * paramNorm,
      params.chroma * paramNorm * maxChroma,
  };
}

// Entry i sits at t = i / 15 along the gradient, the same spread FastLED uses
// when loading a gradient palette into 16 entries.
void buildPalette(const PaletteKnobs &knobs) {
  for (int i = 0; i < 16; i++) {
    const float t = i * (1.0f / 15.0f);
    // sin(2 * PI * t) via FastLED's integer sin16 (65535 / 15 = 4369 per entry).
    const float swing = sin16(static_cast<uint16_t>(i * 4369)) * (1.0f / 32767.0f);
    OKLCH color = {
        clampFloat(knobs.lightness + knobs.lightSwing * 0.5f * swing),
        knobs.chroma,
        wrapTurns(knobs.hueBase + knobs.hueSpan * t),
    };
    currentPalette[i] = oklchToCRGB(color);
  }
}

// Jumps straight to the knobs in params with no fade, e.g. at boot.
void initPalette() {
  currentKnobs = targetKnobs();
  knobVelocity = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
  buildPalette(currentKnobs);
  paletteSettled = true;
}

// Critically damped smoothing, from Game Programming Gems 4, "Critically Damped
// Ease-In/Ease-Out Smoothing". Like smootherstep it eases in and out, but a new
// target mid-fade keeps the current velocity instead of restarting from zero,
// so dragging a knob follows smoothly rather than stalling.
float smoothDamp(float current, float target, float &velocity, float omega, float dt, float decay) {
  float change = current - target;
  float temp = (velocity + omega * change) * dt;
  velocity = (velocity - omega * temp) * decay;
  return target + (change + temp) * decay;
}

void updatePaletteBlend(unsigned long currentMicros) {
  // Clamp dt so a pause in serial frames doesn't turn into one giant step.
  float dt = (currentMicros - previousBlendMicros) * 1e-6f;
  previousBlendMicros = currentMicros;
  if (dt > 0.1f) {
    dt = 0.1f;
  }

  const PaletteKnobs target = targetKnobs();
  // Settling snaps currentKnobs to exactly targetKnobs(), so == is safe here.
  if (paletteSettled && target.hueBase == currentKnobs.hueBase && target.hueSpan == currentKnobs.hueSpan &&
      target.lightness == currentKnobs.lightness && target.lightSwing == currentKnobs.lightSwing &&
      target.chroma == currentKnobs.chroma) {
    return;
  }
  paletteSettled = false;

  // The cubic is a cheap stand-in for expf.
  const float omega = 2.0f / paletteSmoothSeconds;
  const float x = omega * dt;
  const float decay = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);

  PaletteKnobs &cur = currentKnobs;
  PaletteKnobs &vel = knobVelocity;
  // Ease hueBase toward the nearest copy of the target hue so it takes the short way round.
  float nearTargetHue = cur.hueBase + wrapTurnsSigned(target.hueBase - cur.hueBase);
  cur.hueBase = wrapTurns(smoothDamp(cur.hueBase, nearTargetHue, vel.hueBase, omega, dt, decay));
  cur.hueSpan = smoothDamp(cur.hueSpan, target.hueSpan, vel.hueSpan, omega, dt, decay);
  cur.lightness = smoothDamp(cur.lightness, target.lightness, vel.lightness, omega, dt, decay);
  cur.lightSwing = smoothDamp(cur.lightSwing, target.lightSwing, vel.lightSwing, omega, dt, decay);
  cur.chroma = fmaxf(smoothDamp(cur.chroma, target.chroma, vel.chroma, omega, dt, decay), 0.0f);

  float maxDelta = fabsf(wrapTurnsSigned(cur.hueBase - target.hueBase));
  maxDelta = fmaxf(maxDelta, fabsf(cur.hueSpan - target.hueSpan));
  maxDelta = fmaxf(maxDelta, fabsf(cur.lightness - target.lightness));
  maxDelta = fmaxf(maxDelta, fabsf(cur.lightSwing - target.lightSwing));
  maxDelta = fmaxf(maxDelta, fabsf(cur.chroma - target.chroma));

  // Close enough to be invisible: snap and stop spending float math every frame.
  if (maxDelta < 0.0005f) {
    currentKnobs = target;
    knobVelocity = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    paletteSettled = true;
  }

  buildPalette(currentKnobs);
}
