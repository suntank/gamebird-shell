#include "platform/console.h"

#include <array>
#include <cerrno>
#include <cctype>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <fcntl.h>
#include <linux/kd.h>
#include <linux/major.h>
#include <linux/vt.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <termios.h>
#include <thread>
#include <unistd.h>

namespace gb::platform {
namespace {
using namespace std::chrono_literals;

bool BluetoothAddress(std::string_view address) {
  if (address.size() != 17) return false;
  for (size_t i = 0; i < address.size(); ++i) {
    if (i % 3 == 2 ? address[i] != ':' : !std::isxdigit(static_cast<unsigned char>(address[i])))
      return false;
  }
  return true;
}

bool HasKeyboard() {
  namespace fs = std::filesystem;
  std::error_code ec;
  for (fs::directory_iterator it("/sys/class/input", ec), end; !ec && it != end; it.increment(ec)) {
    const auto event = it->path().filename().string();
    if (!event.starts_with("event")) continue;
    std::error_code missing;
    const auto path = fs::canonical(it->path() / "device", missing);
    if (missing) continue;
    const int fd = open(("/dev/input/" + event).c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) continue;
    input_id id{};
    char address[80]{};
    std::array<unsigned char, (KEY_CNT + 7) / 8> raw{};
    const bool ok = ioctl(fd, EVIOCGID, &id) == 0 &&
                    ioctl(fd, EVIOCGBIT(EV_KEY, raw.size()), raw.data()) > 0;
    if (id.bustype == BUS_BLUETOOTH) ioctl(fd, EVIOCGUNIQ(sizeof(address) - 1), address);
    close(fd);
    if (!ok) continue;
    std::bitset<KEY_CNT> keys;
    for (int i = 0; i < KEY_CNT; ++i) keys[i] = raw[i / 8] & (1u << (i % 8));
    if (console::IsKeyboard(id.bustype, path.native(), address, keys)) return true;
  }
  return false;
}

bool LocalTextVT(int fd) {
  struct stat info{};
  vt_stat vt{};
  int mode = 0, keyboard = 0;
  return fstat(fd, &info) == 0 && S_ISCHR(info.st_mode) &&
         major(info.st_rdev) == TTY_MAJOR && minor(info.st_rdev) == 1 &&
         ioctl(fd, VT_GETSTATE, &vt) == 0 && vt.v_active == 1 &&
         ioctl(fd, KDGETMODE, &mode) == 0 && mode == KD_TEXT &&
         ioctl(fd, KDGKBMODE, &keyboard) == 0 && (keyboard == K_UNICODE || keyboard == K_XLATE);
}
}  // namespace

bool console::IsKeyboard(unsigned bus, std::string_view path, std::string_view address,
                         const std::bitset<KEY_CNT>& keys) {
  // uinput can claim a USB bus ID. Require a physical USB HID ancestor.
  // BlueZ keyboards can live under UHID, with a Bluetooth HID ID and peer address.
  const bool usb = bus == BUS_USB && path.find("/usb") != path.npos &&
                   path.find("/0003:") != path.npos && path.find("/virtual/") == path.npos;
  const bool bluetooth = bus == BUS_BLUETOOTH && path.find("/0005:") != path.npos &&
      (path.find("/bluetooth/") != path.npos ||
       (path.find("/misc/uhid/") != path.npos && BluetoothAddress(address)));
  if (!usb && !bluetooth) return false;
  if (keys[BTN_GAMEPAD] || keys[BTN_JOYSTICK] || keys[BTN_DPAD_UP] || keys[BTN_START]) return false;
  for (int code : {KEY_ENTER, KEY_SPACE, KEY_BACKSPACE, KEY_LEFTSHIFT, KEY_TAB,
                   KEY_A, KEY_E, KEY_I, KEY_M, KEY_Q, KEY_T, KEY_X, KEY_Z}) {
    if (!keys[code]) return false;
  }
  return true;
}

bool console::RunSession(int tty, const std::function<bool()>& keyboard_present) {
  const auto parent = getpgrp();
  termios original{};
  if (!getuid() || !getgid() || getuid() != geteuid() || getgid() != getegid() ||
      tcgetpgrp(tty) != parent || tcgetattr(tty, &original) != 0 || !keyboard_present())
    return false;

  // No buffered controller/keyboard input should enter the interpreter.
  if (tcflush(tty, TCIFLUSH) != 0) return false;
  const auto child = fork();
  if (child < 0) return false;
  if (!child) {
    signal(SIGTTOU, SIG_IGN);
    if (setpgid(0, 0) != 0 || tcsetpgrp(tty, getpid()) != 0 ||
        dup2(tty, STDIN_FILENO) < 0 || dup2(tty, STDOUT_FILENO) < 0 ||
        dup2(tty, STDERR_FILENO) < 0) _exit(126);
    if (tty > STDERR_FILENO) close(tty);
    signal(SIGTTOU, SIG_DFL);
    constexpr char prompt[] = "\033[2J\033[HGame Bird console\r\nType exit to return.\r\n";
    const auto ignored = write(STDOUT_FILENO, prompt, sizeof(prompt) - 1);
    (void)ignored;
    // Keep service variables and shell history out of the local console.
    char term[] = "TERM=linux", history[] = "HISTFILE=/dev/null";
    char path[] = "PATH=/usr/local/bin:/usr/bin:/bin";
    char home[] = "HOME=/home/gamebird", user[] = "USER=gamebird";
    char* environment[] = {term, history, path, home, user, nullptr};
    execle("/bin/bash", "bash", "--noprofile", "--norc", "-i", nullptr, environment);
    _exit(127);
  }

  bool unplugged = false;
  int status = 0;
  while (true) {
    const auto result = waitpid(child, &status, WNOHANG);
    if (result == child || (result < 0 && errno != EINTR)) break;
    if (unplugged || !keyboard_present()) {
      // A running command may own the terminal in a separate job-control
      // process group. Hang up both, then bound the wait for a stubborn shell.
      const auto foreground = tcgetpgrp(tty);
      if (foreground > 0 && foreground != parent && foreground != child && getsid(foreground) == getsid(0))
        kill(-foreground, SIGHUP);
      kill(child, unplugged ? SIGKILL : SIGHUP);
      unplugged = true;
    }
    std::this_thread::sleep_for(200ms);
  }
  // Reclaim the terminal while still in its background process group.
  sigset_t block{}, saved{};
  sigemptyset(&block);
  sigaddset(&block, SIGTTOU);
  sigprocmask(SIG_BLOCK, &block, &saved);
  tcsetpgrp(tty, parent);
  tcsetattr(tty, TCSAFLUSH, &original);
  sigprocmask(SIG_SETMASK, &saved, nullptr);
  return unplugged || (WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

void RunLocalConsole() {
  // gbshell.service supplies tty1 on stdin and routes stdout/stderr to the
  // journal. Never run on a remote PTY, as root or under another account.
  const auto* user = getpwnam("gamebird");
  if (!user || user->pw_uid != getuid() || !LocalTextVT(STDIN_FILENO)) return;
  const int tty = open("/dev/tty", O_RDWR | O_CLOEXEC | O_NOCTTY);
  if (tty < 0) return;
  console::RunSession(tty, [] { return LocalTextVT(STDIN_FILENO) && HasKeyboard(); });
  close(tty);
}

}  // namespace gb::platform
