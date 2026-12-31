// Drive the real directory watch, FIFO event reads, device probing and binding
// capture without requiring /dev/uinput, root, or any attached controllers.
#include "platform/input_evdev.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <fcntl.h>
#include <linux/joystick.h>
#include <sys/ioctl.h>
#include <sys/stat.h>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

namespace gb::platform {

struct Adapter {
  input_id id{BUS_USB, 0x081f, 0xe401, 1};
  std::string name = "USB gamepad           ";
  std::vector<unsigned short> keys{BTN_TRIGGER, BTN_THUMB, BTN_THUMB2, BTN_TOP, BTN_TOP2,
                                   BTN_PINKIE, BTN_BASE, BTN_BASE2, BTN_BASE3, BTN_BASE4};
  std::vector<unsigned char> axes{ABS_X, ABS_Y};
  int minimum = 0;
  int maximum = 255;
} adapter;

// Namespace-local overloads substitute only the ioctl replies. The production
// translation unit below still uses real open/read/poll/inotify/sysfs traversal.
int ioctl(int, unsigned long req, int) { return req == EVIOCGRAB ? 0 : -1; }
int ioctl(int, unsigned long req, void* dst) {
  auto bits = [&](const auto& codes) {
    for (auto code : codes) {
      CHECK(static_cast<unsigned>(code / 8) < _IOC_SIZE(req));
      static_cast<unsigned char*>(dst)[code / 8] |= 1u << (code % 8);
    }
    return 0;
  };
  if (req == EVIOCGNAME(256)) {
    std::memcpy(dst, adapter.name.c_str(), adapter.name.size() + 1);
    return static_cast<int>(adapter.name.size() + 1);
  }
  if (req == EVIOCGID) *static_cast<input_id*>(dst) = adapter.id;
  else if (req == EVIOCGBIT(0, (EV_MAX + 8) / 8)) return bits(std::array{EV_KEY, EV_ABS});
  else if (req == EVIOCGBIT(EV_KEY, (KEY_MAX + 8) / 8)) return bits(adapter.keys);
  else if (req == EVIOCGBIT(EV_ABS, (ABS_MAX + 8) / 8)) return bits(adapter.axes);
  else if (req == JSIOCGAXES) *static_cast<unsigned char*>(dst) = adapter.axes.size();
  else if (req == JSIOCGAXMAP) {
    std::copy(adapter.axes.begin(), adapter.axes.end(), static_cast<unsigned char*>(dst));
  } else if (req == JSIOCGBTNMAP) {
    std::copy(adapter.keys.begin(), adapter.keys.end(), static_cast<unsigned short*>(dst));
  } else {
    for (auto code : adapter.axes) {
      if (req == EVIOCGABS(code)) {
        auto* info = static_cast<input_absinfo*>(dst);
        info->minimum = adapter.minimum;
        info->maximum = adapter.maximum;
        if (adapter.id.vendor == 0x081f) {
          info->value = 127;
          info->flat = 15;
        }
        return 0;
      }
    }
    return -1;
  }
  return 0;
}

}  // namespace gb::platform

#include "../src/platform/input_evdev.cpp"

namespace fs = std::filesystem;
using namespace gb::platform;

struct Fixture {
  fs::path root;
  int feed = -1;
  Fixture() {
    char dir[] = "input-test-XXXXXX";
    CHECK(mkdtemp(dir));
    root = fs::absolute(dir);
    fs::create_directory(root / "input");
    fs::create_directories(root / "sys/adapter");
    for (const auto* name : {"event0", "js0", "js2"}) {
      fs::create_directory(root / "sys" / name);
      fs::create_directory_symlink(root / "sys/adapter", root / "sys" / name / "device");
    }
  }
  void plug() {
    const auto path = root / "input/event0";
    if (feed >= 0) close(feed);
    fs::remove(path);
    CHECK(mkfifo(path.c_str(), 0600) == 0);
    feed = open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    CHECK(feed >= 0);
  }
  ~Fixture() {
    if (feed >= 0) close(feed);
    fs::remove_all(root);
  }
  void send(unsigned short type, unsigned short code, int value) const {
    input_event ev{{}, type, code, value};
    CHECK(write(feed, &ev, sizeof(ev)) == sizeof(ev));
  }
};

