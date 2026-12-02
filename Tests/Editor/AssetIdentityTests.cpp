#include "Nexora/Editor/EditorWorkspace.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace nexora;
namespace fs = std::filesystem;
using Mode = editor::AssetIdentityMode;
using Id = runtime::AssetUuid;

void Require(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}

void Write(const fs::path &path, std::string_view bytes) {
  fs::create_directories(path.parent_path());
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  Require(static_cast<bool>(output), "Could not write identity fixture");
}

std::string Read(const fs::path &path) {
  std::ifstream input(path, std::ios::binary);
  Require(static_cast<bool>(input), "Could not read identity fixture");
  return {std::istreambuf_iterator<char>(input), {}};
}

fs::path Meta(const fs::path &path) { return editor::AssetWorkspace::IdentitySidecar(path); }

Id Find(const editor::AssetWorkspace &assets, std::string_view relative) {
  const auto entries = assets.Entries();
  const auto found = std::ranges::find(entries, relative, &editor::AssetEntry::relative_path);
  Require(found != entries.end() && found->id != Id{}, "Missing nonzero asset identity");
  return found->id;
}

void FreshAndRelocated(const fs::path &root) {
  const auto first = root / "First";
  const auto second = root / "Second";
  Write(first / "Same.asset", "same bytes");
  Write(second / "Same.asset", "same bytes");
  editor::AssetWorkspace compatibility, other_compatibility;
  Require(compatibility.ImportTree(first) && other_compatibility.ImportTree(second) &&
              Find(compatibility, "Same.asset") == Find(other_compatibility, "Same.asset") &&
              !fs::exists(Meta(first / "Same.asset")),
          "Explicit path-derived compatibility changed or wrote metadata");
  const auto derived = Find(compatibility, "Same.asset");

  editor::AssetWorkspace assets, independent;
  Require(assets.ImportTree(first, {}, {}, Mode::PersistentReadWrite) &&
              independent.ImportTree(second, {}, {}, Mode::PersistentReadWrite),
          "Fresh persistent import failed");
  const auto original = Find(assets, "Same.asset");
  Require(original != derived && Find(independent, "Same.asset") != derived &&
              original != Find(independent, "Same.asset"),
          "Independent persistent assets inherited identity from their identical paths or bytes");
  const auto metadata = Read(Meta(first / "Same.asset"));
  Require(assets.ImportTree(first, {}, {}, Mode::PersistentReadWrite) &&
              Find(assets, "Same.asset") == original &&
              Read(Meta(first / "Same.asset")) == metadata,
          "Reindex regenerated a persisted UUID or rewrote its metadata");

  fs::create_directories(first / "Moved");
  fs::rename(first / "Same.asset", first / "Moved/Renamed.asset");
  fs::rename(Meta(first / "Same.asset"), Meta(first / "Moved/Renamed.asset"));
  const auto relocated = root / fs::path(u8"搬移專案");
  fs::rename(first, relocated);
  editor::AssetWorkspace reopened;
  Require(reopened.ImportTree(relocated, {}, {}, Mode::PersistentReadOnly) &&
              Find(reopened, "Moved/Renamed.asset") == original &&
              Read(Meta(relocated / "Moved/Renamed.asset")) == metadata,
          "Source/sidecar or project relocation changed persistent identity");

  fs::copy_file(relocated / "Moved/Renamed.asset", relocated / "Copy.asset");
  std::string error;
  Require(!reopened.ImportTree(relocated, {}, {}, Mode::PersistentReadOnly, &error) &&
              !error.empty() && reopened.Entries().size() == 1 &&
              Find(reopened, "Moved/Renamed.asset") == original &&
              !fs::exists(Meta(relocated / "Copy.asset")),
          "Read-only indexing created a missing identity or replaced the last good index");
  Require(reopened.ImportTree(relocated, {}, {}, Mode::PersistentReadWrite) &&
              Find(reopened, "Copy.asset") != original,
          "A source-only copy inherited the original identity");

  auto previous = Find(independent, "Same.asset");
  for (unsigned generation = 0; generation < 16; ++generation) {
    fs::remove(Meta(second / "Same.asset"));
    Write(second / "Same.asset", "replacement bytes");
    Require(independent.ImportTree(second, {}, {}, Mode::PersistentReadWrite),
            "Replacement source could not receive a new identity");
    const auto next = Find(independent, "Same.asset");
    Require(next != previous && next != derived,
            "Lost metadata revived an identity from the reused filename");
    previous = next;
  }
}

