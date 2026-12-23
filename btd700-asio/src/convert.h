// BTD 700 ASIO driver
// Copyright (C) 2026 JaLP
//
// This file is part of BTD 700 ASIO.
//
// BTD 700 ASIO is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// BTD 700 ASIO is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with BTD 700 ASIO. If not, see <https://www.gnu.org/licenses/>.

// Sample conversion between ASIO Int32LSB and the device formats. No Windows dependency.
#pragma once
#include <cstdint>
#include <cstring>

enum class SampleFmt { Pcm24, Pcm16, Float32 };
inline uint32_t bytesPerSample(SampleFmt f) { return f == SampleFmt::Pcm24 ? 3 : f == SampleFmt::Pcm16 ? 2 : 4; }

inline int32_t toPcm24(int32_t x) {  // rounds and saturates; result is in the low 24 bits
  int64_t v = ((int64_t)x + 128) >> 8;
  return (int32_t)(v > 8388607 ? 8388607 : v);
}

struct Dither {  // xorshift32; call twice for a triangular distribution
  uint32_t s;
  uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
};

inline int16_t toPcm16(int32_t x, Dither& d) {
  if (x == 0) return 0;  // digital silence stays silent
  int64_t t = (int64_t)(d.next() >> 16) - (int64_t)(d.next() >> 16);  // +-1 LSB of 16 bit, triangular
  int64_t v = ((int64_t)x + t + 32768) >> 16;
  return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

// Writes interleaved stereo. A null source channel is silent.
inline void writeStereo(uint8_t* dst, const int32_t* const src[2], uint32_t frames, SampleFmt f, Dither d[2]) {
  for (int c = 0; c < 2; c++) {
    const int32_t* s = src[c];
    const uint32_t bps = bytesPerSample(f);
    uint8_t* p = dst + c * bps;
    for (uint32_t i = 0; i < frames; i++, p += 2 * bps) {
      const int32_t x = s ? s[i] : 0;
      if (f == SampleFmt::Pcm24) {
        const int32_t v = toPcm24(x);
        p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16);
      } else if (f == SampleFmt::Pcm16) {
        const int16_t v = toPcm16(x, d[c]);
        memcpy(p, &v, 2);
      } else {
        const float v = (float)(x * (1.0 / 2147483648.0));
        memcpy(p, &v, 4);
      }
    }
  }
}

inline int32_t fromPcm16(int16_t x) { return (int32_t)x * 65536; }


