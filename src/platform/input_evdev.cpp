#include "platform/input_evdev.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <exception>
#include <filesystem>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include <fcntl.h>
#include <linux/input.h>
#include <linux/joystick.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "core/logging.h"
#include "core/time.h"

namespace gb::platform {

namespace {

struct ProbeResult {
  std::string path;
  std::string name;
  std::string bus;
  std::uint16_t bus_type = 0;
  std::uint16_t vendor = 0;
  std::uint16_t product = 0;
  bool is_bluetooth = false;
  bool is_gamepad = false;
  bool is_keyboard = false;
  bool is_mouse = false;
  bool xy_pad_candidate = false;
  bool usb_snes_layout = false;
  int gamepad_score = 0;
  int keyboard_score = 0;
};

std::string BusTypeName(unsigned short bustype) {
  switch (bustype) {
    case BUS_BLUETOOTH:
      return "bluetooth";
    case BUS_USB:
      return "usb";
    case BUS_I2C:
      return "i2c";
    case BUS_SPI:
      return "spi";
    case BUS_HOST:
      return "host";
    default:
      return "other";
  }
}

bool TestBit(const std::vector<unsigned char>& bits, const int bit) {
  if (bit < 0) {
    return false;
  }
  const std::size_t idx = static_cast<std::size_t>(bit / 8);
  if (idx >= bits.size()) {
    return false;
  }
  return (bits[idx] & static_cast<unsigned char>(1u << (bit % 8))) != 0;
}

std::vector<unsigned char> ReadEventBits(const int fd, const int ev_type, const int max_code) {
  std::vector<unsigned char> bits(static_cast<std::size_t>((max_code + 8) / 8), 0);
  if (ioctl(fd, EVIOCGBIT(ev_type, bits.size()), bits.data()) < 0) {
    bits.clear();
  }
  return bits;
}

std::string ReadDeviceNameFromFd(const int fd) {
  char name[256] = {};
  if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) <= 0) {
    return {};
  }
  return std::string(name);
}

