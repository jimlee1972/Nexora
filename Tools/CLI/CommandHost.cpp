#include "Nexora/Editor/SceneFiles.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
namespace fs = std::filesystem;
using namespace nexora;
using namespace nexora::editor;
struct Failure {
  std::string code, message;
};
void Check(bool ok, std::string code = "invalid_argument",
           std::string message = "Invalid command or argument") {
  if (!ok)
    throw Failure{std::move(code), std::move(message)};
}
std::string Json(std::string_view value) {
  Check(foundation::IsValidUtf8(value), "encoding", "Expected UTF-8 text");
  std::ostringstream out;
  out << '"';
  for (unsigned char ch : value) {
    if (ch < 32)
      out << "\\u00" << std::hex << std::setw(2) << std::setfill('0') << unsigned(ch);
    else {
      if (ch == '"' || ch == '\\')
        out << '\\';
      out << char(ch);
    }
  }
  out << '"';
  return out.str();
}
// Private, single-request transport. Strings never become shell arguments.
std::string Field() {
  std::array<char, 4098> line{};
  Check(bool(std::cin.getline(line.data(), line.size())) && !std::cin.eof());
  std::string value(line.data(), static_cast<std::size_t>(std::cin.gcount() - 1));
  Check(value.size() <= 4096 && value.find('\0') == std::string::npos &&
        foundation::IsValidUtf8(value));
  return value;
}
template <class T> T Number() {
  auto s = Field();
  T value{};
  if constexpr (std::is_floating_point_v<T>) {
    std::istringstream input(s);
    input.imbue(std::locale::classic());
    Check(bool(input >> value) && input.peek() == EOF && std::isfinite(value));
  } else {
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    Check(!s.empty() && ec == std::errc{} && p == s.data() + s.size());
  }
  return value;
}
bool Portable(std::string text) {
  if (text.empty() || text.size() > 64 ||
      text.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") !=
          std::string::npos)
    return false;
  for (char &c : text)
    if (c >= 'a' && c <= 'z')
      c = char(c - 'a' + 'A');
  return text != "CON" && text != "PRN" && text != "AUX" && text != "NUL" &&
         !(text.size() == 4 && (text.starts_with("COM") || text.starts_with("LPT")) &&
           text.back() >= '0' && text.back() <= '9');
}
bool Plain(const fs::path &path, bool directory = false) {
  auto status = fs::symlink_status(path);
  if (status.type() == fs::file_type::not_found)
    return false;
#ifdef _WIN32
  Check(!(GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT), "unsafe_path",
        "Reparse points are not permitted");
#endif
  Check(directory ? fs::is_directory(status)
                  : fs::is_regular_file(status) && fs::hard_link_count(path) == 1,
        "unsafe_path", "Expected a plain project entry");
  return true;
}
constexpr auto Limit = SceneFileSession::kMaximumDiskBaselineBytes;
std::string Read(const fs::path &path, std::size_t limit = Limit) {
  Check(Plain(path), "not_found", "File not found");
  auto size = fs::file_size(path);
  Check(size <= limit, "limit", "File exceeds the command limit");
  std::string bytes(static_cast<std::size_t>(size), '\0');
  std::ifstream input(path, std::ios::binary);
  Check(bool(input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) &&
            input.peek() == EOF,
        "io", "Could not read a stable file");
  return bytes;
}
// Optimistic change token only. Undo and save compare actual bytes.
std::string Revision(std::string_view data) {
  std::uint64_t hash = 14695981039346656037ULL;
  for (unsigned char ch : data)
    hash = (hash ^ ch) * 1099511628211ULL;
  return std::to_string(hash);
}
std::vector<std::string> Scenes(const fs::path &root) {
  std::vector<std::string> names;
  for (auto &entry : fs::directory_iterator(root)) {
    if (entry.path().extension() != ".scene")
      continue;
    auto stem = entry.path().stem().string();
    Check(Portable(stem) && Plain(entry.path()), "unsupported_scene",
          "Expected portable root scene names and plain files");
    names.push_back(stem);
    Check(names.size() <= 256, "limit", "Too many root scenes");
  }
  std::sort(names.begin(), names.end());
  return names;
}
struct Scene {
  runtime::World world;
  SceneDocument doc;
  SceneFileSession files;
  Scene(const ProjectWorkspace &project, const std::string &name)
      : doc(world, world.LoadScene(name)), files(project, doc) {}
  void Open(const fs::path &relative) {
    auto result = files.Open(files.Token(), relative);
    Check(result.Applied(), "invalid_scene", result.message);
  }
};
std::string Inspect(const SceneDocument &doc, unsigned offset, unsigned limit) {
  auto nodes = doc.Nodes();
  std::size_t nameBytes{};
  std::ostringstream out;
  out << std::setprecision(17);
  out << R"("total":)" << nodes.size() << R"(,"entities":[)";
  for (std::size_t i = offset; i < nodes.size() && i - offset < limit; ++i) {
    auto node = nodes[i];
    nameBytes += node.name.size();
    Check(nameBytes <= 65536, "limit", "Entity names exceed page budget. Request fewer rows.");
    auto pose = doc.Transform(node.id);
    Check(pose.has_value(), "invalid_scene", "Entity transform missing");
    auto t = *pose;
    if (i != offset)
      out << ',';
    out << R"({"id":")" << node.id << R"(","parent":")" << node.parent << R"(","name":)"
        << Json(node.name) << R"(,"position":[)" << t.x << ',' << t.y << ',' << t.z
        << R"(],"rotation":[)" << t.qx << ',' << t.qy << ',' << t.qz << ',' << t.qw
        << R"(],"scale":[)" << t.sx << ',' << t.sy << ',' << t.sz
        << R"(],"components":["Transform")";
    if (doc.Camera(node.Key()))
      out << R"(,"Camera")";
    if (doc.Light(node.Key()))
      out << R"(,"Light")";
    if (doc.MeshRenderer(node.Key()))
      out << R"(,"MeshRenderer")";
    out << "]}";
  }
  out << ']';
  return out.str();
}
std::string Name() {
  auto text = Field();
  Check(!text.empty() && text.size() <= 256 &&
        std::none_of(text.begin(), text.end(), [](unsigned char c) { return c < 32 || c == 127; }));
  return text;
}
runtime::Id Edit(SceneDocument &doc) {
  auto op = Field();
  auto id = Number<runtime::Id>();
  if (op == "create") {
    auto kind = Field(), name = Name();
    Check(kind == "Camera" || kind == "Light" || kind == "Entity");
    auto created = kind == "Camera"  ? doc.CreateCamera(name, id)
                   : kind == "Light" ? doc.CreateLight(name, id)
                                     : doc.Create(name, id);
    Check(created != 0, "edit_failed", "Cannot create entity with specified parent");
    return created;
  }
  auto key = doc.Key(id);
  Check(key.has_value(), "not_found", "Entity not found");
  bool ok = false;
  if (op == "rename")
    ok = doc.Rename(*key, Name());
  else if (op == "delete")
    ok = doc.Select(std::span{&id, 1}) && doc.DeleteSelection();
  else if (op == "parent")
    ok = doc.Reparent(id, Number<runtime::Id>());
  else if (op == "position" || op == "scale" || op == "rotation") {
    auto t = doc.Transform(id).value();
    const auto x = Number<double>(), y = Number<double>(), z = Number<double>();
    if (op == "position")
      t = runtime::WithPosition(t, x, y, z);
    else if (op == "scale") {
      t.sx = x;
      t.sy = y;
      t.sz = z;
    } else {
      t.qx = x;
      t.qy = y;
      t.qz = z;
      t.qw = Number<double>();
    }
    ok = runtime::IsValidTransform(t) && doc.SetTransform(id, t);
  } else if (op == "add" || op == "remove") {
    const auto type = Field();
    const bool add = op == "add";
    if (type == "Camera" && bool(doc.Camera(*key)) != add)
      ok = doc.SetCamera(*key, add ? std::optional{runtime::CameraComponent{}} : std::nullopt);
    if (type == "Light" && bool(doc.Light(*key)) != add)
      ok = doc.SetLight(*key, add ? std::optional{runtime::LightComponent{}} : std::nullopt);
  }
  Check(ok, "edit_failed", "Invalid operation, hierarchy, transform or component state");
  return id;
}

