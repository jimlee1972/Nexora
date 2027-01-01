#pragma once
#include "Nexora/Presentation/Surface.h"
#include "Nexora/RHI/BlockTexture.h"
#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <vector>

namespace nexora::player {
// One cache per surface. Only immutable world Atlas generations participate.
// The upload views borrow the current extracted frame until its draw has been recorded.
class TextureStreaming final {
  using Upload = Nexora::Presentation::UiTextureUpload;
  struct Entry {
    std::uint64_t bytes{}, lastUse{};
    unsigned hits{};
  };
  std::map<std::uint64_t, Entry> resident;
  // A rejected scene candidate can leave an unknown prefix of native uploads.
  std::set<std::uint64_t> unconfirmed;
  std::uint64_t clock{}, used{};
  unsigned level_{};
  std::filesystem::path textureDirectory_;
  static bool Companion(Upload &item, std::vector<std::byte> &bytes,
                        const std::filesystem::path &directory, unsigned requestedMip) {
    if (directory.empty() || !(item.atlasHigh || item.atlasLow))
      return false;
    const auto stem = std::to_string(item.atlasHigh) + "-" + std::to_string(item.atlasLow);
    for (auto extension : {".ktx2", ".dds"}) {
      const auto path = directory / (stem + extension);
      if (!std::filesystem::exists(path))
        continue;
      std::ifstream stream(path, std::ios::binary | std::ios::ate);
      const auto size = stream.tellg();
      if (size <= 0 || size > 24 * 1024 * 1024)
        throw std::invalid_argument("invalid Atlas container size");
      std::vector<std::byte> file(static_cast<std::size_t>(size));
      stream.seekg(0);
      if (!stream.read(reinterpret_cast<char *>(file.data()),
                       static_cast<std::streamsize>(file.size())))
        throw std::runtime_error("Atlas container read failed");
      const auto chain = rhi::BlockTexture::Parse(file);
      if (chain.width != item.width || chain.height != item.height || item.width > 4096 ||
          item.height > 4096)
        throw std::invalid_argument("Atlas companion extent mismatch");
      const auto base = (std::min)(std::size_t(requestedMip), chain.levels.size() - 1);

      for (auto i = base; i < chain.levels.size(); ++i)
        bytes.insert(bytes.end(), chain.levels[i].begin(), chain.levels[i].end());
      if (bytes.size() > 16U * 1024 * 1024)
        throw std::invalid_argument("Atlas mip tail exceeds Sprite packet limit");
      item.width = (std::max)(1U, item.width >> base);
      item.height = (std::max)(1U, item.height >> base);
      item.blockBytes = chain.encoding == rhi::TextureEncoding::BC1 ? 8U : 16U;
      item.rowPitch = (item.width + 3) / 4 * item.blockBytes;
      item.pixels = bytes;
      return true;
    }
    return false;
  }
  struct Result {
    Upload item;
    std::vector<std::byte> bytes;
  };
  struct Reader {
    using Job = std::packaged_task<Result()>;
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> jobs;
    bool stop{};
    std::jthread worker{[this] {
      for (;;) {
        std::unique_lock lock(mutex);
        wake.wait(lock, [this] { return stop || !jobs.empty(); });
        if (stop)
          return;
        auto job = std::move(jobs.front());
        jobs.pop_front();
        lock.unlock();
        job();
      }
    }};
    ~Reader() {
      {
        std::lock_guard lock(mutex);
        stop = true;
      }
      wake.notify_one();
    }
    std::future<Result> Start(Upload item, std::filesystem::path root, unsigned level) {
      item.pixels = {};
      Job job([item, root = std::move(root), level] {
        Result result{item, {}};
        Companion(result.item, result.bytes, root, level);
        result.item.pixels = {};
        return result;
      });
      auto result = job.get_future();
      {
        std::lock_guard lock(mutex);
        if (jobs.size() >= 128)
          return {};
        jobs.push_back(std::move(job));
      }
      wake.notify_one();
      return result;
    }
  };
  struct Request {
    std::shared_future<Result> future;
    std::uint64_t seen{};
    bool Ready() const {
      return future.valid() &&
             future.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }
  };
  std::shared_ptr<Reader> reader;
  std::map<std::uint64_t, Request> requests;
  bool game{};
  unsigned requestedLevel{};
  using Candidate = std::tuple<unsigned, std::uint64_t, std::uint64_t>;
  Candidate Priority(std::uint64_t id, const Entry &entry) const {
    // Repeatedly visible Atlases keep priority for 30 frames. Cold generations age out.
    return {clock - entry.lastUse <= 30 ? entry.hits : 0U, entry.lastUse, id};
  }
  static void Half(Upload &item, std::vector<std::byte> &pixels) {
    const auto pitch = item.rowPitch;
    item.width /= 2;
    item.height /= 2;
    item.rowPitch = item.width * 4;
    pixels.resize(std::size_t(item.rowPitch) * item.height);
    for (unsigned y = 0; y < item.height; ++y)
      for (unsigned x = 0; x < item.width; ++x) {
        auto *dst = pixels.data() + y * item.rowPitch + x * 4;
        const auto *src = item.pixels.data() + 2 * y * pitch + 8 * x;
        if (item.nearest) {
          std::copy_n(src, 4, dst);
          continue;
        }
        unsigned alpha{}, rgb[3]{};
        for (auto offset : {0U, 4U, pitch, pitch + 4}) {
          const auto a = std::to_integer<unsigned>(src[offset + 3]);
          alpha += a;
          for (unsigned channel = 0; channel < 3; ++channel)
            rgb[channel] += std::to_integer<unsigned>(src[offset + channel]) * a;
        }
        for (unsigned channel = 0; channel < 3; ++channel)
          dst[channel] = std::byte(alpha ? (rgb[channel] + alpha / 2) / alpha : 0);
        dst[3] = std::byte((alpha + 2) / 4);
      }
    item.pixels = pixels;
  }

public:
  TextureStreaming() {
#if defined(_MSC_VER)
    wchar_t *path = nullptr;
    if (_wdupenv_s(&path, nullptr, L"NEXORA_PLAYER_TEXTURE_DIR") == 0) {
      const std::unique_ptr<wchar_t, decltype(&std::free)> root(path, &std::free);
      if (root && *root)
        textureDirectory_ = root.get();
    }
#else
    if (auto root = std::getenv("NEXORA_PLAYER_TEXTURE_DIR"); root && *root)
      textureDirectory_ = root;
#endif
  }
  static TextureStreaming ForProject(const std::filesystem::path &directory) {
    TextureStreaming result;
    if (result.textureDirectory_.empty() && !directory.empty() &&
        std::filesystem::is_directory(directory))
      result.textureDirectory_ = directory;
    return result;
  }
  void ResetDevice() {
    resident.clear();
    unconfirmed.clear();
    used = 0;
  }
  bool HasCompanions() const { return !textureDirectory_.empty(); }
  explicit TextureStreaming(std::filesystem::path directory)
      : textureDirectory_(std::move(directory)) {}
  struct Plan {
    std::vector<Upload> uploads;
    std::vector<std::vector<std::byte>> mipStorage;
    Plan() = default;
    Plan(Plan &&) = default;
    Plan &operator=(Plan &&) = default;
    std::vector<std::uint64_t> evict;
    std::uint64_t bytes{};
    bool ready{true};
    std::set<std::uint64_t> resolved;
  };
  void Rejected(const Plan &plan) {
    for (const auto &item : plan.uploads)
      unconfirmed.insert(item.textureId);
  }
  // A game packet must publish all visible Sprites together. Keep room for both
  // a new candidate and a retained redraw (up to 64 Atlases each).
  template <class Release> bool BeginGameFrame(unsigned level, Release release) {
    level = (std::min)(level, 2U);
    std::vector<std::uint64_t> ids(unconfirmed.begin(), unconfirmed.end());
    game = true;
    std::erase_if(requests, [&](const auto &pair) {
      const auto &[id, request] = pair;
      if (!resident.contains(id))
        return false;
      if (request.Ready()) {
        // A missing companion leaves the cooked generation in place.
        if (request.future.get().bytes.empty())
          return true;
      } else if (request.future.valid())
        return false;
      ids.push_back(id);
      return false;
    });
    const std::size_t keep = level != level_ ? 0 : (level ? 64 : 128);
    if (resident.size() > keep) {
      auto cold = PressureBatch(resident.size() - keep);
      ids.insert(ids.end(), cold.begin(), cold.end());
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    if (!ids.empty() && !release(ids))
      return false;
    Forget(ids);
    level_ = level;
    return true;
  }
  std::uint64_t ResidentCount(std::span<const std::uint64_t> ids) const {
    std::uint64_t count{};
    for (auto id : ids)
      count += resident.contains(id);
    return count;
  }
  bool Reduced() const { return level_ != 0; }
  template <class Release> bool SetReduced(unsigned level, Release release) {
    level = (std::min)(level, 2U);
    std::vector<std::uint64_t> ids(unconfirmed.begin(), unconfirmed.end());
    if (level != level_)
      for (const auto &item : resident)
        ids.push_back(item.first);
    if (!ids.empty() && !release(ids))
      return false;
    Forget(ids);
    level_ = level;
    return true;
  }
  std::uint64_t ResidentBytes() const { return used; }
  // Called between frames after a refused acquire. No draw packet is pinned.
  std::vector<std::uint64_t> PressureBatch(std::size_t limit = 8) const {
    std::vector<Candidate> order;
    for (const auto &[id, entry] : resident)
      order.push_back(Priority(id, entry));
    std::sort(order.begin(), order.end());
    std::vector<std::uint64_t> ids;
    for (const auto &item : order) {
      if (ids.size() == limit)
        break;
      ids.push_back(std::get<2>(item));
    }
    return ids;
  }
  void Forget(std::span<const std::uint64_t> ids) {
    for (auto id : ids) {
      unconfirmed.erase(id);
      auto it = resident.find(id);
      if (it != resident.end()) {
        used -= it->second.bytes;
        resident.erase(it);
      }
    }
  }
  Plan Prepare(std::span<const Upload> visible, std::uint64_t uploadLimit,
               std::uint64_t cacheLimit) {
    Plan plan;
    ++clock;
    std::erase_if(requests, [&](const auto &pair) {
      return level_ != requestedLevel ||
             (!resident.contains(pair.first) && clock - pair.second.seen > 2);
    });
    requestedLevel = level_;
    std::set<std::uint64_t> pinned;
    std::uint64_t required{};
    for (auto item : visible) {
      if (!item.immutable || !item.textureId || item.pixels.empty() || item.blockBytes)
        throw std::runtime_error("Atlas exceeds streaming upload limit or is not immutable");
      if (!pinned.insert(item.textureId).second)
        continue;
      if (pinned.size() > 128)
        throw std::runtime_error("Atlas packet capacity exceeded");
      const auto existing = resident.find(item.textureId);
      bool packed = false;
      if (existing == resident.end() && HasCompanions() && (item.atlasHigh || item.atlasLow)) {
        if (!reader)
          reader = std::make_shared<Reader>();
        // At most eight selected 16 MiB payloads during incremental warmup.
        if (!game && requests.size() >= 8 && !requests.contains(item.textureId)) {
          plan.ready = false;
          continue;
        }
        auto &request = requests[item.textureId];
        request.seen = clock;
        if (!request.future.valid()) {
          request.future = reader->Start(item, textureDirectory_, level_);
          if (!game) {
            plan.ready = false;
            continue;
          }
        }
        if (request.Ready()) {
          const auto &result = request.future.get();
          plan.resolved.insert(item.textureId);
          if (!result.bytes.empty()) {
            item = result.item;
            item.pixels = plan.mipStorage.emplace_back(result.bytes);
            packed = true;
          }
        } else if (!game) {
          plan.ready = false;
          continue;
        }
      }
      const bool half = !packed && level_ && item.width >= 4 && item.height >= 4 &&
                        item.width <= 4096 && item.height <= 4096 && !(item.width % 2) &&
                        !(item.height % 2) && item.rowPitch == item.width * 4 &&
                        item.pixels.size() == std::size_t(item.rowPitch) * item.height;
      const bool quarter = half && level_ == 2 && item.width >= 8 && item.height >= 8 &&
                           item.width % 4 == 0 && item.height % 4 == 0;
      const auto bytes = existing != resident.end() ? existing->second.bytes
                                                    : item.pixels.size() / (quarter ? 16
                                                                            : half  ? 4
                                                                                    : 1);
      // A missing compressed companion can fall back to a smaller generated mip.
      if (existing == resident.end() && bytes > uploadLimit)
        throw std::runtime_error("Atlas exceeds streaming upload limit");
      required += bytes;
      if (required > cacheLimit)
        throw std::runtime_error("Visible Atlases exceed streaming cache or packet capacity");
      if (existing != resident.end()) {
        auto &entry = existing->second;
        entry.hits = clock - entry.lastUse > 30 ? 0 : (std::min)(entry.hits + 1, 3U);
        entry.lastUse = clock;
        continue;
      }
      if (bytes > uploadLimit - plan.bytes) {
        if (packed)
          plan.mipStorage.pop_back();
        plan.ready = false;
        continue;
      }
      if (half) {
        std::vector<std::byte> intermediate;
        if (quarter)
          Half(item, intermediate);
        Half(item, plan.mipStorage.emplace_back());
      }
      plan.bytes += bytes;
      plan.uploads.push_back(item);
    }
    // The surface can only release resources between frames. Never exceed the cap even
    // transiently by admitting replacements before the old generations have drained.
    if (level_)
      cacheLimit = (std::max)(required, cacheLimit >> level_);
    if (used + plan.bytes > cacheLimit || resident.size() + plan.uploads.size() > 256) {
      std::vector<Candidate> cold;
      for (const auto &[id, entry] : resident)
        if (!pinned.contains(id))
          cold.push_back(Priority(id, entry));
      std::sort(cold.begin(), cold.end());
      auto projected = used + plan.bytes;
      for (const auto &candidate : cold) {
        const auto id = std::get<2>(candidate);
        plan.evict.push_back(id);
        projected -= resident.at(id).bytes;
        if (plan.evict.size() == 8 ||
            (projected <= cacheLimit &&
             resident.size() + plan.uploads.size() - plan.evict.size() <= 256))
          break;
      }
      plan.uploads.clear();
      plan.bytes = 0;
      plan.ready = false;
    }
    return plan;
  }
  // A refused draw can have installed any prefix of the immutable uploads.
  // End the image and retire those IDs before reusing them at a different size.
  template <class Surface>
  Nexora::Presentation::SurfaceStatus
  Restart(Surface &surface, Plan &plan, std::span<const Upload> visible, std::uint64_t uploadLimit,
          std::uint64_t cacheLimit, std::uint64_t &evictions, unsigned level = 1) {
    using Nexora::Presentation::SurfaceStatus;
    std::set<std::uint64_t> pinned;
    level = std::clamp(level, 1U, 2U);
    if (level == level_)
      for (const auto &item : visible)
        pinned.insert(item.textureId);
    std::vector<std::uint64_t> ids;
    for (const auto &[id, entry] : resident)
      if (!pinned.contains(id))
        ids.push_back(id);
    const auto known = ids.size();
    // Prepare only schedules unique, nonresident IDs.
    for (const auto &item : plan.uploads)
      ids.push_back(item.textureId);
    for (auto id : unconfirmed)
      if (std::find(ids.begin(), ids.end(), id) == ids.end())
        ids.push_back(id);
    const auto status = surface.RestartBudgetFrame(ids);
    if (status != SurfaceStatus::Ready) {
      if (status == SurfaceStatus::BudgetExceeded || status == SurfaceStatus::OutOfDate ||
          status == SurfaceStatus::Occluded || status == SurfaceStatus::ZeroExtent) {
        // Retirement may have succeeded before reacquisition failed. Reconcile between frames.
        Forget(ids);
        unconfirmed.insert(ids.begin(), ids.end());
      }
      return status;
    }
    Forget(ids);
    evictions += known;
    level_ = level;
    plan = Prepare(visible, uploadLimit, cacheLimit);
    return SurfaceStatus::Ready;
  }
  void Recorded(const Plan &plan) {
    for (const auto &item : plan.uploads) {
      unconfirmed.erase(item.textureId);
      if (plan.resolved.contains(item.textureId))
        requests.erase(item.textureId);
      if (resident.emplace(item.textureId, Entry{item.pixels.size(), clock}).second)
        used += item.pixels.size();
    }
  }
};
} // namespace nexora::player
