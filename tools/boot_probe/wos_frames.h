// SPDX-License-Identifier: MIT
// Frames for a host that draws while the game runs (pm4_runner.cpp).
//
// With a sink installed the GPU thread records frames in memory instead of to
// files: at each swap it hands the frame that just ended to `frame` (WCAP1
// bytes, see wcap.h and tools/render/replay_common.h) and asks `want` whether
// to record the next one, so a host that is still drawing lets frames go by
// instead of holding the game up. Both run on the GPU thread.
//
// A memory block (texture, vertex or index buffer) goes into a frame only when
// it changed since it was last handed over; the host keeps the earlier ones
// (the renderer's GPU copy of guest memory) and reads the rest of guest memory
// directly. So the host must draw, or at least take in, every frame it is
// handed; wos_frames_resend_all() starts over (a new renderer).
//
// What `frame` leaves in the vector it is given (a frame drawn already, swapped
// for the new one) is written over with the next.
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

struct WosFrameSink {
  std::function<bool()> want;
  std::function<void(std::vector<std::uint8_t>&&)> frame;
};

void wos_set_frame_sink(WosFrameSink sink);
void wos_frames_resend_all();
// The controller as the host reads it (XINPUT_GAMEPAD's fields and button
// bits). XamInputGetState asks `source` each time the game polls; scripted
// presses (WOS_PRESS_BUTTONS) are added on top. Return false for "no pad".
struct WosPad {
  std::uint16_t buttons = 0;
  std::uint8_t left_trigger = 0, right_trigger = 0;
  std::int16_t lx = 0, ly = 0, rx = 0, ry = 0;
};
void wos_set_input_source(std::function<bool(WosPad&)> source);
// The motors as the game last set them: left (low) << 16 | right (high), 0..65535 each.
std::uint32_t wos_rumble();
// Called after the last report and before the process ends on an error, if set.
extern void (*wos_before_exit)();
// WOS_PAD_FILE: buttons a test program writes, over the ones in `pad`.
void wos_pad_from_file(WosPad& pad);

// Guest physical memory (512 MB, as the GPU sees it), for the host's renderer.
const std::uint8_t* wos_guest_physical();
