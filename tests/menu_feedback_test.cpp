#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <signal.h>
#include <unistd.h>

#include <SDL2/SDL.h>

#include "core/settings.h"
#include "platform/audio_sdl.h"
#include "ui/menu_motion.h"
#include "ui/widgets/list.h"

namespace {
int failures = 0;
void Expect(bool ok, const char* message) {
  if (!ok) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}
}  // namespace

int main() {
  using namespace gb;
  using platform::MenuCue;
  using Effect = ui::MenuMotion::Effect;
  const auto theme = render::DefaultTheme();
  render::Surface240 canvas;
  ui::MenuMotion motion;
  Expect(motion.WaitMs(100, 250) == 250, "no idle frame pump");
  const auto list = [&](const render::Theme& frame) {
    canvas.Clear(frame.bg);
    ui::widgets::DrawList(canvas, 16, 40, 208, 66, 22, {"Nest", "Browse", "Tools"}, 1, frame);
  };
  motion.Start(Effect::Focus, 0, 100, canvas);
  list(motion.Frame(theme, 125));
  Expect(canvas.Pixels()[56 * 240 + 16] == theme.accent &&
         canvas.Pixels()[78 * 240 + 16] != theme.accent, "highlight travels between rows");
  Expect(motion.WaitMs(126, 250) > 0 && motion.WaitMs(126, 250) < 30, "animation sleeps between frames");
  list(motion.Frame(theme, 325));
  Expect(canvas.Pixels()[56 * 240 + 16] != theme.accent &&
         canvas.Pixels()[78 * 240 + 16] == theme.accent, "highlight lands on selection");
  Expect(motion.WaitMs(326, 250) == 250, "final frame restores idle timeout");
  Expect(canvas.DirtyRects().size() == 1, "full repaint covers all glyphs");

  for (auto effect : {Effect::Forward, Effect::Back, Effect::Right, Effect::Left, Effect::Up, Effect::Down}) {
    canvas.Clear(0xf800);
    motion.Start(effect, 0, 500, canvas);
    motion.Frame(theme, 535);
    canvas.Clear(0x001f);
    motion.Composite(canvas);
    const auto pixel = canvas.Pixels()[120 * 240 + 120];
    Expect((pixel & 0xf800) && (pixel & 0x001f) && !(pixel & 0x07e0), "channels blend without green spill");
    if (effect != Effect::Forward && effect != Effect::Back)
      Expect(canvas.Pixels()[0] == 0x001f && canvas.Pixels()[239 * 240] == 0x001f, "carousel keeps chrome fixed");
    motion.Start(Effect::Back, 0, 535, canvas);
    motion.Frame(theme, 1050);
    canvas.Clear(theme.gold);
    motion.Composite(canvas);
    Expect(canvas.Pixels()[100] == theme.gold && motion.WaitMs(1050, 250) == 250,
           "late frame after interruption shows the final page");
  }

  const auto path = std::filesystem::temp_directory_path() /
      ("gamebird-menu-settings-" + std::to_string(getpid()) + ".json");
  std::ofstream(path) << R"({"show_hidden_games":true})";
  core::RuntimeSettings settings;
  std::string error;
  Expect(core::LoadRuntimeSettings(path, settings, error) && settings.menu_sounds &&
         settings.menu_animations, "legacy settings enable both effects");
  settings.menu_sounds = settings.menu_animations = false;
  Expect(core::SaveRuntimeSettings(path, settings, error) &&
         core::LoadRuntimeSettings(path, settings, error) && !settings.menu_animations &&
         !settings.menu_sounds && settings.show_hidden_games, "menu preferences round trip");
  std::filesystem::remove(path);

  std::set<std::vector<std::int16_t>> unique;
  for (auto cue : {MenuCue::Move, MenuCue::Open, MenuCue::Back, MenuCue::Toggle,
                   MenuCue::Reward, MenuCue::Unavailable}) {
    const auto samples = platform::SynthesizeMenuCue(cue);
    Expect(!samples.empty() && samples.size() < 12000 && !samples.front() && !samples.back(),
           "brief tones start and end at zero");
    int peak = 0;
    for (int sample : samples) peak = std::max(peak, std::abs(sample));
    Expect(peak > 1000 && peak < 8000, "audible signal with headroom");
    Expect(unique.insert(samples).second, "distinct cue");
  }

  SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
  struct sigaction prior{}, during{};
  sigaction(SIGTERM, nullptr, &prior);
  platform::MenuAudio audio;
  const auto prepare = [&]() {
    audio.Prepare();
    for (int i = 0; i < 1000 && audio.Opening(); ++i) SDL_Delay(1);
    Expect(!audio.Opening(), "audio initialization finishes");
  };
  prepare();
  sigaction(SIGTERM, nullptr, &during);
  Expect(prior.sa_handler == during.sa_handler, "audio-only mode preserves service stop signals");
  Expect(audio.Play(MenuCue::Open, 100) && audio.Play(MenuCue::Move, 120), "rapid presses replace cues");
  audio.Update(4200, 250);
  Expect(!SDL_WasInit(SDL_INIT_AUDIO), "idle menus release the audio output");
  Expect(audio.Play(MenuCue::Move, 4300), "first key after idle can start audio asynchronously");
  prepare();
  audio.Update(4350, 250);
  audio.Close();
  Expect(!SDL_WasInit(SDL_INIT_AUDIO), "device released for games");
  prepare();
  Expect(audio.Play(MenuCue::Back, 200), "device can reopen on return");
  audio.Close();
  SDL_setenv("SDL_AUDIODRIVER", "no-such-driver", 1);
  prepare();
  Expect(!audio.Play(MenuCue::Open, 300), "no audio output is nonfatal");
  SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
  Expect(!audio.Play(MenuCue::Move, 320), "audio service uses backoff");
  prepare();
  Expect(audio.Play(MenuCue::Move, 11000),
         "missing device is retried after backoff");
  return failures ? 1 : 0;
}
