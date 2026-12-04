#include "impl/project/loader.hpp"

#include "core/validation.hpp"
#include "impl/project.hpp"
#include "impl/project/format.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mewo::impl {
namespace {

std::unexpected<LoadError> load_err(LoadError::Kind kind, std::string_view message) {
  return std::unexpected(LoadError{kind, std::string(message)});
}

}  // namespace

std::expected<std::unique_ptr<ProjectLoader>, LoadError> ProjectLoader::create(
  std::string_view manifest_name,
  std::string_view manifest_bytes
) {
  // Constructor is private so can't use `std::make_unique`
  std::unique_ptr<ProjectLoader> loader(new ProjectLoader());

  if (!manifest_name.ends_with(kManifestExtension))
    return load_err(LoadError::Kind::kInvalidManifest, "manifest does not end in .mewo");

  auto project_name = manifest_name.substr(0, manifest_name.size() - kManifestExtension.size());
  if (!is_valid_name(project_name))
    return load_err(LoadError::Kind::kInvalidProjectName, "project name is invalid");
  loader->set_name(project_name);

  using nlohmann::ordered_json;
  ordered_json manifest = ordered_json::parse(manifest_bytes, nullptr, false);
  if (manifest.is_discarded())
    return load_err(LoadError::Kind::kInvalidManifest, "manifest is not valid JSON");

  if (!manifest.contains("version"))
    return load_err(LoadError::Kind::kMissingVersionKey, "manifest is missing \"version\" key");

  const auto& version = manifest["version"];
  if (!version.is_number_integer())
    return load_err(LoadError::Kind::kInvalidVersion, "\"version\" is not an integer");
  if (version < 1 || version > kProjectFormatVersion)
    return load_err(LoadError::Kind::kInvalidVersion, "invalid \"version\" value");

  if (!manifest.contains("passes"))
    return load_err(LoadError::Kind::kMissingPassesKey, "manifest is missing \"passes\" key");

  const auto& passes = manifest["passes"];
  if (!passes.is_array() || passes.empty())
    return load_err(LoadError::Kind::kInvalidPasses, "\"passes\" is not an array or is empty");

  std::vector<std::string> pass_names;
  for (const auto& it : passes) {
    if (!it.is_object())
      return load_err(LoadError::Kind::kInvalidPassEntry, "pass entry is not an object");
    if (!it.contains("name"))
      return load_err(
        LoadError::Kind::kInvalidPassEntry, "pass entry does not contain \"name\" key"
      );

    const auto& name = it["name"];
    if (!name.is_string())
      return load_err(LoadError::Kind::kInvalidPassEntry, "\"name\" is not a string");
    if (!is_valid_name(name))
      return load_err(LoadError::Kind::kInvalidPassEntry, "pass name is invalid");
    if (std::ranges::any_of(pass_names, [&name](const std::string& pass_name) {
          return equals_ignore_case(pass_name, name);
        })) {
      return load_err(
        LoadError::Kind::kInvalidPassEntry,
        std::format("duplicate \"{}\" pass entry found", name.get<std::string_view>())
      );
    }

    pass_names.emplace_back(name);
    loader->add_pass_entry(name);
  }

  return loader;
}

bool ProjectLoader::provide_pass_bytes(std::string_view pass_path, std::string_view bytes) {
  auto it = std::ranges::find(pass_entries_, pass_path, &PassEntry::path);
  if (it == pass_entries_.end())
    return false;

  it->bytes = bytes;
  return true;
}

std::optional<std::unique_ptr<Project>> ProjectLoader::finish() {
  PassEntry& first = pass_entries_.front();

  if (!first.bytes.has_value())
    return std::nullopt;

  auto project = Project::create(name_, std::move(first.name), std::move(first.bytes.value()));

  for (std::size_t idx = 1; idx < pass_entries_.size(); ++idx) {
    PassEntry& entry = pass_entries_[idx];

    if (!entry.bytes.has_value())
      return std::nullopt;

    project.value()->add_pass(std::move(entry.name), std::move(entry.bytes.value()));
  }

  project.value()->set_common_source(common_bytes_.value_or(""));

  return project;
}

}  // namespace mewo::impl
