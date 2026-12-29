#include "../../Apps/Common/PlayerScript.h"
#include "Nexora/Editor/GameProjectExport.h"
#include "Nexora/Editor/MaterialAssetCatalog.h"
#include "Nexora/Editor/MeshAssetCatalog.h"
#include "Nexora/Editor/PrefabAssets.h"
#include "Nexora/Editor/ReflectedInspector.h"
#include "Nexora/Editor/SceneFiles.h"
#include "Nexora/Editor/StaticProjectExport.h"
#include "Nexora/Runtime/GamePhysics2DComponent.h"
#include "Nexora/Runtime/GameplayAudio.h"
#include "Nexora/Runtime/RenderSync.h"
#include <random>
#include <set>
#if defined(NEXORA_HAS_PHYSICS_2D)
#include "Nexora/Editor/SpriteSourceCatalog.h"
#include "Nexora/Physics2D/Codec.h"
#include "Nexora/TwoD/PhysicsSession.h"
#endif
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <span>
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
// Private line transport for single commands and retained Play sessions.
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
template <class T, std::size_t N> std::string Array(const std::array<T, N> &values) {
  std::ostringstream out;
  out << std::setprecision(17) << '[';
  for (std::size_t i = 0; i < N; ++i) {
    Check(std::isfinite(values[i]), "invalid_scene", "Non-finite value");
    if (i)
      out << ',';
    out << values[i];
  }
  return out.str() + "]";
}

struct Content {
  fs::path root;
  AssetWorkspace assets;
  MeshAssetCatalog meshes;
  bool ready{};
  explicit Content(const fs::path &project) : root(project / "Content") {}

  void Load(AssetIdentityMode policy = AssetIdentityMode::PersistentReadOnly) {
    if (ready)
      return;
    Check(Plain(root, true), "not_found", "Missing Content directory");
    std::uintmax_t total{};
    unsigned count{};
    for (auto &entry : fs::recursive_directory_iterator(root)) {
      const bool dir = fs::is_directory(entry.symlink_status());
      Check(Plain(entry.path(), dir), "unsafe_path", "Content changed during scan");
      if (!dir)
        total += fs::file_size(entry.path());
      Check(++count <= 16384 && total <= (512ULL << 20), "limit",
            "Content exceeds command scan budget");
    }
    std::string error;
    if (!assets.ImportTree(root, {}, {}, policy, &error, {4096, 1024}))
      throw Failure{"import_failed", error.empty() ? "Content import failed" : error};
    for (const auto &item : assets.Entries())
      Check(item.state == ImportState::Imported, "import_failed",
            item.relative_path + ": " + item.error);
    if (!meshes.Publish(assets.Entries(), 1, &error))
      throw Failure{"import_failed", error};
    ready = true;
  }
  const AssetEntry &Get(runtime::AssetUuid id) {
    Load();
    auto entry = assets.Find(id);
    Check(entry != nullptr, "not_found", "Asset UUID is not in the project");
    return *entry;
  }
  std::string List(const std::string &op, const std::string &mode) {
    const auto offset = Number<unsigned>(), limit = Number<unsigned>();
    Check(limit > 0 && limit <= 128);
    const auto query = Field();
    const bool scan = op == "asset_import" || op == "asset_scan";
    if (scan)
      Load(AssetIdentityMode::DerivedFromPath);
    if (op == "asset_import" && mode == "apply") {
      // Release scan-only geometry before loading persistent identities.
      assets = AssetWorkspace{};
      meshes.Clear();
      ready = false;
      Load(AssetIdentityMode::PersistentReadWrite);
    }
    if (!scan)
      Load();
    auto rows = assets.Search(query);
    std::ostringstream out;
    out << std::setprecision(9) << R"({"persistent":)"
        << (assets.PersistentIdentities() ? "true" : "false") << R"(,"total":)" << rows.size()
        << R"(,"assets":[)";
    for (std::size_t i = offset; i < rows.size() && i - offset < limit; ++i) {
      auto &item = *rows[i];
      if (i != offset)
        out << ',';
      out << R"({"path":)" << Json(item.relative_path) << R"(,"type":)" << Json(item.type)
          << R"(,"hash":)" << Json(item.artifact_hash);
      if (assets.PersistentIdentities())
        out << R"(,"uuid":)" << Json(item.id.ToString());
      if (item.mesh) {
        out << R"(,"vertices":)" << item.mesh->vertices.size() << R"(,"triangles":)"
            << item.mesh->indices.size() / 3;
        if (assets.PersistentIdentities())
          out << R"(,"resource":)" << Json(std::to_string(runtime::MeshResourceId(item.id)));
      }
      if (auto m = item.material)
        out << R"(,"baseColor":)" << Array(m->base_color) << R"(,"metallic":)" << m->metallic
            << R"(,"roughness":)" << m->roughness << R"(,"occlusion":)" << m->occlusion
            << R"(,"emission":)" << Array(m->emission);
      out << '}';
    }
    return out.str() + "]}";
  }

  std::string Create(bool material, bool write) {
    const auto name = Field();
    Check(Portable(name) && Plain(root, true));
    auto filename = name + (material ? ".nmaterial" : ".obj");
    auto path = root / filename;
    Check(!Plain(path) && !Plain(AssetWorkspace::IdentitySidecar(path)), "conflict",
          "Source or identity already exists");
    std::ostringstream text;
    text << std::setprecision(9);
    if (material) {
      text << "NEXORA_MATERIAL 1\nbase_color ";
      for (int i = 0; i < 3; ++i)
        text << Number<float>() << ' ';
      text << "\nmetallic " << Number<float>() << "\nroughness " << Number<float>()
           << "\nocclusion " << Number<float>() << "\nemission ";
      for (int i = 0; i < 3; ++i)
        text << Number<float>() << ' ';
      auto parsed = ImportMaterial(text.str());
      Check(parsed.material.has_value(), "invalid_material", parsed.error);
      auto exported = ExportMaterial(*parsed.material);
      Check(exported.source.has_value(), "invalid_material", exported.error);
      text.str(*exported.source);
    } else {
      auto vertices = Number<unsigned>();
      Check(vertices >= 3 && vertices <= 4096);
      for (unsigned i = 0; i < vertices; ++i)
        text << "v " << Number<float>() << ' ' << Number<float>() << ' ' << Number<float>() << '\n';
      auto triangles = Number<unsigned>();
      Check(triangles && triangles <= 4096);
      for (unsigned i = 0; i < triangles; ++i) {
        text << "f";
        for (int j = 0; j < 3; ++j) {
          auto index = Number<unsigned>();
          Check(index < vertices, "invalid_mesh", "Index outside vertex array");
          text << ' ' << index + 1;
        }
        text << '\n';
      }
      auto parsed = ImportObjMesh(text.str());
      Check(parsed.geometry.has_value(), "invalid_mesh", parsed.error);
    }
    if (write) {
      auto temp = path;
      temp += ".cli-tmp";
      Check(!Plain(temp), "conflict", "Source staging path occupied");
      std::ofstream stream(temp, std::ios::binary);
      stream << text.str();
      stream.close();
      if (!stream) {
        fs::remove(temp);
        throw Failure{"io", "Source write failed"};
      }
      std::error_code ec;
      // A link publishes a fully written file without replacing another writer's output.
      fs::create_hard_link(temp, path, ec);
      fs::remove(temp);
      Check(!ec, "io", "Source publication requires a free destination and hard link support");
    }
    return R"({"source":)" + Json(filename) + R"(,"requiresImport":true})";
  }
};

