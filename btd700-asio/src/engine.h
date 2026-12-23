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

// Streaming engine. One audio thread opens, runs and closes the streams.
#pragma once
#include <memory>
#include <mutex>
#include <vector>
#include "asio_sdk.h"
#include "backend.h"
#include "fifo.h"
#include "shared.h"

struct EngineParams {
  uint32_t rate = 48000, frames = 144;
  bool out[2] = {false, false};
  bool in = false;
  bool timeInfo = false;
  ASIOCallbacks cb{};
};

struct Stats {
  std::atomic<uint64_t> switches{0}, late{0}, missed{0}, hostLate{0}, hostOverrun{0}, micUnder{0}, micOver{0}, writeErr{0};
  std::atomic<uint32_t> prerollEvents{0};
  std::atomic<double> micAgeMs{-1}, maxCallbackMs{0}, maxIntervalMs{0};
  void clear() {
    switches = late = missed = hostLate = hostOverrun = micUnder = micOver = writeErr = 0;
    prerollEvents = 0; micAgeMs = -1; maxCallbackMs = 0; maxIntervalMs = 0;
  }
};

class Engine : public std::enable_shared_from_this<Engine> {
 public:
  Engine(std::shared_ptr<EngineShared> sh, std::unique_ptr<IBackend> be, const EngineParams& p);
  ~Engine();

  // Host side; the caller serialises these.
  HRESULT open(OpenError& err, bool& failedCapture);
  HRESULT start(OpenError& err, bool& failedCapture);  // reopens the streams if they were lost
  void stop();                // no callback runs after this returns
  void setRate(uint32_t r);   // only while stopped; takes effect at the next start
  void close();               // stops and joins the audio thread

  // Audio thread side
  bool onAudioThread() const { return sh_->onAudioThread(); }
  void stopFromCallback() { selfStop_ = true; }
  void detach();              // the driver was released from inside a callback

  bool running() const { return running_; }
  int32_t* buffer(bool input, int channel, int half) { return input ? in_[half] : out_[channel][half]; }
  const EngineParams& params() const { return p_; }
  const Stats& stats() const { return st_; }
  StreamInfo renderInfo() const { return rInfo_; }
  StreamInfo captureInfo() const { return cInfo_; }
  std::string summary() const;  // while stopped

 private:
  enum Cmd { None, Open, Start, Stop, Rate, Exit };
  enum class End { Ok, Lost };

  static unsigned __stdcall thunk(void* p);
  void threadMain();
  void send(Cmd c);
  HRESULT openStreams();
  void closeStreams();
  HRESULT doStart();
  HRESULT prime();
  void stopStreams();

  End run();
  End renderEvent(int64_t t);
  End cycle(int64_t t, double deadlineMs);
  bool drainMic(int64_t t);
  void readMic(int64_t t);
  void micStopped(double hr);
  void settleReady(bool got, uint32_t ready0);
  End captureEvent(int64_t t);
  void callHost();
  HRESULT write(int half);  // -1 = silence
  End lost(HRESULT hr);
  bool stopRequested() const { return selfStop_ || cmd_.load() != None; }
  void addInterval(double ms);
  void measurePipeline();
  double percentile(double q) const;

  std::shared_ptr<EngineShared> sh_;
  std::unique_ptr<IBackend> be_;
  EngineParams p_;
  Stats st_;
  std::unique_ptr<IDeviceStream> r_, c_;
  StreamInfo rInfo_, cInfo_;
  std::vector<int32_t> mem_;
  int32_t* out_[2][2]{};
  int32_t* in_[2]{};

  HANDLE thread_ = nullptr;
  std::atomic<Cmd> cmd_{None};
  HANDLE cmdEvent_, ackEvent_, timer_;
  HRESULT result_ = S_OK;
  OpenError err_;
  bool errCapture_ = false;
  std::atomic<bool> selfStop_{false}, running_{false};
  bool fresh_ = false;

  // Audio thread state for one run
  double periodMs_ = 3, blockMs_ = 3;
  int half_ = 0;
  bool preroll_ = true, modeA_ = false, pendingHalf1_ = false;
  int64_t tStart_ = 0, tLastRender_ = 0, tLastCapture_ = 0, tNs_ = 0, clockOffsetNs_ = 0;
  uint32_t events_ = 0, steady_ = 0;
  int64_t pos_ = 0, written_ = 0;
  int64_t tFirstPacket_ = 0, tLastPacket_ = 0;  // of the current uninterrupted microphone run
  uint32_t readyMisses_ = 0, readyStreak_ = 0, writeFails_ = 0;
  // After a missed deadline the late outputReady call for that block is still to come (owed_) and must not be
  // taken for the next block.
  bool owed_ = false;
  uint32_t readyMark_ = 0, owedCycles_ = 0;
  Dither dither_[2]{{0x12345678u}, {0x9E3779B9u}};
  MicFifo fifo_;
  Reserve reserve_{0, 0};
  bool micSync_ = false, micReprime_ = false, micLostSent_ = false;
  uint32_t micPackets_ = 0, ageCount_ = 0, micWindow_ = 0, micMinLevel_ = 0;
  double ages_[8]{};
  double pipe_[16]{};
  uint32_t pipeCount_ = 0, pipeSkip_ = 0;
  std::vector<uint32_t> hist_;  // 10 us bins
  uint64_t histCount_ = 0;
};


