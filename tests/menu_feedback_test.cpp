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
#include "ui/screens/home.h"
#include "ui/widgets/list.h"
#include "ui/widgets/chrome.h"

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
  {
    // Missing icon and logo pairs should still produce distinct system art,
    // independent of the title, count and adjacent carousel items.
    std::set<std::vector<std::uint16_t>> icons;
    for (std::string id : {"apps", "snes", "n64", "psx"}) {
      const std::string path = "/missing/" + id;
      ui::screens::DrawSystems(canvas, theme, {{"Test", 0, path + "-icon.png", path + "-logo.png"}}, 0, "");
      icons.emplace(canvas.Pixels() + 40 * 240, canvas.Pixels() + 130 * 240);
    }
    Expect(icons.size() == 4, "each system has a distinct built-in icon");
    // Check the eye and wing in sprite coordinates at rest and in motion.
    auto frame = theme;
    const auto pixel = [&](int x, int y, int hop = 0) {
      return canvas.Pixels()[(2 - hop + y) * 240 + 195 + x];
    };
    const auto ink = render::Rgb565(38, 28, 102);
    ui::widgets::DrawMenuFrame(canvas, frame, "GAME BIRD");
    Expect(pixel(24, 7) == ink && pixel(5, 14) == ink, "header shows Tweetrix at native size");
    frame.mascot = .15f;
    ui::widgets::DrawMenuFrame(canvas, frame, "GAME BIRD");
    Expect(pixel(24, 7) == render::Rgb565(33, 202, 243) && pixel(24, 6) == ink,
           "Tweetrix blinks before takeoff");
    frame.mascot = .15f + .85f / 4;
    ui::widgets::DrawMenuFrame(canvas, frame, "GAME BIRD");
    Expect(pixel(24, 7, 2) == ink && pixel(5, 14, 2) != ink, "Tweetrix lifts its wing");
  }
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

  motion.Start(Effect::Focus, 0, 2000, canvas, 1);
  const float first = motion.Frame(theme, 2029).cursor;
  Expect(first > 0 && first < 1 && motion.WaitMs(2029, 250) == 11,
         "a delayed render stays on the original 20 ms cadence");
  motion.Start(Effect::Focus, 1, 2035, canvas, 2);
  Expect(std::abs(motion.Frame(theme, 2035).cursor - first) < .001f,
         "a repeat starts at the last visible position");
  motion.Start(Effect::Focus, 2, 2035, canvas, 1);
  motion.Start(Effect::Focus, 1, 2035, canvas, 0);
  Expect(std::abs(motion.Frame(theme, 2035).cursor - first) < .001f &&
         motion.Frame(theme, 2075).cursor < first, "multiple events can reverse in the same poll");
  motion.Start(Effect::Focus, 0, 2100, canvas, 9);
  Expect(motion.Frame(theme, 2100).cursor == 9, "wrapping skips unrelated rows");
  motion.Start(Effect::Focus, 2, 2400, canvas, 3);
  const auto partial = motion.Frame(theme, 2440);
  const auto window = ui::widgets::ScrollingList(partial, 3, 5, 3, 22, 2);
  Expect(window.rows == 4 && window.shift > 0 && window.shift < 22 && window.highlight == 44,
         "list scrolls through partial rows under the highlight");
  canvas.Clear(theme.bg);
  ui::widgets::DrawList(canvas, 16, 40, 208, 66, 22, {"A", "B", "C", "D", "E"}, 3, partial);
  const auto clear = [&](int start, int end) {
    return std::all_of(canvas.Pixels() + start * 240, canvas.Pixels() + end * 240,
                       [&](auto color) { return color == theme.bg; });
  };
  Expect(clear(0, 40) && clear(106, 240), "partly visible rows stay inside the list");
  canvas.FillRect(10, 0, 1, 1, theme.text);
  Expect(canvas.Pixels()[10] == theme.text, "list releases the viewport for the header and footer");

  for (int interval : {16, 20}) {
    motion.Stop();
    float last = 0.f;
    for (int i = 0; i < 6; ++i) {
      const int now = 2600 + i * interval;
      motion.Start(Effect::Focus, i, now, canvas, i + 1);
      const auto current = motion.Frame(theme, now).cursor;
      Expect(i == 0 || current > last, "frame-rate repeats keep the selection moving");
      last = current;
    }
  }

  for (auto effect : {Effect::ConsoleRight, Effect::ConsoleLeft}) {
    const int direction = effect == Effect::ConsoleRight ? 1 : -1;
    motion.Start(effect, 1, 3000, canvas);
    Expect(motion.Frame(theme, 3000).carousel_x * direction > 0 &&
           motion.Frame(theme, 3180).carousel_x * direction < 0 &&
           motion.Frame(theme, 3260).carousel_x == 0 && !motion.Active(),
           "console enters from the correct side, overshoots and settles");
  }
  motion.Start(Effect::Mascot, -1, 4000, canvas);
  const auto bird = motion.Frame(theme, 4300);
  Expect(bird.mascot == .5f && bird.glint == 1.f && motion.Frame(theme, 4600).mascot == 0.f &&
         !motion.Active(), "idle bird does not restart the selection glint");
  motion.Start(Effect::Favorite, 1, 5000, canvas);
  list(motion.Frame(theme, 5100));
  const auto gold = [&] { return std::count(canvas.Pixels(), canvas.Pixels() + 240 * 240, theme.gold); };
  const auto burst = gold();
  list(motion.Frame(theme, 5420));
  Expect(burst > gold() && !motion.Active(), "gold sparks disappear after favoriting");

  render::Surface240 menu, cover;
  menu.Clear(0xf800);
  cover.Clear(0x001f);
  const auto center = 120 * 240 + 120;
  ui::DrawLaunchFrame(canvas, menu, &cover, 0);
  Expect(canvas.Pixels()[center] == 0xf800, "launch starts on the visible game menu");
  ui::DrawLaunchFrame(canvas, menu, &cover, 100);
  Expect(canvas.Pixels()[center] == 0x001f && !canvas.Pixels()[center - 100],
         "cover is centered before fading");
  ui::DrawLaunchFrame(canvas, menu, &cover, 160);
  Expect(canvas.Pixels()[center - 100] > 0 && canvas.Pixels()[center - 100] < 0x001f,
         "cover grows while fading");
  for (const render::Surface240* art : {&cover, static_cast<render::Surface240*>(nullptr)}) {
    ui::DrawLaunchFrame(canvas, menu, art, 240);
    Expect(std::all_of(canvas.Pixels(), canvas.Pixels() + 240 * 240, [](auto p) { return !p; }),
           "game and RetroArch launches reach black");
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
                   MenuCue::Reward, MenuCue::Unavailable, MenuCue::Launch}) {
    const auto samples = platform::SynthesizeMenuCue(cue);
    Expect(!samples.empty() && samples.size() < 12000 && !samples.front() && !samples.back(),
           "brief tones start and end at zero");
    int peak = 0;
    for (int sample : samples) peak = std::max(peak, std::abs(sample));
    Expect(peak > 1000 && peak < 8000, "audible signal with headroom");
    Expect(unique.insert(samples).second, "distinct cue");
  }

  for (int pitch : {1, 2})
    Expect(unique.insert(platform::SynthesizeMenuCue(MenuCue::Move, pitch)).second,
           "rapid navigation has three distinct pitches");
  Expect(platform::SynthesizeMenuCue(MenuCue::Move, 3) == platform::SynthesizeMenuCue(MenuCue::Move),
         "pitch variation cycles");
  const auto launch = platform::SynthesizeMenuCue(MenuCue::Launch);
  Expect(launch.size() == 168 * 48, "launch cue fits inside the hand-off");
  for (int ms : {30, 60, 92})
    Expect(launch.size() > ms * 48u && !launch[ms * 48 - 1] && !launch[ms * 48],
           "launch notes meet at zero amplitude");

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