std::string ToLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](const unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

ProbeResult ProbeEventDevice(const std::string& event_path, int fd) {
  ProbeResult out;
  out.path = event_path;

  out.name = ReadDeviceNameFromFd(fd);
  const std::string lower_name = ToLower(out.name);

  input_id devid {};
  if (ioctl(fd, EVIOCGID, &devid) == 0) {
    out.bus = BusTypeName(devid.bustype);
    out.bus_type = devid.bustype;
    out.vendor = devid.vendor;
    out.product = devid.product;
    out.is_bluetooth = (devid.bustype == BUS_BLUETOOTH);
  }

  const auto ev_bits = ReadEventBits(fd, 0, EV_MAX);
  const bool has_ev_key = TestBit(ev_bits, EV_KEY);
  const bool has_ev_abs = TestBit(ev_bits, EV_ABS);
  const bool has_ev_rel = TestBit(ev_bits, EV_REL);

  const auto key_bits = has_ev_key ? ReadEventBits(fd, EV_KEY, KEY_MAX) : std::vector<unsigned char>{};
  const auto abs_bits = has_ev_abs ? ReadEventBits(fd, EV_ABS, ABS_MAX) : std::vector<unsigned char>{};
  const auto rel_bits = has_ev_rel ? ReadEventBits(fd, EV_REL, REL_MAX) : std::vector<unsigned char>{};

  const bool has_mouse_btn = TestBit(key_bits, BTN_MOUSE);
  const bool has_rel_xy = TestBit(rel_bits, REL_X) && TestBit(rel_bits, REL_Y);
  out.is_mouse = has_mouse_btn || (has_ev_rel && has_rel_xy);

  const bool has_btn_start = TestBit(key_bits, BTN_START);
  const bool has_btn_select = TestBit(key_bits, BTN_SELECT);
  const bool has_btn_gamepad = TestBit(key_bits, BTN_GAMEPAD);
  const bool has_dpad_buttons = TestBit(key_bits, BTN_DPAD_UP) || TestBit(key_bits, BTN_DPAD_DOWN) ||
                                TestBit(key_bits, BTN_DPAD_LEFT) || TestBit(key_bits, BTN_DPAD_RIGHT);
  const bool has_hat_axes = TestBit(abs_bits, ABS_HAT0X) || TestBit(abs_bits, ABS_HAT0Y);
  const bool has_xy = TestBit(abs_bits, ABS_X) && TestBit(abs_bits, ABS_Y);
  const auto all_keys = [&](int first, int last) {
    for (int code = first; code <= last; ++code) {
      if (!TestBit(key_bits, code)) return false;
    }
    return true;
  };
  // Older USB adapters often advertise joystick or numbered buttons and
  // two axes without BTN_GAMEPAD. Reject pointers and axis-only sensors.
  const bool legacy_pad = !out.is_mouse && (has_xy || has_dpad_buttons || has_hat_axes) &&
      (all_keys(BTN_TRIGGER, BTN_THUMB) || all_keys(BTN_0, BTN_1));
  const bool has_extra_axes = [&] {
    for (int code = ABS_Y + 1; code <= ABS_MAX; ++code) {
      if (TestBit(abs_bits, code)) return true;
    }
    return false;
  }();
  out.xy_pad_candidate = out.bus_type == BUS_USB && !out.is_mouse &&
      has_xy && !has_extra_axes && !has_dpad_buttons && !TestBit(key_bits, BTN_TRIGGER_HAPPY1) &&
      !TestBit(key_bits, BTN_THUMBL) && !TestBit(key_bits, BTN_THUMBR) &&
      (legacy_pad || has_btn_gamepad);
  // Other two-axis USB joysticks can have the same range as this D-pad.
  // Only apply this adapter's button order to its ten-button variant.
  out.usb_snes_layout = out.xy_pad_candidate && out.vendor == 0x081f && out.product == 0xe401 &&
      all_keys(BTN_TRIGGER, BTN_BASE4) && !TestBit(key_bits, BTN_BASE5) &&
      !TestBit(key_bits, BTN_BASE6) && !has_btn_gamepad;

  out.gamepad_score = 0;
  if (has_btn_gamepad || legacy_pad) {
    out.gamepad_score += 6;
  }
  if (has_btn_start || has_btn_select) {
    out.gamepad_score += 2;
  }
  if (has_dpad_buttons) {
    out.gamepad_score += 3;
  }
  if (has_hat_axes) {
    out.gamepad_score += 2;
  }
  if (lower_name.find("gamepad") != std::string::npos || lower_name.find("joystick") != std::string::npos ||
      lower_name.find("joypad") != std::string::npos || lower_name.find("controller") != std::string::npos) {
    out.gamepad_score += 3;
  }
  if (out.is_bluetooth) {
    // Prefer Bluetooth pads over generic keyboards when both exist.
    out.gamepad_score += 1;
  }

  const bool has_arrow_keys =
      TestBit(key_bits, KEY_UP) && TestBit(key_bits, KEY_DOWN) && TestBit(key_bits, KEY_LEFT) && TestBit(key_bits, KEY_RIGHT);
  const bool has_confirm_keys = TestBit(key_bits, KEY_ENTER) || TestBit(key_bits, KEY_SPACE) || TestBit(key_bits, KEY_Z);
  const bool has_letter_keys = TestBit(key_bits, KEY_A) || TestBit(key_bits, KEY_S) || TestBit(key_bits, KEY_X);

  out.keyboard_score = 0;
  if (has_arrow_keys) {
    out.keyboard_score += 4;
  }
  if (has_confirm_keys) {
    out.keyboard_score += 2;
  }
  if (has_letter_keys) {
    out.keyboard_score += 1;
  }
  if (lower_name.find("keyboard") != std::string::npos) {
    out.keyboard_score += 2;
  }
  if (out.is_mouse) {
    out.keyboard_score -= 2;
  }

  out.is_gamepad = out.gamepad_score >= 6;
  out.is_keyboard = out.keyboard_score >= 5;
  return out;
}

std::vector<ProbeResult> ProbeAllEventDevices(const std::string& directory = "/dev/input",
                                              InputWatch* watch = nullptr) {
  std::vector<ProbeResult> probes;
  try {
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
      const std::string path = entry.path().string();
      if (!entry.path().filename().string().starts_with("event")) {
        continue;
      }
      const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (fd < 0) {
        if (watch) watch->Reset();
        continue;
      }
      const auto probe = ProbeEventDevice(path, fd);
      close(fd);
      probes.push_back(probe);
    }
  } catch (const std::exception&) {
    return {};
  }

  std::sort(probes.begin(), probes.end(), [](const ProbeResult& a, const ProbeResult& b) {
    return a.path < b.path;
  });
  return probes;
}

std::filesystem::path CanonicalInputDevicePath(const std::string& directory, const std::string& input_name) {
  std::error_code ec;
  const auto path = std::filesystem::weakly_canonical(
      std::filesystem::path(directory) / input_name / "device", ec);
  return ec ? std::filesystem::path() : path;
}

std::string FindJoystickForEvent(const std::string& event_path, const std::string& directory,
                                 const std::string& sys_input_dir) {
  const auto event_name = std::filesystem::path(event_path).filename().string();
  const auto event_device = CanonicalInputDevicePath(sys_input_dir, event_name);
  if (event_device.empty()) {
    return {};
  }
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
    if (ec) {
      break;
    }
    const auto name = entry.path().filename().string();
    if (name.rfind("js", 0) != 0) {
      continue;
    }
    if (CanonicalInputDevicePath(sys_input_dir, name) == event_device) {
      return entry.path().string();
    }
  }
  return {};
}