void LegacyAndDuplicate(const fs::path &root) {
  Write(root / "Legacy.asset", "legacy source");
  editor::AssetWorkspace compatibility;
  Require(compatibility.ImportTree(root), "Legacy path-derived fixture failed");
  const auto legacy = Find(compatibility, "Legacy.asset");
  const auto metadata = "schema=1\nuuid=" + legacy.ToString() + "\ntype=.asset\n";
  Write(Meta(root / "Legacy.asset"), metadata);
  editor::AssetWorkspace assets;
  Require(assets.ImportTree(root, {}, {}, Mode::PersistentReadWrite) &&
              Find(assets, "Legacy.asset") == legacy &&
              Read(Meta(root / "Legacy.asset")) == metadata,
          "Existing path-derived sidecar was migrated or regenerated");
  Write(root / "Duplicate.asset", "copied source");
  Write(Meta(root / "Duplicate.asset"), metadata);
  std::string error;
  Require(!assets.ImportTree(root, {}, {}, Mode::PersistentReadWrite, &error) && !error.empty() &&
              assets.Entries().size() == 1 && Find(assets, "Legacy.asset") == legacy &&
              Read(Meta(root / "Duplicate.asset")) == metadata,
          "Copied duplicate metadata was silently reassigned or replaced the last good index");
}

void SavedScenes(const fs::path &root) {
  fs::create_directories(root);
  editor::AssetWorkspace assets;
  Require(assets.ImportTree(root, {}, {}, Mode::PersistentReadWrite), "Empty scene index failed");
  runtime::World world;
  editor::SceneDocument scene(world, world.LoadScene("Identity"));
  Require(scene.Save(root / "Level.scene") && assets.ImportSavedScene("Level.scene"),
          "First saved-scene identity failed");
  const auto original = Find(assets, "Level.scene");
  const auto metadata = Read(Meta(root / "Level.scene"));
  editor::AssetWorkspace compatibility;
  Require(compatibility.ImportTree(root) && Find(compatibility, "Level.scene") != original,
          "Saved-scene identity was derived from its path");
  Require(scene.Save(root / "Level.scene") && assets.ImportSavedScene("Level.scene") &&
              Find(assets, "Level.scene") == original &&
              Read(Meta(root / "Level.scene")) == metadata,
          "Ordinary scene Save changed its UUID or metadata");
  Require(scene.Save(root / "Copy.scene") && assets.ImportSavedScene("Copy.scene") &&
              Find(assets, "Copy.scene") != original,
          "Scene Save As reused the original asset UUID");
  fs::rename(root / "Level.scene", root / "Renamed.scene");
  fs::rename(Meta(root / "Level.scene"), Meta(root / "Renamed.scene"));
  Require(assets.ImportSavedScene("Renamed.scene") && Find(assets, "Renamed.scene") == original &&
              assets.Entries().size() == 2,
          "Saved-scene import did not retarget its stable UUID after rename");
  fs::remove(Meta(root / "Renamed.scene"));
  Require(assets.ImportSavedScene("Renamed.scene") && Find(assets, "Renamed.scene") != original &&
              assets.Entries().size() == 2,
          "Missing saved-scene metadata revived an old identity");
  editor::AssetWorkspace reopened;
  Require(reopened.ImportTree(root, {}, {}, Mode::PersistentReadOnly) &&
              Find(reopened, "Renamed.scene") == Find(assets, "Renamed.scene") &&
              Find(reopened, "Copy.scene") == Find(assets, "Copy.scene"),
          "Incremental scene identities did not survive read-only tree reopening");
}
} // namespace

int main() {
  const auto root = fs::temp_directory_path() /
                    ("nexora-asset-identity-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  struct Cleanup final {
    fs::path root;
    ~Cleanup() {
      std::error_code error;
      fs::remove_all(root, error);
    }
  } cleanup{root};
  try {
    FreshAndRelocated(root / "assets");
    LegacyAndDuplicate(root / "legacy");
    SavedScenes(root / "scenes");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