// Alternate checkpoints. A failed publication cannot displace the checkpoint
// matching the current scene. Unpublished candidates are never restored.
std::string Checkpoint(const fs::path &root, const std::string &stem, const std::string &before,
                       const std::string *after) {
  const std::string magic = "NXCLI1\n";
  fs::path target;
  for (auto suffix : {".0", ".1"}) {
    auto path = root / ".nexora" / ("cli-" + stem + ".undo" + suffix);
    if (Plain(path)) {
      auto bytes = Read(path, 2 * Limit + 64);
      Check(bytes.starts_with(magic), "conflict", "Foreign undo file");
      const auto pos = bytes.find('\n', magic.size());
      Check(pos != std::string::npos, "invalid_history", "Incomplete checkpoint");
      if (bytes.substr(magic.size(), pos - magic.size()) == std::to_string(before.size()) &&
          bytes.compare(pos + 1, before.size(), before) == 0) {
        if (!after)
          return bytes.substr(pos + 1 + before.size());
        continue;
      }
      if (after &&
          bytes.substr(magic.size(), pos - magic.size()) == std::to_string(after->size()) &&
          bytes.compare(pos + 1, after->size(), *after) == 0) {
        target = path;
        break;
      }
    }
    if (target.empty())
      target = path;
  }
  Check(after != nullptr, "conflict", "No undo checkpoint matches the current scene");
  Check(!target.empty(), "conflict", "Ambiguous undo checkpoints");
  auto temp = target;
  temp += ".tmp";
  Check(!Plain(temp), "conflict", "Undo staging path occupied");
  std::ofstream out(temp, std::ios::binary);
  out << magic << after->size() << '\n' << *after << before;
  out.close();
  if (!out) {
    fs::remove(temp);
    throw Failure{"io", "Cannot stage undo checkpoint"};
  }
#ifdef _WIN32
  if (!MoveFileExW(temp.c_str(), target.c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    fs::remove(temp);
    throw Failure{"io", "Cannot publish undo checkpoint"};
  }
#else
  fs::rename(temp, target);
#endif
  return {};
}

std::string Execute() {
  const auto text = Field();
  const auto root = fs::canonical(fs::path(std::u8string(text.begin(), text.end())));
  Check(fs::is_directory(root), "invalid_argument", "Expected a workspace directory");
  auto mode = Field(), op = Field();
  if (op == "project_list") {
    std::vector<std::string> names;
    for (const auto &entry : fs::directory_iterator(root)) {
      if (!fs::is_directory(entry.symlink_status()))
        continue;
      auto bytes = entry.path().filename().u8string();
      std::string name(bytes.begin(), bytes.end());
      if (!Portable(name) || !Plain(entry.path(), true) || !Plain(entry.path() / "project.nexora"))
        continue;
      Check(names.size() < 256, "limit", "Too many projects");
      names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    std::string result = R"({"projects":[)";
    for (const auto &name : names) {
      if (result.back() != '[')
        result += ',';
      result += Json(name);
    }
    return result + "]}";
  }
  auto project = Field();
  Check(Portable(project) && (mode == "read" || mode == "apply" || mode == "preview"));
  const bool write = mode == "apply";
  const auto path = root / project;
  ProjectWorkspace workspace;
  std::string error;
  if (op == "project_create") {
    Check(mode != "read" && !Plain(path, true), "conflict", "Project destination occupied");
    if (write) {
      Check(fs::create_directory(path), "conflict", "Project directory already exists");
      if (!workspace.Create(path, project, &error)) {
        throw Failure{"create_failed", error};
      }
    }
    return R"({"project":)" + Json(project) + "}";
  }
  Check(Plain(path, true) && Plain(path / "project.nexora") && Plain(path / ".nexora", true),
        "not_found", "Project not found");
  for (auto &file : fs::directory_iterator(path / ".nexora")) {
    auto status = file.symlink_status();
    Plain(file.path(), fs::is_directory(status));
  }
  auto preview = ProjectWorkspace::PreviewUpgrade(path, &error);
  Check(preview && preview->state == ProjectUpgradeState::Current, "invalid_project",
        "Expected current schema and valid workspace");
  if (!workspace.Open(path, write ? ProjectAccess::ReadWrite : ProjectAccess::ReadOnly, &error))
    throw Failure{"open_failed", error};
  Check(!workspace.HasRecoveryJournal(), "recovery_required",
        "Resolve project recovery before using commands");
  if (op == "project_inspect" || op == "project_validate" || op == "scene_list") {
    std::string result = R"({"name":)" + Json(workspace.Project().name) + R"(,"uuid":)" +
                         Json(workspace.Project().id.ToString()) + R"(,"scenes":[)";
    bool comma = false;
    for (auto &scene : Scenes(path)) {
      if (op == "project_validate")
        Scene(workspace, scene).Open(scene + ".scene");
      if (comma)
        result += ',';
      comma = true;
      result += Json(scene);
    }
    return result + "]}";
  }
  auto scene = Field();
  Check(Portable(scene));
  auto relative = scene + ".scene";
  auto source = path / relative;
  if (op == "scene_create")
    Check(Scenes(path).size() < 256, "limit", "Root scene capacity reached");
  Scene state(workspace, scene);
  const bool create = op == "scene_create";
  Check(Plain(source) != create, "conflict", "Scene missing or destination occupied");
  std::string before;
  if (!create) {
    before = Read(source);
    state.Open(relative);
    Check(Read(source) == before, "conflict", "Scene changed during open");
  }
  if (op == "scene_inspect") {
    auto offset = Number<unsigned>(), limit = Number<unsigned>();
    Check(limit && limit <= 128);
    return R"({"revision":)" + Json(Revision(before)) + "," + Inspect(state.doc, offset, limit) +
           "}";
  }
  Check(mode != "read");
  std::string ids = "[";
  if (!create) {
    auto revision = Field();
    Check(revision == Revision(before), "conflict", "Scene changed. Inspect it again.");
    if (op == "scene_undo") {
      const auto previous = Checkpoint(path, scene, before, nullptr);
      Check(state.doc.ReloadBytes(previous), "invalid_history",
            "Undo checkpoint could not be loaded");
    } else {
      Check(op == "scene_edit");
      auto count = Number<unsigned>();
      Check(count && count <= 64);
      for (unsigned i = 0; i < count; ++i) {
        if (i)
          ids += ',';
        try {
          ids += Json(std::to_string(Edit(state.doc)));
        } catch (Failure &fail) {
          fail.message = "Edit " + std::to_string(i + 1) + ": " + fail.message;
          throw;
        }
      }
    }
  }
  auto prepared = state.doc.PrepareSave();
  Check(prepared.has_value(), "invalid_scene", "Scene serialization rejected");
  auto &bytes = prepared->Bytes();
  auto result = R"({"revision":)" + Json(Revision(bytes)) + R"(,"affectedIds":)" + ids + "]," +
                Inspect(state.doc, 0, 32) + "}";
  if (write && (create || before != bytes)) {
    SceneFileSession publish(workspace, state.doc);
    if (!create) {
      Check(publish.BindCurrent(relative) && Read(source) == before, "conflict",
            "Scene changed before save");
      if (op != "scene_undo")
        Checkpoint(path, scene, before, &bytes);
    }
    auto saved = create ? publish.SaveAs(publish.Token(), relative) : publish.Save(publish.Token());
    Check(saved.Applied(), "save_failed", saved.message);
  }
  return result;
}
} // namespace
int main() {
  try {
    auto result = Execute();
    std::cout << R"({"ok":true,"result":)" << result << "}\n";
    return 0;
  } catch (const Failure &failure) {
    std::cout << R"({"ok":false,"code":)" << Json(failure.code) << R"(,"message":)"
              << Json(nexora::foundation::IsValidUtf8(failure.message) ? failure.message
                                                                       : "Invalid text")
              << "}\n";
  } catch (const std::exception &) {
    std::cout << R"({"ok":false,"code":"io","message":"Native project operation failed"})" << '\n';
  }
  return 1;
}
