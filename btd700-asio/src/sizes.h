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

// Rates and buffer sizes.
#pragma once
#include <algorithm>
#include <cstdint>

struct Grid { int32_t min, max, preferred, step; };

inline constexpr uint32_t kRates[] = {48000, 44100, 96000};
inline int rateIndex(double r) {
  for (int i = 0; i < 3; i++) if (r == (double)kRates[i]) return i;
  return -1;
}

// minPeriod is the device's own minimum in 100 ns units (0 = unknown).
inline Grid gridFor(uint32_t rate, int64_t minPeriod, int preferredFrames) {
  Grid g{144, 2048, 144, 16};
  if (rate == 96000) g = {288, 2048, 288, 32};
  const int64_t need = (minPeriod * rate + 9999999) / 10000000;
  while (g.min < need && g.min < g.max) g.min += g.step;
  g.preferred = g.min;
  if (preferredFrames > 0) {
    const int32_t k = (std::max(preferredFrames, g.min) - g.min + g.step / 2) / g.step;
    g.preferred = std::min(g.min + k * g.step, g.max);
  }
  return g;
}
inline bool sizeValid(const Grid& g, int32_t n) { return n >= g.min && n <= g.max && (n - g.min) % g.step == 0; }


