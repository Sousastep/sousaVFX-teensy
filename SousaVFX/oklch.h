#pragma once

//
// OKLCH -> LED color. https://bottosson.github.io/posts/oklab/
//
// L is lightness 0..1, C is chroma 0..~0.32 for colors the LEDs can show, and
// h is hue in turns (0..1 = 0..360 degrees) so wrapping is a floorf.
//
// WS2812 output is linear in the value written, so linear sRGB goes straight to
// the LEDs with no sRGB transfer curve. The old cpt-city palettes were already
// gamma-converted for LEDs, which is the same idea.
//
struct OKLCH {
  float L;
  float C;
  float h;
};

// Wraps a hue in turns into 0..1.
float wrapTurns(float h) {
  return h - floorf(h);
}

// Wraps a hue difference in turns into -0.5..0.5, the shortest way around.
float wrapTurnsSigned(float dh) {
  return dh - floorf(dh + 0.5f);
}

CRGB oklchToCRGB(const OKLCH &color) {
  float L = clampFloat(color.L);
  // FastLED's integer sin16/cos16 avoid software-float trig (no FPU on Teensy 3.2).
  uint16_t angle = static_cast<uint16_t>(static_cast<int32_t>(color.h * 65536.0f));
  float a = color.C * cos16(angle) * (1.0f / 32767.0f);
  float b = color.C * sin16(angle) * (1.0f / 32767.0f);

  // OKLab -> LMS (cube roots) -> LMS -> linear sRGB
  float l_ = L + 0.3963377774f * a + 0.2158037573f * b;
  float m_ = L - 0.1055613458f * a - 0.0638541728f * b;
  float s_ = L - 0.0894841775f * a - 1.2914855480f * b;
  float l = l_ * l_ * l_;
  float m = m_ * m_ * m_;
  float s = s_ * s_ * s_;
  float rgb[3] = {
      +4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s,
      -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s,
      -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s,
  };

  // Out-of-gamut colors move straight toward the grey of the same lightness
  // until they fit: mostly a loss of chroma, with hue and lightness roughly kept.
  // In OKLab that grey is L^3 on every channel.
  float grey = L * L * L;
  float scale = 1.0f;
  for (int i = 0; i < 3; i++) {
    if (rgb[i] > 1.0f) {
      scale = fminf(scale, (1.0f - grey) / (rgb[i] - grey));
    } else if (rgb[i] < 0.0f) {
      scale = fminf(scale, grey / (grey - rgb[i]));
    }
  }

  uint8_t out[3];
  for (int i = 0; i < 3; i++) {
    float v = clampFloat(grey + scale * (rgb[i] - grey));
    out[i] = static_cast<uint8_t>(v * 255.0f + 0.5f);
  }
  return CRGB(out[0], out[1], out[2]);
}
