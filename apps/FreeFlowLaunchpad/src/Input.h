// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ff_core.h"

namespace ff
{
// One frame's worth of navigation, already edge-detected and repeat-timed.
struct Nav
{
  int dx = 0;
  int dy = 0;
  bool accept = false;
  bool back = false;
  bool favorite = false;
  bool rescan = false;
  bool search = false;
  bool menu = false;
  bool prev_tab = false;
  bool next_tab = false;
  int page = 0;  // -1 / +1 from the left / right trigger
};

// Xbox controller and keyboard feed the same navigation. The mouse only ever clicks.
class Input
{
public:
  void SetKey(int virtual_key, bool down);
  bool IsDown(int virtual_key) const;
  void SetPointer(float x, float y, bool down);
  void Poll();

  Nav Read();
  void Reset();

  // The first controller as the cores' shared snapshot, or all zero while nothing is connected.
  static ff_input Snapshot();

  float MouseX() const { return m_mouse_x; }
  float MouseY() const { return m_mouse_y; }
  bool MouseDown() const { return m_mouse_down; }

private:
  struct Repeater
  {
    bool was_held = false;
    double next = 0.0;
  };

  struct Held
  {
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    bool accept = false;
    bool back = false;
    bool favorite = false;
    bool rescan = false;
    bool search = false;
    bool menu = false;
    bool prev_tab = false;
    bool next_tab = false;
    bool page_up = false;
    bool page_down = false;
  };

  Held Sample() const;
  static bool Edge(bool held, bool& previous);

  bool m_keys[256]{};
  Held m_pad;
  Held m_previous;
  Repeater m_repeat_up;
  Repeater m_repeat_down;
  Repeater m_repeat_left;
  Repeater m_repeat_right;
  double m_now = 0.0;
  float m_mouse_x = -1.0f;
  float m_mouse_y = -1.0f;
  bool m_mouse_down = false;
};
}  // namespace ff
