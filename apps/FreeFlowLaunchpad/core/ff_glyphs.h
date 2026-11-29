/* Copyright 2026 FreeFlow Launchpad
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Xbox controller button glyphs drawn with Dear ImGui's draw list, shared by the launcher and the
 * in-game menu of every core so a prompt always shows the real button instead of a word. Include
 * <imgui.h> first. Works with ImGui 1.89 to 1.93 (draw-list API only).
 *
 * Tokens: A B X Y LB RB LT RT VIEW MENU DPAD LS RS
 */

#pragma once

#include <cfloat>
#include <cstring>
#include <string>

namespace ff_glyph
{
inline ImU32 Rgba(int r, int g, int b, int a = 255)
{
  return IM_COL32(r, g, b, a);
}

inline float TextW(ImFont* font, float size, const char* text)
{
  ImFont* const used = font ? font : ImGui::GetFont();
  return used->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
}

/* Centered text, drawn twice one pixel apart for a bolder stroke. */
inline void CenteredText(ImDrawList* draw, ImFont* font, float size, ImVec2 centre, ImU32 colour,
                         const char* text, bool bold = true)
{
  const float w = TextW(font, size, text);
  const ImVec2 p{centre.x - w * 0.5f, centre.y - size * 0.5f};
  draw->AddText(font, size, p, colour, text);
  if (bold)
    draw->AddText(font, size, {p.x + size * 0.04f, p.y}, colour, text);
}

inline bool Is(const char* a, const char* b)
{
  return std::strcmp(a, b) == 0;
}

/* Width the glyph takes at height h. */
inline float Width(const char* token, float h)
{
  if (Is(token, "LB") || Is(token, "RB") || Is(token, "LT") || Is(token, "RT"))
    return h * 1.75f;
  return h;
}

/* Draws the glyph with its left edge at x and vertically centred on y. Returns its width. */
inline float Draw(ImDrawList* draw, ImFont* font, float x, float y, const char* token, float h)
{
  const float w = Width(token, h);
  const float r = h * 0.5f;
  const ImVec2 c{x + w * 0.5f, y};
  const ImU32 dark = Rgba(14, 14, 16);
  const ImU32 grey = Rgba(58, 58, 66);
  const ImU32 light = Rgba(226, 226, 232);

  if (Is(token, "A") || Is(token, "B") || Is(token, "X") || Is(token, "Y"))
  {
    ImU32 colour = Rgba(76, 190, 96);
    if (Is(token, "B"))
      colour = Rgba(232, 72, 78);
    else if (Is(token, "X"))
      colour = Rgba(64, 128, 240);
    else if (Is(token, "Y"))
      colour = Rgba(244, 196, 30);
    draw->AddCircleFilled(c, r, colour, 24);
    draw->AddCircle(c, r, Rgba(0, 0, 0, 120), 24, 1.5f);
    CenteredText(draw, font, h * 0.62f, {c.x, c.y + h * 0.02f}, dark, token);
  }
  else if (Is(token, "LB") || Is(token, "RB") || Is(token, "LT") || Is(token, "RT"))
  {
    const ImVec2 p0{x, y - r * 0.8f};
    const ImVec2 p1{x + w, y + r * 0.8f};
    draw->AddRectFilled(p0, p1, grey, h * 0.4f);
    draw->AddRect(p0, p1, Rgba(150, 150, 160), h * 0.4f, 0, 1.5f);
    CenteredText(draw, font, h * 0.5f, c, light, token);
  }
  else if (Is(token, "VIEW"))
  {
    draw->AddCircleFilled(c, r, grey, 24);
    draw->AddCircle(c, r, Rgba(150, 150, 160), 24, 1.5f);
    const float s = h * 0.17f;
    draw->AddRect({c.x - s * 1.6f, c.y - s * 0.6f}, {c.x + s * 0.6f, c.y + s * 1.6f}, light, 2.0f, 0,
                  1.6f);
    draw->AddRect({c.x - s * 0.6f, c.y - s * 1.6f}, {c.x + s * 1.6f, c.y + s * 0.6f}, light, 2.0f, 0,
                  1.6f);
  }
  else if (Is(token, "MENU"))
  {
    draw->AddCircleFilled(c, r, grey, 24);
    draw->AddCircle(c, r, Rgba(150, 150, 160), 24, 1.5f);
    const float s = h * 0.2f;
    for (int i = -1; i <= 1; ++i)
      draw->AddLine({c.x - s * 1.2f, c.y + i * s * 0.9f}, {c.x + s * 1.2f, c.y + i * s * 0.9f}, light,
                    1.8f);
  }
  else if (Is(token, "DPAD"))
  {
    const float arm = h * 0.34f;
    draw->AddRectFilled({c.x - arm * 0.5f, c.y - r * 0.92f}, {c.x + arm * 0.5f, c.y + r * 0.92f},
                        light, 3.0f);
    draw->AddRectFilled({c.x - r * 0.92f, c.y - arm * 0.5f}, {c.x + r * 0.92f, c.y + arm * 0.5f},
                        light, 3.0f);
    draw->AddCircleFilled(c, arm * 0.28f, grey, 12);
  }
  else if (Is(token, "LS") || Is(token, "RS"))
  {
    draw->AddCircleFilled(c, r, grey, 24);
    draw->AddCircle(c, r, Rgba(150, 150, 160), 24, 1.5f);
    draw->AddCircle(c, r * 0.58f, light, 16, 1.5f);
    CenteredText(draw, font, h * 0.4f, c, light, token[0] == 'L' ? "L" : "R", false);
  }
  else
  {
    draw->AddCircleFilled(c, r, grey, 24);
    CenteredText(draw, font, h * 0.5f, c, light, token);
  }
  return w;
}

/* A line of "[A] Play   [B] Back" with real glyphs. Everything outside brackets is text. Returns the
 * width used; when draw is null it only measures. */
inline float Hint(ImDrawList* draw, ImFont* font, float x, float y, float h, const char* text,
                  ImU32 colour)
{
  const float text_size = h * 0.78f;
  float cursor = x;
  const char* p = text;
  while (*p)
  {
    if (*p == '[')
    {
      const char* end = std::strchr(p, ']');
      if (end && end - p < 8)
      {
        const std::string token(p + 1, end);
        if (draw)
          Draw(draw, font, cursor, y, token.c_str(), h);
        cursor += Width(token.c_str(), h) + h * 0.22f;
        p = end + 1;
        continue;
      }
    }
    const char* next = p;
    while (*next && *next != '[')
      ++next;
    if (next == p)
      ++next;
    const std::string run(p, next);
    if (draw)
      draw->AddText(font, text_size, {cursor, y - text_size * 0.5f - h * 0.04f}, colour, run.c_str());
    cursor += TextW(font, text_size, run.c_str());
    p = next;
  }
  return cursor - x;
}
}  // namespace ff_glyph
