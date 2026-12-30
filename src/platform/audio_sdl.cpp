#include "platform/audio_sdl.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <map>
#include <string>
#include <utility>

#include <SDL2/SDL.h>

#include "core/logging.h"

namespace gb::platform {
namespace {
constexpr int kRate = 48000;
constexpr double kTau = 6.283185307179586;
constexpr int kMoveHz[] = {784, 806, 764};
constexpr int kMoveVariants = std::size(kMoveHz);

// Share note boundaries with the cold-start path so it can join the
// ascending D major arpeggio on a clean attack partway through a fade.
struct LaunchNote { int hz, ms; };
constexpr LaunchNote kLaunch[] = {{587, 30}, {740, 30}, {880, 32}, {1175, 76}};

const auto& Clips() {
  static const auto clips = [] {
    std::map<std::pair<MenuCue, int>, std::vector<std::int16_t>> bank;
    for (auto cue : {MenuCue::Move, MenuCue::Open, MenuCue::Back, MenuCue::Toggle,
                     MenuCue::Reward, MenuCue::Unavailable, MenuCue::Launch}) {
      const int count = cue == MenuCue::Move ? kMoveVariants : 1;
      for (int i = 0; i < count; ++i)
        bank.emplace(std::pair{cue, i}, SynthesizeMenuCue(cue, i));
    }
    return bank;
  }();
  return clips;
}
}  // namespace

std::vector<std::int16_t> SynthesizeMenuCue(MenuCue cue, int variation) {
  std::vector<std::int16_t> pcm;
  // A short pluck with a soft second harmonic and a tiny pitch bend.
  // Start and finish at zero, including the joins between notes.
  const auto note = [&](double hz, int ms, double bend, int level = 4800) {
    const int length = ms * (kRate / 1000);
    double phase = 0;
    for (int i = 0; i < length; ++i) {
      const double t = static_cast<double>(i) / (length - 1);
      const double envelope = std::min(1., i / 96.) * (1 - t) * (1 - t);
      pcm.push_back(static_cast<std::int16_t>(level * envelope *
          (std::sin(phase) + 0.18 * std::sin(2 * phase))));
      phase += kTau * (hz + bend * t) / kRate;
    }
  };
  switch (cue) {
    case MenuCue::Move:
      note(kMoveHz[std::max(0, variation) % kMoveVariants], 38, 144, 3250);
      break;
    case MenuCue::Open: note(659, 46, 32); note(988, 86, 40); break;
    case MenuCue::Back: note(659, 42, -36); note(494, 74, -45); break;
    case MenuCue::Toggle: note(880, 66, 230); break;
    case MenuCue::Reward: note(784, 46, 0); note(988, 46, 0); note(1319, 116, 12); break;
    case MenuCue::Unavailable: note(330, 94, -105, 3900); break;
    case MenuCue::Launch:
      for (const auto& tone : kLaunch) note(tone.hz, tone.ms, 18, 4200);
      break;
  }
  return pcm;
}

MenuAudio::~MenuAudio() { Close(); }

// On a handheld the first connection to the audio server may take hundreds
// of milliseconds. Never hold the navigation thread or replay a stale cue.
void MenuAudio::Prepare() {
  if (device_ || opening_.valid()) return;
  opening_ = std::async(std::launch::async, []() -> std::uint32_t {
    // The framebuffer presenter polls evdev, so it cannot consume SDL_QUIT
    // events. Keep the normal systemd SIGTERM behavior in audio-only mode.
    if (!SDL_WasInit(SDL_INIT_VIDEO)) SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    const bool initialized = SDL_InitSubSystem(SDL_INIT_AUDIO) == 0;
    SDL_AudioSpec spec{};
    spec.freq = kRate;
    spec.format = AUDIO_S16SYS;
    spec.channels = 1;
    spec.samples = 512;
    auto id = initialized ? SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0) : 0;
    // On a cold boot PipeWire's Pulse socket can accept connections before
    // WirePlumber has attached the speakers. Retry on this worker only.
    const auto* driver = initialized ? SDL_GetCurrentAudioDriver() : nullptr;
    if (!id && driver && std::string(driver) == "pulseaudio") {
      for (int delay : {250, 500, 750}) {
        SDL_Delay(delay);
        id = SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0);
        if (id) break;
      }
    }
    if (!id) {
      core::Log(core::LogLevel::Warn, std::string("Menu audio unavailable: ") + SDL_GetError());
      if (initialized) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    } else {
      // Synthesize once on the opening thread, never on a navigation frame.
      Clips();
    }
    return id;
  });
}

bool MenuAudio::Opening() const {
  return opening_.valid() && opening_.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

bool MenuAudio::Play(MenuCue cue, std::uint64_t now) {
  if (now < retry_after_) return false;
  if (cue != MenuCue::Move) move_variation_ = -1;
  else if (now - last_use_ > 500) move_variation_ = 0;
  else move_variation_ = (move_variation_ + 1) % kMoveVariants;
  last_use_ = now;
  pending_ = cue;
  Prepare();
  return Opening() || QueuePending(now);
}

bool MenuAudio::QueuePending(std::uint64_t now) {
  const MenuCue cue = *pending_;
  pending_.reset();
  if (!device_) {
    device_ = opening_.get();
    if (!device_) {
      retry_after_ = now + 10000;
      return false;
    }
  }
  const auto& samples = Clips().at({cue, std::max(0, move_variation_)});
  std::size_t offset = 0;
  if (cue == MenuCue::Launch) {
    // The hand-off has a fixed deadline. Skip notes already missed while
    // opening the device rather than holding up the game to finish playback.
    auto elapsed = now - last_use_;
    for (const auto& tone : kLaunch) {
      if (elapsed < static_cast<std::uint64_t>(tone.ms)) break;
      elapsed -= tone.ms;
      offset += tone.ms * (kRate / 1000);
    }
    if (offset == samples.size()) return false;
  }
  // Do not build up a backlog during fast d-pad repeats.
  SDL_ClearQueuedAudio(device_);
  if (SDL_QueueAudio(device_, samples.data() + offset, (samples.size() - offset) * sizeof(samples[0])) != 0) {
    Close();
    retry_after_ = now + 10000;
    return false;
  }
  SDL_PauseAudioDevice(device_, 0);
  playing_ = true;
  return true;
}

int MenuAudio::Update(std::uint64_t now, int wait_ms) {
  if (!device_ && !opening_.valid()) return wait_ms;
  if (!last_use_) last_use_ = now;
  if (pending_) {
    if (now - last_use_ > 350) pending_.reset();
    else if (Opening()) return std::min(10, wait_ms);
    else {
      QueuePending(now);
      return wait_ms;
    }
  }
  // SDL can continue writing silence to PipeWire even when paused. Allow the
  // DAC to suspend between sessions while keeping rapid navigation responsive.
  if (now - last_use_ >= 4000 && !Opening()) {
    Close();
    return wait_ms;
  }
  if (playing_ && SDL_GetQueuedAudioSize(device_) == 0) {
    SDL_PauseAudioDevice(device_, 1);
    playing_ = false;
  }
  return wait_ms;
}

void MenuAudio::Close() {
  if (opening_.valid()) device_ = opening_.get();
  if (device_) {
    SDL_CloseAudioDevice(device_);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }
  playing_ = false;
  pending_.reset();
  move_variation_ = -1;
  last_use_ = 0;
  device_ = 0;
  retry_after_ = 0;
}

}  // namespace gb::platform
