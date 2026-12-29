#pragma once
#include "Nexora/RHI/Device.h"
#include <algorithm>
#include <array>
#include <map>
#include <utility>

namespace nexora::rhi {
// One owner thread and one allocation-ID namespace per history. Compare full
// snapshots taken at equivalent frame boundaries, never filtered site lists.
class GpuMemoryHistory final {
public:
  struct Sample {
    std::uint64_t reserved{}, live{}, fragmented{}, added{}, released{}, suspect_sites{},
        suspect_bytes{}, retained_allocations{}, retained_bytes{};
  };
  using Site = std::pair<std::string, std::uint32_t>;
  struct Totals {
    std::uint64_t oldest{}, bytes{}, count{}, growth{}, retained_bytes{}, oldest_samples{};
    bool Suspect() const { return growth >= 3; }
  };

private:
  std::array<Sample, 60> samples_{};
  std::uint64_t count_{};
  std::map<Site, Totals> sites_;
  struct Lifetime {
    std::uint64_t bytes{}, samples{};
  };
  std::map<std::uint64_t, Lifetime> ids_;
  template <class Visit> void Capture(Sample sample, Visit visit) {
    decltype(sites_) sites;
    decltype(ids_) ids;
    visit([&](const auto &allocation) {
      auto [entry, added] = ids.emplace(allocation.id, Lifetime{allocation.bytes, 1});
      if (!added)
        return;
      auto &age = entry->second.samples;
      const auto previous = ids_.find(allocation.id);
      if (previous == ids_.end())
        sample.added += allocation.bytes;
      else
        age = previous->second.samples + 1;
      auto &site = sites[{allocation.source, allocation.line}];
      site.oldest_samples = (std::max)(site.oldest_samples, age);
      if (age >= 4) {
        ++sample.retained_allocations;
        sample.retained_bytes += allocation.bytes;
        site.retained_bytes += allocation.bytes;
      }
      if (!site.count || site.oldest > allocation.id)
        site.oldest = allocation.id;
      site.bytes += allocation.bytes;
      ++site.count;
    });
    for (const auto &[id, lifetime] : ids_)
      if (!ids.contains(id))
        sample.released += lifetime.bytes;
    for (auto &[key, site] : sites) {
      auto prev = sites_.find(key);
      if (prev == sites_.end())
        continue;
      const auto &before = prev->second;
      if (site.oldest == before.oldest && site.bytes > before.bytes && site.count > before.count)
        site.growth = before.growth + 1;
      if (site.Suspect()) {
        ++sample.suspect_sites;
        sample.suspect_bytes += site.bytes;
      }
    }
    ids_.swap(ids);
    sites_.swap(sites);
    samples_[count_++ % samples_.size()] = sample;
  }

public:
  void Record(const GpuMemoryProfile &profile) {
    Sample sample{};
    for (const auto &page : profile.pages) {
      sample.reserved += page.capacity;
      sample.live += page.capacity - page.free_bytes;
      sample.fragmented += page.free_bytes - page.largest_gap;
    }
    Capture(sample, [&](auto add) {
      for (const auto &page : profile.pages)
        for (const auto &item : page.allocations)
          if (!item.relocating)
            add(item);
    });
  }
  template <class Profile> void RecordSurface(const Profile &profile) {
    Sample sample{};
    sample.reserved = profile.usage.reservedBytes;
    sample.live = profile.usage.resourceBytes;
    Capture(sample, [&](auto add) {
      for (const auto &item : profile.outstanding)
        add(item);
    });
  }
  std::uint64_t Count() const { return count_; }
  Sample Recent(std::size_t age = 0) const {
    if (age >= count_ || age >= samples_.size())
      return {};
    return samples_[(count_ - 1 - age) % samples_.size()];
  }
  const auto &Sites() const { return sites_; }
};
} // namespace nexora::rhi
