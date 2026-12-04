#pragma once

#include "core/pinned.hpp"
#include "impl/project.hpp"
#include "impl/project/format.hpp"

#include <expected>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

namespace mewo::impl {

struct LoadError {
  enum class Kind {
    kInvalidManifest,
    kInvalidProjectName,
    kMissingVersionKey,
    kInvalidVersion,
    kMissingPassesKey,
    kInvalidPasses,
    kInvalidPassEntry,
  };

  Kind kind;
  std::string message;
};

class ProjectLoader : private Pinned {
 public:
  static std::expected<std::unique_ptr<ProjectLoader>, LoadError> create(
    std::string_view manifest_name,
    std::string_view manifest_bytes
  );

  bool provide_pass_bytes(std::string_view pass_path, std::string_view bytes);

  void provide_common_bytes(std::string_view bytes) { common_bytes_ = bytes; }

  auto retrieve_pass_paths() const {
    return pass_entries_ | std::views::transform(&PassEntry::path);
  }

  std::optional<std::unique_ptr<Project>> finish();

 private:
  struct PassEntry {
    std::string name;
    std::string path;
    std::optional<std::string> bytes;
  };

  ProjectLoader() = default;

  void set_name(std::string_view project_name) { name_ = project_name; }

  void add_pass_entry(std::string_view pass_name) {
    pass_entries_.emplace_back(
      PassEntry{std::string(pass_name), pass_path(pass_name), std::nullopt}
    );
  }

  std::string name_;
  std::vector<PassEntry> pass_entries_;
  std::optional<std::string> common_bytes_;
};

}  // namespace mewo::impl

struct mewo_project_loader {
  std::expected<std::unique_ptr<mewo::impl::ProjectLoader>, mewo::impl::LoadError> impl;
};
