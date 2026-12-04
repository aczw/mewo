#include "core/pass.hpp"
#include "impl/project.hpp"
#include "impl/project/format.hpp"
#include "impl/project/loader.hpp"
#include "impl/project/serializer.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using mewo::Pass;
using mewo::impl::kCommonFileName;
using mewo::impl::kProjectFormatVersion;
using mewo::impl::LoadError;
using mewo::impl::Project;
using mewo::impl::ProjectFile;
using mewo::impl::ProjectLoader;
using mewo::impl::serialize;

using LoadResult = std::expected<std::unique_ptr<ProjectLoader>, LoadError>;

constexpr std::string_view kManifestName = "Project.mewo";

/** A valid manifest with passes `A` and `B`. */
constexpr std::string_view kTwoPassManifest = R"({
  "version": 1,
  "passes": [
    { "name": "A" },
    { "name": "B" }
  ]
})";

/** Creates a loader that must succeed. */
std::unique_ptr<ProjectLoader> create_loader(
  std::string_view manifest_bytes,
  std::string_view manifest_name = kManifestName
) {
  LoadResult loader = ProjectLoader::create(manifest_name, manifest_bytes);
  if (!loader)
    FAIL("create failed: " << loader.error().message);
  return std::move(loader.value());
}

/** Checks that `create` fails with this kind. */
void check_create_fails(
  LoadError::Kind kind,
  std::string_view manifest_bytes,
  std::string_view manifest_name = kManifestName
) {
  INFO("manifest name: " << manifest_name);
  INFO("manifest: " << manifest_bytes);
  LoadResult loader = ProjectLoader::create(manifest_name, manifest_bytes);
  REQUIRE_FALSE(loader);
  CHECK(loader.error().kind == kind);
  CHECK_FALSE(loader.error().message.empty());
}

/** A manifest with a valid version whose `passes` value is `passes_json`. */
std::string manifest_with_passes(std::string_view passes_json) {
  return std::format(R"({{ "version": 1, "passes": {} }})", passes_json);
}

/** Loads a serialized project the way a host would: read the manifest, then provide every file. */
std::unique_ptr<Project> load(const std::vector<ProjectFile>& files) {
  const ProjectFile& manifest = files.back();
  std::unique_ptr<ProjectLoader> loader = create_loader(manifest.bytes, manifest.path);

  for (std::size_t idx = 0; idx + 1 < files.size(); ++idx) {
    const ProjectFile& file = files[idx];
    if (file.path == kCommonFileName)
      loader->provide_common_bytes(file.bytes);
    else
      REQUIRE(loader->provide_pass_bytes(file.path, file.bytes));
  }

  std::optional<std::unique_ptr<Project>> project = loader->finish();
  REQUIRE(project);
  return std::move(project.value());
}

std::vector<std::string> pass_names(const Project& project) {
  std::vector<std::string> names;
  for (const Pass& pass : project.passes())
    names.push_back(pass.name());
  return names;
}

}  // namespace

TEST_CASE("loaded project round-trips through the serializer", "[loader]") {
  std::optional<std::unique_ptr<Project>> created = Project::create("v1.2 test", "Scene", "// scene");
  REQUIRE(created);
  Project& original = *created.value();
  REQUIRE(original.add_pass("Blur (wide)", "// blur\r\n"));
  REQUIRE(original.add_pass("Tonemap", ""));
  original.set_common_source("fn helper() -> f32 { return 1.0; }");

  std::vector<ProjectFile> files = serialize(original);
  std::unique_ptr<Project> loaded = load(files);

  CHECK(loaded->name() == "v1.2 test");
  CHECK(pass_names(*loaded) == std::vector<std::string>{"Scene", "Blur (wide)", "Tonemap"});
  CHECK(loaded->passes()[0].source() == "// scene");
  CHECK(loaded->passes()[1].source() == "// blur\r\n");
  CHECK(loaded->passes()[2].source().empty());
  CHECK(loaded->common_source() == "fn helper() -> f32 { return 1.0; }");

  // Serializing the loaded project gives back the same bytes.
  std::vector<ProjectFile> reserialized = serialize(*loaded);
  REQUIRE(reserialized.size() == files.size());
  for (std::size_t idx = 0; idx < files.size(); ++idx) {
    CHECK(reserialized[idx].path == files[idx].path);
    CHECK(reserialized[idx].bytes == files[idx].bytes);
  }
}