bool BindAsset(SceneDocument &doc, SceneDocument::NodeKey key, Content &content, bool mesh) {
  auto uuid = runtime::AssetUuid::Parse(Field());
  Check(uuid.has_value());
  const auto &asset = content.Get(*uuid);
  if (mesh) {
    Check(bool(asset.mesh), "invalid_mesh", "Expected an imported OBJ");
    auto value = doc.MeshRenderer(key).value_or(runtime::MeshComponent{});
    value.mesh = runtime::MeshResourceId(*uuid);
    return doc.SetMeshRenderer(key, value);
  }
  Check(asset.material && doc.MeshRenderer(key), "invalid_material",
        "Assign a mesh first and supply a material UUID");
  auto records = doc.InspectOpaqueComponents(key);
  Check(records.has_value());
  for (const auto &record : *records)
    if (record.type == kMaterialAssetReferenceType ||
        record.type_name == kMaterialAssetReferenceName)
      Check(ReadMaterialAssetReference(record).has_value(), "invalid_material",
            "Unsupported material reference");
  return doc.SetOpaqueComponent(key, MaterialAssetReference(*uuid));
}

#if defined(NEXORA_HAS_PHYSICS_2D)
bool BodyEdit(SceneDocument &doc, SceneDocument::NodeKey key, bool remove) {
  auto records = doc.InspectOpaqueComponents(runtime::kGameBody2DType, runtime::kGameBody2DName);
  Check(records.has_value());
  const bool exists =
      std::ranges::any_of(*records, [&](const auto &record) { return record.entity == key.id; });
  Check(!exists || ReadSceneBody2D(doc, key).has_value(), "invalid_body",
        "Unsupported Body2D record");
  if (remove)
    return exists && doc.RemoveOpaqueComponents(std::span{&key, 1}, runtime::kGameBody2DType);
  Check(exists || records->size() < 4096, "limit", "Body count exceeds project limit");
  physics2d::BodyDef body;
  auto type = Field(), shape = Field();
  Check(type == "static" || type == "dynamic" || type == "kinematic");
  body.type = type == "static"    ? physics2d::BodyType::Static
              : type == "dynamic" ? physics2d::BodyType::Dynamic
                                  : physics2d::BodyType::Kinematic;
  body.velocity = {Number<float>(), Number<float>()};
  auto &fixture = body.fixtures.front();
  if (shape == "circle") {
    fixture.kind = physics2d::ShapeKind::Circle;
    fixture.radius = Number<float>();
  } else {
    Check(shape == "box");
    fixture.halfExtent = {Number<float>(), Number<float>()};
  }
  Check(physics2d::ValidateBody(body), "invalid_body", "Invalid Body2D geometry or velocity");
  auto bytes = physics2d::EncodeBody(body);
  Check(!bytes.empty());
  OpaqueComponent record{runtime::kGameBody2DType, std::string(runtime::kGameBody2DName), {}};
  for (auto b : bytes)
    record.data.push_back(std::to_integer<std::uint8_t>(b));
  return doc.SetOpaqueComponent(key, std::move(record));
}
#endif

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
    auto bodyRecords = doc.InspectOpaqueComponents(node.Key());
    Check(bodyRecords.has_value());
    for (auto &record : *bodyRecords)
      if (record.type == runtime::kGameBody2DType)
        out << R"(,"Body2D")";
    out << "]";
#if defined(NEXORA_HAS_PHYSICS_2D)
    if (std::ranges::any_of(*bodyRecords, [](const auto &record) {
          return record.type == runtime::kGameBody2DType;
        })) {
      auto body = ReadSceneBody2D(doc, node.Key());
      if (body) {
        const auto motion = body->type == physics2d::BodyType::Dynamic  ? "dynamic"
                            : body->type == physics2d::BodyType::Static ? "static"
                                                                        : "kinematic";
        out << R"(,"body2D":{"motion":)" << Json(motion) << R"(,"velocity":)"
            << Array(std::array{body->velocity.x, body->velocity.y}) << R"(,"fixtureCount":)"
            << body->fixtures.size();
        if (body->fixtures.size() == 1) {
          const auto &fixture = body->fixtures.front();
          if (fixture.kind == physics2d::ShapeKind::Box)
            out << R"(,"shape":"box","halfExtent":)"
                << Array(std::array{fixture.halfExtent.x, fixture.halfExtent.y});
          else if (fixture.kind == physics2d::ShapeKind::Circle)
            out << R"(,"shape":"circle","radius":)" << fixture.radius;
        }
        out << '}';
      }
    }
#endif
    if (auto mesh = doc.MeshRenderer(node.Key()))
      out << R"(,"meshResource":)" << Json(std::to_string(mesh->mesh));
    if (auto material = ReadMaterialAssetReference(doc, node.Key()))
      out << R"(,"material":)" << Json(material->ToString());
    out << '}';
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
using Kind = ReflectedKind;
constexpr std::array kindNames{"bool", "int",  "uint", "number", "enum",   "flags",
                               "vec2", "vec3", "vec4", "color",  "entity", "asset"};
