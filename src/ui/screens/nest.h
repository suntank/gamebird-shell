#pragma once

#include <memory>
#include <string>

#include "nest/service.h"
#include "platform/platform.h"
#include "render/surface_240.h"
#include "render/theme.h"
#include "ui/ui_state.h"

namespace gb::ui::screens {

// Native, controller-first Nest. All network and package work runs off the UI
// thread. The shell keeps this controller alive while it is hidden.
class NestController {
 public:
  NestController();
  explicit NestController(const nest::Config& config);
  ~NestController();
  NestController(const NestController&) = delete;
  NestController& operator=(const NestController&) = delete;

  void Configure(const nest::Config& config);
  void Open();
  // Standalone settings page. Cannot navigate to Nest's catalog.
  void OpenFamilyFilter();
  bool FamilyFilterEnabled() const;
  // True means return to the shell. B from Nest's home relocks the PIN.
  bool HandleButton(platform::Button button);
  MenuPosition Position() const;
  // Poll completed work without blocking; true requests a repaint.
  bool Tick();
  void Draw(render::Surface240& surface, const render::Theme& theme) const;
  bool TakeLibraryChanged();
  std::string TakeLaunchPath();
  bool Busy() const;
  struct UpdateResult {
    std::vector<nest::UpdateInfo> remaining;
    std::string error;
  };
  // Uses the store's single worker and library refresh path. Empty = check.
  void RunSystemUpdates(std::vector<nest::UpdateInfo> offers);
  std::optional<UpdateResult> TakeUpdateResult();
  int ProgressPercent() const;
  const std::string& ProgressStage() const;
  const std::map<std::string, nest::InstalledGame>& Installed() const;
  const std::vector<nest::Entry>& Catalog() const;
  // Shell launch/scan failures remain visible until B dismisses them.
  void ReportStatus(const std::string& message, bool failed);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  friend struct NestControllerTestAccess;
};

}  // namespace gb::ui::screens
