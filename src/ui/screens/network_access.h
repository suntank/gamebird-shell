#pragma once

#include <array>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <string_view>

#include "platform/proc.h"
#include "render/surface_240.h"
#include "render/theme.h"
#include "ui/ui_state.h"

namespace gb::ui::screens {

class NetworkAccessController {
 public:
  void Open();
  bool HandleButton(platform::Button button);  // True returns to Tools.
  bool HandleKeyboard(const platform::InputEvent& event);  // True consumes a typed key.
  bool Tick();  // True requests a redraw.
  bool Busy() const { return work_.valid(); }
  MenuPosition Position() const;
  void Draw(render::Surface240& surface, const render::Theme& theme) const;

 private:
  enum class View { Overview, Confirm, Editor, Password };
  enum class Action { Refresh, Enable, Replace, Disable };
  enum class Status { Unknown, Off, On, Failed };

  struct Password {
    std::array<char, 65> line{};  // Up to 64 bytes and a newline for the helper.
    std::size_t size = 0;
    std::size_t wrap = 0;
    std::string_view Text() const { return {line.data(), size}; }
    bool Generate();
    ~Password();
  };
  struct Snapshot {
    std::array<Status, 2> status{};
    std::string ip;
    std::string error;
    bool login_checked = false;
    std::unique_ptr<Password> password;
  };
  using Runner = decltype(&platform::RunProcessCapture);
  static Snapshot Run(Runner runner, int selected, Action action, std::unique_ptr<Password> typed);
  void Start(Action action);
  void HidePassword();
  void Type(char ch);
  void Edit(platform::Button button);
  void DrawEditor(render::Surface240& surface, const render::Theme& theme) const;

  View view_ = View::Overview;
  Action action_ = Action::Refresh;
  int selected_ = 0;
  int page_ = 0;
  int key_ = 0;
  bool revealed_ = false;
  bool caps_lock_ = false;
  bool left_shift_ = false;
  bool right_shift_ = false;
  std::unique_ptr<Password> typed_;
  Snapshot data_;
  std::future<Snapshot> work_;
  std::chrono::steady_clock::time_point hide_at_;
  Runner runner_ = platform::RunProcessCapture;
  friend struct NetworkAccessTest;
};

}  // namespace gb::ui::screens
