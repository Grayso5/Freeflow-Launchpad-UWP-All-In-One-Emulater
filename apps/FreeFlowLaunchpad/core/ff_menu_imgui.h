/* Copyright 2026 FreeFlow Launchpad
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Header-only drawing of the host's in-game menu (ff_menu) with Dear ImGui, shared by every core
 * so the menu looks the same whichever emulator draws it. Include <imgui.h> first. The core
 * calls ff_overlay::Draw from inside its own ImGui frame on its render thread.
 *
 * Works with ImGui 1.89 to 1.93: it uses only the draw-list API.
 */

#pragma once

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <vector>

#include "ff_core.h"
#include "ff_glyphs.h"

namespace ff_overlay
{
struct Row
{
  std::string label;
  std::string value;
  int flags = 0;
};

struct Model
{
  std::string title;
  std::string subtitle;
  std::vector<std::string> tabs;
  int active_tab = 0;
  std::vector<Row> rows;
  int selected = 0;
  std::string hint;
  std::string prompt;
  std::string toast;
  unsigned generation = 0;
};

inline const char* Text(const char* text)
{
  return text ? text : "";
}

/* Thread-safe holder: Show() on the host thread, Snapshot() on the render thread. */
class Holder
{
public:
  void Show(const ff_menu* menu)
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!menu)
    {
      m_visible = false;
      return;
    }
    Model& model = m_model;
    model.title = Text(menu->title);
    model.subtitle = Text(menu->subtitle);
    model.tabs.clear();
    for (int i = 0; i < menu->tab_count && menu->tabs; ++i)
      model.tabs.emplace_back(Text(menu->tabs[i]));
    model.active_tab = menu->active_tab;
    model.rows.clear();
    for (int i = 0; i < menu->row_count && menu->rows; ++i)
      model.rows.push_back({Text(menu->rows[i].label), Text(menu->rows[i].value), menu->rows[i].flags});
    model.selected = menu->selected;
    model.hint = Text(menu->hint);
    model.prompt = Text(menu->prompt);
    model.toast = Text(menu->toast);
    ++model.generation;
    m_visible = true;
  }

  bool Visible() const
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_visible;
  }

  bool Snapshot(Model* out) const
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_visible)
      return false;
    *out = m_model;
    return true;
  }

private:
  mutable std::mutex m_mutex;
  Model m_model;
  bool m_visible = false;
};

constexpr ImU32 kRed = IM_COL32(229, 32, 46, 255);
constexpr ImU32 kRedDeep = IM_COL32(150, 14, 28, 255);

inline float TextWidth(ImFont* font, float size, const std::string& text)
{
  return ff_glyph::TextW(font, size, text.c_str());
}

/* The FreeFlow mark: a red tile with a white flowing arrow. */
inline void LogoMark(ImDrawList* draw, ImVec2 p, float s)
{
  draw->AddRectFilledMultiColor(p, {p.x + s, p.y + s}, kRed, IM_COL32(255, 70, 70, 255), kRedDeep,
                                IM_COL32(190, 20, 34, 255));
  draw->AddRect(p, {p.x + s, p.y + s}, IM_COL32(255, 255, 255, 40), 0.0f, 0, 1.5f);
  const float u = s / 10.0f;
  draw->AddTriangleFilled({p.x + 4.4f * u, p.y + 2.2f * u}, {p.x + 4.4f * u, p.y + 7.8f * u},
                          {p.x + 8.6f * u, p.y + 5.0f * u}, IM_COL32(255, 255, 255, 255));
  // Three speed bars: the "flow".
  const float bar_y[3] = {3.4f, 4.5f, 5.6f};
  const float bar_w[3] = {2.4f, 3.0f, 2.4f};
  const int bar_a[3] = {255, 200, 145};
  for (int i = 0; i < 3; ++i)
    draw->AddRectFilled({p.x + (3.6f - bar_w[i]) * u, p.y + bar_y[i] * u},
                        {p.x + 3.6f * u, p.y + bar_y[i] * u + 0.62f * u}, IM_COL32(255, 255, 255, bar_a[i]));
}
inline void Toggle(ImDrawList* draw, float right, float cy, float h, bool on, bool selected)
{
  const float w = h * 1.9f;
  const ImVec2 p0{right - w, cy - h * 0.5f};
  const ImVec2 p1{right, cy + h * 0.5f};
  draw->AddRectFilled(p0, p1, on ? kRed : IM_COL32(58, 58, 66, 255), h * 0.5f);
  if (selected)
    draw->AddRect(p0, p1, IM_COL32(255, 255, 255, 200), h * 0.5f, 0, 2.0f);
  const float knob = h * 0.38f;
  draw->AddCircleFilled({on ? p1.x - h * 0.5f : p0.x + h * 0.5f, cy}, knob, IM_COL32(255, 255, 255, 255),
                        20);
}

