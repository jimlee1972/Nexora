#include "Nexora/Runtime/Runtime.h"
#include "Nexora/Renderer/FramePipeline.h"
#include "Nexora/Runtime/AssetPipeline.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <ostream>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <unordered_map>
#include <utility>

namespace nexora::runtime {

// GameWorld owns asset-keyed containers even when the optional asset pipeline is stripped.
// Their pure hash operations must remain linkable without importing the asset implementation.
std::size_t AssetUuidHash::operator()(const AssetUuid &id) const noexcept {
  return static_cast<std::size_t>(
      id.high ^ (id.low + 0x9e3779b97f4a7c15ULL + (id.high << 6U) + (id.high >> 2U)));
}
std::size_t
AssetGenerationStore::ResidentKeyHash::operator()(const ResidentKey &key) const noexcept {
  return AssetUuidHash{}(key.id) ^ static_cast<std::size_t>(key.generation);
}

namespace {
// No put area bypasses these checks: both formatted characters and bulk strings validate their
// complete append against the remaining logical budget before changing owning output storage.
class SceneSaveBuffer final : public std::streambuf {
public:
  explicit SceneSaveBuffer(std::size_t max_bytes) : max_bytes_(max_bytes) {}
  [[nodiscard]] bool Failed() const noexcept { return failed_; }
  [[nodiscard]] std::string Take() && { return std::move(bytes_); }

protected:
  std::streamsize xsputn(const char *data, std::streamsize count) override {
    if (failed_)
      return 0;
    if (!std::in_range<std::size_t>(count)) {
      failed_ = true;
      return 0;
    }
    const auto size = static_cast<std::size_t>(count);
    if (size > max_bytes_ - bytes_.size()) {
      failed_ = true;
      return 0;
    }
    if (size != 0)
      bytes_.append(data, size);
    return count;
  }

