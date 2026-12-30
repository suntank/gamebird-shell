#pragma once

#include <array>
#include <chrono>
#include <future>
#include <memory>
#include <string>

#include "platform/proc.h"
#include "render/surface_240.h"
#include "render/theme.h"
#include "ui/ui_state.h"

namespace gb::ui::screens {

class NetworkAccessController {
 public:
  void Open();
  bool HandleButton(platform::Button button);  // True returns to Tools.
  bool Tick();  // True requests a redraw.
  bool Busy() const { return work_.valid(); }
  MenuPosition Position() const;
  void Draw(render::Surface240& surface, const render::Theme& theme) const;

 private:
  enum class View { Overview, Confirm, Password };
  enum class Action { Refresh, Enable, Replace, Disable };
  enum class Status { Unknown, Off, On, Failed };

  struct Password {
    std::array<char, 17> line{};  // Includes the newline sent to the helper.
    ~Password();
  };
  struct Snapshot {
    std::array<Status, 2> status{};
    std::string ip;
    std::string error;
    std::unique_ptr<Password> password;
  };
  using Runner = decltype(&platform::RunProcessCapture);
  static Snapshot Run(Runner runner, int selected, Action action);
  void Start(Action action);
  void HidePassword();

  View view_ = View::Overview;
  Action action_ = Action::Refresh;
  int selected_ = 0;
  Snapshot data_;
  std::future<Snapshot> work_;
  std::chrono::steady_clock::time_point hide_at_;
  Runner runner_ = platform::RunProcessCapture;
  friend struct NetworkAccessTest;
};

}  // namespace gb::ui::screens