unsigned Width(Kind kind) {
  return kind == Kind::Vector2                            ? 2
         : kind == Kind::Vector3                          ? 3
         : (kind == Kind::Vector4 || kind == Kind::Color) ? 4
                                                          : 1;
}
std::string ValueText(const ReflectedValue &value, Kind kind) {
  std::ostringstream out;
  out << std::setprecision(17);
  std::visit(
      [&](auto v) {
        using T = decltype(v);
        if constexpr (std::is_same_v<T, foundation::Uuid>)
          out << v.ToString();
        else if constexpr (std::is_same_v<T, std::array<double, 4>>) {
          for (unsigned i = 0; i < Width(kind); ++i)
            out << (i ? " " : "") << v[i];
        } else
          out << v;
      },
      value);
  return out.str();
}
ReflectedValue ReadValue(Kind kind) {
  if (kind == Kind::Boolean) {
    auto v = Number<unsigned>();
    Check(v <= 1);
    return bool(v);
  }
  if (kind == Kind::Integer)
    return Number<std::int64_t>();
  if (kind == Kind::Number)
    return Number<double>();
  if (kind == Kind::AssetReference) {
    auto id = foundation::Uuid::Parse(Field());
    Check(bool(id));
    return id.Value();
  }
  if (Width(kind) > 1) {
    std::array<double, 4> v{};
    for (unsigned i = 0; i < Width(kind); ++i)
      v[i] = Number<double>();
    return v;
  }
  return Number<std::uint64_t>();
}
// Both discovery and writes use the same catalog and the current scene snapshot.
std::string Properties(SceneDocument &doc, SceneDocument::NodeKey key, const fs::path &project,
                       bool edit) {
  auto inspector = ReflectedInspector::LoadProject(project);
  Check(inspector.has_value(), "invalid_catalog", "Invalid inspector.reflection");
  auto component = edit ? Number<runtime::TypeId>() : 0;
  auto path = edit ? Name() : std::string{};
  auto count = edit ? Number<unsigned>() : 0;
  bool applied = false;
  std::string rows = "[";
  auto property = [&](runtime::TypeId type, std::string_view name, std::string_view field,
                      Kind kind, const ReflectedValue &value, auto apply) {
    if (edit) {
      if (type == component && field == path) {
        Check(!applied && count == Width(kind));
        auto v = ReadValue(kind);
        Check(apply(v), "edit_failed", "Invalid component value or binding");
        applied = true;
      }
      return;
    }
    Check(rows.size() < 1024 * 1024, "limit", "Component response exceeds 1 MiB");
    if (rows.size() > 1)
      rows += ',';
    rows += R"({"type":")" + std::to_string(type) + R"(","component":)" + Json(name) +
            R"(,"path":)" + Json(field) + R"(,"kind":)" +
            Json(kindNames.at(static_cast<unsigned>(kind))) + R"(,"value":)" +
            Json(ValueText(value, kind)) + "}";
  };
  auto pose = doc.Transform(key.id).value();
  using Vec = std::array<double, 4>;
  property(0, "Transform", "position", Kind::Vector3, Vec{pose.x, pose.y, pose.z}, [&](auto &v) {
    auto a = std::get<Vec>(v);
    return doc.SetTransform(key.id, runtime::WithPosition(pose, a[0], a[1], a[2]));
  });
  property(0, "Transform", "rotation", Kind::Vector4, Vec{pose.qx, pose.qy, pose.qz, pose.qw},
           [&](auto &v) {
             auto a = std::get<Vec>(v);
             pose.qx = a[0];
             pose.qy = a[1];
             pose.qz = a[2];
             pose.qw = a[3];
             return runtime::IsValidTransform(pose) && doc.SetTransform(key.id, pose);
           });
  property(0, "Transform", "scale", Kind::Vector3, Vec{pose.sx, pose.sy, pose.sz}, [&](auto &v) {
    auto a = std::get<Vec>(v);
    pose.sx = a[0];
    pose.sy = a[1];
    pose.sz = a[2];
    return runtime::IsValidTransform(pose) && doc.SetTransform(key.id, pose);
  });
  if (auto camera = doc.Camera(key)) {
    auto field = [&](const char *name, double &member) {
      property(0, "Camera", name, Kind::Number, member, [&](auto &v) {
        member = std::get<double>(v);
        return camera->vertical_field_of_view > 0 && camera->vertical_field_of_view < 180 &&
               camera->near_plane > 0 && camera->far_plane > camera->near_plane &&
               doc.SetCamera(key, camera);
      });
    };
    field("verticalFov", camera->vertical_field_of_view);
    field("near", camera->near_plane);
    field("far", camera->far_plane);
  }
  if (auto light = doc.Light(key))
    property(0, "Light", "intensity", Kind::Number, double(light->intensity), [&](auto &v) {
      auto d = std::get<double>(v);
      return d >= 0 && d <= 65504 &&
             doc.SetLight(key, runtime::LightComponent{static_cast<float>(d)});
    });
  for (const auto &schema : inspector->Components()) {
    if (edit && schema.type != component)
      continue;
    if (auto view = inspector->Inspect(doc, std::span{&key, 1}, schema.type)) {
      for (std::size_t i = 0; i < view->properties.size(); ++i) {
        const auto &p = view->properties[i];
        property(schema.type, schema.name, p.path, p.kind, p.value, [&](auto &v) {
          return doc.Select(std::span{&key.id, 1}) && inspector->Apply(doc, *view, i, v, true);
        });
      }
    }
  }
  Check(!edit || applied, "not_found", "No matching component property");
  return rows + "]";
}

