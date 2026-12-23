#pragma once

//
// VFXParams arrive COBS-encoded and terminated by a 0x00 byte, so every param
// can use the full 0..255 range. COBS guarantees 0x00 never appears inside an
// encoded frame, so if the cable is unplugged and plugged back in, the receiver
// resyncs on the next 0x00 and the partial frame fails the length check.
// https://en.wikipedia.org/wiki/Consistent_Overhead_Byte_Stuffing
//
// The last five params are the palette knobs, all 0..255 in FastLED's rainbow
// HSV (see palette_blend.h):
//   hueBase   -> FastLED hue: 0 red, 64 yellow, 96 green, 160 blue, 192 purple
//   hueSpan   -> how far the hue sweeps across the palette, 255 = a full turn
//   volume    -> HSV value; FastLED squares it, so 128 is about 25% output
//   volumeSwing -> value swing across the palette, peak to peak
//   saturation -> HSV saturation, 255 = fully saturated
//
// rotationLo and gradientOffsetLo came later, so they sit at the end: 1/256ths
// of a step of rotation and gradientOffset. With whole steps only, the two step
// at different moments: one brightens an LED, a moment later the other dims it
// again, which flickers at slow speeds. A sender that doesn't have them can
// leave them out (18 bytes instead of 20), and they count as 0.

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
  // Boot palette until the sender has one: a bright full-circle rainbow.
  uint8_t hueBase = 0;
  uint8_t hueSpan = 255;
  uint8_t volume = 230;
  uint8_t volumeSwing = 50;
  uint8_t saturation = 240;
  uint8_t rotationLo = 0;
  uint8_t gradientOffsetLo = 0;
} params;

const uint8_t sizeofparams = sizeof(VFXParams);
const uint8_t sizeofparamsWithoutLo = sizeofparams - 2;
constexpr float paramNorm = 1.0f / 255.0f;
uint8_t receivedChars[sizeofparams];
boolean newData = false;

// Longest COBS encoding of one VFXParams: one overhead byte per 254 data bytes.
constexpr size_t maxEncodedLen = sizeofparams + sizeofparams / 254 + 1;

// Decodes one COBS frame (without its 0x00 delimiter) from src into dst.
// Returns the decoded length, or 0 if the frame is malformed or won't fit in dst.
size_t cobsDecode(const uint8_t *src, size_t srcLen, uint8_t *dst, size_t dstMax) {
  size_t readIdx = 0;
  size_t writeIdx = 0;
  while (readIdx < srcLen) {
    uint8_t code = src[readIdx++];
    if (code == 0 || readIdx + code - 1 > srcLen) {
      return 0;
    }
    for (uint8_t i = 1; i < code; i++) {
      if (writeIdx >= dstMax) {
        return 0;
      }
      dst[writeIdx++] = src[readIdx++];
    }
    // A code below 0xFF stands for a zero after its block, except at the end of the frame.
    if (code < 0xFF && readIdx < srcLen) {
      if (writeIdx >= dstMax) {
        return 0;
      }
      dst[writeIdx++] = 0;
    }
  }
  return writeIdx;
}

// The longest that drawing a frame took since the last question, without waiting for the LEDs.
// It has to stay under frameInterval.
uint32_t longestFrameMicros = 0;

// A sender can ask what this firmware understands, with a frame of the single byte '?'.
// Firmware from before the Lo params ignores the question.
void answerQuestion() {
  char answer[40];
  int length = sniprintf(answer, sizeof(answer), "SousaVFX %u %lu\n", sizeofparams, (unsigned long)longestFrameMicros);
  // Never wait for a sender that doesn't read.
  if (Serial.availableForWrite() >= length) {
    Serial.write(answer, length);
    Serial.send_now();
  }
  longestFrameMicros = 0;
}

void recvCOBSFrames() {
  static uint8_t encoded[maxEncodedLen];
  static size_t encodedLen = 0;
  static boolean overflowed = false;
  uint8_t decoded[sizeofparams];

  // Drain everything available so params never lag behind the sender.
  while (Serial.available() > 0) {
    uint8_t rc = Serial.read();
    if (rc != 0) {
      if (encodedLen < maxEncodedLen) {
        encoded[encodedLen++] = rc;
      } else {
        overflowed = true;
      }
      continue;
    }

    // 0x00 ends a frame. Decode into a scratch buffer so a bad frame never
    // touches receivedChars, and accept only exactly one VFXParams worth of data,
    // with or without the Lo params.
    size_t length = overflowed ? 0 : cobsDecode(encoded, encodedLen, decoded, sizeofparams);
    if (length == sizeofparams || length == sizeofparamsWithoutLo) {
      memset(receivedChars, 0, sizeofparams);
      memcpy(receivedChars, decoded, length);
      newData = true;
    } else if (length == 1 && decoded[0] == '?') {
      answerQuestion();
    }
    encodedLen = 0;
    overflowed = false;
  }
}
