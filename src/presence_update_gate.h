//  Copyright (c) 2024 Exle
//
//  Permission is hereby granted, free of charge, to any person obtaining a
//  copy of this software and associated documentation files (the "Software"),
//  to deal in the Software without restriction, including without limitation
//  the rights to use, copy, modify, merge, publish, distribute, sublicense,
//  and/or sell copies of the Software, and to permit persons to whom the
//  Software is furnished to do so, subject to the following conditions:
//
//  The above copyright notice and this permission notice shall be included in
//  all copies or substantial portions of the Software.
//
//  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
//  OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
//  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
//  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
//  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
//  FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
//  DEALINGS IN THE SOFTWARE.

#ifndef AIMPDISCORDPRESENCE_SRC_PRESENCE_UPDATE_GATE_H_
#define AIMPDISCORDPRESENCE_SRC_PRESENCE_UPDATE_GATE_H_

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

class PresenceUpdateGate {
 public:
  enum class Decision { Skip, Hold, Send };

  static constexpr uint64_t kHoldMs = 3000;
  static constexpr uint64_t kDefaultHoldMs = 1500;
  static constexpr uint64_t kMinHoldMs = 1000;
  static constexpr uint64_t kRapidSkipHoldMs = 1000;
  static constexpr uint64_t kRapidSkipThresholdMs = 1500;
  static constexpr size_t kMaxSamples = 8;

  void Reset() {
    known_key_.clear();
    pending_key_.clear();
    deadline_ms_ = 0;
    has_pending_ = false;
    artwork_ready_ = false;
    pending_start_ms_ = 0;
    last_track_start_ms_ = 0;
    has_last_start_ = false;
  }

  uint64_t PredictedBudgetMs(uint64_t now_ms) const {
    uint64_t budget = kDefaultHoldMs;
    if (!samples_.empty()) {
      budget = ClampBudget(2 * MedianOf(samples_));
    }
    if (has_last_start_ && now_ms >= last_track_start_ms_ &&
        now_ms - last_track_start_ms_ < kRapidSkipThresholdMs) {
      if (budget > kRapidSkipHoldMs) {
        budget = kRapidSkipHoldMs;
      }
    }
    return budget;
  }

  Decision OnTrack(const std::string& track_key, bool file_empty,
                   bool artwork_ready, uint64_t now_ms,
                   bool has_cover_source_pending = true) {
    if (file_empty) {
      Reset();
      return Decision::Skip;
    }
    if (track_key != known_key_) {
      const uint64_t budget = PredictedBudgetMs(now_ms);
      known_key_ = track_key;
      last_track_start_ms_ = now_ms;
      has_last_start_ = true;
      if (artwork_ready) {
        has_pending_ = false;
        pending_key_.clear();
        artwork_ready_ = true;
        return Decision::Send;
      }
      if (!has_cover_source_pending) {
        has_pending_ = false;
        pending_key_.clear();
        artwork_ready_ = false;
        return Decision::Send;
      }
      has_pending_ = true;
      pending_key_ = track_key;
      pending_start_ms_ = now_ms;
      deadline_ms_ = now_ms + budget;
      artwork_ready_ = false;
      return Decision::Hold;
    }
    if (has_pending_) {
      if (artwork_ready) {
        RecordSample(now_ms >= pending_start_ms_ ? now_ms - pending_start_ms_ : 0);
        artwork_ready_ = true;
        has_pending_ = false;
        pending_key_.clear();
        return Decision::Send;
      }
      if (now_ms >= deadline_ms_) {
        has_pending_ = false;
        pending_key_.clear();
        return Decision::Send;
      }
      return Decision::Hold;
    }
    return Decision::Send;
  }

  Decision OnArtworkReady(uint64_t now_ms) {
    if (!has_pending_) {
      return Decision::Send;
    }
    RecordSample(now_ms >= pending_start_ms_ ? now_ms - pending_start_ms_ : 0);
    artwork_ready_ = true;
    has_pending_ = false;
    pending_key_.clear();
    return Decision::Send;
  }

  Decision OnDefinitiveMiss(uint64_t now_ms) {
    (void)now_ms;
    if (!has_pending_) {
      return Decision::Send;
    }
    has_pending_ = false;
    pending_key_.clear();
    return Decision::Send;
  }

  void NoteLateCover(uint64_t now_ms) {
    if (!has_last_start_) {
      return;
    }
    const uint64_t elapsed =
        now_ms >= last_track_start_ms_ ? now_ms - last_track_start_ms_ : 0;
    RecordSample(elapsed);
  }

  Decision OnTick(uint64_t now_ms) {
    if (!has_pending_) {
      return Decision::Send;
    }
    if (now_ms >= deadline_ms_) {
      has_pending_ = false;
      pending_key_.clear();
      return Decision::Send;
    }
    return Decision::Hold;
  }

  bool HasPending() const { return has_pending_; }
  bool artwork_ready() const { return artwork_ready_; }
  uint64_t deadline_ms() const { return deadline_ms_; }
  const std::string& pending_key() const { return pending_key_; }
  size_t sample_count() const { return samples_.size(); }

  struct CoverSourceState {
    bool local_pending = false;
    bool local_result_pending = false;
    bool online_requested = false;
    bool online_key_matches = false;
    bool online_url_nonempty = false;
    bool cover_ready = false;
  };

  static bool CoverSourcePending(const CoverSourceState& state) {
    if (state.cover_ready) {
      return false;
    }
    if (state.local_pending || state.local_result_pending) {
      return true;
    }
    if (!state.online_requested) {
      return false;
    }
    if (!state.online_key_matches) {
      return true;
    }
    return state.online_url_nonempty;
  }

 private:
  static uint64_t MedianOf(const std::vector<uint64_t>& samples) {
    std::vector<uint64_t> sorted = samples;
    std::sort(sorted.begin(), sorted.end());
    const size_t n = sorted.size();
    if (n == 0) {
      return 0;
    }
    if (n % 2 == 1) {
      return sorted[n / 2];
    }
    return (sorted[n / 2 - 1] + sorted[n / 2]) / 2;
  }

  static uint64_t ClampBudget(uint64_t budget) {
    if (budget < kMinHoldMs) {
      return kMinHoldMs;
    }
    if (budget > kHoldMs) {
      return kHoldMs;
    }
    return budget;
  }

  void RecordSample(uint64_t elapsed_ms) {
    samples_.push_back(elapsed_ms);
    while (samples_.size() > kMaxSamples) {
      samples_.erase(samples_.begin());
    }
  }

  std::string known_key_;
  std::string pending_key_;
  uint64_t deadline_ms_ = 0;
  bool has_pending_ = false;
  bool artwork_ready_ = false;
  uint64_t pending_start_ms_ = 0;
  uint64_t last_track_start_ms_ = 0;
  bool has_last_start_ = false;
  std::vector<uint64_t> samples_;
};

#endif