inline void Arrow(ImDrawList* draw, ImVec2 c, float s, bool left, ImU32 col)
{
  if (left)
    draw->AddTriangleFilled({c.x + s * 0.5f, c.y - s}, {c.x + s * 0.5f, c.y + s}, {c.x - s * 0.6f, c.y}, col);
  else
    draw->AddTriangleFilled({c.x - s * 0.5f, c.y - s}, {c.x - s * 0.5f, c.y + s}, {c.x + s * 0.6f, c.y}, col);
}

/* Draws the whole menu with the draw-list API only, so no ImGui window state, focus or input is
 * touched; navigation stays entirely with the host. `scroll` persists between frames. */
inline void Draw(const Model& model, ImFont* font, float* scroll)
{
  ImGuiIO& io = ImGui::GetIO();
  const float width = io.DisplaySize.x;
  const float height = io.DisplaySize.y;
  if (width <= 0.0f || height <= 0.0f)
    return;

  const float unit = std::max(height / 1080.0f, 0.5f);
  const float body = 26.0f * unit;
  const float sm = 20.0f * unit;
  const float big = 38.0f * unit;

  ImDrawList* const draw = ImGui::GetForegroundDrawList();
  ImFont* const used = font ? font : ImGui::GetFont();

  draw->AddRectFilled({0.0f, 0.0f}, {width, height}, IM_COL32(0, 0, 0, 205));

  const float panel_w = std::min(width * 0.84f, 1360.0f * unit);
  const float panel_h = height * 0.86f;
  const ImVec2 p0{(width - panel_w) * 0.5f, (height - panel_h) * 0.5f};
  const ImVec2 p1{p0.x + panel_w, p0.y + panel_h};
  const float radius = 18.0f * unit;
  draw->AddRectFilled({p0.x - 3.0f, p0.y - 3.0f}, {p1.x + 3.0f, p1.y + 3.0f}, IM_COL32(229, 32, 46, 40),
                      radius + 3.0f);
  draw->AddRectFilled(p0, p1, IM_COL32(13, 13, 16, 252), radius);
  // Red glow along the top edge.
  draw->AddRectFilledMultiColor({p0.x, p0.y}, {p1.x, p0.y + 150.0f * unit}, IM_COL32(120, 10, 24, 150),
                                IM_COL32(60, 6, 14, 90), IM_COL32(13, 13, 16, 0), IM_COL32(13, 13, 16, 0));
  draw->AddRect(p0, p1, IM_COL32(229, 32, 46, 170), radius, 0, 2.0f * unit);

  const float pad = 36.0f * unit;
  float y = p0.y + pad * 0.8f;

  const float mark = big * 1.25f;
  LogoMark(draw, {p0.x + pad, y}, mark);
  const float title_x = p0.x + pad + mark + 16.0f * unit;
  draw->AddText(used, big, {title_x, y - 2.0f * unit}, IM_COL32(255, 255, 255, 255), model.title.c_str());
  draw->AddText(used, big, {title_x + 1.2f, y - 2.0f * unit}, IM_COL32(255, 255, 255, 255), model.title.c_str());
  if (!model.subtitle.empty())
    draw->AddText(used, sm, {title_x, y + big + 2.0f * unit}, IM_COL32(255, 120, 126, 255),
                  model.subtitle.c_str());
  y += mark + 24.0f * unit;

  if (!model.tabs.empty())
  {
    const float tab_h = body + 18.0f * unit;
    float x = p0.x + pad;
    ff_glyph::Draw(draw, used, x, y + tab_h * 0.5f, "LB", tab_h * 0.62f);
    x += ff_glyph::Width("LB", tab_h * 0.62f) + 12.0f * unit;
    for (int i = 0; i < static_cast<int>(model.tabs.size()); ++i)
    {
      const std::string& tab = model.tabs[i];
      const float w = TextWidth(used, body, tab) + 38.0f * unit;
      const bool active = i == model.active_tab;
      if (active)
        draw->AddRectFilledMultiColor({x, y}, {x + w, y + tab_h}, kRed, IM_COL32(255, 60, 66, 255),
                                      IM_COL32(190, 18, 34, 255), kRedDeep);
      else
        draw->AddRectFilled({x, y}, {x + w, y + tab_h}, IM_COL32(28, 28, 34, 255), tab_h * 0.5f);
      draw->AddText(used, body, {x + 19.0f * unit, y + 9.0f * unit},
                    active ? IM_COL32(255, 255, 255, 255) : IM_COL32(170, 170, 180, 255), tab.c_str());
      x += w + 10.0f * unit;
    }
    ff_glyph::Draw(draw, used, x + 4.0f * unit, y + tab_h * 0.5f, "RB", tab_h * 0.62f);
    y += tab_h + 18.0f * unit;
  }

  const float hint_h = 34.0f * unit;
  const float list_top = y;
  const float list_bottom = p1.y - pad * 0.7f - hint_h - 14.0f * unit;
  const float row_h = body + 24.0f * unit;
  const float header_h = sm + 30.0f * unit;

  float content = 0.0f;
  float selected_top = 0.0f;
  float selected_bottom = 0.0f;
  for (int i = 0; i < static_cast<int>(model.rows.size()); ++i)
  {
    const float h = (model.rows[i].flags & FF_ROW_HEADER) ? header_h : row_h;
    if (i == model.selected)
    {
      selected_top = content;
      selected_bottom = content + h;
    }
    content += h;
  }
  const float view = list_bottom - list_top;
  float offset = scroll ? *scroll : 0.0f;
  if (selected_top - offset < 0.0f)
    offset = std::max(0.0f, selected_top - header_h);
  if (selected_bottom - offset > view)
    offset = selected_bottom - view;
  offset = std::clamp(offset, 0.0f, std::max(0.0f, content - view));
  if (scroll)
    *scroll = offset;

  const float left = p0.x + pad;
  const float right = p1.x - pad - 14.0f * unit;
  draw->PushClipRect({p0.x, list_top}, {p1.x, list_bottom}, true);
  float row_y = list_top - offset;
  for (int i = 0; i < static_cast<int>(model.rows.size()); ++i)
  {
    const Row& row = model.rows[i];
    if (row.flags & FF_ROW_HEADER)
    {
      if (row_y + header_h > list_top && row_y < list_bottom)
      {
        const float ty = row_y + header_h - sm - 8.0f * unit;
        draw->AddRectFilled({left, ty + 3.0f * unit}, {left + 5.0f * unit, ty + sm - 1.0f * unit}, kRed, 2.0f);
        draw->AddText(used, sm, {left + 14.0f * unit, ty}, IM_COL32(255, 112, 120, 255), row.label.c_str());
        const float tw = TextWidth(used, sm, row.label);
        draw->AddLine({left + 24.0f * unit + tw, ty + sm * 0.55f}, {right, ty + sm * 0.55f},
                      IM_COL32(60, 26, 32, 255), 1.5f);
      }
      row_y += header_h;
      continue;
    }
    if (row_y + row_h > list_top && row_y < list_bottom)
    {
      const bool selected = i == model.selected;
      const float cy = row_y + row_h * 0.5f;
      if (selected)
      {
        draw->AddRectFilledMultiColor({left - 14.0f * unit, row_y + 2.0f * unit},
                                      {right + 12.0f * unit, row_y + row_h - 2.0f * unit},
                                      IM_COL32(229, 32, 46, 235), IM_COL32(120, 14, 26, 200),
                                      IM_COL32(100, 10, 22, 200), IM_COL32(190, 22, 38, 235));
        draw->AddRectFilled({left - 14.0f * unit, row_y + 2.0f * unit},
                            {left - 8.0f * unit, row_y + row_h - 2.0f * unit}, IM_COL32(255, 255, 255, 255));
      }
      ImU32 colour = selected ? IM_COL32(255, 255, 255, 255) : IM_COL32(222, 222, 230, 255);
      if (row.flags & FF_ROW_DISABLED)
        colour = IM_COL32(110, 110, 120, 255);
      else if ((row.flags & FF_ROW_DANGER) && !selected)
        colour = IM_COL32(255, 112, 118, 255);
      draw->AddText(used, body, {left + 6.0f * unit, cy - body * 0.5f - 1.0f * unit}, colour, row.label.c_str());

      if (!row.value.empty())
      {
        const float rh = body * 0.95f;
        if (row.value == "On" || row.value == "Off")
        {
          Toggle(draw, right, cy, rh, row.value == "On", selected);
        }
        else
        {
          const float vw = TextWidth(used, body, row.value);
          float vx = right - vw;
          if (selected)
          {
            Arrow(draw, {right + 2.0f * unit, cy}, body * 0.32f, false, IM_COL32(255, 255, 255, 220));
            vx -= body * 0.9f;
            Arrow(draw, {vx - body * 0.4f, cy}, body * 0.32f, true, IM_COL32(255, 255, 255, 220));
            vx += body * 0.0f;
          }
          const bool chip = row.value == "Unbound" || row.value == "Custom" || row.value.size() <= 18;
          if (chip && !selected)
          {
            draw->AddRectFilled({vx - 14.0f * unit, cy - body * 0.62f}, {vx + vw + 14.0f * unit, cy + body * 0.62f},
                                IM_COL32(30, 30, 36, 255), body * 0.62f);
          }
          draw->AddText(used, body, {vx, cy - body * 0.5f - 1.0f * unit},
                        selected ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 138, 144, 255), row.value.c_str());
        }
      }
    }
    row_y += row_h;
  }
  draw->PopClipRect();

  if (content > view && view > 0.0f)
  {
    const float bar_x = p1.x - 16.0f * unit;
    const float bar_h = std::max(view * view / content, 34.0f * unit);
    const float bar_y = list_top + (view - bar_h) * (offset / (content - view));
    draw->AddRectFilled({bar_x, list_top}, {bar_x + 5.0f * unit, list_bottom}, IM_COL32(34, 34, 40, 255), 3.0f);
    draw->AddRectFilled({bar_x, bar_y}, {bar_x + 5.0f * unit, bar_y + bar_h}, kRed, 3.0f);
  }

  const float hint_y = p1.y - pad * 0.7f - hint_h * 0.5f;
  draw->AddLine({left, hint_y - hint_h * 0.8f}, {right + 12.0f * unit, hint_y - hint_h * 0.8f},
                IM_COL32(52, 24, 30, 255), 1.5f);
  ff_glyph::Hint(draw, used, left, hint_y, hint_h * 0.82f, model.hint.c_str(), IM_COL32(176, 176, 186, 255));
  if (!model.toast.empty())
  {
    const float w = TextWidth(used, sm, model.toast);
    const float bx = right - w - 28.0f * unit;
    draw->AddRectFilled({bx, hint_y - sm * 0.9f}, {right + 12.0f * unit, hint_y + sm * 0.9f},
                        IM_COL32(28, 90, 48, 255), sm * 0.9f);
    draw->AddText(used, sm, {bx + 14.0f * unit, hint_y - sm * 0.5f}, IM_COL32(255, 255, 255, 255),
                  model.toast.c_str());
  }

  if (!model.prompt.empty())
  {
    draw->AddRectFilled(p0, p1, IM_COL32(0, 0, 0, 175), radius);
    const float w = std::min(panel_w * 0.8f, TextWidth(used, body * 1.15f, model.prompt) + 140.0f * unit);
    const float h = body * 4.2f;
    const ImVec2 m0{(width - w) * 0.5f, (height - h) * 0.5f};
    draw->AddRectFilled(m0, {m0.x + w, m0.y + h}, IM_COL32(22, 22, 27, 255), 16.0f * unit);
    draw->AddRect(m0, {m0.x + w, m0.y + h}, kRed, 16.0f * unit, 0, 3.0f * unit);
    const float tw = TextWidth(used, body * 1.15f, model.prompt);
    draw->AddText(used, body * 1.15f, {m0.x + (w - tw) * 0.5f, m0.y + h * 0.5f - body * 0.58f},
                  IM_COL32(255, 255, 255, 255), model.prompt.c_str());
  }
}
}  // namespace ff_overlay
