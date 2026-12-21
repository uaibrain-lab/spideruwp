// SPDX-License-Identifier: MIT
// Frames for a host that draws while the game runs (pm4_runner.cpp).
//
// With a sink installed the GPU thread records frames in memory instead of to
// files: at each swap it hands the frame that just ended to `frame` (WCAP1
// bytes, see wcap.h and tools/render/replay_common.h) and asks `want` whether
// to record the next one, so a host that is still drawing lets frames go by
// instead of holding the game up. Both run on the GPU thread.
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

struct WosFrameSink {
  std::function<bool()> want;
  std::function<void(std::vector<std::uint8_t>&&)> frame;
};

void wos_set_frame_sink(WosFrameSink sink);
