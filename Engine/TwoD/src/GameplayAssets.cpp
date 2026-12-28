#include "Nexora/TwoD/GameplayAssets.h"
#include "nexora/nexora.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <future>
#include <map>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <variant>

namespace nexora::twod {
namespace {
constexpr int Ok = NEXORA_GAMEPLAY_OK, Invalid = NEXORA_GAMEPLAY_ERROR_INVALID_ARGUMENT,
              Missing = NEXORA_GAMEPLAY_ERROR_UNSUPPORTED,
              Lifecycle = NEXORA_GAMEPLAY_ERROR_LIFECYCLE;
constexpr std::uint64_t FileLimit = 64 * 1024 * 1024;
} // namespace
struct GameplayAssets::State final {
  struct Request final {
    NexoraAssetLoadStateV1 state{};
    std::uint64_t reservation{};
    Bytes bytes;
    std::uint64_t batch{};
    std::vector<std::uint32_t> plan;
    std::size_t step{};
    bool running{};
    std::uint32_t Current() const { return plan.empty() ? state.catalog_index : plan[step]; }
    bool IsDependency() const { return Current() != state.catalog_index; }
  };
  GameplayContent &content;
  std::vector<GameplayAssetFile> catalog;
  std::vector<GameplayAssetMetadata> metadata;
  std::unordered_map<AssetId, std::uint32_t, runtime::AssetUuidHash> indices;
  Reader reader;
  const std::thread::id thread{std::this_thread::get_id()};
  std::map<std::uint64_t, Request> requests;
  std::uint64_t next{1}, reserved{}, limit{}, peak{};
  bool stopped{};
  using Decoded = std::variant<std::monostate, Bytes, Atlas, Clip, SpriteAsset>;
  struct Read final {
    std::uint64_t ticket{}, reservation{};
    std::future<Decoded> pending;
  };
  std::array<Read, 2> reads;
  // Freeze priority at the first Tick after submission. Later Atlas requests cannot starve Clips.
  auto Order(std::uint64_t ticket, const Request &r) const {
    const auto kind = catalog[r.state.catalog_index].kind;
    const unsigned rank = kind == NEXORA_ASSET_CATALOG_ATLAS           ? 0
                          : kind == NEXORA_ASSET_CATALOG_SPRITE_SOURCE ? 1
                          : kind == NEXORA_ASSET_CATALOG_CLIP          ? 2
                                                                       : 3;
    return std::tuple{r.batch, rank, ticket};
  }
  State(GameplayContent &c, std::vector<GameplayAssetFile> files, Reader read, std::uint64_t size)
      : content(c), catalog(std::move(files)), reader(std::move(read)), limit(size) {
    if (!reader || catalog.size() > 4096 || !limit || limit > 128 * 1024 * 1024)
      throw std::invalid_argument("Asset catalog capacity");
    for (const auto &f : catalog)
      if (f.kind < 1 || f.kind > NEXORA_ASSET_CATALOG_SPRITE_SOURCE ||
          (f.missingVoice ? (f.kind != NEXORA_ASSET_CATALOG_OPAQUE || f.bytes != 0) : !f.bytes) ||
          f.bytes > FileLimit || f.path.empty() || f.path.size() > 1024)
        throw std::invalid_argument("Asset catalog entry");
  }
  void Index(std::vector<GameplayAssetMetadata> entries) {
    if (entries.empty())
      return;
    if (entries.size() != catalog.size())
      throw std::invalid_argument("Asset index size");
    std::size_t edges{};
    for (std::uint32_t i = 0; i < entries.size(); ++i) {
      const auto &entry = entries[i];
      const auto kind = catalog[i].kind;
      if (kind == NEXORA_ASSET_CATALOG_OPAQUE && entry.id == AssetId{} &&
          entry.dependencies.empty())
        continue;
      if (kind == NEXORA_ASSET_CATALOG_OPAQUE || entry.id == AssetId{} ||
          content.ResolveAtlas(entry.id) || content.ResolveSprite(entry.id) ||
          content.ResolveClip(entry.id) || !indices.emplace(entry.id, i).second ||
          entry.dependencies.size() > 4096 ||
          (kind == NEXORA_ASSET_CATALOG_CLIP && entry.dependencies.empty()) ||
          (edges += entry.dependencies.size()) > 65536 ||
          (kind == NEXORA_ASSET_CATALOG_ATLAS && !entry.dependencies.empty()) ||
          (kind == NEXORA_ASSET_CATALOG_SPRITE_SOURCE && entry.dependencies.size() != 1))
        throw std::invalid_argument("Asset index identity or dependency limit");
    }
    for (std::size_t i = 0; i < entries.size(); ++i)
      for (const auto id : entries[i].dependencies) {
        const auto found = indices.find(id);
        if (found == indices.end()) {
          if (!content.ResolveAtlas(id) &&
              !(catalog[i].kind == NEXORA_ASSET_CATALOG_CLIP && content.ResolveSprite(id)))
            throw std::invalid_argument("Unresolved catalog dependency");
          continue;
        }
        const auto kind = catalog[found->second].kind;
        if (kind != NEXORA_ASSET_CATALOG_ATLAS && !(kind == NEXORA_ASSET_CATALOG_SPRITE_SOURCE &&
                                                    catalog[i].kind == NEXORA_ASSET_CATALOG_CLIP))
          throw std::invalid_argument("Incompatible catalog dependency");
      }
    metadata = std::move(entries);
  }
  bool Resident(std::uint32_t index) const {
    const auto id = metadata[index].id;
    return catalog[index].kind == NEXORA_ASSET_CATALOG_ATLAS ? bool(content.ResolveAtlas(id))
                                                             : bool(content.ResolveSprite(id));
  }
  // Only Clip -> Sprite -> Atlas edges are admitted. Each ticket owns its traversal and
  // reserves the largest file because its steps never overlap one another.
  void Plan(Request &r, std::uint32_t index, std::vector<bool> &seen) const {
    if (seen[index])
      return;
    seen[index] = true;
    for (const auto id : metadata[index].dependencies)
      if (const auto it = indices.find(id); it != indices.end() && !Resident(it->second))
        Plan(r, it->second, seen);
    r.plan.push_back(index);
    r.reservation = std::max(r.reservation, catalog[index].bytes);
  }
  template <class Fn> static int Call(void *ctx, Fn &&fn) noexcept {
    if (!ctx)
      return Invalid;
    auto &s = *static_cast<State *>(ctx);
    if (s.thread != std::this_thread::get_id())
      return Lifecycle;
    if (s.stopped)
      return Lifecycle;
    try {
      return fn(s);
    } catch (...) {
      return Lifecycle;
    }
  }
  void Observe() {
    const auto u = content.Statistics();
    peak = std::max(peak, u.active_bytes + u.retired_bytes);
  }
  static int Describe(void *ctx, std::uint32_t index, NexoraAssetCatalogEntryV1 *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (!out || out->struct_size < sizeof(*out))
        return Invalid;
      if (index >= s.catalog.size())
        return Missing;
      const auto &f = s.catalog[index];
      *out = {sizeof(*out), f.kind, f.bytes};
      return Ok;
    });
  }
  static int Load(void *ctx, std::uint32_t index, std::uint64_t *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (!out)
        return Invalid;
      if (index >= s.catalog.size() || s.requests.size() >= 64 || !s.next)
        return Missing;
      if (s.catalog[index].missingVoice)
        return Missing;
      const auto size = s.catalog[index].bytes;

      const auto ticket = s.next;
      Request request;
      request.state = {sizeof(NexoraAssetLoadStateV1), NEXORA_ASSET_QUEUED, 0, index, 0, 0, size};
      request.reservation = size;
      if (!s.metadata.empty() && !s.metadata[index].dependencies.empty()) {
        std::vector<bool> seen(s.catalog.size());
        s.Plan(request, index, seen);
      }
      if (request.reservation > s.limit || s.reserved > s.limit - request.reservation)
        return Missing;
      const auto charge = request.reservation;
      s.requests.emplace(ticket, std::move(request));
      ++s.next;
      s.reserved += charge;
      *out = ticket;
      return Ok;
    });
  }
  static int Poll(void *ctx, std::uint64_t ticket, NexoraAssetLoadStateV1 *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (!out || out->struct_size < sizeof(*out))
        return Invalid;
      const auto found = s.requests.find(ticket);
      if (found == s.requests.end())
        return Missing;
      *out = found->second.state;
      return Ok;
    });
  }
  static int Release(void *ctx, std::uint64_t ticket) noexcept {
    return Call(ctx, [&](State &s) {
      const auto found = s.requests.find(ticket);
      if (found == s.requests.end())
        return Missing;
      if (!found->second.running)
        s.reserved -= found->second.reservation;
      s.requests.erase(found);
      return Ok;
    });
  }
  static int Remove(void *ctx, std::uint64_t high, std::uint64_t low) noexcept {
    return Call(ctx, [&](State &s) {
      const auto result = s.content.Remove({high, low});
      s.Observe();
      return result;
    });
  }
  static int Usage(void *ctx, NexoraAssetUsageV1 *out) noexcept {
    return Call(ctx, [&](State &s) {
      if (!out || out->struct_size < sizeof(*out))
        return Invalid;
      s.Observe();
      const auto u = s.content.Statistics();
      *out = {sizeof(*out),
              u.active_assets,
              u.retired_generations,
              static_cast<std::uint32_t>(s.requests.size()),
              u.active_bytes,
              u.retired_bytes,
              u.texture_bytes,
              s.reserved,
              s.peak};
      return Ok;
    });
  }
  static int Copy(void *ctx, std::uint64_t ticket, void *out, std::uint64_t capacity,
                  std::uint64_t *length) noexcept {
    return Call(ctx, [&](State &s) {
      if (!length || (!out && capacity))
        return Invalid;
      const auto found = s.requests.find(ticket);
      if (found == s.requests.end())
        return Missing;
      const auto &r = found->second;
      if (r.state.phase != NEXORA_ASSET_READY || s.catalog[r.state.catalog_index].kind != 3)
        return Lifecycle;
      const auto size = r.bytes.size();
      if (!out || capacity < size) {
        *length = size;
        return out ? Missing : Ok;
      }
      std::memcpy(out, r.bytes.data(), size);
      *length = size;
      return Ok;
    });
  }
  static Decoded Prepare(const GameplayAssetFile &f, Bytes bytes,
                         const GameplayAssetMetadata *expected) {
    if (bytes.size() != f.bytes)
      return {};
    if (f.kind == NEXORA_ASSET_CATALOG_OPAQUE)
      return bytes;
    const auto blob = runtime::AssetCooker::Deserialize(bytes);
    if (!blob ||
        (expected && (expected->id != blob->id || expected->dependencies != blob->dependencies)))
      return {};
    Bytes{}.swap(bytes);
    if (f.kind == NEXORA_ASSET_CATALOG_ATLAS && blob->type == "sprite_atlas") {
      auto decoded = DecodeAtlas(blob->payload);
      if (decoded && decoded->id == blob->id && blob->dependencies.empty())
        return std::move(*decoded);
    } else if (f.kind == NEXORA_ASSET_CATALOG_CLIP && blob->type == "sprite_clip") {
      auto decoded = DecodeClip(blob->payload);
      if (decoded && decoded->id == blob->id && blob->dependencies == ClipDependencies(*decoded))
        return std::move(*decoded);
    } else if (f.kind == NEXORA_ASSET_CATALOG_SPRITE_SOURCE && blob->type == "sprite_source") {
      auto decoded = DecodeSpriteAsset(blob->payload);
      if (decoded && decoded->id == blob->id &&
          blob->dependencies == std::vector<AssetId>{decoded->atlas})
        return std::move(*decoded);
    }
    return {};
  }
  int Publish(Request &r, Decoded value) {
    return std::visit(
        [&](auto &&decoded) -> int {
          using T = std::remove_cvref_t<decltype(decoded)>;
          if constexpr (std::is_same_v<T, std::monostate>)
            return Invalid;
          else if constexpr (std::is_same_v<T, Bytes>) {
            r.bytes = std::move(decoded);
            return Ok;
          } else
            return content.Publish(std::move(decoded), &r.state.high, &r.state.low);
        },
        std::move(value));
  }
  void Tick() {
    if (thread != std::this_thread::get_id())
      throw std::logic_error("Assets owner thread");
    if (stopped)
      return;
    Read *first = nullptr;
    for (auto &read : reads) {
      if (!read.ticket)
        continue;
      auto found = requests.find(read.ticket);
      if (found == requests.end()) {
        // Released tickets no longer participate in ordering. Keep their slots until IO drains.
        if (read.pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
          reserved -= read.reservation;
          read = {};
        }
        continue;
      }
      if (!first ||
          Order(read.ticket, found->second) < Order(first->ticket, requests.at(first->ticket)))
        first = &read;
    }
    // A faster decode must not publish before its dependencies or win a duplicate-ID race.
    if (first && first->pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      auto &r = requests.at(first->ticket);
      int result = Lifecycle;
      try {
        auto value = first->pending.get();
        if (r.IsDependency()) {
          Request temporary;
          result = Resident(r.Current()) ? Ok : Publish(temporary, std::move(value));
        } else
          result = Publish(r, std::move(value));
      } catch (...) {
        result = Lifecycle;
      }
      *first = {};
      r.running = false;
      if (result == Ok && r.IsDependency()) {
        ++r.step;
      } else {
        r.state.result = result;
        r.state.phase = result == Ok ? NEXORA_ASSET_READY : NEXORA_ASSET_FAILED;
        if (result != Ok || catalog[r.state.catalog_index].kind != NEXORA_ASSET_CATALOG_OPAQUE) {
          reserved -= r.reservation;
          r.reservation = 0;
        }
      }
      Observe();
    }
    for (auto &[ticket, r] : requests)
      if (!r.batch)
        r.batch = next - 1;
    for (auto &read : reads) {
      if (read.ticket)
        continue;
      auto best = requests.end();
      for (auto it = requests.begin(); it != requests.end(); ++it) {
        if (!it->second.running &&
            (it->second.state.phase == NEXORA_ASSET_QUEUED ||
             it->second.state.phase == NEXORA_ASSET_LOADING) &&
            (best == requests.end() ||
             Order(it->first, it->second) < Order(best->first, best->second)))
          best = it;
      }
      if (best == requests.end())
        break;
      auto &[ticket, r] = *best;
      try {
        while (r.IsDependency() && Resident(r.Current()))
          ++r.step;
        const auto file = catalog[r.Current()];
        const auto *expected = metadata.empty() ? nullptr : &metadata[r.Current()];
        read.pending = std::async(std::launch::async, [readFile = reader, file, expected] {
          return Prepare(file, readFile(file), expected);
        });
        r.running = true;
        read.ticket = ticket;
        read.reservation = r.reservation;
        r.state.phase = NEXORA_ASSET_LOADING;
      } catch (...) {
        reserved -= r.reservation;
        r.reservation = 0;
        r.state.phase = NEXORA_ASSET_FAILED;
        r.state.result = Lifecycle;
      }
    }
  }
};
GameplayAssets::GameplayAssets(GameplayContent &c, std::vector<GameplayAssetFile> files,
                               Reader read, std::uint64_t staging)
    : state_(std::make_unique<State>(c, std::move(files), std::move(read), staging)) {}
