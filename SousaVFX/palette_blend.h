#pragma once

//
// The palette is generated on the Teensy from five knobs in params rather than
// picked from a fixed list. Across the 16 palette entries the hue sweeps
// hueSpan from hueBase while volume swings by one sine period, so a
// full-circle span loops seamlessly.
//
// Colors use FastLED's "rainbow" HSV map (hsv2rgb_rainbow) rather than a
// perceptual space like OKLCH. Rainbow keeps the total light output roughly
// flat across hues and gives yellow a full-width, boosted band, so yellow
// stays bright instead of being darkened to olive to match the other hues.
// https://github.com/FastLED/FastLED/wiki/FastLED-HSV-Colors
//
// Fades happen on the knobs themselves, in HSV: a hueBase change rotates the
// whole palette the short way round, a hueSpan change widens or narrows the
// sweep, and saturation stays up mid-fade instead of passing through RGB grey.
//
CRGBPalette16 currentPalette;

// Hues in turns (0..1 = 0..360 degrees), volume and saturation 0..1.
struct PaletteKnobs {
  float hueBase;
  float hueSpan;
  float volume;
  float volumeSwing;
  float saturation;
};
PaletteKnobs currentKnobs;
PaletteKnobs knobVelocity;

// Roughly the time to cover 60% of a change; a change settles in about 3x this.
constexpr float paletteSmoothSeconds = 0.3f;
unsigned long previousBlendMicros = 0;
bool paletteSettled = false;

// Wraps a hue in turns into 0..1.
float wrapTurns(float h) {
  return h - floorf(h);
}

// Wraps a hue difference in turns into -0.5..0.5, the shortest way around.
float wrapTurnsSigned(float dh) {
  return dh - floorf(dh + 0.5f);
}

PaletteKnobs targetKnobs() {
  return {
      params.hueBase * (1.0f / 256.0f),  // 256 would be a full turn back to 0
      params.hueSpan * paramNorm,        // 255 is a full turn, so the palette loops
      params.volume * paramNorm,
      params.volumeSwing * paramNorm,
      params.saturation * paramNorm,
  };
}

// FastLED's rainbow map with a 16-bit hue. CHSV hues are 8-bit, and neighboring
// hues can differ by up to 7 levels on a channel, so a slow hue fade would step
// visibly. Rainbow is close to linear within each 32-hue band, so blending the
// two neighboring 8-bit hues by the low byte fills in the colors between them.
CRGB rainbow16(uint16_t hue16, uint8_t sat, uint8_t val) {
  const uint8_t hue = hue16 >> 8;
  const uint8_t frac = hue16 & 0xFF;
  const CRGB a = hsv2rgb_rainbow(CHSV(hue, sat, val));
  if (frac == 0) {
    return a;
  }
  const CRGB b = hsv2rgb_rainbow(CHSV(static_cast<uint8_t>(hue + 1), sat, val));
  return CRGB(lerp8(a.r, b.r, frac), lerp8(a.g, b.g, frac), lerp8(a.b, b.b, frac));
}

// Entry i sits at t = i / 15 along the gradient, the same spread FastLED uses
// when loading a gradient palette into 16 entries.
void buildPalette(const PaletteKnobs &knobs) {
  const uint8_t sat = static_cast<uint8_t>(clampFloat(knobs.saturation) * 255.0f + 0.5f);
  for (int i = 0; i < 16; i++) {
    const float t = i * (1.0f / 15.0f);
    // sin(2 * PI * t) via FastLED's integer sin16 (65535 / 15 = 4369 per entry).
    const float swing = sin16(static_cast<uint16_t>(i * 4369)) * (1.0f / 32767.0f);
    const float val = clampFloat(knobs.volume + knobs.volumeSwing * 0.5f * swing);
    // Through int32 so a hue of exactly 1.0 turn wraps to 0 instead of saturating.
    const uint16_t hue16 =
        static_cast<uint16_t>(static_cast<int32_t>(wrapTurns(knobs.hueBase + knobs.hueSpan * t) * 65536.0f));
    currentPalette[i] = rainbow16(hue16, sat, static_cast<uint8_t>(val * 255.0f + 0.5f));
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
      target.volume == currentKnobs.volume && target.volumeSwing == currentKnobs.volumeSwing &&
      target.saturation == currentKnobs.saturation) {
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
  cur.volume = smoothDamp(cur.volume, target.volume, vel.volume, omega, dt, decay);
  cur.volumeSwing = smoothDamp(cur.volumeSwing, target.volumeSwing, vel.volumeSwing, omega, dt, decay);
  cur.saturation = smoothDamp(cur.saturation, target.saturation, vel.saturation, omega, dt, decay);

  float maxDelta = fabsf(wrapTurnsSigned(cur.hueBase - target.hueBase));
  maxDelta = fmaxf(maxDelta, fabsf(cur.hueSpan - target.hueSpan));
  maxDelta = fmaxf(maxDelta, fabsf(cur.volume - target.volume));
  maxDelta = fmaxf(maxDelta, fabsf(cur.volumeSwing - target.volumeSwing));
  maxDelta = fmaxf(maxDelta, fabsf(cur.saturation - target.saturation));

  // Close enough to be invisible: snap and stop spending float math every frame.
  if (maxDelta < 0.0005f) {
    currentKnobs = target;
    knobVelocity = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    paletteSettled = true;
  }

  buildPalette(currentKnobs);
}
