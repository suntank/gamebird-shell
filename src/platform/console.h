#pragma once

#include <bitset>
#include <functional>
#include <linux/input.h>
#include <string_view>

namespace gb::platform {

// Called only after the framebuffer and evdev grabs have been released.
// Return immediately if no usable local keyboard and text VT are available.
void RunLocalConsole();

namespace console {
bool IsKeyboard(unsigned bus, std::string_view path, std::string_view address,
                const std::bitset<KEY_CNT>& keys);
bool RunSession(int tty, const std::function<bool()>& keyboard_present);
}  // namespace console
}  // namespace gb::platform