GameplayAssets::GameplayAssets(GameplayContent &c, std::vector<GameplayAssetFile> files,
                               Reader read, std::uint64_t staging,
                               std::vector<GameplayAssetMetadata> index)
    : GameplayAssets(c, std::move(files), std::move(read), staging) {
  state_->Index(std::move(index));
}
GameplayAssets::~GameplayAssets() = default;
void GameplayAssets::Tick() { state_->Tick(); }
void GameplayAssets::Shutdown() {
  if (state_->thread != std::this_thread::get_id())
    throw std::logic_error("Assets owner thread");
  for (auto &read : state_->reads) {
    if (read.pending.valid())
      read.pending.wait();
    read = {};
  }
  state_->requests.clear();
  state_->reserved = 0;
  state_->stopped = true;
}
int32_t GameplayAssets::GetApi(NexoraGameplayAssetsApiV1 *out) noexcept {
  return State::Call(state_.get(), [&](State &s) {
    if (!out)
      return Invalid;
    if (out->struct_size < sizeof(*out) || out->abi_version != 1)
      return Missing;
    *out = {sizeof(*out),
            1,
            &s,
            State::Describe,
            State::Load,
            State::Poll,
            State::Release,
            State::Remove,
            State::Usage,
            State::Copy};
    return Ok;
  });
}
} // namespace nexora::twod
