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

#ifndef AIMPDISCORDPRESENCE_SRC_PRESENCE_THROTTLE_PLAN_H_
#define AIMPDISCORDPRESENCE_SRC_PRESENCE_THROTTLE_PLAN_H_

#include <cstdint>

#include "presence_rate_limit.h"

namespace PresenceThrottlePlan {

enum class Action {
  kIdle,
  kWait,
  kSend,
  kClear,
};

struct Request {
  bool desired_valid = false;
  uint64_t desired_revision = 0;
  uint64_t last_sent_revision = 0;
  uint64_t last_sent_ms = 0;
};

struct Decision {
  Action action = Action::kIdle;
  uint64_t wait_ms = 0;
};

inline Decision Decide(const Request& request, uint64_t now_ms,
                       uint32_t min_interval_ms) {
  if (request.desired_revision == request.last_sent_revision) {
    return Decision{Action::kIdle, 0};
  }
  if (!request.desired_valid) {
    return Decision{Action::kClear, 0};
  }
  if (!PresenceRateLimit::ShouldSendNow(now_ms, request.last_sent_ms,
                                        min_interval_ms)) {
    const uint64_t deadline = request.last_sent_ms + min_interval_ms;
    return Decision{Action::kWait, deadline > now_ms ? deadline - now_ms : 0};
  }
  return Decision{Action::kSend, 0};
}

inline uint64_t GateAfterAction(Action action, uint64_t gate_before,
                                uint64_t gate_now, uint64_t sent_at_ms) {
  if (action != Action::kSend) {
    return gate_now;
  }
  return gate_now == gate_before ? sent_at_ms : gate_now;
}

}

#endif
