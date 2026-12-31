#pragma once

#include <iosfwd>
#include <string>
#include <utility>
#include <vector>

namespace gb::core {

// Each binding value is encoded as key:<name>, btn:<index-or-hat>, or
// axis:<signed-index>. Control names use RetroPad names such as "up" and "a".
std::string BuildRetroArchInputConfig(
    const std::string& device_name,
    const std::vector<std::pair<std::string, std::string>>& bindings,
    int joypad_index = -1);

std::string BuildRetroArchInputConfig(
    const std::string& device_name,
    const std::vector<std::pair<std::string, std::string>>& bindings,
    const std::vector<int>& active_joypad_indices);

// Retain TV driver, audio and fallback settings unless a live binding replaces them.
std::string MergeRetroArchTvInputConfig(std::istream& tv_input, const std::string& generated);

bool WriteRetroArchInputConfig(
    const std::string& path,
    const std::string& device_name,
    const std::vector<std::pair<std::string, std::string>>& bindings,
    int joypad_index,
    std::string& error);

bool WriteRetroArchInputConfig(
    const std::string& path,
    const std::string& device_name,
    const std::vector<std::pair<std::string, std::string>>& bindings,
    const std::vector<int>& active_joypad_indices,
    std::string& error);

}  // namespace gb::core
