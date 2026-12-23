#pragma once

// Where each LED is within its pinwheel division: 0 at one edge, 65536 would be the
// other. Runs before the pattern, since divisionPalette() needs it too.
void updateDivisionPhases() {
  // Moire patterns emerge with high numbers of divisions
  // inspired by: mojovideotech's pinwheel shader https://editor.isf.video/shaders/5e7a7fe07c113618206de624
  //              & Jason Coon's work https://github.com/jasoncoon/
  // divisionLo represents the fractional part of the overall number of pinwheel divisions.
  // It's divided by 256 instead of 255 because divisionLo never needs to reach 1.
  float divisionLo = (params.divisionLo / 256.0f);
  // With divisionHi and divisionLo both 0 there would be no divisions,
  // so hold it at the smallest nonzero step.
  float pinwheelDivisions = max(params.divisionHi + divisionLo, 1.0f / 256.0f);

  // Instead of doing a full 360 deg rot with params.rotation, it only moves one "division length",
  // which causes a full rotation of the moire pattern.
  // It's divided by 256 (and 65536) instead of 255 because 256 would equal 0, so a 0..255 ramp wraps seamlessly.
  float rotationNormalized = ((params.rotation << 8) | params.rotationLo) / 65536.0f;

  constexpr float oneDeg = 1.0f / 360.0f;
  constexpr float oneIndex = 1.0f / 200.0f;
  float phaseMultAngle = oneDeg * pinwheelDivisions;
  float phaseMultIndex = oneIndex * pinwheelDivisions;
  // float phaseMultCoord = (1.0f / 800.0f) * pinwheelDivisions;

  // The number of divisions doesn't change how far the curve reaches, to keep it sane.
  float curveNormalized = (((params.divisionCurve * paramNorm) * 6.0f) - 3.0f) * oneDeg;

  for (int i = 0; i < NUM_LEDS; i++) {
    float totalPhase = 0;

    /*
    // case 0 is how I originally developed this effect, which has a seam.
    // case 1 is inspired by Jason Coon, and doesn't have a seam:
    // https://bsky.app/profile/evilgeniuslabs.org/post/3lufmcvpolk2k
    // case 2 is experimental.
    */
    switch (params.maskType) {
      case 0:
        totalPhase = (angleshirez[swapindex[i]] * phaseMultAngle);
        break;
      case 1:
        totalPhase = (swapindex[i] * phaseMultIndex);
        break;
      // case 2:
      //   totalPhase = (coordhirez[swapindex[i]] * phaseMultCoord);
      //   break;
    }

    totalPhase += (rotationNormalized + (radiihirez[swapindex[i]] * curveNormalized));

    // use int wrap instead of fmod:
    // On ARM, negative floats cast to unsigned types are clipped at 0 instead of wrapped.
    // Bridge Cast allows wrap-around behavior: Float -> Signed Int -> Unsigned Int
    divisionPhases[i] = static_cast<uint16_t>(static_cast<int32_t>(totalPhase * 65536.0f));
  }
}

// The color at index along currentPalette, times scale (0..65535). Like FastLED's ColorFromPalette, but
// with 4096 steps from one entry to the next, and color and brightness are rounded together, only once.
// Rounded one after the other they'd step at different moments, which flickers.
inline CRGB scaledPaletteColor(uint16_t index, uint32_t scale) {
  const CRGB &a = currentPalette[index >> 12];
  const CRGB &b = currentPalette[((index >> 12) + 1) & 15];
  uint32_t toB = index & 4095;
  uint32_t toA = 4096 - toB;
  return CRGB((((a.r * toA + b.r * toB) >> 4) * scale + (1UL << 23)) >> 24,
              (((a.g * toA + b.g * toB) >> 4) * scale + (1UL << 23)) >> 24,
              (((a.b * toA + b.b * toB) >> 4) * scale + (1UL << 23)) >> 24);
}

void applyPinwheelMask() {
  // The following helps fade each division in and out.
  float divisionWidthNorm = params.divisionWidth * paramNorm;
  float peakPosNorm = params.peakPos * paramNorm * divisionWidthNorm;
  uint16_t divisionWidthFixed = divisionWidthNorm * 65535.0f;
  uint16_t peakPosFixed = peakPosNorm * 65535.0f;

  // Fade edge of radius cutoff.
  constexpr float radiusFadeLength = 0.08f;  // could be a param
  float radiusCutoff = params.radiusCutoff;

  // 0..255 to 0..65535
  uint32_t brightness16 = params.brightness * 257;
  uint32_t fadeIn16 = params.fadeIn * 257;
  uint32_t fadeOut16 = params.fadeOut * 257;

  // Pre-scale constants once per frame so the per-LED loop is just one float
  // multiply (position -> easing input) followed by pure integer math.
  constexpr float radiusFadeInv = 65535.0f / (radiusFadeLength * 255.0f);
  float invPeakPos = (peakPosFixed > 0) ? (65535.0f / static_cast<float>(peakPosFixed)) : 0.0f;
  float invFadeSpan = (divisionWidthFixed > peakPosFixed)
                          ? (65535.0f / (static_cast<float>(divisionWidthFixed) - static_cast<float>(peakPosFixed)))
                          : 0.0f;
  bool isPalettePattern = params.pattern < palettePatternCount;

  for (int i = 0; i < NUM_LEDS; i++) {
    uint16_t phase = divisionPhases[i];

    // Calculate pinwheel division's fade ins and outs, eased via the LUT.
    uint32_t dimmermask = 0;
    if (phase < divisionWidthFixed) {
      if (phase < peakPosFixed) {
        // Fade in from fadeIn to full across [0, peakPos]
        dimmermask = fadeIn16 + mul16(65535 - fadeIn16, ease16(clampTo16(static_cast<float>(phase) * invPeakPos)));
      } else {
        // Fade out from full to fadeOut across [peakPos, divisionWidth]
        dimmermask = 65535 - mul16(65535 - fadeOut16, ease16(clampTo16(static_cast<float>(phase - peakPosFixed) * invFadeSpan)));
      }
    }

    // Calculate fade out above certain radius, eased via the LUT, then
    // combine division fade, brightness and radius fade into one scale.
    uint32_t radiiScale = 65535 - ease16(clampTo16((radiihirez[swapindex[i]] - radiusCutoff) * radiusFadeInv));
    uint32_t scale = mul16(mul16(dimmermask, brightness16), radiiScale);

    if (isPalettePattern) {
      leds[i] = scaledPaletteColor(paletteIndexes[i], scale);
    } else {
      leds[i].nscale8(scale >> 8);
    }
  }
}
