#include "impl/project/serializer.hpp"

#include "core/pass.hpp"
#include "impl/project.hpp"
#include "impl/project/format.hpp"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace mewo::impl {
namespace {

std::string manifest_bytes(const Project& project) {
  using nlohmann::ordered_json;

  ordered_json manifest;
  manifest["version"] = kProjectFormatVersion;
  manifest["passes"] = ordered_json::array();
  for (const Pass& pass : project.passes())
    manifest["passes"].emplace_back(ordered_json{{"name", pass.name()}});

  return manifest.dump(2) + "\n";
}

}  // namespace

std::vector<ProjectFile> serialize(const Project& project) {
  std::vector<ProjectFile> files;

  for (const Pass& pass : project.passes()) {
    files.push_back({
      .path = std::string(kPassesDir) + "/" + pass.name() + std::string(kPassExtension),
      .bytes = pass.source(),
    });
  }

  files.push_back({.path = std::string(kCommonFileName), .bytes = project.common_source()});
  files.push_back({
    .path = project.name() + std::string(kManifestExtension),
    .bytes = manifest_bytes(project),
  });

  return files;
}

}  // namespace mewo::impl
