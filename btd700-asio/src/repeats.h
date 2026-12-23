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

// Combines repeated stream events, so that a long fault costs a line every few seconds instead of one per event.
#pragma once
#include <algorithm>
#include <cstdint>

struct Repeats {
  static constexpr uint64_t kEveryMs = 10000;
  uint32_t count = 0;
  int64_t first = 0, last = 0;  // blocks
  double worst = 0, limit = 0;
  uint64_t next = 0;

  void add(int64_t block, double a, double b) {
    if (!count++) { first = block; worst = a; }
    last = block;
    worst = (std::max)(worst, a);
    limit = b;
  }
  // The first event is due at once, later ones together after kEveryMs, and all of them when the stream ends.
  bool due(uint64_t now, bool ended) const { return count && (ended || now >= next); }
  void written(uint64_t now, bool ended) { count = 0; next = ended ? 0 : now + kEveryMs; }
};