  int_type overflow(int_type value) override {
    if (failed_)
      return traits_type::eof();
    if (traits_type::eq_int_type(value, traits_type::eof()))
      return traits_type::not_eof(value);
    if (max_bytes_ - bytes_.size() == 0) {
      failed_ = true;
      return traits_type::eof();
    }
    bytes_.push_back(traits_type::to_char_type(value));
    return value;
  }

private:
  const std::size_t max_bytes_;
  std::string bytes_;
  bool failed_{};
};

// std::quoted may first build its escaped string in a formatter-owned temporary. Bound that
// representation before invoking it; this checks its size without creating a second serializer.
bool QuotedSceneNameFits(std::string_view name, std::size_t max_bytes) noexcept {
  if (max_bytes < 2 || name.size() > max_bytes - 2)
    return false;
  auto remaining = max_bytes - 2 - name.size();
  for (const auto value : name) {
    if (value != '"' && value != '\\')
      continue;
    if (remaining == 0)
      return false;
    --remaining;
  }
  return true;
}

struct Quat final {
  double x, y, z, w;
};
struct Vec3 final {
  double x, y, z;
};
Quat RotationOf(const Transform &t) noexcept { return {t.qx, t.qy, t.qz, t.qw}; }
Quat Conjugate(const Quat &q) noexcept { return {-q.x, -q.y, -q.z, q.w}; }
Quat Multiply(const Quat &a, const Quat &b) noexcept {
  return {
      a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
      a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
Vec3 Rotate(const Quat &q, const Vec3 &v) noexcept {
  // v' = v + 2w(u x v) + 2u x (u x v), with u the vector part of the unit quaternion.
  const Vec3 t{2.0 * (q.y * v.z - q.z * v.y), 2.0 * (q.z * v.x - q.x * v.z),
               2.0 * (q.x * v.y - q.y * v.x)};
  return {v.x + q.w * t.x + (q.y * t.z - q.z * t.y), v.y + q.w * t.y + (q.z * t.x - q.x * t.z),
          v.z + q.w * t.z + (q.x * t.y - q.y * t.x)};
}
void SetRotation(Transform &t, Quat q) noexcept {
  const auto length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  if (length > 0.0 && std::isfinite(length)) {
    q.x /= length;
    q.y /= length;
    q.z /= length;
    q.w /= length;
  }
  t.qx = q.x;
  t.qy = q.y;
  t.qz = q.z;
  t.qw = q.w;
}
} // namespace

TransformMatrix MultiplyMatrices(const TransformMatrix &a, const TransformMatrix &b) noexcept {
  TransformMatrix result{};
  for (int column = 0; column < 4; ++column)
    for (int row = 0; row < 4; ++row) {
      double sum = 0.0;
      for (int k = 0; k < 4; ++k)
        sum += a[k * 4 + row] * b[column * 4 + k];
      result[column * 4 + row] = sum;
    }
  return result;
}

TransformMatrix ToMatrix(const Transform &t) noexcept {
  const auto q = RotationOf(t);
  const double xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
  const double xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
  const double wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
  // Column-major translation * rotation * scale.
  return {(1.0 - 2.0 * (yy + zz)) * t.sx,
          2.0 * (xy + wz) * t.sx,
          2.0 * (xz - wy) * t.sx,
          0.0,
          2.0 * (xy - wz) * t.sy,
          (1.0 - 2.0 * (xx + zz)) * t.sy,
          2.0 * (yz + wx) * t.sy,
          0.0,
          2.0 * (xz + wy) * t.sz,
          2.0 * (yz - wx) * t.sz,
          (1.0 - 2.0 * (xx + yy)) * t.sz,
          0.0,
          t.x,
          t.y,
          t.z,
          1.0};
}

Transform ComposeTransforms(const Transform &parent, const Transform &child) noexcept {
  const auto rotation = RotationOf(parent);
  const auto offset =
      Rotate(rotation, {parent.sx * child.x, parent.sy * child.y, parent.sz * child.z});
  Transform result{parent.x + offset.x, parent.y + offset.y, parent.z + offset.z};
  SetRotation(result, Multiply(rotation, RotationOf(child)));
  result.sx = parent.sx * child.sx;
  result.sy = parent.sy * child.sy;
  result.sz = parent.sz * child.sz;
  return result;
}

Transform RelativeTransform(const Transform &parent, const Transform &world) noexcept {
  const auto inverse = Conjugate(RotationOf(parent));
  const auto local = Rotate(inverse, {world.x - parent.x, world.y - parent.y, world.z - parent.z});
  Transform result{local.x / parent.sx, local.y / parent.sy, local.z / parent.sz};
  SetRotation(result, Multiply(inverse, RotationOf(world)));
  result.sx = world.sx / parent.sx;
  result.sy = world.sy / parent.sy;
  result.sz = world.sz / parent.sz;
  return result;
}

bool IsValidTransform(const Transform &transform) noexcept {
  const double values[] = {transform.x,  transform.y,  transform.z,  transform.qx, transform.qy,
                           transform.qz, transform.qw, transform.sx, transform.sy, transform.sz};
  for (const auto value : values)
    if (!std::isfinite(value))
      return false;
  if (transform.sx == 0.0 || transform.sy == 0.0 || transform.sz == 0.0)
    return false;
  const auto length = std::sqrt(transform.qx * transform.qx + transform.qy * transform.qy +
                                transform.qz * transform.qz + transform.qw * transform.qw);
  // Tiny lengths cannot be normalized meaningfully; an overflowed length is not finite.
  return std::isfinite(length) && length > 1e-12;
}

std::optional<Transform> NormalizedTransform(Transform transform) noexcept {
  if (!IsValidTransform(transform))
    return std::nullopt;
  const auto length = std::sqrt(transform.qx * transform.qx + transform.qy * transform.qy +
                                transform.qz * transform.qz + transform.qw * transform.qw);
  transform.qx /= length;
  transform.qy /= length;
  transform.qz /= length;
  transform.qw /= length;
  return transform;
}

Id World::LoadScene(std::string name, bool persistent) {
  if (next_id_ == std::numeric_limits<Id>::max())
    throw std::overflow_error("World object IDs exhausted");
  const auto id = next_id_;
  scenes_.push_back({id, std::move(name), SceneState::LoadedInactive, persistent, {}});
  ++next_id_;
  return id;
}

std::optional<World::SceneImport> World::InstantiateScene(std::string_view snapshot,
                                                          bool persistent) {
  World staging;
  const auto loaded = staging.LoadSceneSnapshot(snapshot);
  if (!loaded)
    return std::nullopt;
  auto source = *staging.FindScene(*loaded);
  const auto count = source.entities.size();
  if (next_id_ == std::numeric_limits<Id>::max() ||
      count >= std::numeric_limits<Id>::max() - next_id_)
    throw std::overflow_error("World object IDs exhausted");
  SceneImport result{next_id_, {}};
  result.entities.reserve(count);
  Id next = next_id_ + 1;
  for (auto &entity : source.entities) {
    const auto original = entity.id;
    entity.id = next++;
    result.entities.emplace(original, entity.id);
  }
  for (auto &entity : source.entities)
    if (entity.parent)
      entity.parent = result.entities.at(entity.parent);
  source.id = result.scene;
  source.persistent = persistent;
  source.state = SceneState::LoadedInactive;
  scenes_.push_back(std::move(source));
  next_id_ = next;
  return result;
}
void World::CollectUnloadedScenes() noexcept {
  std::erase_if(scenes_, [](const Scene &scene) { return scene.state == SceneState::Unloaded; });
}

std::optional<std::string> World::SaveScene(Id id) const {
  return SaveScene(id, std::numeric_limits<std::size_t>::max());
}

std::optional<std::string> World::SaveScene(Id id, std::size_t max_bytes) const {
  const auto *scene = FindScene(id);
  if (scene == nullptr || scene->state == SceneState::Unloading ||
      scene->state == SceneState::Unloaded)
    return std::nullopt;
  return SaveSceneRecord(*scene, max_bytes);
}

std::optional<std::string> World::SaveSceneRecord(const Scene &scene, std::size_t max_bytes) {
  if (!QuotedSceneNameFits(scene.name, max_bytes))
    return std::nullopt;
  SceneSaveBuffer buffer(max_bytes);
  std::ostream output(&buffer);
  // The classic locale keeps the text identical regardless of the process locale.
  output.imbue(std::locale::classic());
  output << "NEXORA_SCENE 3 " << std::quoted(scene.name) << ' ' << scene.persistent << ' '
         << scene.entities.size() << '\n';
  if (!output || buffer.Failed())
    return std::nullopt;
  output << std::setprecision(17);
  for (const auto &entity : scene.entities) {
    output << entity.id << ' ' << entity.parent << ' ' << entity.transform.x << ' '
           << entity.transform.y << ' ' << entity.transform.z << ' ' << entity.transform.qx << ' '
           << entity.transform.qy << ' ' << entity.transform.qz << ' ' << entity.transform.qw << ' '
           << entity.transform.sx << ' ' << entity.transform.sy << ' ' << entity.transform.sz << ' '
           << entity.camera << ' ' << entity.light << ' ' << entity.mesh_renderer << ' '
           << entity.camera_data.vertical_field_of_view << ' ' << entity.camera_data.near_plane
           << ' ' << entity.camera_data.far_plane << ' ' << entity.light_data.intensity << ' '
           << entity.mesh_data.mesh << ' ' << entity.mesh_data.material.shader << '\n';
    if (!output || buffer.Failed())
      return std::nullopt;
  }
  return std::move(buffer).Take();
}

std::optional<Id> World::LoadSceneSnapshot(std::string_view snapshot) {
  return LoadSceneRecord(snapshot, SceneInput::Snapshot);
}

std::optional<Id> World::LoadSceneRecord(std::string_view snapshot, SceneInput source) {
  if (next_id_ == std::numeric_limits<Id>::max())
    return std::nullopt;
  std::istringstream input{std::string(snapshot)};
  input.imbue(std::locale::classic());
  std::string magic, name;
  unsigned version{};
  bool persistent{};
  std::size_t count{};
  // Version 1 stored only a position, version 2 added rotation and scale, and version 3 adds the
  // parent id. All stay readable: a version 1 entity loads with identity rotation and unit scale,
  // and version 1 and 2 entities load as roots.
  if (!(input >> magic >> version >> std::quoted(name) >> persistent >> count) ||
      magic != "NEXORA_SCENE" || version < 1 || version > 3 || name.empty())
    return std::nullopt;
  // `count` comes from the snapshot itself, so it can claim billions of entities and make the
  // reservation throw or allocate gigabytes. An entity record is 13, 20, or 21 whitespace-separated
  // tokens (versions 1, 2, 3), so it needs at least 25, 39, or 41 characters; reject counts the
  // text cannot hold, and never reserve more than a small constant up front (the vector grows as
  // records are actually parsed).
  const std::size_t min_entity_text_size = version == 1 ? 25 : version == 2 ? 39 : 41;
  constexpr std::size_t kMaxInitialReserve = 1024;
  if (count > snapshot.size() / min_entity_text_size)
    return std::nullopt;
  Scene loaded{next_id_, std::move(name), SceneState::LoadedInactive, persistent, {}};
  loaded.entities.reserve(std::min(count, kMaxInitialReserve));
  std::unordered_set<Id> ids;
  auto next_id = next_id_ + 1;
  for (std::size_t index = 0; index < count; ++index) {
    Entity entity;
    if (!(input >> entity.id) || (version >= 3 && !(input >> entity.parent)) ||
        !(input >> entity.transform.x >> entity.transform.y >> entity.transform.z))
      return std::nullopt;
    if (version >= 2 &&
        !(input >> entity.transform.qx >> entity.transform.qy >> entity.transform.qz >>
          entity.transform.qw >> entity.transform.sx >> entity.transform.sy >> entity.transform.sz))
      return std::nullopt;
    if (!(input >> entity.camera >> entity.light >> entity.mesh_renderer >>
          entity.camera_data.vertical_field_of_view >> entity.camera_data.near_plane >>
          entity.camera_data.far_plane >> entity.light_data.intensity >> entity.mesh_data.mesh >>
          entity.mesh_data.material.shader) ||
        entity.id == 0 || entity.id == std::numeric_limits<Id>::max() ||
        FindEntity(entity.id) != nullptr || !ids.insert(entity.id).second)
      return std::nullopt;
    // Rejects non-finite values, a zero scale, and a degenerate quaternion; a valid quaternion that
    // is not unit length is normalized so a loaded scene always holds unit rotations.
    const auto normalized = NormalizedTransform(entity.transform);
    if (!normalized)
      return std::nullopt;
    // Re-dividing a stored unit quaternion by a length one ULP away
    // from 1 can change its components and a derived Sprite vertex. Only
    // a checkpoint can preserve the original normalized representation.
    const auto &t = entity.transform;
    if (source != SceneInput::Checkpoint ||
        std::abs(t.qx * t.qx + t.qy * t.qy + t.qz * t.qz + t.qw * t.qw - 1.0) >
            8 * std::numeric_limits<double>::epsilon())
      entity.transform = *normalized;
    next_id = std::max(next_id, entity.id + 1);
    loaded.entities.push_back(entity);
  }
  input >> std::ws;
  if (!input.eof())
    return std::nullopt;
  // Parents must be entities of this snapshot, never the entity itself, and the hierarchy must be
  // acyclic. Each entity is walked up only until it reaches an entity already proven to lead to a
  // root, so the whole check is linear in the entity count even for one long chain.
  std::unordered_map<Id, Id> parents;
  for (const auto &entity : loaded.entities)
    parents.emplace(entity.id, entity.parent);
  enum class Mark : unsigned char { Walking, Rooted };
  std::unordered_map<Id, Mark> marks;
  std::vector<Id> path;
  for (const auto &entity : loaded.entities) {
    path.clear();
    for (auto current = entity.id; current != 0 && !marks.contains(current);
         current = parents.at(current)) {
      const auto parent = parents.at(current);
      if (parent != 0 && !parents.contains(parent))
        return std::nullopt;
      marks.emplace(current, Mark::Walking);
      path.push_back(current);
      // Reaching an entity of the current walk again is a cycle (self-parenting included).
      if (const auto found = marks.find(parent);
          found != marks.end() && found->second == Mark::Walking)
        return std::nullopt;
    }
    for (const auto id : path)
      marks[id] = Mark::Rooted;
  }
  const auto id = loaded.id;
  scenes_.push_back(std::move(loaded));
  next_id_ = next_id;
  return id;
}

bool World::ReplaceSceneSnapshot(Id scene, std::string_view snapshot) {
  const auto current = std::ranges::find(scenes_, scene, &Scene::id);
  if (kind_ != WorldKind::Editor || current == scenes_.end() ||
      current->state == SceneState::Unloading || current->state == SceneState::Unloaded)
    return false;
  World staged{kind_};
  if (!staged.LoadSceneSnapshot(snapshot))
    return false;
  std::unordered_set<Id> occupied;
  for (const auto &other : scenes_)
    if (other.id != scene)
      for (const auto &entity : other.entities)
        occupied.insert(entity.id);
  for (const auto &entity : staged.scenes_.front().entities)
    if (occupied.contains(entity.id))
      return false;
  auto replacement = std::move(staged.scenes_.front());
  replacement.id = scene;
  replacement.state = current->state;
  *current = std::move(replacement);
  next_id_ = std::max(next_id_, staged.next_id_);
  return true;
}

bool World::Activate(Id id) {
  auto *scene = const_cast<Scene *>(FindScene(id));
  if (scene == nullptr || scene->state != SceneState::LoadedInactive)
    return false;
  scene->state = SceneState::Active;
  return true;
}

bool World::RequestUnload(Id id) {
  auto *scene = const_cast<Scene *>(FindScene(id));
  if (scene == nullptr || scene->persistent || scene->state == SceneState::Unloaded ||
      scene->state == SceneState::Unloading)
    return false;
  scene->state = SceneState::Unloading;
  return true;
}

void World::EndFrame() {
  for (auto &scene : scenes_)
    if (scene.state == SceneState::Unloading) {
      scene.entities.clear();
      scene.state = SceneState::Unloaded;
    }
}

bool World::RemoveEditorScene(Id id) noexcept {
  if (kind_ != WorldKind::Editor)
    return false;
  const auto found = std::ranges::find(scenes_, id, &Scene::id);
  if (found == scenes_.end())
    return false;
  scenes_.erase(found);
  return true;
}

Entity &World::CreateEntity(Id id) {
  auto *scene = const_cast<Scene *>(FindScene(id));
  if (scene == nullptr || scene->state == SceneState::Unloaded ||
      scene->state == SceneState::Unloading)
    throw std::invalid_argument("entity requires a loaded scene");
  if (next_id_ == std::numeric_limits<Id>::max())
    throw std::overflow_error("World object IDs exhausted");
  scene->entities.push_back({next_id_});
  ++next_id_;
  return scene->entities.back();
}

const Scene *World::FindScene(Id id) const {
  const auto found = std::find_if(scenes_.begin(), scenes_.end(),
                                  [id](const auto &scene) { return scene.id == id; });
  return found == scenes_.end() ? nullptr : &*found;
}

const Entity *World::FindEntity(Id id) const {
  for (const auto &scene : scenes_)
    if (scene.state != SceneState::Unloaded)
      if (const auto found = std::ranges::find(scene.entities, id, &Entity::id);
          found != scene.entities.end())
        return &*found;
  return nullptr;
}

bool World::SetTransforms(std::span<const TransformWrite> writes) {
  if (writes.empty())
    return true;
  if (writes.size() > 100000)
    return false;
  std::unordered_map<Id, std::size_t> requested;
  requested.reserve(writes.size());
  std::vector<std::pair<Entity *, Transform>> staged;
  staged.reserve(writes.size());
  for (const auto &write : writes) {
    const auto value = NormalizedTransform(write.value);
    if (!write.entity || !value || !requested.emplace(write.entity, staged.size()).second)
      return false;
    staged.emplace_back(nullptr, *value);
  }
  std::size_t matched{};
  for (auto &scene : scenes_) {
    if (scene.state == SceneState::Unloaded || scene.state == SceneState::Unloading)
      continue;
    for (auto &entity : scene.entities)
      if (const auto found = requested.find(entity.id); found != requested.end()) {
        staged[found->second].first = &entity;
        ++matched;
      }
  }
  if (matched != staged.size())
    return false;
  for (const auto &[entity, value] : staged)
    entity->transform = value;
  return true;
}
std::optional<Id> World::Parent(Id entity) const {
  const auto *found = FindEntity(entity);
  return found == nullptr ? std::nullopt : std::optional<Id>(found->parent);
}

std::vector<Id> World::Children(Id entity) const {
  std::vector<Id> children;
  if (entity == 0)
    return children;
  for (const auto &scene : scenes_)
    if (scene.state != SceneState::Unloaded &&
        std::ranges::find(scene.entities, entity, &Entity::id) != scene.entities.end()) {
      for (const auto &candidate : scene.entities)
        if (candidate.parent == entity)
          children.push_back(candidate.id);
      break;
    }
  return children;
}

std::optional<std::size_t> World::SiblingIndex(Id entity) const {
  for (const auto &scene : scenes_) {
    if (scene.state == SceneState::Unloaded)
      continue;
    const auto found = std::ranges::find(scene.entities, entity, &Entity::id);
    if (found == scene.entities.end())
      continue;
    return static_cast<std::size_t>(
        std::count_if(scene.entities.begin(), found, [parent = found->parent](const Entity &other) {
          return other.parent == parent;
        }));
  }
  return std::nullopt;
}

namespace {
// Moves `entity` (stored in `scene`) to position `index` among its siblings, keeping every other
// entity's relative order; an index past the end makes it the last sibling.
void MoveToSiblingIndex(Scene &scene, Id entity, std::size_t index) {
  auto &entities = scene.entities;
  const auto from = std::ranges::find(entities, entity, &Entity::id);
  if (from == entities.end())
    return;
  const auto moved = *from;
  entities.erase(from);
  std::size_t seen = 0;
  auto insert_at = entities.end();
  std::optional<std::size_t> last_sibling;
  for (std::size_t position = 0; position < entities.size(); ++position) {
    if (entities[position].parent != moved.parent)
      continue;
    if (seen++ == index) {
      insert_at = entities.begin() + static_cast<std::ptrdiff_t>(position);
      break;
    }
    last_sibling = position;
  }
  if (insert_at == entities.end() && last_sibling)
    insert_at = entities.begin() + static_cast<std::ptrdiff_t>(*last_sibling + 1);
  entities.insert(insert_at, moved);
}
} // namespace

std::vector<Id> World::Subtree(Id entity) const {
  std::vector<Id> subtree;
  for (const auto &scene : scenes_) {
    if (scene.state == SceneState::Unloaded ||
        std::ranges::find(scene.entities, entity, &Entity::id) == scene.entities.end())
      continue;
    // One pass builds the child lists, so the walk is linear in the scene size. The visited set
    // keeps a hierarchy corrupted by direct writes to Entity::parent from looping.
    std::unordered_map<Id, std::vector<Id>> children;
    for (const auto &candidate : scene.entities)
      if (candidate.parent != 0)
        children[candidate.parent].push_back(candidate.id);
    std::unordered_set<Id> visited{entity};
    subtree.push_back(entity);
    for (std::size_t index = 0; index < subtree.size(); ++index)
      if (const auto found = children.find(subtree[index]); found != children.end())
        for (const auto child : found->second)
          if (visited.insert(child).second)
            subtree.push_back(child);
    break;
  }
  return subtree;
}

namespace {
// The entity followed by its ancestors, or empty when the entity does not exist. The hierarchy is
// validated acyclic on every mutation and load; the step limit only guards against corruption.
std::vector<const Entity *> Ancestry(const World &world, Id entity) {
  std::vector<const Entity *> chain;
  for (auto *current = world.FindEntity(entity); current != nullptr;
       current = current->parent == 0 ? nullptr : world.FindEntity(current->parent)) {
    if (chain.size() > 1'000'000)
      return {};
    chain.push_back(current);
  }
  return chain;
}
} // namespace

std::optional<Transform> World::WorldTransform(Id entity) const {
  const auto chain = Ancestry(*this, entity);
  if (chain.empty())
    return std::nullopt;
  auto result = chain.back()->transform;
  auto matrix = ToMatrix(result);
  for (auto it = chain.rbegin() + 1; it != chain.rend(); ++it) {
    result = ComposeTransforms(result, (*it)->transform);
    matrix = MultiplyMatrices(matrix, ToMatrix((*it)->transform));
  }
  // Rotation and component-wise scale remain TRS approximations; the origin is affine-exact.
  return WithPosition(result, matrix[12], matrix[13], matrix[14]);
}

std::optional<TransformMatrix> World::WorldMatrix(Id entity) const {
  const auto chain = Ancestry(*this, entity);
  if (chain.empty())
    return std::nullopt;
  auto result = ToMatrix(chain.back()->transform);
  for (auto it = chain.rbegin() + 1; it != chain.rend(); ++it)
    result = MultiplyMatrices(result, ToMatrix((*it)->transform));
  return result;
}

std::optional<std::vector<SceneWorldPose>> World::SceneWorldPoses(Id scene_id) const {
  const auto *scene = FindScene(scene_id);
  if (!scene || scene->state == SceneState::Unloading || scene->state == SceneState::Unloaded)
    return std::nullopt;
  const auto &entities = scene->entities;
  std::unordered_map<Id, std::size_t> indexed;
  indexed.reserve(entities.size());
  for (std::size_t i = 0; i < entities.size(); ++i)
    if (!entities[i].id || !indexed.emplace(entities[i].id, i).second ||
        !IsValidTransform(entities[i].transform))
      return std::nullopt;
  enum class Mark : unsigned char { Unseen, Walking, Ready };
  std::vector<Mark> marks(entities.size(), Mark::Unseen);
  std::vector<SceneWorldPose> result(entities.size());
  std::vector<std::size_t> path;
  path.reserve(entities.size());
  for (std::size_t first = 0; first < entities.size(); ++first) {
    path.clear();
    auto current = first;
    while (marks[current] != Mark::Ready) {
      if (marks[current] == Mark::Walking)
        return std::nullopt;
      marks[current] = Mark::Walking;
      path.push_back(current);
      if (entities[current].parent == 0)
        break;
      const auto parent = indexed.find(entities[current].parent);
      if (parent == indexed.end())
        return std::nullopt;
      current = parent->second;
    }
    for (auto at = path.rbegin(); at != path.rend(); ++at) {
      const auto &entity = entities[*at];
      auto pose = entity.transform;
      auto matrix = ToMatrix(pose);
      if (entity.parent) {
        const auto &parent = result[indexed.at(entity.parent)];
        pose = ComposeTransforms(parent.transform, pose);
        matrix = MultiplyMatrices(parent.matrix, matrix);
      }
      pose = WithPosition(pose, matrix[12], matrix[13], matrix[14]);
      if (!IsValidTransform(pose) ||
          !std::ranges::all_of(matrix, [](double value) { return std::isfinite(value); }))
        return std::nullopt;
      result[*at] = {entity.id, pose, matrix};
      marks[*at] = Mark::Ready;
    }
  }
  return result;
}

std::size_t World::ActiveSceneCount() const {
  return static_cast<std::size_t>(
      std::count_if(scenes_.begin(), scenes_.end(),
                    [](const auto &scene) { return scene.state == SceneState::Active; }));
}

std::size_t World::ActiveEntityCount() const noexcept {
  std::size_t count = 0;
  for (const auto &scene : scenes_)
    if (scene.state == SceneState::Active)
      count += scene.entities.size();
  return count;
}

World World::CloneForPlay() const {
  World clone{WorldKind::Play};
  clone.next_id_ = next_id_;
  clone.scenes_ = scenes_;
  return clone;
}

void WorldCommandBuffer::SetTransform(Id entity, Transform transform) {
  Command command{};
  command.entity = entity;
  command.kind = Command::Kind::Transform;
  command.transform = transform;
  commands_.push_back(command);
}
void WorldCommandBuffer::SetParent(Id entity, Id parent, bool keep_world) {
  Command command{};
  command.entity = entity;
  command.kind = Command::Kind::Parent;
  command.parent = parent;
  command.keep_world = keep_world;
  commands_.push_back(command);
}
void WorldCommandBuffer::SetSiblingIndex(Id entity, std::size_t index) {
  Command command{};
  command.entity = entity;
  command.kind = Command::Kind::SiblingIndex;
  command.sibling_index = index;
  commands_.push_back(command);
}
void WorldCommandBuffer::SetCamera(Id entity, std::optional<CameraComponent> camera) {
  Command command{};
  command.entity = entity;
  command.kind = Command::Kind::Camera;
  command.camera = camera;
  commands_.push_back(command);
}
void WorldCommandBuffer::SetLight(Id entity, std::optional<LightComponent> light) {
  Command command{};
  command.entity = entity;
  command.kind = Command::Kind::Light;
  command.light = light;
  commands_.push_back(command);
}
void WorldCommandBuffer::SetMeshRenderer(Id entity, std::optional<MeshComponent> mesh) {
  Command command{};
  command.entity = entity;
  command.kind = Command::Kind::MeshRenderer;
  command.mesh = mesh;
  commands_.push_back(command);
}
void WorldCommandBuffer::DestroyEntity(Id entity) {
  Command command{};
  command.entity = entity;
  command.kind = Command::Kind::Destroy;
  commands_.push_back(command);
}

bool WorldCommandBuffer::Apply(World &world) {
  last_destroyed_.clear();
  // Pass 1 validates the whole batch without mutating the world. Reparenting and destruction depend
  // on the hierarchy as it will be after the earlier commands of the same batch, so those batches
  // are checked against a simulated copy of each entity's scene and parent.
  const bool hierarchy = std::ranges::any_of(commands_, [](const Command &command) {
    return command.kind == Command::Kind::Parent || command.kind == Command::Kind::Destroy;
  });
  struct Node final {
    Id scene{};
    Id parent{};
  };
  std::unordered_map<Id, Node> nodes;
  if (hierarchy)
    for (const auto &scene : world.scenes_)
      if (scene.state != SceneState::Unloaded)
        for (const auto &entity : scene.entities)
          nodes.emplace(entity.id, Node{scene.id, entity.parent});
  std::unordered_set<Id> destroyed;
  const auto alive = [&](Id id) {
    if (destroyed.contains(id))
      return false;
    return hierarchy ? nodes.contains(id) : world.FindEntity(id) != nullptr;
  };
  for (const auto &command : commands_) {
    if (!alive(command.entity))
      return false;
    if (command.kind == Command::Kind::Transform && !IsValidTransform(command.transform))
      return false;
    if (command.kind == Command::Kind::Parent) {
      if (command.parent != 0) {
        if (command.parent == command.entity || !alive(command.parent) ||
            nodes.at(command.parent).scene != nodes.at(command.entity).scene)
          return false;
        // The new parent must not be the entity itself or one of its descendants. The walk is
        // bounded and checks each step, so an ancestor chain corrupted by a direct write to
        // Entity::parent (a dangling parent or a cycle) rejects the batch instead of hanging.
        std::size_t steps = 0;
        for (auto ancestor = command.parent; ancestor != 0; ancestor = nodes.at(ancestor).parent) {
          if (ancestor == command.entity || !nodes.contains(ancestor) || ++steps > nodes.size())
            return false;
        }
      }
      nodes.at(command.entity).parent = command.parent;
    }
    if (command.kind == Command::Kind::Destroy) {
      std::unordered_map<Id, std::vector<Id>> children;
      for (const auto &[id, node] : nodes)
        if (node.parent != 0 && !destroyed.contains(id))
          children[node.parent].push_back(id);
      std::vector<Id> doomed{command.entity};
      destroyed.insert(command.entity);
      for (std::size_t index = 0; index < doomed.size(); ++index)
        if (const auto found = children.find(doomed[index]); found != children.end())
          for (const auto child : found->second)
            if (destroyed.insert(child).second)
              doomed.push_back(child);
    }
  }

  // Pass 2 applies in order; every command was proven valid against the state it will see. The one
  // thing pass 1 cannot prove is that a keep-world reparent yields a representable local transform
  // (two valid poses can still overflow when re-expressed). A batch with one is therefore rehearsed
  // on a scratch copy first and applied to the real world only once the rehearsal succeeds, so a
  // rejected batch never touches the world's storage (borrowed entity references stay valid).
  const auto apply_to = [this](World &target, std::vector<Id> *destroyed_out) {
    const auto locate = [&target](Id id) -> std::pair<Scene *, Entity *> {
      for (auto &scene : target.scenes_)
        if (const auto found = std::ranges::find(scene.entities, id, &Entity::id);
            found != scene.entities.end())
          return {&scene, &*found};
      return {nullptr, nullptr};
    };
    for (const auto &command : commands_) {
      const auto [scene, found] = locate(command.entity);
      if (found == nullptr)
        continue;
      if (command.kind == Command::Kind::Transform) {
        found->transform = *NormalizedTransform(command.transform);
      } else if (command.kind == Command::Kind::Parent) {
        if (command.keep_world) {
          // Keep the world pose (Unity's worldPositionStays): re-express it under the new parent.
          auto local = *target.WorldTransform(command.entity);
          if (command.parent != 0) {
            auto position = local;
            local = RelativeTransform(*target.WorldTransform(command.parent), local);
            const auto ancestors = Ancestry(target, command.parent);
            for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it)
              position = RelativeTransform((*it)->transform, position);
            local = WithPosition(local, position.x, position.y, position.z);
          }
          const auto normalized = NormalizedTransform(local);
          if (!normalized)
            return false;
          found->transform = *normalized;
        }
        // Like Unity, a reparented entity becomes its new parent's last child. This moves it in the
        // scene storage, so `found` must not be used afterwards.
        const bool reparented = found->parent != command.parent;
        found->parent = command.parent;
        if (reparented)
          MoveToSiblingIndex(*scene, command.entity, std::numeric_limits<std::size_t>::max());
      } else if (command.kind == Command::Kind::SiblingIndex) {
        MoveToSiblingIndex(*scene, command.entity, command.sibling_index);
      } else if (command.kind == Command::Kind::Camera) {
        found->camera = command.camera.has_value() && command.component_present;
        found->camera_data = command.camera.value_or(CameraComponent{});
      } else if (command.kind == Command::Kind::Light) {
        found->light = command.light.has_value() && command.component_present;
        found->light_data = command.light.value_or(LightComponent{});
      } else if (command.kind == Command::Kind::MeshRenderer) {
        found->mesh_renderer = command.mesh.has_value() && command.component_present;
        found->mesh_data = command.mesh.value_or(MeshComponent{});
      } else {
        const auto doomed = target.Subtree(command.entity);
        const std::unordered_set<Id> doomed_ids(doomed.begin(), doomed.end());
        std::erase_if(scene->entities, [&doomed_ids](const Entity &entity) {
          return doomed_ids.contains(entity.id);
        });
        if (destroyed_out)
          destroyed_out->insert(destroyed_out->end(), doomed.begin(), doomed.end());
      }
    }
    return true;
  };
  if (std::ranges::any_of(commands_, [](const Command &command) {
        return command.kind == Command::Kind::Parent && command.keep_world;
      })) {
    World rehearsal{world.kind_};
    rehearsal.next_id_ = world.next_id_;
    rehearsal.scenes_ = world.scenes_;
    if (!apply_to(rehearsal, nullptr))
      return false;
  }
  // Deterministic, so after a successful rehearsal this cannot fail.
  if (!apply_to(world, &last_destroyed_))
    return false;
  commands_.clear();
  return true;
}

bool SystemScheduler::Add(std::string name, std::vector<std::string> after, System system) {
  if (executing_ || name.empty() || !system ||
      std::ranges::any_of(systems_, [&name](const auto &entry) { return entry.name == name; }))
    return false;
  systems_.push_back({std::move(name), std::move(after), std::move(system)});
  order_.reset();
  return true;
}

bool SystemScheduler::Compile() const {
  const auto size = systems_.size();
  if (order_)
    return order_->size() == size;

  std::unordered_map<std::string_view, std::size_t> names;
  names.reserve(size);
  for (std::size_t i = 0; i < size; ++i)
    names.emplace(systems_[i].name, i);

  std::vector<std::vector<std::size_t>> successors(size);
  std::vector<std::size_t> remaining(size), pass(size), order;
  order.reserve(size);
  for (std::size_t i = 0; i < size; ++i) {
    for (const auto &name : systems_[i].after) {
      const auto found = names.find(name);
      if (found == names.end()) {
        order_.emplace();
        return false;
      }
      successors[found->second].push_back(i);
      ++remaining[i];
    }
    if (!remaining[i])
      order.push_back(i);
  }
  // Preserve the old repeated registration-order scan. An edge pointing back to an
  // earlier entry costs one additional pass, even with several independent chains.
  for (std::size_t cursor = 0; cursor < order.size(); ++cursor) {
    const auto predecessor = order[cursor];
    for (auto next : successors[predecessor]) {
      pass[next] = std::max(pass[next], pass[predecessor] + (next < predecessor));
      if (--remaining[next] == 0)
        order.push_back(next);
    }
  }
  if (order.size() != size) {
    order_.emplace();
    return false;
  }
  std::sort(order.begin(), order.end(),
            [&](auto a, auto b) { return pass[a] == pass[b] ? a < b : pass[a] < pass[b]; });
  order_ = std::move(order);
  return true;
}

bool SystemScheduler::Execute(World &world) const {
  if (executing_ || !Compile())
    return false;
  struct Reset final {
    bool &flag;
    ~Reset() { flag = false; }
  } reset{executing_};
  executing_ = true;
  WorldCommandBuffer commands;
  for (auto index : *order_)
    systems_[index].system(world, commands);
  return commands.Apply(world);
}

std::optional<SceneFrameResult> RenderSceneFrame(const World &world, rhi::Device &device,
                                                 rhi::TextureHandle target,
                                                 const rhi::TextureDescriptor &target_descriptor,
                                                 rhi::PipelineHandle pipeline) {
#if !NEXORA_SCENE_RENDERING_ENABLED
  static_cast<void>(world);
  static_cast<void>(device);
  static_cast<void>(target);
  static_cast<void>(target_descriptor);
  static_cast<void>(pipeline);
  return std::nullopt;
#else
  bool camera = false, light = false;
  std::size_t meshes = 0;
  for (const auto &scene : world.scenes_) {
    if (scene.state != SceneState::Active)
      continue;
    for (const auto &entity : scene.entities) {
      camera = camera || entity.camera;
      light = light || entity.light;
      meshes += static_cast<std::size_t>(entity.mesh_renderer && entity.mesh_data.mesh != 0 &&
                                         entity.mesh_data.material.shader != 0);
    }
  }
  if (!camera || !light || meshes == 0)
    return std::nullopt;
  const auto result =
      renderer::ExecuteSceneFrame(device, target, target_descriptor, pipeline, meshes);
  return SceneFrameResult{meshes, result.passes, result.barriers};
#endif
}

bool SceneRenderingEnabled() noexcept {
#if NEXORA_SCENE_RENDERING_ENABLED
  return true;
#else
  return false;
#endif
}

bool AssetRegistry::IsAcyclic(const std::vector<AssetRecord> &assets) const {
  std::unordered_map<Id, std::vector<Id>> graph;
  for (const auto &asset : assets)
    graph.emplace(asset.id, asset.dependencies);
  std::unordered_set<Id> visiting, visited;
  std::function<bool(Id)> visit = [&](Id id) {
    if (visiting.contains(id))
      return false;
    if (visited.contains(id))
      return true;
    visiting.insert(id);
    if (const auto node = graph.find(id); node != graph.end())
      for (const auto dependency : node->second)
        if (graph.contains(dependency) && !visit(dependency))
          return false;
    visiting.erase(id);
    visited.insert(id);
    return true;
  };
  for (const auto &[id, unused] : graph)
    if (!visit(id))
      return false;
  return true;
}

bool AssetRegistry::Stage(std::vector<AssetRecord> assets) {
  if (assets.empty() || !IsAcyclic(assets))
    return false;
  const auto generation = assets.front().generation;
  if (generation == 0 || std::ranges::any_of(assets, [generation](const auto &asset) {
        return asset.generation != generation || asset.hash.empty();
      }))
    return false;
  staged_ = generation;
  return true;
}

bool AssetRegistry::ActivateStaged() {
  if (staged_ == 0)
    return false;
  previous_ = active_;
  active_ = staged_;
  staged_ = 0;
  return true;
}

bool AssetRegistry::Rollback() {
  if (previous_ == 0)
    return false;
  std::swap(active_, previous_);
  return true;
}
void AssetRegistry::PinGeneration(std::uint64_t generation) { pins_.insert(generation); }
void AssetRegistry::UnpinGeneration(std::uint64_t generation) { pins_.erase(generation); }
bool AssetRegistry::IsPinned(std::uint64_t generation) const { return pins_.contains(generation); }

bool ExtensionRegistry::Load(PluginDescriptor descriptor) {
  if (descriptor.name.empty() || descriptor.abi != host_abi_)
    return false;
  plugins_.push_back(std::move(descriptor));
  return true;
}
bool ExtensionRegistry::HasService(std::string_view service) const {
  return std::ranges::any_of(plugins_, [service](const auto &plugin) {
    return std::ranges::find(plugin.services, service) != plugin.services.end();
  });
}

void UndoStack::Execute(const std::function<void()> &apply, std::function<void()> undo) {
  if (!apply || !undo)
    throw std::invalid_argument("transaction callbacks must be valid");
  apply();
  Record(
      [undo = std::move(undo)] {
        undo();
        return true;
      },
      [apply] {
        apply();
        return true;
      });
}
void UndoStack::Record(std::function<bool()> undo, std::function<bool()> redo) {
  if (!undo || !redo)
    throw std::invalid_argument("transaction callbacks must be valid");
  operations_.erase(operations_.begin() + static_cast<std::ptrdiff_t>(cursor_), operations_.end());
  operations_.push_back({std::move(undo), std::move(redo)});
  ++cursor_;
}
bool UndoStack::Undo() {
  if (cursor_ == 0 || !operations_[cursor_ - 1].undo())
    return false;
  --cursor_;
  return true;
}
bool UndoStack::Redo() {
  if (cursor_ == operations_.size() || !operations_[cursor_].redo())
    return false;
  ++cursor_;
  return true;
}

bool InputRouter::Route(InputEvent event) {
  if (event.consumed)
    return false;
  if (event.kind == InputKind::Touch && !touch_ids_.insert(event.pointer_id).second)
    return false;
  ++delivered_;
  return true;
}
void InputRouter::EndFrame() { touch_ids_.clear(); }
std::size_t VirtualList::ElementCount() const noexcept {
  return std::min(item_count - std::min(item_count, first_visible), visible_count);
}

#if NEXORA_GAMEPLAY_SIMULATION_ENABLED
CharacterMotion CharacterMotor::Simulate(CharacterIntent intent, double max_speed,
                                         bool ground_contact) const {
  const auto length = std::hypot(intent.requested_x, intent.requested_z);
  const auto scale = length > max_speed && length > 0.0 ? max_speed / length : 1.0;
  return {intent.requested_x * scale, intent.requested_z * scale, ground_contact};
}

bool NavigationGraph::AddNode(NavigationNode node) {
  if (node.id == 0 || !std::isfinite(node.x) || !std::isfinite(node.z) || nodes_.contains(node.id))
    return false;
  nodes_.emplace(node.id, std::move(node));
  return true;
}

std::vector<Id> NavigationGraph::FindPath(Id start, Id goal) const {
  if (!nodes_.contains(start) || !nodes_.contains(goal))
    return {};
  std::queue<Id> open;
  std::unordered_map<Id, Id> parent;
  open.push(start);
  parent.emplace(start, 0);
  while (!open.empty() && !parent.contains(goal)) {
    const auto current = open.front();
    open.pop();
    for (const auto neighbour : nodes_.at(current).neighbours) {
      if (!nodes_.contains(neighbour) || parent.contains(neighbour))
        continue;
      parent.emplace(neighbour, current);
      open.push(neighbour);
    }
  }
  if (!parent.contains(goal))
    return {};
  std::vector<Id> path;
  for (auto cursor = goal; cursor != 0; cursor = parent.at(cursor))
    path.push_back(cursor);
  std::ranges::reverse(path);
  return path;
}
#endif

bool LocalizationCatalog::Add(LocalizedEntry entry) {
  if (entry.key.empty() || entry.translations.empty() || entries_.contains(entry.key))
    return false;
  return entries_.emplace(entry.key, std::move(entry)).second;
}

// The two string views deliberately mirror the conventional lookup(key, locale) API.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
std::string_view LocalizationCatalog::Resolve(std::string_view key, std::string_view locale) const {
  const auto entry = entries_.find(std::string(key));
  if (entry == entries_.end())
    return key;
  if (const auto exact = entry->second.translations.find(std::string(locale));
      exact != entry->second.translations.end())
    return exact->second;
  if (const auto fallback = entry->second.translations.find(fallback_locale_);
      fallback != entry->second.translations.end())
    return fallback->second;
  return key;
}

bool AnimationPlayer::Play(AnimationClip clip) {
  if (clip.id == 0 || !std::isfinite(clip.duration) || clip.duration <= 0.0)
    return false;
  clip_ = clip;
  time_ = 0.0;
  playing_ = true;
  return true;
}

void AnimationPlayer::Advance(double seconds) {
  if (!playing_ || !std::isfinite(seconds) || seconds <= 0.0)
    return;
  time_ += seconds;
  if (time_ < clip_.duration)
    return;
  if (clip_.looping)
    time_ = std::fmod(time_, clip_.duration);
  else {
    time_ = clip_.duration;
    playing_ = false;
  }
}

bool AudioMixer::Play(AudioVoice voice) {
  if (voice.resource == 0 || !std::isfinite(voice.gain) || voice.gain < 0.0F ||
      voices_.size() >= voice_limit_)
    return false;
  voices_.push_back(voice);
  return true;
}

bool AudioMixer::Stop(Id resource) {
  const auto voice = std::ranges::find_if(
      voices_, [resource](const auto &candidate) { return candidate.resource == resource; });
  if (voice == voices_.end())
    return false;
  voices_.erase(voice);
  return true;
}

void AudioMixer::SetMasterGain(float gain) noexcept {
  master_gain_ = std::isfinite(gain) ? std::clamp(gain, 0.0F, 1.0F) : 0.0F;
}

bool MediaQueue::Push(VideoFrame frame) {
  if (capacity_ == 0 || frames_.size() >= capacity_ || frame.sequence <= last_sequence_ ||
      !std::isfinite(frame.presentation_time) || frame.presentation_time < seek_time_)
    return false;
  last_sequence_ = frame.sequence;
  frames_.push_back(frame);
  return true;
}

std::optional<VideoFrame> MediaQueue::PopReady(double clock) {
  if (frames_.empty() || !std::isfinite(clock) || frames_.front().presentation_time > clock)
    return std::nullopt;
  const auto frame = frames_.front();
  frames_.pop_front();
  return frame;
}

void MediaQueue::Seek(double presentation_time) {
  frames_.clear();
  last_sequence_ = 0;
  seek_time_ = std::isfinite(presentation_time) ? std::max(0.0, presentation_time) : 0.0;
}

void ResidencySet::Acquire(Id resource) { ++references_[resource]; }
void ResidencySet::Release(Id resource) {
  const auto found = references_.find(resource);
  if (found != references_.end() && --found->second == 0)
    references_.erase(found);
}
bool ResidencySet::Resident(Id resource) const { return references_.contains(resource); }

bool StreamingWorld::Add(StreamingCell cell) {
  if (cell.cell_id == 0 || cell.bundle_id == 0 || Find(cell.cell_id) != nullptr)
    return false;
  cells_.push_back(cell);
  return true;
}
bool StreamingWorld::UnloadFull(Id id) {
  auto found = std::ranges::find_if(cells_, [id](const auto &cell) { return cell.cell_id == id; });
  if (found == cells_.end() || found->occupied)
    return false;
  found->full = false;
  return true;
}
std::pair<std::size_t, std::size_t> StreamingWorld::Usage() const {
  std::pair<std::size_t, std::size_t> result{};
  for (const auto &cell : cells_) {
    if (cell.full || cell.hlod) {
      result.first += cell.ram;
      result.second += cell.vram;
    }
  }
  return result;
}
const StreamingCell *StreamingWorld::Find(Id id) const {
  const auto found =
      std::ranges::find_if(cells_, [id](const auto &cell) { return cell.cell_id == id; });
  return found == cells_.end() ? nullptr : &*found;
}

PlatformPolicy PlatformRuntime::Pressure(bool thermal, bool memory) const noexcept {
  return {thermal, memory};
}
bool PlatformRuntime::RouteWebViewPointer(bool inside_native_view) const noexcept {
  return inside_native_view;
}

} // namespace nexora::runtime