runtime::Id Edit(SceneDocument &doc, Content &content, const ProjectWorkspace &workspace) {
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
  if (op == "prefab") {
    auto asset = foundation::Uuid::Parse(Field());
    Check(bool(asset) && id);
    PrefabRevisionReference ref{asset.Value(), id};
    auto graph = PrefabAssets::ResolveProject(workspace, ref);
    auto current = doc.PrepareSave();
    Check(graph && current, "not_found", "Missing prefab revision or dependency");
    auto imported = PrefabAssets::Instantiate(ref, graph->assets, doc, *current, true);
    Check(imported && !imported->empty(), "edit_failed", "Prefab import rejected");
    return imported->front().target.id;
  }
  auto key = doc.Key(id);
  Check(key.has_value(), "not_found", "Entity not found");
  bool ok = false;
  if (op == "property") {
    Properties(doc, *key, workspace.Root(), true);
    return id;
  }
  if (op == "mesh" || op == "material")
    ok = BindAsset(doc, *key, content, op == "mesh");
  else if (op == "body" || op == "unbody") {
#if defined(NEXORA_HAS_PHYSICS_2D)
    ok = BodyEdit(doc, *key, op == "unbody");
#else
    throw Failure{"unsupported", "Build with TwoD and Physics2D enabled"};
#endif
  } else if (op == "rename")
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

// Orthographic inspection of the actual Play poses. No window, shader or graphics context.
class Preview {
  static constexpr int Side = 256;
  using Point = std::array<double, 3>;
  std::vector<double> depth =
      std::vector<double>(Side * Side, -std::numeric_limits<double>::infinity());
  std::vector<unsigned> colors = std::vector<unsigned>(Side * Side, 0x161922);
  double cx = Number<double>(), cy = Number<double>(), height = Number<double>();
  unsigned triangles{}, samples{};
  static double Edge(Point a, Point b, double x, double y) {
    return (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
  }
  void Triangle(Point a, Point b, Point c, unsigned color) {
    double area = Edge(a, b, c[0], c[1]);
    if (std::abs(area) < 1e-9)
      return;
    auto clip = [](double v) { return int(std::clamp(v, 0., double(Side))); };
    int left = clip(std::min({a[0], b[0], c[0]})), right = clip(std::max({a[0], b[0], c[0]}) + 1);
    int top = clip(std::min({a[1], b[1], c[1]})), bottom = clip(std::max({a[1], b[1], c[1]}) + 1);
    samples += unsigned((right - left) * (bottom - top));
    Check(samples <= 32000000, "limit", "Preview exceeds raster work budget");
    for (int y = top; y < bottom; ++y)
      for (int x = left; x < right; ++x) {
        double u = Edge(b, c, x + .5, y + .5) / area, v = Edge(c, a, x + .5, y + .5) / area,
               w = 1 - u - v;
        if (u < 0 || v < 0 || w < 0)
          continue;
        double z = u * a[2] + v * b[2] + w * c[2];
        auto i = y * Side + x;
        if (z > depth[i]) {
          depth[i] = z;
          colors[i] = color;
        }
      }
  }

public:
  Preview() { Check(height > 0 && height <= 1e9); }
  void Draw(const MeshGeometry &geometry, const runtime::TransformMatrix &m,
            const MaterialAsset *material) {
    Check(geometry.indices.size() / 3 <= 200000 - triangles, "limit", "Too many preview triangles");
    triangles += static_cast<unsigned>(geometry.indices.size() / 3);
    unsigned color = 0xb7c0d0;
    if (material) {
      color = 0;
      for (auto channel : material->base_color)
        color = (color << 8) | unsigned(std::round(255 * std::pow(double(channel), 1. / 2.2)));
    }
    auto point = [&](unsigned index) {
      auto p = geometry.vertices.at(index).position;
      Point result{};
      for (int k = 0; k < 3; ++k)
        result[k] = m[k] * p[0] + m[k + 4] * p[1] + m[k + 8] * p[2] + m[k + 12];
      result[0] = Side * (.5 + (result[0] - cx) / height);
      result[1] = Side * (.5 - (result[1] - cy) / height);
      for (auto v : result)
        Check(std::abs(v) <= 1e12, "limit", "Position outside preview range");
      return result;
    };
    for (std::size_t i = 0; i < geometry.indices.size(); i += 3)
      Triangle(point(geometry.indices[i]), point(geometry.indices[i + 1]),
               point(geometry.indices[i + 2]), color);
  }
  std::string Image() const {
    std::ostringstream out;
    out << R"(,"renderer":"cpu-orthographic","width":)" << Side << R"(,"height":)" << Side
        << R"(,"rgb":")" << std::hex << std::setfill('0');
    for (auto value : colors)
      out << std::setw(6) << value;
    return out.str() + "\"";
  }
};

std::string Play(const std::string &command, const SceneDocument &doc, Content &content,
                 const std::string &revision) {
  using Clock = std::chrono::steady_clock;
  const auto start = Clock::now();
  const bool live = command == "runtime_start";
  auto capture = doc.CaptureRuntimeScene();
  Check(bool(capture), "invalid_scene", "Cannot capture the authoring scene");
  runtime::World world(runtime::WorldKind::Play);
  auto scene = world.LoadSceneSnapshot(capture->runtime_snapshot);
  Check(scene && world.Activate(*scene), "invalid_scene", "Cannot activate Play world");
  const auto entityCount = world.FindScene(*scene)->entities.size();
  Check(entityCount <= 10000, "limit", "Play preview exceeds entity budget");
  std::size_t bodyCount{};
  std::uint64_t tick{};
  double lastAdvanceMs{};
  unsigned lastAdvanceFrames{};
#if defined(NEXORA_HAS_PHYSICS_2D)
  twod::SpriteScene sprites(world, *scene);
  twod::PhysicsSession physics(world);
  const twod::PhysicsSceneView views[]{{&sprites, nullptr, 0}};
#endif
  std::map<runtime::Id, runtime::AssetUuid> materials;
  for (auto &node : capture->nodes) {
    for (const auto &record : node.opaque) {
      if (record.type == kMaterialAssetReferenceType ||
          record.type_name == kMaterialAssetReferenceName) {
        auto uuid = ReadMaterialAssetReference(doc, node.key);
        Check(uuid && materials.emplace(node.key.id, *uuid).second, "invalid_material",
              "Invalid scene material binding");
      }
      if (record.type != runtime::kGameBody2DType && record.type_name != runtime::kGameBody2DName)
        continue;
#if defined(NEXORA_HAS_PHYSICS_2D)
      auto bytes = std::as_bytes(std::span(record.data));
      auto definition = physics2d::DecodeBody(bytes);
      Check(runtime::IsGameBody2DComponent(record.type, record.type_name, bytes) && definition &&
                sprites.SetBody(node.key.id, *definition),
            "invalid_body", "Invalid Body2D component");
      ++bodyCount;
#else
      throw Failure{"unsupported", "This scene requires Physics2D"};
#endif
    }
  }
  if (live && std::ranges::any_of(world.FindScene(*scene)->entities,
                                  [](const auto &entity) { return entity.mesh_renderer; }))
    content.Load();
  const auto prepared = Clock::now();
  auto observe = [&](const std::string &op) {
    auto frames = Number<unsigned>();
    Check(frames <= 600 && entityCount * (frames + 1) <= 1000000, "limit",
          "Play step exceeds work budget");
    std::size_t events{};
    std::ostringstream result;
    result << std::setprecision(17) << R"({"revision":)" << Json(revision) << R"(,"frames":)"
           << frames << R"(,"entities":)" << entityCount;
    const auto stepping = Clock::now();
#if defined(NEXORA_HAS_PHYSICS_2D)
    std::string error;
    if (!physics.Synchronize(world, views, &error))
      throw Failure{"physics", error};
    for (unsigned i = 0; i < frames; ++i) {
      if (!physics.Advance(1. / 60, views, &error))
        throw Failure{"physics", error};
      if (auto *solver = physics.Solver())
        events += solver->Events().size();
      world.EndFrame();
    }
    if (op == "physics_raycast") {
      const physics2d::Vec2 a{Number<float>(), Number<float>()},
          b{Number<float>(), Number<float>()};
      Check(a != b);
      result << R"(,"hits":[)";
      if (auto *solver = physics.Solver()) {
        auto hits = solver->Raycast(a, b);
        Check(hits && hits->size() <= 1024, "physics", "Invalid ray or too many hits");
        bool comma = false;
        for (auto &hit : *hits) {
          auto owner = physics.Describe(hit.body);
          Check(owner.has_value());
          if (comma)
            result << ',';
          comma = true;
          result << R"({"id":)" << Json(std::to_string(owner->entity)) << R"(,"fraction":)"
                 << hit.fraction << R"(,"point":)" << Array(std::array{hit.point.x, hit.point.y})
                 << R"(,"normal":)" << Array(std::array{hit.normal.x, hit.normal.y}) << '}';
        }
      }
      result << ']';
    }
#else
    Check(!frames && op != "physics_raycast", "unsupported",
          "Enable TwoD and Physics2D to advance the solver");
#endif
    tick += frames;
    result << R"(,"tick":)" << tick;
    const auto end = Clock::now();
    if (frames) {
      lastAdvanceMs = std::chrono::duration<double, std::milli>(end - stepping).count();
      lastAdvanceFrames = frames;
    }
    const auto poses = world.SceneWorldPoses(*scene);
    Check(poses && poses->size() == entityCount, "invalid_scene", "Cannot resolve Play transforms");
    result << R"(,"bodies":)" << bodyCount << R"(,"events":)" << events;
    if (op == "runtime_step") {
      auto offset = Number<unsigned>(), limit = Number<unsigned>();
      Check(limit && limit <= 128);
      result << R"(,"poses":[)";
      for (std::size_t i = offset; i < poses->size() && i - offset < limit; ++i) {
        if (i != offset)
          result << ',';
        const auto &pose = (*poses)[i];
        auto t = pose.transform;
        result << R"({"id":)" << Json(std::to_string(pose.id)) << R"(,"position":)"
               << Array(std::array{t.x, t.y, t.z}) << R"(,"rotation":)"
               << Array(std::array{t.qx, t.qy, t.qz, t.qw}) << '}';
      }
      result << ']';
    }
    if (op == "capture_screenshot" || op == "profiler_memory" || op == "scene_dependencies") {
      std::optional<Preview> preview;
      if (op == "capture_screenshot")
        preview.emplace();
      std::size_t instances{}, meshBytes{};
      std::map<std::uint64_t, std::string> resources;
      result << R"(,"dependencies":[)";
      std::map<runtime::Id, runtime::TransformMatrix> matrices;
      for (auto &pose : *poses)
        matrices.emplace(pose.id, pose.matrix);
      for (auto &entity : world.FindScene(*scene)->entities) {
        if (!entity.mesh_renderer)
          continue;
        content.Load();
        auto resource = entity.mesh_data.mesh;
        auto mesh = content.meshes.ResolveResource(resource, 1);
        Check(mesh.has_value(), "missing_mesh", "Unresolved scene mesh");
        if (resources.emplace(resource, mesh->asset.ToString()).second)
          meshBytes += mesh->geometry->vertices.size() * sizeof(MeshVertex) +
                       mesh->geometry->indices.size() * sizeof(std::uint16_t);
        const MaterialAsset *material = nullptr;
        if (instances++)
          result << ',';
        Check(instances <= 2048, "limit", "Too many mesh instances");
        result << R"({"id":)" << Json(std::to_string(entity.id)) << R"(,"mesh":)"
               << Json(mesh->asset.ToString());
        if (auto it = materials.find(entity.id); it != materials.end()) {
          material = content.Get(it->second).material.get();
          Check(material != nullptr, "missing_material", "Unresolved scene material");
          result << R"(,"material":)" << Json(it->second.ToString());
        } else
          Check(!entity.mesh_data.material.shader, "unsupported",
                "Legacy shader requires a scalar material override");
        result << '}';
        if (preview)
          preview->Draw(*mesh->geometry, matrices.at(entity.id), material);
      }
      result << R"(],"meshBytes":)" << meshBytes;
      if (preview)
        result << preview->Image();
    }
    if (op == "profiler_memory") {
      ProfileSession profile;
      profile.SampleProcessMemory(Clock::now());
      auto rss = profile.ProcessMemory().resident_bytes;
      result << R"(,"hostResidentBytes":)" << (rss ? std::to_string(*rss) : "null")
             << R"(,"snapshotBytes":)" << capture->runtime_snapshot.size() << R"(,"prepareMs":)"
             << std::chrono::duration<double, std::milli>(prepared - start).count()
             << R"(,"simulationMs":)" << lastAdvanceMs << R"(,"simulationFrames":)"
             << lastAdvanceFrames;
    }
    return result.str() + "}";
  };
  if (!live)
    return observe(command);

  // Keep this Play world and its solver on the owning thread. Time advances only
  // on explicit requests. EOF retires the process and all snapshot ownership.
  std::string operation = "runtime_step";
  for (;;) {
    Check(operation == "runtime_step" || operation == "physics_raycast" ||
          operation == "profiler_memory" || operation == "capture_screenshot");
    auto value = observe(operation);
    std::cout << R"({"ok":true,"result":)" << value << "}\n" << std::flush;
    if (!std::cout || std::cin.peek() == EOF)
      return {};
    operation = Field();
  }
}

void Publish(const fs::path &target, std::string_view data) {
  auto temp = target;
  temp += ".tmp";
  Check(!Plain(temp), "conflict", "Staging path occupied");
  std::ofstream output(temp, std::ios::binary);
  output.write(data.data(), static_cast<std::streamsize>(data.size()));
  output.close();
  std::error_code ec;
  if (output) {
#ifdef _WIN32
    if (MoveFileExW(temp.c_str(), target.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
      return;
#else
    fs::rename(temp, target, ec);
    if (!ec)
      return;
#endif
  }
  fs::remove(temp, ec);
  throw Failure{"io", "Publication failed"};
}

// Restrict transport to decoded RGBA or a validated WAVE. No Player filename inputs.
std::string Media(std::string_view type, const std::string &bytes, bool exportData) {
  auto raw = std::as_bytes(std::span{bytes});
  std::string result, payload;
  if (type == ".obj") {
    auto mesh = ImportObjMesh(bytes);
    Check(mesh.geometry.has_value(), "invalid_mesh", mesh.error);
    Check(!exportData);
  } else if (type == ".wav") {
    runtime::GameplayAudio validator;
    Check(validator.RegisterWave(1, raw), "invalid_audio",
          "Expected mono/stereo PCM16 or float WAVE");
    if (exportData)
      payload = bytes;
  } else {
    Check(type == ".tga" && bytes.size() >= 18);
    auto u = [&](unsigned i) { return static_cast<unsigned char>(bytes[i]); };
    unsigned w = u(12) + 256 * u(13), h = u(14) + 256 * u(15), stride = u(16) / 8;
    auto offset = 18u + u(0);
    Check(!u(1) && u(2) == 2 && (u(16) == 24 || u(16) == 32) && !(u(17) & 0xc0) && w && h &&
              w <= 1024 && h <= 1024 && bytes.size() >= offset + w * h * stride,
          "invalid_texture", "Expected uncompressed 24/32-bit TGA up to 1024 square");
    result = R"(,"width":)" + std::to_string(w) + R"(,"height":)" + std::to_string(h);
    if (exportData) {
      payload.reserve(w * h * 4);
      for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x) {
          auto i = offset +
                   (((u(17) & 32) ? y : h - 1 - y) * w + ((u(17) & 16) ? w - 1 - x : x)) * stride;
          payload.append(
              {bytes[i + 2], bytes[i + 1], bytes[i], stride == 4 ? bytes[i + 3] : char(255)});
        }
    }
  }
  if (exportData) {
    constexpr char hex[] = "0123456789abcdef";
    result += R"(,"hex":")";
    result.reserve(result.size() + 2 * payload.size() + 1);
    for (unsigned char c : payload) {
      result += hex[c >> 4];
      result += hex[c & 15];
    }
    result += '"';
  }
  return result;
}

std::string Source(Content &content, const std::string &op, bool write) {
  constexpr auto maxBytes = 8u << 20;
  if (op == "asset_payload") {
    auto id = runtime::AssetUuid::Parse(Field());
    Check(bool(id));
    const auto &asset = content.Get(*id);
    Check(asset.type == ".wav" || asset.type == ".tga");
    auto file = content.root /
                fs::path(std::u8string(asset.relative_path.begin(), asset.relative_path.end()));
    return R"({"type":)" + Json(asset.type) + Media(asset.type, Read(file, maxBytes), true) + "}";
  }
  auto name = Field(), type = Field();
  Check(Portable(name) && (type == "obj" || type == "wav" || type == "tga"));
  auto filename = name + "." + type;
  auto imports = content.root.parent_path() / "Imports";
  Check(Plain(imports, true), "not_found", "Missing project Imports directory");
  auto bytes = Read(imports / filename, maxBytes);
  auto result = R"({"source":)" + Json(filename) + Media("." + type, bytes, false);
  auto dest = content.root / filename;
  bool replace = op == "asset_reimport";
  Check(Plain(content.root, true) && Plain(dest) == replace &&
            Plain(AssetWorkspace::IdentitySidecar(dest)) == replace,
        "conflict", "Source or identity state changed");
  std::string old;
  if (replace) {
    auto id = runtime::AssetUuid::Parse(Field());
    Check(bool(id));
    auto &entry = content.Get(*id);
    Check(entry.relative_path == filename && entry.artifact_hash == Field(), "conflict",
          "Inspect the current asset UUID and hash");
    old = Read(dest, maxBytes);
  } else
    content.Load();
  if (write) {
    Check(replace ? Read(dest, maxBytes) == old : !Plain(dest), "conflict", "Source changed");
    Publish(dest, bytes);
    try {
      Content after(content.root.parent_path());
      after.Load(AssetIdentityMode::PersistentReadWrite);
      for (auto &a : after.assets.Entries())
        if (a.relative_path == filename)
          return result + R"(,"uuid":)" + Json(a.id.ToString()) + R"(,"hash":)" +
                 Json(a.artifact_hash) + "}";
      throw Failure{"import_failed", "Missing imported source"};
    } catch (...) {
      if (Read(dest, maxBytes) == bytes) {
        if (replace)
          Publish(dest, old);
        else {
          fs::remove(dest);
          auto meta = AssetWorkspace::IdentitySidecar(dest);
          if (Plain(meta))
            fs::remove(meta);
        }
      }
      throw;
    }
  }
  return result + "}";
}
#if NEXORA_ASSET_PIPELINE_ENABLED
struct BuildAssets {
  std::set<std::uint64_t> meshes;
  std::set<std::string> materials;
  template <class Output>
  void Collect(const SceneDocument &doc, Content &content,
               const SceneDocument::RuntimeSceneCapture &capture, Output &input, bool inspect,
               std::string &fingerprint) {
    for (const auto &node : capture.nodes) {
      auto renderer = doc.MeshRenderer(node.key);
      if (!renderer)
        continue;
      content.Load();
      if (meshes.insert(renderer->mesh).second) {
        auto mesh = content.meshes.ResolveResource(renderer->mesh, 1);
        Check(mesh.has_value(), "missing_mesh", "Import referenced meshes before building");
        fingerprint += mesh->asset.ToString() + content.Get(mesh->asset).artifact_hash;
        if (!inspect)
          input.meshes.push_back({mesh->asset, *mesh->geometry});
      }
      auto material = ReadMaterialAssetReference(doc, node.key);
      if (material && materials.insert(material->ToString()).second) {
        auto data = content.Get(*material).material;
        Check(bool(data), "missing_material", "Expected a scalar material");
        fingerprint += material->ToString() + content.Get(*material).artifact_hash;
        if (!inspect)
          input.materials.push_back({*material, *data});
      }
    }
  }
};

std::string GameBuild(ProjectWorkspace &workspace, Content &content, bool write) {
  auto count = Number<unsigned>();
  Check(count && count <= 32);
  auto root = workspace.Root();
  auto id = workspace.Project().id;
  GameProjectExportInput input{};
  input.project = {id.high, id.low};
  BuildAssets assets;
  std::string rows = "[", fingerprint;
  std::map<std::string, std::string> sources;
  std::size_t total{};
  for (unsigned i = 0; i < count; ++i) {
    auto scene = Field(), revision = Field();
    Check(Portable(scene));
    auto filename = scene + ".scene";
    auto bytes = Read(root / filename);
    total += bytes.size();
    Check(total <= 64u << 20, "limit", "Scene inputs exceed 64 MiB");
    Check(Revision(bytes) == revision && sources.emplace(filename, revision).second, "conflict",
          "Repeated or stale scene");
    Scene state(workspace, scene);
    state.Open(filename);
    Check(Read(root / filename) == bytes, "conflict", "Scene changed during open");
    auto capture = state.doc.CaptureRuntimeScene();
    Check(bool(capture), "invalid_scene", "Cannot capture scene");
    assets.Collect(state.doc, content, *capture, input, false, fingerprint);
    runtime::AssetUuid uuid{std::stoull(Revision(id.ToString() + "/" + scene)),
                            std::stoull(Revision(filename))};
    if (!i)
      input.start_scene = uuid;
    else
      rows += ',';
    rows += R"({"scene":)" + Json(scene) + R"(,"asset":)" + Json(uuid.ToString()) + "}";
    input.scenes.push_back({{uuid, filename}, std::move(*capture)});
  }
  std::string error;
  auto bytes = CookGameProject(input, &error);
  if (!bytes || !runtime::DecodeGameProjectPackage(*bytes, &error))
    throw Failure{"build_failed", error};
  auto file = ".nexora/cli-game.nxgame";
  if (Plain(root / file)) {
    auto existing = runtime::ReadGameProjectPackage(root / file, &error);
    Check(existing && existing->ProjectId() == input.project, "conflict",
          "Another package occupies destination");
  }
  for (auto &[filename, revision] : sources)
    Check(Revision(Read(root / filename)) == revision, "conflict", "Scene changed during build");
  if (write)
    Publish(root / file, {reinterpret_cast<const char *>(bytes->data()), bytes->size()});
  return R"({"package":)" + Json(file) + R"(,"scenes":)" + rows + "]}";
}
std::string Build(const fs::path &root, const std::string &scene, const std::string &before,
                  runtime::AssetUuid project, const SceneDocument &doc, Content &content,
                  bool inspect, bool write, std::string_view requiredBuild = {}) {
  const auto revision = Revision(before);
  const auto owner = std::stoull(Revision(project.ToString() + "/" + scene));
  auto fingerprint = revision;
  std::uint64_t saved{};
  const auto file = "cli-" + scene + ".nxproject";
  const auto path = root / ".nexora" / file;
  std::string error;
  const auto result =
      R"({"package":)" + Json(".nexora/" + file) + R"(,"revision":)" + Json(revision);
  if (Plain(path)) {
    auto previous = runtime::ReadStaticProjectPackage(path, &error);
    Check(previous && previous->ProjectId() == project && previous->SceneAssetId().high == owner,
          "conflict", "Package destination belongs to another build");
    saved = previous->SceneAssetId().low;
  } else
    Check(!inspect, "not_found", "Run project_build first");
  Check(inspect || Field() == revision, "conflict", "Scene changed before build");
  auto capture = doc.CaptureRuntimeScene();
  Check(capture.has_value(), "invalid_scene", "Cannot capture scene");
  StaticProjectExportInput input{project, {}, std::move(*capture), {}, {}};
  BuildAssets assets;
  assets.Collect(doc, content, input.capture, input, inspect, fingerprint);
  const auto buildRevision = Revision(fingerprint);
  input.scene_asset = {owner, std::stoull(buildRevision)};
  const auto report = result + R"(,"buildRevision":)" + Json(buildRevision);
  if (inspect) {
    Check(saved == input.scene_asset.low &&
              (requiredBuild.empty() || requiredBuild == buildRevision),
          "conflict", "Rebuild the changed scene or assets");
    return report + "}";
  }
  auto bytes = CookStaticProject(input, &error);
  if (!bytes)
    throw Failure{"build_failed", error};
  auto loaded = runtime::DecodeStaticProjectPackage(*bytes, &error);
  if (!loaded)
    throw Failure{"build_failed", error};
  runtime::Id camera{};
  for (const auto &entity : loaded->WorldView().FindScene(loaded->SceneId())->entities)
    if (entity.camera && (!camera || entity.id < camera))
      camera = entity.id;
  Check(camera && runtime::CameraView(loaded->WorldView(), camera, 1) &&
            !loaded->RenderItems().empty(),
        "build_failed", "Static Player needs a valid camera and a mesh renderer");
  Check(Read(root / (scene + ".scene")) == before, "conflict", "Scene changed during build");
  if (write)
    Publish(path, {reinterpret_cast<const char *>(bytes->data()), bytes->size()});
  return report + R"(,"bytes":)" + std::to_string(bytes->size()) + R"(,"renderItems":)" +
         std::to_string(loaded->RenderItems().size()) + "}";
}
#endif

// One explicitly bound, data-only program per scene. The document and program have
// independent revision tokens. A source edit never rewrites scene data or a running World.
std::string Gameplay(const fs::path &root, const std::string &scene, const std::string &op,
                     const std::string &revision, const SceneDocument &doc, bool write) {
  auto path = root / ".nexora" / ("cli-" + scene + ".nxscript");
  const bool exists = Plain(path);
  const bool inspect = op == "gameplay_inspect";
  if (inspect && !exists)
    return R"({"exists":false,"revision":)" + Json(revision) + "}";
  if (!inspect)
    Check(Field() == revision, "conflict", "Scene changed before gameplay edit");
  Check(exists != (op == "gameplay_create"), "conflict", "Unexpected gameplay source state");
  player::PlayerScript script;
  std::string data;
  if (exists) {
    data = Read(path, 8192);
    std::istringstream input(data);
    std::string magic;
    Check(input >> magic >> script.target && magic == "NXMOVE1" && script.ReadRules(input) &&
              (input >> std::ws).eof(),
          "invalid_script", "Invalid gameplay source");
    if (!inspect)
      Check(Field() == Revision(data), "conflict", "Gameplay source changed");
  }
  if (op == "gameplay_bind") {
    script.target = Number<runtime::Id>();
    Check(!script.target || doc.Key(script.target).has_value(), "not_found",
          "Missing binding target");
  } else if (!inspect) {
    Check(script.ReadRules(std::cin), "invalid_script", "Invalid movement program");
  }
  std::ostringstream source, result;
  source << std::setprecision(17) << "NXMOVE1 " << script.target << ' ' << script.rules.size();
  result << std::setprecision(17) << R"({"exists":true,"revision":)" << Json(revision)
         << R"(,"id":)" << Json(std::to_string(script.target)) << R"(,"rules":[)";
  for (const auto &rule : script.rules) {
    source << ' ' << rule.device << ' ' << rule.control;
    for (auto value : rule.velocity)
      source << ' ' << value;
    if (&rule != &script.rules.front())
      result << ',';
    result << R"({"device":)" << rule.device << R"(,"control":)" << rule.control
           << R"(,"velocity":)" << Array(rule.velocity) << "}";
  }
  source << '\n';
  if (write) {
    Check(Plain(path) == exists && (!exists || Read(path, 8192) == data) &&
              Revision(Read(root / (scene + ".scene"))) == revision,
          "conflict", "Gameplay inputs changed");
    Publish(path, source.str());
  }
  result << R"(],"scriptRevision":)" << Json(Revision(inspect ? data : source.str())) << "}";
  return result.str();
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
  Content content(path);
  if (op == "game_build") {
    Check(mode != "read");
#if NEXORA_ASSET_PIPELINE_ENABLED
    return GameBuild(workspace, content, write);
#else
    throw Failure{"unsupported", "Build with Asset Pipeline enabled"};
#endif
  }
  if (op == "asset_scan" || op == "asset_import" || op == "asset_list")
    return content.List(op, mode);
  if (op == "asset_payload" || op == "asset_source" || op == "asset_reimport") {
    Check((mode == "read") == (op == "asset_payload"));
    return Source(content, op, write);
  }
  if (op == "material_create" || op == "mesh_create") {
    Check(mode != "read");
    return content.Create(op == "material_create", write);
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
  const bool checkpoint = op == "checkpoint_inspect" || op == "player_checkpoint_save";
  if (checkpoint || op == "preset_inspect" || op == "player_preset_save") {
    const auto limit = checkpoint ? (3u << 20) : (256u << 10);
    const std::string key = checkpoint ? R"(,"checkpointRevision":)" : R"(,"presetRevision":)";
    const std::string_view magic =
        checkpoint ? "NEXORA_PLAYER_CHECKPOINT 1\n" : "NEXORA_PLAYER_PRESET 1\n";
    const auto preset =
        path / ".nexora" / ("cli-" + scene + (checkpoint ? ".nxcheckpoint" : ".nxpreset"));
    const bool exists = Plain(preset);
    std::string data;
    if (exists) {
      data = Read(preset, limit + 128);
      Check(data.starts_with(magic), "conflict", "Save destination is occupied");
    }
    auto token = exists ? Revision(data) : "0";
    auto result = R"({"revision":)" + Json(Revision(before));
    if (op == "preset_inspect" || op == "checkpoint_inspect") {
      Check(mode == "read");
      result += key + Json(token);
      if (!exists)
        return result + R"(,"exists":false})";
      return result + R"(,"exists":true,"payload":)" +
             Json(std::string_view(data).substr(magic.size())) + "}";
    }
    Check(mode != "read");
#if NEXORA_ASSET_PIPELINE_ENABLED
    auto revision = Field(), build = Field(), expected = Field();
    Check(!build.empty() && revision == Revision(before) && token == expected, "conflict",
          "Scene or save changed");
    Build(path, scene, before, {workspace.Project().id.high, workspace.Project().id.low}, state.doc,
          content, true, false, build);
    auto script = path / ".nexora" / ("cli-" + scene + ".nxscript");
    const auto scriptRevision = checkpoint ? Field() : std::string{};
    auto sameScript = [&] {
      return !checkpoint || scriptRevision == (Plain(script) ? Revision(Read(script, 8192)) : "0");
    };
    Check(sameScript(), "conflict", "Movement script changed");
    auto count = Number<unsigned>();
    Check(count && count <= limit / 4096);
    std::string candidate(magic);
    for (unsigned i = 0; i < count; ++i)
      candidate += Field();
    Check(candidate.size() > magic.size() && candidate.size() <= magic.size() + limit);
    if (write) {
      Check(sameScript() && Read(source) == before &&
                (exists ? Read(preset, limit + 128) == data : !Plain(preset)),
            "conflict", "Scene or save changed before save");
      Publish(preset, candidate);
    }
    return result + key + Json(Revision(candidate)) + "}";
#else
    throw Failure{"unsupported", "Build with Asset Pipeline enabled"};
#endif
  }
  if (op == "project_build" || op == "project_output") {
    Check((op == "project_output") == (mode == "read"));
#if NEXORA_ASSET_PIPELINE_ENABLED
    return Build(path, scene, before, {workspace.Project().id.high, workspace.Project().id.low},
                 state.doc, content, op == "project_output", write);
#else
    throw Failure{"unsupported", "Build with Asset Pipeline enabled"};
#endif
  }
  if (op == "gameplay_create" || op == "gameplay_update" || op == "gameplay_bind" ||
      op == "gameplay_inspect") {
    Check((op == "gameplay_inspect") == (mode == "read"));
    return Gameplay(path, scene, op, Revision(before), state.doc, write);
  }
  if (op == "runtime_start" || op == "runtime_step" || op == "physics_raycast" ||
      op == "capture_screenshot" || op == "profiler_memory" || op == "scene_dependencies")
    return Play(op, state.doc, content, Revision(before));
  if (op == "component_inspect") {
    auto key = state.doc.Key(Number<runtime::Id>());
    Check(bool(key), "not_found", "Unknown entity");
    return R"({"revision":)" + Json(Revision(before)) + R"(,"properties":)" +
           Properties(state.doc, *key, path, false) + "}";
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
    if (op == "prefab_create") {
      std::random_device seed;
      std::mt19937_64 rng((std::uint64_t(seed()) << 32) | seed());
      auto fresh = [&] { return foundation::Uuid{rng(), rng()}; };
      auto captured = PrefabAssets::Capture(fresh(), state.doc, fresh);
      Check(captured && !captured->nodes.empty() && PrefabAssets::Validate(*captured),
            "invalid_prefab", "Expected a nonempty bounded scene");
      if (write && !PrefabAssets::Publish(workspace, *captured, nullptr, &error))
        throw Failure{"save_failed", error};
      return R"({"asset":)" + Json(captured->id.ToString()) + R"(,"prefabRevision":"1","nodes":)" +
             std::to_string(captured->nodes.size()) + "}";
    }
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
          ids += Json(std::to_string(Edit(state.doc, content, workspace)));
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
    if (result.empty())
      return 0;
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