int main() {
  Fixture fixture;
  EvdevInput input(fixture.root / "input", fixture.root / "sys");
  CHECK(input.Init("auto", false, true) && input.DeviceCount() == 0);
  fixture.plug();
  CHECK(input.RefreshDevices(true) && input.ConsumeDevicesChanged());
  auto device = [&] { return input.ConnectedDevices().at(0); };
  CHECK(device().is_gamepad && device().directions_on_xy && device().joypad_index == -1);
  InputFrame frame;
  auto poll_one = [&](unsigned short type, unsigned short code, int value,
                      Button button, const std::string& binding) {
    fixture.send(type, code, value);
    CHECK(input.WaitAndPoll(frame, 0) && frame.events.size() == 1);
    const auto& event = frame.events[0];
    CHECK(event.mapped_button && event.button == button && event.raw_code == code);
    CHECK(event.retroarch_binding == binding);
    CHECK(event.retroarch_joypad_index == device().joypad_index);
    return event.raw_value;
  };
  CHECK(poll_one(EV_KEY, BTN_BASE4, 1, Button::Start, "btn:9") == 1);
  CHECK(poll_one(EV_KEY, BTN_BASE4, 0, Button::Start, "btn:9") == 0);
  CHECK(poll_one(EV_ABS, ABS_X, 255, Button::Right, "axis:+0") > 0);
  CHECK(poll_one(EV_ABS, ABS_Y, 255, Button::Down, "axis:+1") > 0);
  std::ofstream(fixture.root / "input/js0");
  CHECK(input.RefreshDevices(true) && input.ConsumeDevicesChanged() && device().joypad_index == 0);
  fixture.send(EV_ABS, ABS_X, 0);
  fixture.send(EV_ABS, ABS_Y, 0);
  CHECK(input.WaitAndPoll(frame, 0) && frame.events.size() == 2);
  CHECK(frame.events[0].button == Button::Left && frame.events[0].raw_value < 0);
  CHECK(frame.events[1].button == Button::Up && frame.events[1].raw_value < 0);
  CHECK(frame.events[0].retroarch_binding == "axis:-0");
  CHECK(frame.events[1].retroarch_binding == "axis:-1");
  fixture.send(EV_ABS, ABS_X, 0);
  fixture.send(EV_ABS, ABS_X, 127);
  fixture.send(EV_ABS, ABS_Y, 128);
  CHECK(!input.WaitAndPoll(frame, 0) && frame.events.empty());
  CHECK(poll_one(EV_ABS, ABS_X, 255, Button::Right, "axis:+0") > 0);
  CHECK(poll_one(EV_ABS, ABS_Y, 255, Button::Down, "axis:+1") > 0);
  constexpr std::array buttons{Button::X, Button::A, Button::B, Button::Y, Button::L,
                               Button::R, Button::L2, Button::R2, Button::Select, Button::Start};
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    for (int value : {1, 0}) {
      CHECK(poll_one(EV_KEY, BTN_TRIGGER + i, value, buttons[i], "btn:" + std::to_string(i)) == value);
    }
  }
  fs::rename(fixture.root / "input/js0", fixture.root / "input/js2");
  CHECK(input.RefreshDevices(true) && input.ConsumeDevicesChanged() && device().joypad_index == 2);

  // A replacement can reuse event0, and an analog joystick can look similar.
  adapter.id.vendor = 0x1234;
  fixture.plug();
  CHECK(input.RefreshDevices(true) && !device().directions_on_xy);
  CHECK(poll_one(EV_ABS, ABS_X, 0, Button::LeftStickLeft, "axis:-0") < 0);
  CHECK(poll_one(EV_KEY, BTN_TRIGGER, 1, Button::A, "btn:0") == 1);
  adapter.keys = {BTN_0, BTN_1, BTN_2, BTN_3, BTN_4, BTN_5, BTN_6, BTN_7};
  adapter.minimum = -1;
  adapter.maximum = 1;
  fixture.plug();
  CHECK(input.RefreshDevices(true) && device().directions_on_xy);
  CHECK(poll_one(EV_ABS, ABS_Y, -1, Button::Up, "axis:-1") == -1);
  CHECK(poll_one(EV_KEY, BTN_7, 1, Button::Start, "btn:7") == 1);

  adapter.keys = {BTN_SOUTH, BTN_EAST, BTN_START};
  adapter.axes = {ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_HAT0X, ABS_HAT0Y};
  adapter.minimum = -32768;
  adapter.maximum = 32767;
  fixture.plug();
  CHECK(input.RefreshDevices(true) && !device().directions_on_xy);
  CHECK(poll_one(EV_ABS, ABS_X, -26000, Button::LeftStickLeft, "axis:-0") == -26000);
  CHECK(poll_one(EV_ABS, ABS_RY, 26000, Button::RightStickDown, "axis:+3") == 26000);
  CHECK(poll_one(EV_ABS, ABS_HAT0Y, -1, Button::Up, "btn:h0up") == -1);

  adapter.name = "Game Bird Controls";
  adapter.id.bustype = BUS_HOST;
  adapter.keys = {BTN_SOUTH, BTN_DPAD_LEFT, BTN_START};
  adapter.axes.clear();
  fixture.plug();
  CHECK(input.RefreshDevices(true) && device().is_gamepad && !device().directions_on_xy);
  CHECK(poll_one(EV_KEY, BTN_DPAD_LEFT, 1, Button::Left, "btn:1") == 1);
  adapter = Adapter{};
  adapter.keys = {BTN_MOUSE, BTN_TRIGGER, BTN_THUMB};
  fixture.plug();
  CHECK(!input.RefreshDevices(true) && input.DeviceCount() == 0);
}