TEST_CASE("loader lists the pass files in manifest order", "[loader]") {
  std::unique_ptr<ProjectLoader> loader = create_loader(kTwoPassManifest);

  CHECK(std::ranges::equal(
    loader->retrieve_pass_paths(),
    std::vector<std::string_view>{"passes/A.wgsl", "passes/B.wgsl"}
  ));
}

TEST_CASE("loader builds the project from the provided files", "[loader]") {
  std::unique_ptr<ProjectLoader> loader = create_loader(kTwoPassManifest);
  REQUIRE(loader->provide_pass_bytes("passes/A.wgsl", "// a"));
  REQUIRE(loader->provide_pass_bytes("passes/B.wgsl", "// b"));

  SECTION("a missing common.wgsl loads as empty Common") {
    std::optional<std::unique_ptr<Project>> project = loader->finish();
    REQUIRE(project);
    CHECK(project.value()->common_source().empty());
  }

  SECTION("a provided common.wgsl becomes the Common source") {
    loader->provide_common_bytes("// common");
    std::optional<std::unique_ptr<Project>> project = loader->finish();
    REQUIRE(project);
    CHECK(project.value()->common_source() == "// common");
  }

  SECTION("the project is named after the manifest's stem") {
    std::optional<std::unique_ptr<Project>> project = loader->finish();
    REQUIRE(project);
    CHECK(project.value()->name() == "Project");
  }
}

TEST_CASE("loader accepts an empty pass file", "[loader]") {
  std::unique_ptr<ProjectLoader> loader = create_loader(kTwoPassManifest);
  REQUIRE(loader->provide_pass_bytes("passes/A.wgsl", ""));
  REQUIRE(loader->provide_pass_bytes("passes/B.wgsl", ""));

  std::optional<std::unique_ptr<Project>> project = loader->finish();

  REQUIRE(project);
  CHECK(project.value()->passes()[0].source().empty());
  CHECK(project.value()->passes()[1].source().empty());
}

TEST_CASE("loader fails to finish when a pass file is missing", "[loader]") {
  std::unique_ptr<ProjectLoader> loader = create_loader(kTwoPassManifest);

  SECTION("the first pass") {
    REQUIRE(loader->provide_pass_bytes("passes/B.wgsl", "// b"));
  }

  SECTION("a later pass") {
    REQUIRE(loader->provide_pass_bytes("passes/A.wgsl", "// a"));
  }

  SECTION("every pass") {}

  loader->provide_common_bytes("// common");
  CHECK_FALSE(loader->finish());
}

TEST_CASE("loader rejects paths it didn't ask for", "[loader]") {
  std::unique_ptr<ProjectLoader> loader = create_loader(kTwoPassManifest);

  std::string_view path = GENERATE(
    "passes/C.wgsl",
    "A.wgsl",
    "passes/a.wgsl",  // Paths compare exactly, even though names are case-insensitive.
    "common.wgsl",    // Common has its own call.
    "Project.mewo"
  );
  INFO("path: " << path);

  CHECK_FALSE(loader->provide_pass_bytes(path, "// bytes"));
}

TEST_CASE("providing a pass file twice keeps the last bytes", "[loader]") {
  std::unique_ptr<ProjectLoader> loader = create_loader(kTwoPassManifest);
  REQUIRE(loader->provide_pass_bytes("passes/A.wgsl", "// first"));
  REQUIRE(loader->provide_pass_bytes("passes/A.wgsl", "// second"));
  REQUIRE(loader->provide_pass_bytes("passes/B.wgsl", "// b"));

  std::optional<std::unique_ptr<Project>> project = loader->finish();

  REQUIRE(project);
  CHECK(project.value()->passes()[0].source() == "// second");
}

TEST_CASE("loader ignores unknown manifest fields", "[loader]") {
  std::unique_ptr<ProjectLoader> loader = create_loader(R"({
    "version": 1,
    "author": "someone",
    "passes": [
      { "name": "A", "inputs": [{ "name": "noise" }], "file": "elsewhere.wgsl" }
    ],
    "assets": {}
  })");

  CHECK(std::ranges::equal(loader->retrieve_pass_paths(), std::vector<std::string_view>{"passes/A.wgsl"}));
}

TEST_CASE("loader rejects an invalid manifest file name", "[loader]") {
  SECTION("wrong extension") {
    std::string_view name = GENERATE("Project.json", "Project", "Project.mewo.bak");
    check_create_fails(LoadError::Kind::kInvalidManifest, kTwoPassManifest, name);
  }

  SECTION("stem that isn't a valid project name") {
    std::string_view name = GENERATE(".mewo", " Project.mewo", "CON.mewo", "a/b.mewo", "Proj#1.mewo");
    check_create_fails(LoadError::Kind::kInvalidProjectName, kTwoPassManifest, name);
  }
}

