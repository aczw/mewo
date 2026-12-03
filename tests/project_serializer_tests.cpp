#include "core/pass.hpp"
#include "impl/project.hpp"
#include "impl/project/serializer.hpp"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using mewo::Pass;
using mewo::impl::Project;
using mewo::impl::ProjectFile;
using mewo::impl::serialize;

constexpr std::string_view kProjectName = "Project";
constexpr std::string_view kName = "Pass";
constexpr std::string_view kSource = "fn main(frag_coord: vec2f) -> vec4f { return vec4f(1.0); }";

/** A project whose single pass is named `kName` with source `kSource`. */
std::unique_ptr<Project> create_project() {
  std::optional<std::unique_ptr<Project>> project =
    Project::create(kProjectName, std::string(kName), std::string(kSource));
  REQUIRE(project);
  return std::move(project.value());
}

Pass::Id add_pass(Project& project, std::string name, std::string source) {
  std::optional<Pass::Id> id = project.add_pass(std::move(name), std::move(source));
  REQUIRE(id);
  return id.value();
}

/** The file with this path, or nothing. Looks up by path because only the manifest's position is guaranteed. */
const ProjectFile* find_file(const std::vector<ProjectFile>& files, std::string_view path) {
  for (const ProjectFile& file : files) {
    if (file.path == path)
      return &file;
  }
  return nullptr;
}

/** The bytes of the file with this path; fails the test if there is none. */
const std::string& file_bytes(const std::vector<ProjectFile>& files, std::string_view path) {
  const ProjectFile* file = find_file(files, path);
  INFO("path: " << path);
  REQUIRE(file != nullptr);
  return file->bytes;
}

}  // namespace

TEST_CASE("serialized manifest is the last entry", "[serializer]") {
  std::unique_ptr<Project> project = create_project();

  SECTION("with one pass") {}

  SECTION("with several passes") {
    add_pass(*project, "Blur", "");
    add_pass(*project, "Tonemap", "");
  }

  std::vector<ProjectFile> files = serialize(*project);

  REQUIRE_FALSE(files.empty());
  CHECK(files.back().path == "Project.mewo");
}

TEST_CASE("serialized one-pass project has the exact expected files", "[serializer]") {
  std::unique_ptr<Project> project = create_project();

  std::vector<ProjectFile> files = serialize(*project);

  CHECK(files.size() == 3);
  CHECK(file_bytes(files, "passes/Pass.wgsl") == kSource);
  CHECK(file_bytes(files, "common.wgsl").empty());
  CHECK(file_bytes(files, "Project.mewo") == R"({
  "version": 1,
  "passes": [
    {
      "name": "Pass"
    }
  ]
}
)");
}

TEST_CASE("serialized manifest lists passes in list order", "[serializer]") {
  std::unique_ptr<Project> project = create_project();
  add_pass(*project, "Blur", "");
  Pass::Id tonemap = add_pass(*project, "Tonemap", "");
  REQUIRE(project->move_pass(tonemap, 0));

  std::vector<ProjectFile> files = serialize(*project);

  CHECK(file_bytes(files, "Project.mewo") == R"({
  "version": 1,
  "passes": [
    {
      "name": "Tonemap"
    },
    {
      "name": "Pass"
    },
    {
      "name": "Blur"
    }
  ]
}
)");
}

TEST_CASE("serialized project has one file per pass with its source", "[serializer]") {
  std::unique_ptr<Project> project = create_project();
  add_pass(*project, "Blur", "// blur");
  add_pass(*project, "Tone map (v2)", "// tone map\r\nwith CRLF\r\n");

  std::vector<ProjectFile> files = serialize(*project);

  // Every pass, plus common.wgsl and the manifest; nothing else.
  CHECK(files.size() == 5);
  CHECK(file_bytes(files, "passes/Pass.wgsl") == kSource);
  CHECK(file_bytes(files, "passes/Blur.wgsl") == "// blur");
  // Sources are written byte for byte, line endings included.
  CHECK(file_bytes(files, "passes/Tone map (v2).wgsl") == "// tone map\r\nwith CRLF\r\n");
}

TEST_CASE("serialized project always contains common.wgsl", "[serializer]") {
  std::unique_ptr<Project> project = create_project();

  SECTION("empty when there is no Common source") {
    CHECK(file_bytes(serialize(*project), "common.wgsl").empty());
  }

  SECTION("with the Common source") {
    project->set_common_source("fn helper() -> f32 { return 1.0; }");
    CHECK(file_bytes(serialize(*project), "common.wgsl") == "fn helper() -> f32 { return 1.0; }");
  }

  SECTION("empty again after Common is cleared") {
    project->set_common_source("fn helper() -> f32 { return 1.0; }");
    project->set_common_source("");
    CHECK(file_bytes(serialize(*project), "common.wgsl").empty());
  }
}

TEST_CASE("serialized paths follow renames", "[serializer]") {
  std::unique_ptr<Project> project = create_project();

  SECTION("renaming a pass renames its file and manifest entry") {
    REQUIRE(project->set_pass_name(project->passes().front().id(), "Scene"));

    std::vector<ProjectFile> files = serialize(*project);

    CHECK(find_file(files, "passes/Pass.wgsl") == nullptr);
    CHECK(file_bytes(files, "passes/Scene.wgsl") == kSource);
    CHECK(file_bytes(files, "Project.mewo").find(R"("name": "Scene")") != std::string::npos);
  }

  SECTION("renaming the project renames the manifest") {
    REQUIRE(project->set_name("Bloom Test"));

    std::vector<ProjectFile> files = serialize(*project);

    CHECK(find_file(files, "Project.mewo") == nullptr);
    CHECK(files.back().path == "Bloom Test.mewo");
  }
}

TEST_CASE("serialized paths use forward slashes", "[serializer]") {
  std::unique_ptr<Project> project = create_project();
  add_pass(*project, "Blur", "");

  for (const ProjectFile& file : serialize(*project)) {
    INFO("path: " << file.path);
    CHECK(file.path.find('\\') == std::string::npos);
  }
}