std::string SelectPrimaryPath(const std::vector<ProbeResult>& probes) {
  const ProbeResult* best_gamepad = nullptr;
  const ProbeResult* best_keyboard = nullptr;
  const ProbeResult* first_non_mouse = nullptr;
  const ProbeResult* first_any = nullptr;

  for (const auto& probe : probes) {
    if (first_any == nullptr) {
      first_any = &probe;
    }
    if (!probe.is_mouse && first_non_mouse == nullptr) {
      first_non_mouse = &probe;
    }
    if (probe.gamepad_score > 0 &&
        (best_gamepad == nullptr || probe.gamepad_score > best_gamepad->gamepad_score)) {
      best_gamepad = &probe;
    }
    if (probe.keyboard_score > 0 &&
        (best_keyboard == nullptr || probe.keyboard_score > best_keyboard->keyboard_score)) {
      best_keyboard = &probe;
    }
  }

  if (best_gamepad != nullptr) {
    return best_gamepad->path;
  }
  if (best_keyboard != nullptr) {
    return best_keyboard->path;
  }
  if (first_non_mouse != nullptr) {
    return first_non_mouse->path;
  }
  return first_any != nullptr ? first_any->path : std::string{};
}

std::string SelectBestKeyboardPath(const std::vector<ProbeResult>& probes,
                                   const std::string& exclude_path) {
  const ProbeResult* best_keyboard = nullptr;
  for (const auto& probe : probes) {
    if (probe.path == exclude_path || probe.keyboard_score <= 0) {
      continue;
    }
    if (best_keyboard == nullptr || probe.keyboard_score > best_keyboard->keyboard_score) {
      best_keyboard = &probe;
    }
  }
  return best_keyboard != nullptr ? best_keyboard->path : std::string{};
}

}  // namespace

EvdevInput::~EvdevInput() { Shutdown(); }

std::string EvdevInput::AutoDetectPath() {
  const auto probes = ProbeAllEventDevices();
  return SelectPrimaryPath(probes);
}

bool EvdevInput::OpenDevicePath(const std::string& path, const bool grab_input) {
  const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) {
    core::Log(core::LogLevel::Error,
              "evdev open failed for " + path + ": " + std::strerror(errno));
    return false;
  }

  Device dev;
  dev.fd = fd;
  dev.path = path;
  const ProbeResult probe = ProbeEventDevice(path, fd);
  dev.name = probe.name;
  dev.bus = probe.bus;
  dev.bus_type = probe.bus_type;
  dev.vendor = probe.vendor;
  dev.product = probe.product;
  dev.is_bluetooth = probe.is_bluetooth;
  dev.is_gamepad = probe.is_gamepad;
  dev.is_keyboard = probe.is_keyboard;
  PopulateJoystickMaps(dev);

  // Controllers commonly expose the D-pad as HAT0 while still using ABS_X/Y
  // and ABS_RX/RY for their analog sticks. Configure every standard gamepad
  // axis independently: restricting ABS_X/Y to pads without HAT0 makes the
  // sticks disappear on Xbox-style controllers.
  const auto abs_bits = ReadEventBits(fd, EV_ABS, ABS_MAX);
  auto configure_axis = [&](const unsigned short code, Device::AxisState& axis) {
    if (!TestBit(abs_bits, code)) {
      return;
    }
    input_absinfo info {};
    if (ioctl(fd, EVIOCGABS(code), &info) != 0) {
      return;
    }
    if (info.maximum <= info.minimum) return;
    axis.present = true;
    axis.min = info.minimum;
    axis.max = info.maximum;
    const auto maximum = static_cast<std::int64_t>(info.maximum);
    axis.center = static_cast<int>((info.minimum + maximum) / 2);
    const auto span = maximum - info.minimum;
    // A three-position axis (-1..1 or 0..2) has no room for a deadzone.
    axis.deadzone = static_cast<int>(std::min<std::int64_t>(
        std::max<std::int64_t>(info.flat, span / 6), std::max<std::int64_t>(0, span / 2 - 1)));
  };
  configure_axis(ABS_X, dev.abs_x);
  configure_axis(ABS_Y, dev.abs_y);
  configure_axis(ABS_RX, dev.abs_rx);
  configure_axis(ABS_RY, dev.abs_ry);
  configure_axis(ABS_Z, dev.abs_z);
  configure_axis(ABS_RZ, dev.abs_rz);
  configure_axis(ABS_BRAKE, dev.abs_brake);
  configure_axis(ABS_GAS, dev.abs_gas);
  const auto pad_axis = [&](const Device::AxisState& axis) {
    if (!axis.present) return false;
    const auto span = static_cast<std::int64_t>(axis.max) - axis.min;
    return span == 2 || probe.usb_snes_layout;
  };
  dev.directions_on_xy = probe.xy_pad_candidate && pad_axis(dev.abs_x) && pad_axis(dev.abs_y);
  dev.usb_snes_layout = dev.directions_on_xy && probe.usb_snes_layout;

  if (grab_input) {
    if (ioctl(fd, EVIOCGRAB, 1) == 0) {
      dev.grabbed = true;
    } else {
      core::Log(core::LogLevel::Warn,
                "evdev grab failed for " + path + ": " + std::strerror(errno));
    }
  }

  std::string msg = "evdev ready " + dev.path;
  if (!dev.name.empty()) {
    msg += " name=\"" + dev.name + "\"";
  }
  if (!dev.bus.empty()) {
    msg += " bus=" + dev.bus;
  }
  if (dev.is_bluetooth) {
    msg += " bt";
  }
  if (dev.is_gamepad) {
    msg += " pad js=" + std::to_string(dev.joypad_index);
    if (dev.directions_on_xy) msg += " xy-dpad";
  }
  if (dev.grabbed) {
    msg += " grabbed";
  }
  core::Log(core::LogLevel::Info, msg);

  devices_.push_back(std::move(dev));
  devices_changed_ = true;
  return true;
}

