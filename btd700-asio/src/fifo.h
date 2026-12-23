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

// Microphone FIFO and the decision how much of it to keep in reserve.
// Used by the audio thread only. No Windows dependency.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
#include "convert.h"

class MicFifo {
 public:
  void init(uint32_t minCapacity) {
    uint32_t c = 1;
    while (c < minCapacity) c *= 2;
    b_.assign(c, 0);
    clear();
  }
  void clear() { rd_ = wr_ = 1ull << 32; }  // start high so prepending cannot wrap below zero
  uint32_t level() const { return (uint32_t)(wr_ - rd_); }
  uint32_t capacity() const { return (uint32_t)b_.size(); }

  void push(const int16_t* s, uint32_t n) {  // s == nullptr writes silence
    for (uint32_t i = 0; i < n; i++) b_[mask(wr_++)] = s ? fromPcm16(s[i]) : 0;
    if (level() > capacity()) rd_ = wr_ - capacity();  // oldest samples are lost
  }
  // Sets the fill level by dropping the oldest samples or putting silence in front of them.
  void setLevel(uint32_t n) {
    n = std::min(n, capacity());
    while (level() < n) b_[mask(--rd_)] = 0;
    rd_ = wr_ - n;
  }
  // Reads n samples. If there are fewer, the missing part becomes silence in front. Returns the samples missing.
  uint32_t pop(int32_t* d, uint32_t n) {
    const uint32_t have = std::min(level(), n), miss = n - have;
    for (uint32_t i = 0; i < miss; i++) if (d) d[i] = 0;
    for (uint32_t i = 0; i < have; i++, rd_++) if (d) d[miss + i] = b_[mask(rd_)];
    return miss;
  }

 private:
  size_t mask(uint64_t i) const { return (size_t)(i & (b_.size() - 1)); }
  std::vector<int32_t> b_;
  uint64_t rd_ = 0, wr_ = 0;
};

// How many samples must remain after each read.
//
// `age` is the usual time from a mic packet to the render event that reads it. If packets land well
// between render events no reserve is needed. If they land close to the render event, a packet may
// arrive just before it one time and just after it the next. Then the level must be right for the
// late case: when the newest packet has just arrived (`justArrived`), one block stays behind;
// when it is still due, nothing does. Both give the same delay, about two blocks in total.
struct Reserve {
  uint32_t keep;   // samples left after a read
  uint32_t slack;  // extra samples that may be there without meaning drift
};
inline Reserve decideReserve(double ageMs, double periodMs, uint32_t frames, bool wholeMs, bool justArrived) {
  const double m = wholeMs ? 1.0 : 1.25;
  if (ageMs >= m && ageMs <= periodMs - m) return {0, 0};
  return justArrived ? Reserve{frames, 0} : Reserve{0, frames};
}


