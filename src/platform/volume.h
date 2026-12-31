#pragma once

#include <filesystem>
#include <future>

namespace gb::platform {

// Mixer operations return the mapped PCM percentage, or -1 on failure.
int ReadPcmVolume();
int AdjustPcmVolume(bool up, const std::filesystem::path& state_file);

// Restore a valid saved value or the 90% handheld default. Retry if ALSA isn't ready.
bool RestorePcmVolume(const std::filesystem::path& state_file);

// A running PulseAudio/PipeWire server may reset PCM after ALSA startup.
// Returns an invalid future on systems without a user audio server.
std::future<void> WaitForAudioOutput();

}  // namespace gb::platform
