// Copyright 2026 FreeFlow Launchpad
// SPDX-License-Identifier: GPL-3.0-or-later
//
// XAudio2 output for the retro frontend. The core's own sample rate is used for the source voice
// (XAudio2 resamples to the device), and the amount of queued audio paces the emulation thread, so
// games run at their real speed and the sound never crackles from under- or over-runs.

#pragma once

#include <cstdint>
#include <vector>

#include <wrl/client.h>
#include <xaudio2.h>

namespace ffretro
{
class Audio
{
public:
  bool Initialize(double sample_rate);
  void Shutdown();

  // Emulator thread. Interleaved stereo frames.
  void Push(std::int16_t const* samples, size_t frames);
  // Sends whatever was collected this video frame to the voice.
  void Flush();
  // Milliseconds of sound queued on the voice; -1 when there is no audio device.
  double QueuedMs() const;
  bool Active() const { return m_voice != nullptr; }

  void SetVolume(float volume);
  void SetMuted(bool muted) { m_muted = muted; }
  // Drops queued sound, for example when the game is paused or a state is loaded.
  void Clear();

  // Logged at game start so "no sound on Xbox" reports can be checked.
  float peak = 0.0f;
  std::uint64_t frames_pushed = 0;

private:
  static constexpr int kBuffers = 48;

  Microsoft::WRL::ComPtr<IXAudio2> m_xaudio;
  IXAudio2MasteringVoice* m_master = nullptr;
  IXAudio2SourceVoice* m_voice = nullptr;
  double m_rate = 48000.0;
  std::vector<std::int16_t> m_staging;
  std::vector<std::int16_t> m_buffers[kBuffers];
  size_t m_buffer_frames[kBuffers] = {};
  std::uint64_t m_submitted = 0;
  bool m_muted = false;
};
}  // namespace ffretro