void EvdevInput::PopulateJoystickMaps(Device& dev) {
  dev.joypad_index = -1;
  dev.js_button_index.clear();
  dev.js_axis_index.clear();
  const std::string js_path = FindJoystickForEvent(dev.path, input_dir_, sys_input_dir_);
  if (js_path.empty()) {
    return;
  }
  const int js_fd = open(js_path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (js_fd < 0) {
    watch_.Reset();
    return;
  }
  const std::string js_name = std::filesystem::path(js_path).filename().string();
  if (js_name.rfind("js", 0) == 0) {
    try {
      dev.joypad_index = std::stoi(js_name.substr(2));
    } catch (const std::exception&) {
      dev.joypad_index = -1;
    }
  }

  std::array<unsigned short, KEY_MAX - BTN_MISC + 1> button_map {};
  if (ioctl(js_fd, JSIOCGBTNMAP, button_map.data()) >= 0) {
    for (std::size_t i = 0; i < button_map.size(); ++i) {
      if (button_map[i] != 0) {
        dev.js_button_index[button_map[i]] = static_cast<int>(i);
      }
    }
  }
  std::array<unsigned char, ABS_CNT> axis_map {};
  unsigned char axis_count = 0;
  if (ioctl(js_fd, JSIOCGAXES, &axis_count) >= 0 &&
      ioctl(js_fd, JSIOCGAXMAP, axis_map.data()) >= 0) {
    // Padding is zero, the same code as ABS_X. It must never overwrite X.
    for (std::size_t i = 0; i < std::min<std::size_t>(axis_count, axis_map.size()); ++i) {
      dev.js_axis_index.try_emplace(axis_map[i], static_cast<int>(i));
    }
  }
  close(js_fd);
}

bool EvdevInput::Init(const std::string& device_path, const bool grab_input, const bool allow_empty) {
  Shutdown();
  requested_path_ = device_path;
  auto_mode_ = (device_path == "auto");
  allow_empty_ = allow_empty;
  grab_input_ = grab_input;
  last_refresh_ms_ = 0;
  if (!RefreshDevices(true) || devices_.empty()) {
    if (allow_empty && auto_mode_) return true;
    core::Log(core::LogLevel::Error,
              auto_mode_ ? "No suitable /dev/input/event* devices found."
                         : "evdev input unavailable: " + device_path);
    return false;
  }
  return true;
}

void EvdevInput::RebuildDevicePath() {
  device_path_.clear();
  for (std::size_t i = 0; i < devices_.size(); ++i) {
    if (i > 0) {
      device_path_ += ",";
    }
    device_path_ += devices_[i].path;
  }
}

void EvdevInput::RemoveDevices(const std::vector<std::string>& paths) {
  if (paths.empty()) {
    return;
  }
  const std::set<std::string> remove(paths.begin(), paths.end());
  devices_.erase(
      std::remove_if(devices_.begin(), devices_.end(), [&](Device& dev) {
        if (!remove.count(dev.path)) {
          return false;
        }
        if (dev.fd >= 0) {
          if (dev.grabbed) {
            ioctl(dev.fd, EVIOCGRAB, 0);
          }
          close(dev.fd);
          dev.fd = -1;
        }
        core::Log(core::LogLevel::Warn, "evdev disconnected " + dev.path);
        return true;
      }),
      devices_.end());
  devices_changed_ = true;
  RebuildDevicePath();
}

bool EvdevInput::RefreshDevices(const bool force) {
  const auto now = core::NowMs();
  if (!force && last_refresh_ms_ != 0 && now - last_refresh_ms_ < 1000) {
    return !devices_.empty();
  }
  last_refresh_ms_ = now;

  std::set<std::string> desired;
  if (auto_mode_) {
    // On the handheld, closing even an unused evdev descriptor can block
    // for tens of milliseconds. Watch before probing so hotplug during a
    // scan is picked up on the next refresh.
    if (!force && !devices_.empty() && watch_.Unchanged()) {
      // sysfs can lag the /dev notification without another directory event.
      for (auto& dev : devices_) {
        if (dev.is_gamepad && dev.joypad_index < 0) {
          PopulateJoystickMaps(dev);
          if (dev.joypad_index >= 0) devices_changed_ = true;
        }
      }
      return true;
    }
    watch_.Start(input_dir_.c_str());
    const auto probes = ProbeAllEventDevices(input_dir_, &watch_);
    const std::string primary = SelectPrimaryPath(probes);
    for (const auto& probe : probes) {
      if (probe.is_gamepad) {
        desired.insert(probe.path);
      }
    }
    if (!allow_empty_ && desired.empty() && !primary.empty()) {
      desired.insert(primary);
    }
    const std::string keyboard = SelectBestKeyboardPath(probes, {});
    if (!keyboard.empty()) {
      desired.insert(keyboard);
    }
  } else if (!requested_path_.empty() && std::filesystem::exists(requested_path_)) {
    desired.insert(requested_path_);
  }

  std::vector<std::string> removed;
  for (const auto& dev : devices_) {
    // A rapid reconnect can reuse the same event name between scans.
    pollfd status{dev.fd, POLLIN, 0};
    if (!desired.count(dev.path) || !std::filesystem::exists(dev.path) ||
        (poll(&status, 1, 0) > 0 && (status.revents & (POLLERR | POLLHUP | POLLNVAL)))) {
      removed.push_back(dev.path);
    }
  }
  RemoveDevices(removed);

  std::set<std::string> open_paths;
  for (auto& dev : devices_) {
    open_paths.insert(dev.path);
    // joydev can publish jsN after the matching evdev node is open. A
    // directory change must refresh that association even if eventN persists.
    if (dev.is_gamepad) {
      const int previous = dev.joypad_index;
      PopulateJoystickMaps(dev);
      if (dev.joypad_index != previous) devices_changed_ = true;
    }
  }
  for (const auto& path : desired) {
    if (!open_paths.count(path)) {
      if (!OpenDevicePath(path, grab_input_)) watch_.Reset();
    }
  }
  RebuildDevicePath();
  return !devices_.empty();
}

bool EvdevInput::ConsumeDevicesChanged() {
  const bool changed = devices_changed_;
  devices_changed_ = false;
  return changed;
}

bool EvdevInput::MapKeyCode(const unsigned short code,
                            Button& out_button,
                            bool& out_quit) {
  out_quit = false;

  switch (code) {
    case KEY_UP:
    case BTN_DPAD_UP:
    case BTN_TRIGGER_HAPPY3:
      out_button = Button::Up;
      return true;

    case KEY_DOWN:
    case BTN_DPAD_DOWN:
    case BTN_TRIGGER_HAPPY4:
      out_button = Button::Down;
      return true;

    case KEY_LEFT:
    case BTN_DPAD_LEFT:
    case BTN_TRIGGER_HAPPY1:
      out_button = Button::Left;
      return true;

    case KEY_RIGHT:
    case BTN_DPAD_RIGHT:
    case BTN_TRIGGER_HAPPY2:
      out_button = Button::Right;
      return true;

    case BTN_SOUTH:
    case BTN_TRIGGER:
    case BTN_BASE:
    case BTN_0:
    case KEY_D:
      out_button = Button::A;
      return true;

    case BTN_EAST:
    case BTN_THUMB:
    case BTN_BASE2:
    case BTN_1:
    case KEY_S:
      out_button = Button::B;
      return true;

    case BTN_WEST:
    case BTN_THUMB2:
    case BTN_TOP:
    case BTN_2:
    case KEY_W:
      out_button = Button::X;
      return true;

    case BTN_NORTH:
    case BTN_TOP2:
    case BTN_3:
    case KEY_A:
      out_button = Button::Y;
      return true;

    case BTN_TL:
    case BTN_PINKIE:
    case BTN_4:
    case KEY_Q:
      out_button = Button::L;
      return true;

    case BTN_TR:
    case BTN_BASE5:
    case BTN_5:
    case KEY_E:
      out_button = Button::R;
      return true;

    case BTN_TL2:
      out_button = Button::L2;
      return true;

    case BTN_TR2:
      out_button = Button::R2;
      return true;

    case BTN_THUMBL:
      out_button = Button::L3;
      return true;

    case BTN_THUMBR:
      out_button = Button::R3;
      return true;

    case BTN_START:
    case BTN_BASE4:
    case BTN_7:
    case KEY_ENTER:
      out_button = Button::Start;
      return true;

    case BTN_SELECT:
    case BTN_BASE3:
    case BTN_6:
    case KEY_LEFTSHIFT:
    case KEY_RIGHTSHIFT:
      out_button = Button::Select;
      return true;

    case BTN_MODE:
      out_button = Button::Guide;
      return true;

    case KEY_ESC:
      out_button = Button::B;
      return true;

    default:
      return false;
  }
}

std::string EvdevInput::RetroArchKeyName(const unsigned short code) {
  if (code >= KEY_1 && code <= KEY_9) {
    return std::string(1, static_cast<char>('1' + (code - KEY_1)));
  }
  if (code == KEY_0) {
    return "0";
  }
  switch (code) {
    case KEY_A:
      return "a";
    case KEY_B:
      return "b";
    case KEY_C:
      return "c";
    case KEY_D:
      return "d";
    case KEY_E:
      return "e";
    case KEY_F:
      return "f";
    case KEY_G:
      return "g";
    case KEY_H:
      return "h";
    case KEY_I:
      return "i";
    case KEY_J:
      return "j";
    case KEY_K:
      return "k";
    case KEY_L:
      return "l";
    case KEY_M:
      return "m";
    case KEY_N:
      return "n";
    case KEY_O:
      return "o";
    case KEY_P:
      return "p";
    case KEY_Q:
      return "q";
    case KEY_R:
      return "r";
    case KEY_S:
      return "s";
    case KEY_T:
      return "t";
    case KEY_U:
      return "u";
    case KEY_V:
      return "v";
    case KEY_W:
      return "w";
    case KEY_X:
      return "x";
    case KEY_Y:
      return "y";
    case KEY_Z:
      return "z";
    case KEY_UP:
      return "up";
    case KEY_DOWN:
      return "down";
    case KEY_LEFT:
      return "left";
    case KEY_RIGHT:
      return "right";
    case KEY_ENTER:
      return "enter";
    case KEY_SPACE:
      return "space";
    case KEY_TAB:
      return "tab";
    case KEY_BACKSPACE:
      return "backspace";
    case KEY_ESC:
      return "escape";
    case KEY_LEFTSHIFT:
      return "lshift";
    case KEY_RIGHTSHIFT:
      return "rshift";
    case KEY_LEFTCTRL:
      return "lctrl";
    case KEY_RIGHTCTRL:
      return "rctrl";
    case KEY_LEFTALT:
      return "lalt";
    case KEY_RIGHTALT:
      return "ralt";
    default:
      return {};
  }
}

std::string EvdevInput::RetroArchBindingForEvent(const Device& dev,
                                                 const input_event& event) const {
  if (event.type == EV_KEY) {
    if (dev.is_keyboard) {
      const std::string key = RetroArchKeyName(event.code);
      return key.empty() ? std::string() : "key:" + key;
    }
    const auto it = dev.js_button_index.find(event.code);
    if (it != dev.js_button_index.end()) {
      return "btn:" + std::to_string(it->second);
    }
    // TV mode uses udev and can capture before joydev publishes jsN.
    // This adapter has contiguous buttons 288..297 and only two axes.
    if (dev.usb_snes_layout && event.code >= BTN_TRIGGER && event.code <= BTN_BASE4) {
      return "btn:" + std::to_string(event.code - BTN_TRIGGER);
    }
    return {};
  }
  if (event.type != EV_ABS || event.value == 0) {
    return {};
  }
  if (event.code == ABS_HAT0X) {
    return event.value < 0 ? "btn:h0left" : "btn:h0right";
  }
  if (event.code == ABS_HAT0Y) {
    return event.value < 0 ? "btn:h0up" : "btn:h0down";
  }
  const auto it = dev.js_axis_index.find(event.code);
  const bool xy_fallback = dev.usb_snes_layout && (event.code == ABS_X || event.code == ABS_Y);
  if (it == dev.js_axis_index.end() && !xy_fallback) return {};
  const int index = it == dev.js_axis_index.end() ? event.code - ABS_X : it->second;
  return std::string("axis:") + (event.value < 0 ? "-" : "+") +
         std::to_string(index);
}

bool EvdevInput::WaitAndPoll(InputFrame& out, const int timeout_ms) {
  out.pressed.clear();
  out.events.clear();
  out.quit_requested = false;
  out.devices_changed = false;

  RefreshDevices(false);
  if (devices_.empty()) {
    if (timeout_ms > 0) {
      poll(nullptr, 0, timeout_ms);
    }
    RefreshDevices(false);
    return false;
  }

  std::vector<pollfd> pfds(devices_.size());
  for (std::size_t i = 0; i < devices_.size(); ++i) {
    pfds[i].fd = devices_[i].fd;
    pfds[i].events = POLLIN;
    pfds[i].revents = 0;
  }

  const int pr = poll(pfds.data(), pfds.size(), timeout_ms);
  if (pr <= 0) {
    return false;
  }

  bool has_input = false;
  std::vector<std::string> disconnected;
  for (std::size_t i = 0; i < devices_.size(); ++i) {
    const auto revents = pfds[i].revents;
    if (revents == 0) {
      continue;
    }

    if (revents & (POLLERR | POLLHUP | POLLNVAL)) {
      disconnected.push_back(devices_[i].path);
      continue;
    }

    while (true) {
      input_event ev {};
      const ssize_t n = read(devices_[i].fd, &ev, sizeof(ev));
      if (n == static_cast<ssize_t>(sizeof(ev))) {
        auto push_event = [&](const Button button,
                              const input_event& raw_ev,
                              const bool pressed,
                              const int hold_ms,
                              const bool mapped_button = true) {
          if (pressed) {
            out.pressed.push_back(button);
          }
          out.events.push_back(InputEvent{
              .button = button,
              .mapped_button = mapped_button,
              .device_name = devices_[i].name.empty() ? devices_[i].path : devices_[i].name,
              .device_path = devices_[i].path,
              .bus_type = devices_[i].bus_type,
              .vendor = devices_[i].vendor,
              .product = devices_[i].product,
              .is_bluetooth = devices_[i].is_bluetooth,
              .is_keyboard = devices_[i].is_keyboard,
              .raw_type = raw_ev.type,
              .raw_code = raw_ev.code,
              .raw_value = raw_ev.value,
              .hold_ms = hold_ms,
              .retroarch_joypad_index = devices_[i].joypad_index,
              .retroarch_binding = RetroArchBindingForEvent(devices_[i], raw_ev),
          });
          has_input = true;
        };

        if (ev.type == EV_KEY) {
          Button button = Button::A;
          bool quit = false;
          int hold_ms = 0;
          if (ev.code <= KEY_MAX) {
            if (ev.value == 1) {
              devices_[i].key_down_ms[ev.code] = gb::core::NowMs();
            } else if (ev.value == 0) {
              const auto down_ms = devices_[i].key_down_ms[ev.code];
              devices_[i].key_down_ms[ev.code] = 0;
              if (down_ms > 0) {
                hold_ms = static_cast<int>(gb::core::NowMs() - down_ms);
              }
            }
          }

          const bool snes_key = devices_[i].usb_snes_layout &&
              ev.code >= BTN_TRIGGER && ev.code <= BTN_BASE4;
          if (snes_key) {
            button = kUsbSnesButtons[ev.code - BTN_TRIGGER];
          }
          if (snes_key || MapKeyCode(ev.code, button, quit)) {
            if (ev.value == 0) {
              push_event(button, ev, false, hold_ms);
            }

            if (ev.value == 1 || ev.value == 2) {
              push_event(button, ev, true, 0);
            }
          } else if (ev.code != KEY_ESC) {
            if (ev.value == 0) {
              push_event(Button::A, ev, false, hold_ms, false);
            }
            if (ev.value == 1 || ev.value == 2) {
              push_event(Button::A, ev, true, 0, false);
            }
          } else if (quit) {
            if (ev.value == 1 || ev.value == 2) {
              out.quit_requested = true;
              has_input = true;
            }
          }
        }

        if (ev.type == EV_ABS) {
          auto process_directional_axis = [&](Device::AxisState& axis,
                                              const Button negative,
                                              const Button positive) {
            if (!axis.present) {
              return;
            }
            int direction = 0;
            const auto offset = static_cast<std::int64_t>(ev.value) - axis.center;
            if (offset < -axis.deadzone) {
              direction = -1;
            } else if (offset > axis.deadzone) {
              direction = 1;
            }
            if (direction == axis.last_dir) {
              return;
            }
            axis.last_dir = direction;
            if (direction != 0) {
              // Shell actions and RetroArch capture both expect signed values.
              // On 0..255 pads raw zero is fully left/up, not a release.
              auto centered = ev;
              centered.value = static_cast<int>(std::clamp<std::int64_t>(
                  offset, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
              push_event(direction < 0 ? negative : positive, centered, true, 0);
            }
          };
          auto process_trigger_axis = [&](Device::AxisState& axis,
                                          const Button button) {
            if (!axis.present) {
              return;
            }
            const bool active = ev.value > axis.min + axis.deadzone;
            const int state = active ? 1 : 0;
            if (state == axis.last_dir) {
              return;
            }
            axis.last_dir = state;
            if (active) {
              push_event(button, ev, true, 0);
            }
          };
          if (ev.code == ABS_HAT0X) {
            if (ev.value < 0) {
              push_event(Button::Left, ev, true, 0);
            } else if (ev.value > 0) {
              push_event(Button::Right, ev, true, 0);
            }
          } else if (ev.code == ABS_HAT0Y) {
            if (ev.value < 0) {
              push_event(Button::Up, ev, true, 0);
            } else if (ev.value > 0) {
              push_event(Button::Down, ev, true, 0);
            }
          } else if (ev.code == ABS_X) {
            process_directional_axis(devices_[i].abs_x,
                                     devices_[i].directions_on_xy ? Button::Left : Button::LeftStickLeft,
                                     devices_[i].directions_on_xy ? Button::Right : Button::LeftStickRight);
          } else if (ev.code == ABS_Y) {
            process_directional_axis(devices_[i].abs_y,
                                     devices_[i].directions_on_xy ? Button::Up : Button::LeftStickUp,
                                     devices_[i].directions_on_xy ? Button::Down : Button::LeftStickDown);
          } else if (ev.code == ABS_RX) {
            process_directional_axis(devices_[i].abs_rx, Button::RightStickLeft,
                                     Button::RightStickRight);
          } else if (ev.code == ABS_RY) {
            process_directional_axis(devices_[i].abs_ry, Button::RightStickUp,
                                     Button::RightStickDown);
          } else if (ev.code == ABS_Z) {
            process_trigger_axis(devices_[i].abs_z, Button::L2);
          } else if (ev.code == ABS_RZ) {
            process_trigger_axis(devices_[i].abs_rz, Button::R2);
          } else if (ev.code == ABS_BRAKE) {
            process_trigger_axis(devices_[i].abs_brake, Button::L2);
          } else if (ev.code == ABS_GAS) {
            process_trigger_axis(devices_[i].abs_gas, Button::R2);
          }
        }

        continue;
      }

      if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        break;
      }

      if (n < 0) {
        core::Log(core::LogLevel::Warn,
                  "evdev read failed on " + devices_[i].path + ": " +
                      std::string(std::strerror(errno)));
        disconnected.push_back(devices_[i].path);
        break;
      }

      if (n == 0) {
        disconnected.push_back(devices_[i].path);
      }
      break;
    }
  }

  if (!disconnected.empty()) watch_.Reset();
  RemoveDevices(disconnected);

  return has_input;
}

void EvdevInput::Shutdown() {
  watch_.Reset();
  for (auto& dev : devices_) {
    if (dev.fd < 0) {
      continue;
    }
    if (dev.grabbed) {
      ioctl(dev.fd, EVIOCGRAB, 0);
      dev.grabbed = false;
    }
    close(dev.fd);
    dev.fd = -1;
  }
  devices_.clear();
  device_path_.clear();
}

void EvdevInput::ReleaseDeviceGrabs() {
  for (auto& dev : devices_) {
    if (dev.fd < 0 || !dev.grabbed) {
      continue;
    }
    if (ioctl(dev.fd, EVIOCGRAB, 0) == 0) {
      dev.grabbed = false;
    } else {
      core::Log(core::LogLevel::Warn,
                "evdev ungrab failed for " + dev.path + ": " +
                    std::string(std::strerror(errno)));
    }
  }
}

void EvdevInput::AcquireDeviceGrabs() {
  RefreshDevices(true);
  for (auto& dev : devices_) {
    if (dev.fd < 0 || dev.grabbed) {
      continue;
    }
    if (ioctl(dev.fd, EVIOCGRAB, 1) == 0) {
      dev.grabbed = true;
    } else {
      core::Log(core::LogLevel::Warn,
                "evdev re-grab failed for " + dev.path + ": " +
                    std::string(std::strerror(errno)));
    }
  }
}

const std::string& EvdevInput::DevicePath() const { return device_path_; }

std::size_t EvdevInput::DeviceCount() const { return devices_.size(); }

std::vector<EvdevDeviceInfo> EvdevInput::ConnectedDevices() const {
  std::vector<EvdevDeviceInfo> out;
  out.reserve(devices_.size());
  for (const auto& dev : devices_) {
    out.push_back(EvdevDeviceInfo{
        .path = dev.path,
        .name = dev.name,
        .bus = dev.bus,
        .bus_type = dev.bus_type,
        .vendor = dev.vendor,
        .product = dev.product,
        .is_bluetooth = dev.is_bluetooth,
        .is_gamepad = dev.is_gamepad,
        .is_keyboard = dev.is_keyboard,
        .joypad_index = dev.joypad_index,
        .directions_on_xy = dev.directions_on_xy,
        .usb_snes_layout = dev.usb_snes_layout,
    });
  }
  return out;
}

}  // namespace gb::platform
