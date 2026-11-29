// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Audio.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ffretro
{
bool Audio::Initialize(double sample_rate)
{
  Shutdown();
  m_rate = std::clamp(sample_rate > 1000.0 ? sample_rate : 44100.0, 8000.0, 192000.0);
  if (FAILED(XAudio2Create(&m_xaudio, 0, XAUDIO2_DEFAULT_PROCESSOR)))
    return false;
  if (FAILED(m_xaudio->CreateMasteringVoice(&m_master)))
  {
    Shutdown();
    return false;
  }
  WAVEFORMATEX format{};
  format.wFormatTag = WAVE_FORMAT_PCM;
  format.nChannels = 2;
  format.nSamplesPerSec = static_cast<DWORD>(std::lround(m_rate));
  format.wBitsPerSample = 16;
  format.nBlockAlign = 4;
  format.nAvgBytesPerSec = format.nSamplesPerSec * 4;
  if (FAILED(m_xaudio->CreateSourceVoice(&m_voice, &format, 0, 4.0f)))
  {
    Shutdown();
    return false;
  }
  m_voice->Start();
  return true;
}

void Audio::Shutdown()
{
  if (m_voice)
  {
    m_voice->Stop();
    m_voice->FlushSourceBuffers();
    m_voice->DestroyVoice();
    m_voice = nullptr;
  }
  if (m_master)
  {
    m_master->DestroyVoice();
    m_master = nullptr;
  }
  m_xaudio.Reset();
  m_staging.clear();
  m_submitted = 0;
}

void Audio::Push(std::int16_t const* samples, size_t frames)
{
  if (!samples || frames == 0)
    return;
  frames_pushed += frames;
  for (size_t i = 0; i < frames * 2; i += 64)
    peak = std::max(peak, std::abs(samples[i]) / 32768.0f);
  m_staging.insert(m_staging.end(), samples, samples + frames * 2);
}

void Audio::Flush()
{
  if (!m_voice || m_staging.empty())
  {
    m_staging.clear();
    return;
  }
  XAUDIO2_VOICE_STATE state{};
  m_voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
  if (state.BuffersQueued >= kBuffers - 1 || m_muted)
  {
    // Every buffer is still playing (should not happen with pacing on), or the sound is muted.
    m_staging.clear();
    return;
  }
  const int slot = static_cast<int>(m_submitted % kBuffers);
  m_buffers[slot].swap(m_staging);
  m_staging.clear();
  m_buffer_frames[slot] = m_buffers[slot].size() / 2;

  XAUDIO2_BUFFER buffer{};
  buffer.AudioBytes = static_cast<UINT32>(m_buffers[slot].size() * sizeof(std::int16_t));
  buffer.pAudioData = reinterpret_cast<const BYTE*>(m_buffers[slot].data());
  if (SUCCEEDED(m_voice->SubmitSourceBuffer(&buffer)))
    ++m_submitted;
}

double Audio::QueuedMs() const
{
  if (!m_voice)
    return -1.0;
  XAUDIO2_VOICE_STATE state{};
  m_voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
  size_t frames = 0;
  // The queued buffers are the most recently submitted ones.
  for (UINT32 i = 0; i < state.BuffersQueued && i < m_submitted; ++i)
    frames += m_buffer_frames[(m_submitted - 1 - i) % kBuffers];
  return frames * 1000.0 / m_rate;
}

void Audio::SetVolume(float volume)
{
  if (m_voice)
    m_voice->SetVolume(std::clamp(volume, 0.0f, 1.0f));
}

void Audio::Clear()
{
  m_staging.clear();
  if (m_voice)
    m_voice->FlushSourceBuffers();
}
}  // namespace ffretro