TEST_CASE("loader rejects a manifest that isn't valid JSON", "[loader]") {
  std::string_view bytes = GENERATE(
    "",
    "{",
    R"({ "version": 1, "passes": [{ "name": "A" }], })",  // trailing comma
    "version = 1"
  );
  check_create_fails(LoadError::Kind::kInvalidManifest, bytes);
}

TEST_CASE("loader rejects a manifest that isn't a JSON object", "[loader]") {
  std::string_view bytes = GENERATE("[]", "1", R"("Project")", "null");
  INFO("manifest: " << bytes);
  CHECK_FALSE(ProjectLoader::create(kManifestName, bytes));
}

TEST_CASE("loader rejects a missing version", "[loader]") {
  check_create_fails(LoadError::Kind::kMissingVersionKey, R"({ "passes": [{ "name": "A" }] })");
}

TEST_CASE("loader rejects an invalid version", "[loader]") {
  std::string version = GENERATE(
    std::string(R"("1")"),
    std::string("1.0"),
    std::string("true"),
    std::string("null"),
    std::string("0"),
    std::string("-1"),
    std::to_string(kProjectFormatVersion + 1)
  );
  std::string bytes = std::format(R"({{ "version": {}, "passes": [{{ "name": "A" }}] }})", version);
  check_create_fails(LoadError::Kind::kInvalidVersion, bytes);
}

TEST_CASE("loader accepts every supported version", "[loader]") {
  for (int version = 1; version <= kProjectFormatVersion; ++version) {
    std::string bytes = std::format(R"({{ "version": {}, "passes": [{{ "name": "A" }}] }})", version);
    INFO("manifest: " << bytes);
    CHECK(ProjectLoader::create(kManifestName, bytes));
  }
}

TEST_CASE("loader rejects missing passes", "[loader]") {
  check_create_fails(LoadError::Kind::kMissingPassesKey, R"({ "version": 1 })");
}

TEST_CASE("loader rejects passes that aren't a non-empty array", "[loader]") {
  std::string_view passes = GENERATE("[]", "{}", R"({ "name": "A" })", R"("A")", "null");
  check_create_fails(LoadError::Kind::kInvalidPasses, manifest_with_passes(passes));
}

TEST_CASE("loader rejects an invalid pass entry", "[loader]") {
  SECTION("entry that isn't an object") {
    std::string_view passes = GENERATE(R"(["A"])", "[null]", R"([{ "name": "A" }, 1])");
    check_create_fails(LoadError::Kind::kInvalidPassEntry, manifest_with_passes(passes));
  }

  SECTION("entry without a name") {
    std::string_view passes = GENERATE("[{}]", R"([{ "file": "A.wgsl" }])");
    check_create_fails(LoadError::Kind::kInvalidPassEntry, manifest_with_passes(passes));
  }

  SECTION("name that isn't a string") {
    std::string_view passes = GENERATE(R"([{ "name": 1 }])", R"([{ "name": null }])", R"([{ "name": ["A"] }])");
    check_create_fails(LoadError::Kind::kInvalidPassEntry, manifest_with_passes(passes));
  }

  SECTION("name that breaks the name rules") {
    std::string_view passes = GENERATE(
      R"([{ "name": "" }])",
      R"([{ "name": " A" }])",
      R"([{ "name": "A." }])",
      R"([{ "name": "nul" }])",
      R"([{ "name": "Blür" }])"
    );
    check_create_fails(LoadError::Kind::kInvalidPassEntry, manifest_with_passes(passes));
  }

  SECTION("name that would leave the passes folder") {
    std::string_view passes = GENERATE(
      R"([{ "name": "../secret" }])",
      R"([{ "name": "..\\secret" }])",
      R"([{ "name": "sub/pass" }])"
    );
    check_create_fails(LoadError::Kind::kInvalidPassEntry, manifest_with_passes(passes));
  }

  SECTION("duplicate name") {
    std::string_view passes = GENERATE(
      R"([{ "name": "A" }, { "name": "A" }])",
      R"([{ "name": "Blur" }, { "name": "Scene" }, { "name": "BLUR" }])"
    );
    check_create_fails(LoadError::Kind::kInvalidPassEntry, manifest_with_passes(passes));
  }
}
