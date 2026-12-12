#pragma once

#include <cerrno>
#include <sys/inotify.h>
#include <unistd.h>

namespace gb::platform {

// Only the absence of events is a cache hit. A change, overflow, lost watch
// or unsupported filesystem always takes the normal discovery path.
class InputWatch {
 public:
  InputWatch() = default;
  InputWatch(const InputWatch&) = delete;
  InputWatch& operator=(const InputWatch&) = delete;
  ~InputWatch() { Reset(); }

  void Reset() {
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
  }

  void Start(const char* directory) {
    Reset();
    fd_ = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    constexpr auto changes = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO |
                             IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF;
    if (fd_ >= 0 && inotify_add_watch(fd_, directory, changes) < 0) Reset();
  }

  bool Unchanged() {
    if (fd_ < 0) return false;
    alignas(inotify_event) char events[1024];
    if (read(fd_, events, sizeof(events)) < 0 && errno == EAGAIN) return true;
    Reset();
    return false;
  }

 private:
  int fd_ = -1;
};

}  // namespace gb::platform
