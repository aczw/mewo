#pragma once

#include <string>
#include <string_view>

namespace mewo::impl {

inline constexpr int kProjectFormatVersion = 1;

inline constexpr std::string_view kManifestExtension = ".mewo";
inline constexpr std::string_view kPassExtension = ".wgsl";

inline constexpr std::string_view kCommonFileName = "common.wgsl";
inline constexpr std::string_view kPassesDir = "passes";

std::string pass_path(std::string_view pass_name);

}  // namespace mewo::impl
