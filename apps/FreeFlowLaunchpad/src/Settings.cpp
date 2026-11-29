// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Settings.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "Common.h"

namespace ff
{
namespace
{
constexpr size_t kRecentLimit = 40;

std::vector<std::string> Split(std::string_view line, char separator)
{
  std::vector<std::string> parts;
  size_t start = 0;
  while (true)
  {
    const size_t end = line.find(separator, start);
    if (end == std::string_view::npos)
    {
      parts.emplace_back(line.substr(start));
      return parts;
    }
    parts.emplace_back(line.substr(start, end - start));
    start = end + 1;
  }
}

std::int64_t Now()
{
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}
}  // namespace

bool Settings::Load(std::wstring const& path)
{
  std::ifstream file(std::filesystem::path(path), std::ios::binary);
  if (!file)
    return false;

  for (std::string line; std::getline(file, line);)
  {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;

    const auto fields = Split(line, '\t');
    if (fields.size() < 2)
      continue;

    if (fields[0] == "favorite")
    {
      m_favorites.push_back(fields[1]);
    }
    else if (fields[0] == "recent")
    {
      RecentEntry entry;
      entry.id = fields[1];
      entry.when = fields.size() > 2 ? std::atoll(fields[2].c_str()) : 0;
      m_recent.push_back(std::move(entry));
    }
    else if (fields[0] == "flag" && fields.size() > 2)
    {
      m_flags[fields[1]] = fields[2] == "1";
    }
    else if (fields[0] == "title" && fields.size() > 2)
    {
      m_titles[fields[1]] = fields[2];
    }
    else if (fields[0] == "source" && fields.size() >= 5)
    {
      RomSource source;
      source.kind = SourceKind::Picked;
      source.token = fields[1];
      source.root = fields[2];
      source.label = fields[3];
      source.id = fields[4];
      m_picked.push_back(std::move(source));
    }
  }
  return true;
}

bool Settings::Save(std::wstring const& path) const
{
  std::ofstream file(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
  if (!file)
    return false;

  file << "version\t1\n";
  for (const auto& [name, value] : m_flags)
    file << "flag\t" << name << '\t' << (value ? 1 : 0) << '\n';
  for (const auto& id : m_favorites)
    file << "favorite\t" << id << '\n';
  for (const auto& entry : m_recent)
    file << "recent\t" << entry.id << '\t' << entry.when << '\n';
  for (const auto& [id, title] : m_titles)
    file << "title\t" << id << '\t' << title << '\n';
  for (const auto& source : m_picked)
    file << "source\t" << source.token << '\t' << source.root << '\t' << source.label << '\t'
         << source.id << '\n';
  return true;
}

bool Settings::Flag(std::string const& name, bool fallback) const
{
  const auto found = m_flags.find(name);
  return found == m_flags.end() ? fallback : found->second;
}

void Settings::SetFlag(std::string const& name, bool value)
{
  m_flags[name] = value;
}

bool Settings::IsFavorite(std::string_view id) const
{
  return std::find(m_favorites.begin(), m_favorites.end(), id) != m_favorites.end();
}

void Settings::ToggleFavorite(std::string_view id)
{
  const auto found = std::find(m_favorites.begin(), m_favorites.end(), id);
  if (found == m_favorites.end())
    m_favorites.emplace_back(id);
  else
    m_favorites.erase(found);
}

void Settings::MarkPlayed(std::string_view id)
{
  m_recent.erase(std::remove_if(m_recent.begin(), m_recent.end(),
                                [id](RecentEntry const& entry) { return entry.id == id; }),
                 m_recent.end());
  m_recent.insert(m_recent.begin(), RecentEntry{std::string(id), Now()});
  if (m_recent.size() > kRecentLimit)
    m_recent.resize(kRecentLimit);
}

int Settings::RecentRank(std::string_view id) const
{
  for (size_t i = 0; i < m_recent.size(); ++i)
  {
    if (m_recent[i].id == id)
      return static_cast<int>(i);
  }
  return -1;
}

std::string Settings::TitleFor(std::string_view id, std::string const& fallback) const
{
  const auto found = m_titles.find(std::string(id));
  return found == m_titles.end() ? fallback : found->second;
}

void Settings::SetTitle(std::string_view id, std::string title)
{
  if (title.empty())
    m_titles.erase(std::string(id));
  else
    m_titles[std::string(id)] = std::move(title);
}

void Settings::AddPickedSource(RomSource source)
{
  m_picked.erase(std::remove_if(m_picked.begin(), m_picked.end(),
                                [&source](RomSource const& other) { return other.id == source.id; }),
                 m_picked.end());
  m_picked.push_back(std::move(source));
}

void Settings::RemovePickedSource(std::string_view id)
{
  m_picked.erase(std::remove_if(m_picked.begin(), m_picked.end(),
                                [id](RomSource const& source) { return source.id == id; }),
                 m_picked.end());
}
}  // namespace ff
