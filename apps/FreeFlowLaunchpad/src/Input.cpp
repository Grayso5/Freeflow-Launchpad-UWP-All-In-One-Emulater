// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Input.h"

#include <windows.h>

#include <chrono>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Gaming.Input.h>

#include "Log.h"

namespace ff
{
namespace
{
constexpr double kRepeatDelay = 0.42;
constexpr double kRepeatRate = 0.11;
constexpr float kStickDeadzone = 0.55f;
}  // namespace

void Input::SetKey(int virtual_key, bool down)
{
  if (virtual_key >= 0 && virtual_key < 256)
    m_keys[virtual_key] = down;
}

bool Input::IsDown(int virtual_key) const
{
  return virtual_key >= 0 && virtual_key < 256 && m_keys[virtual_key];
}

void Input::SetPointer(float x, float y, bool down)
{
  m_mouse_x = x;
  m_mouse_y = y;
  m_mouse_down = down;
}

void Input::Poll()
{
  m_now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  m_pad = {};
  using namespace winrt::Windows::Gaming::Input;
  try
  {
    const auto pads = Gamepad::Gamepads();
    if (pads.Size() == 0)
      return;

    const GamepadReading reading = pads.GetAt(0).GetCurrentReading();
    const auto pressed = [&reading](GamepadButtons button) {
      return (reading.Buttons & button) == button;
    };
    m_pad.up = pressed(GamepadButtons::DPadUp) || reading.LeftThumbstickY > kStickDeadzone;
    m_pad.down = pressed(GamepadButtons::DPadDown) || reading.LeftThumbstickY < -kStickDeadzone;
    m_pad.left = pressed(GamepadButtons::DPadLeft) || reading.LeftThumbstickX < -kStickDeadzone;
    m_pad.right = pressed(GamepadButtons::DPadRight) || reading.LeftThumbstickX > kStickDeadzone;
    m_pad.accept = pressed(GamepadButtons::A);
    m_pad.back = pressed(GamepadButtons::B);
    m_pad.favorite = pressed(GamepadButtons::X);
    m_pad.rescan = pressed(GamepadButtons::Y);
    m_pad.search = pressed(GamepadButtons::View);
    m_pad.menu = pressed(GamepadButtons::Menu);
    m_pad.prev_tab = pressed(GamepadButtons::LeftShoulder);
    m_pad.next_tab = pressed(GamepadButtons::RightShoulder);
    m_pad.page_up = reading.LeftTrigger > 0.6;
    m_pad.page_down = reading.RightTrigger > 0.6;
  }
  catch (winrt::hresult_error const& failure)
  {
    LogInfo("gamepad read failed: %s", winrt::to_string(failure.message()).c_str());
  }
}

Input::Held Input::Sample() const
{
  Held held;
  held.up = m_pad.up || m_keys[VK_UP];
  held.down = m_pad.down || m_keys[VK_DOWN];
  held.left = m_pad.left || m_keys[VK_LEFT];
  held.right = m_pad.right || m_keys[VK_RIGHT];
  held.accept = m_pad.accept || m_keys[VK_RETURN] || m_keys[VK_SPACE];
  held.back = m_pad.back || m_keys[VK_ESCAPE] || m_keys[VK_BACK];
  held.favorite = m_pad.favorite || m_keys['F'];
  held.rescan = m_pad.rescan || m_keys['R'];
  held.search = m_pad.search || m_keys['S'];
  held.menu = m_pad.menu || m_keys['M'];
  held.prev_tab = m_pad.prev_tab || m_keys['Q'];
  held.next_tab = m_pad.next_tab || m_keys[VK_TAB];
  held.page_up = m_pad.page_up || m_keys[VK_PRIOR];
  held.page_down = m_pad.page_down || m_keys[VK_NEXT];
  return held;
}

bool Input::Edge(bool held, bool& previous)
{
  const bool fired = held && !previous;
  previous = held;
  return fired;
}

Nav Input::Read()
{
  const Held held = Sample();
  Nav nav;

  if (held.left && !held.right)
  {
    if (!m_repeat_left.was_held)
    {
      nav.dx = -1;
      m_repeat_left.next = m_now + kRepeatDelay;
      m_repeat_left.was_held = true;
    }
    else if (m_now >= m_repeat_left.next)
    {
      nav.dx = -1;
      m_repeat_left.next = m_now + kRepeatRate;
    }
  }
  else
  {
    m_repeat_left.was_held = false;
  }

  if (held.right && !held.left)
  {
    if (!m_repeat_right.was_held)
    {
      nav.dx = 1;
      m_repeat_right.next = m_now + kRepeatDelay;
      m_repeat_right.was_held = true;
    }
    else if (m_now >= m_repeat_right.next)
    {
      nav.dx = 1;
      m_repeat_right.next = m_now + kRepeatRate;
    }
  }
  else
  {
    m_repeat_right.was_held = false;
  }

  if (held.up && !held.down)
  {
    if (!m_repeat_up.was_held)
    {
      nav.dy = -1;
      m_repeat_up.next = m_now + kRepeatDelay;
      m_repeat_up.was_held = true;
    }
    else if (m_now >= m_repeat_up.next)
    {
      nav.dy = -1;
      m_repeat_up.next = m_now + kRepeatRate;
    }
  }
  else
  {
    m_repeat_up.was_held = false;
  }

  if (held.down && !held.up)
  {
    if (!m_repeat_down.was_held)
    {
      nav.dy = 1;
      m_repeat_down.next = m_now + kRepeatDelay;
      m_repeat_down.was_held = true;
    }
    else if (m_now >= m_repeat_down.next)
    {
      nav.dy = 1;
      m_repeat_down.next = m_now + kRepeatRate;
    }
  }
  else
  {
    m_repeat_down.was_held = false;
  }
  nav.accept = Edge(held.accept, m_previous.accept);
  nav.back = Edge(held.back, m_previous.back);
  nav.favorite = Edge(held.favorite, m_previous.favorite);
  nav.rescan = Edge(held.rescan, m_previous.rescan);
  nav.search = Edge(held.search, m_previous.search);
  nav.menu = Edge(held.menu, m_previous.menu);
  nav.prev_tab = Edge(held.prev_tab, m_previous.prev_tab);
  nav.next_tab = Edge(held.next_tab, m_previous.next_tab);
  if (Edge(held.page_up, m_previous.page_up))
    nav.page = -1;
  if (Edge(held.page_down, m_previous.page_down))
    nav.page = 1;
  return nav;
}

ff_input Input::Snapshot()
{
  ff_input out{};
  using namespace winrt::Windows::Gaming::Input;
  try
  {
    const auto pads = Gamepad::Gamepads();
    if (pads.Size() == 0)
      return out;
    const GamepadReading r = pads.GetAt(0).GetCurrentReading();
    const auto down = [&r](GamepadButtons b) { return (r.Buttons & b) == b; };
    const auto set = [&out](bool on, unsigned bit) {
      if (on)
        out.buttons |= bit;
    };
    set(down(GamepadButtons::A), FF_BUTTON_A);
    set(down(GamepadButtons::B), FF_BUTTON_B);
    set(down(GamepadButtons::X), FF_BUTTON_X);
    set(down(GamepadButtons::Y), FF_BUTTON_Y);
    set(down(GamepadButtons::DPadUp), FF_BUTTON_DPAD_UP);
    set(down(GamepadButtons::DPadDown), FF_BUTTON_DPAD_DOWN);
    set(down(GamepadButtons::DPadLeft), FF_BUTTON_DPAD_LEFT);
    set(down(GamepadButtons::DPadRight), FF_BUTTON_DPAD_RIGHT);
    set(down(GamepadButtons::Menu), FF_BUTTON_START);
    set(down(GamepadButtons::View), FF_BUTTON_BACK);
    set(down(GamepadButtons::LeftShoulder), FF_BUTTON_LEFT_SHOULDER);
    set(down(GamepadButtons::RightShoulder), FF_BUTTON_RIGHT_SHOULDER);
    set(down(GamepadButtons::LeftThumbstick), FF_BUTTON_LEFT_STICK);
    set(down(GamepadButtons::RightThumbstick), FF_BUTTON_RIGHT_STICK);
    out.left_x = static_cast<float>(r.LeftThumbstickX);
    out.left_y = static_cast<float>(r.LeftThumbstickY);
    out.right_x = static_cast<float>(r.RightThumbstickX);
    out.right_y = static_cast<float>(r.RightThumbstickY);
    out.left_trigger = static_cast<float>(r.LeftTrigger);
    out.right_trigger = static_cast<float>(r.RightTrigger);
  }
  catch (winrt::hresult_error const&)
  {
  }
  return out;
}

void Input::Reset()
{
  m_previous = {};
  m_repeat_up = {};
  m_repeat_down = {};
  m_repeat_left = {};
  m_repeat_right = {};
}
}  // namespace ff
