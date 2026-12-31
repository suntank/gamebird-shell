#pragma once

#include <ctime>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <string>
#include <vector>

#include "render/surface_240.h"
#include "render/theme.h"
#include "ui/ui_state.h"

namespace gb::ui::screens {

class SetupController {
 public:
  enum class Action { None, Wifi, Family, Finish, OpenNest };
  using Apply = std::function<bool(std::string, std::string)>;
  explicit SetupController(Apply apply = {});
  // Replaying from Settings never disturbs a previous completion marker.
  bool Open(const std::filesystem::path& data, bool replay = false);
  bool Active() const { return active_; }
  bool Replaying() const { return replay_; }
  bool Busy() const { return save_.valid(); }
  bool Tick();
  Action HandleButton(platform::Button button);
  void ReturnFromWifi(bool connected);
  void FinishWifi();
  void ReturnFromFamily(bool enabled);
  void FamilyUnavailable();
  MenuPosition Position() const;
  void Draw(render::Surface240& surface, const render::Theme& theme) const;
  const std::string& Error() const { return error_; }

 private:
  enum class Step { Welcome, Wifi, Time, Name, Family, Finish };
  enum class View { Step, Regions, Cities, Keyboard };
  void Go(Step step);
  Action Close(bool skipped, bool nest = false);
  void Remember(const std::string& value);
  void BrowseZones();
  void Save(std::string value);

  Apply apply_;
  std::future<bool> save_;
  std::filesystem::path marker_;
  bool active_ = false, replay_ = false, connected_ = false, filtered_ = false;
  Step step_ = Step::Welcome;
  View view_ = View::Step;
  int selected_ = 0, region_ = 0;
  std::time_t minute_ = 0;
  std::map<std::string, std::vector<std::string>> zones_;
  std::vector<std::string> regions_;
  std::string zone_, name_, entry_, error_;
};

}  // namespace gb::ui::screens
