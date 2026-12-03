#pragma once

#include "impl/project.hpp"

#include <string>
#include <vector>

namespace mewo::impl {

struct ProjectFile {
  std::string path;
  std::string bytes;
};

/**
 * Manifest is always the last entry. The order of the other entries is unspecified.
 * Paths are relative and use `/` as the separator.
 */
std::vector<ProjectFile> serialize(const Project& project);

}  // namespace mewo::impl
