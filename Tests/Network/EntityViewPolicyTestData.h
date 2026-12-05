#pragma once
#include "EntityViewStreamTestData.h"
#include "Nexora/Network/EntityViewPolicy.h"
namespace entity_policy_test {
using namespace entity_stream_test;
using PolicyError = EntityViewPolicyError;
inline ReplicationSchema PolicySchema() {
  return {0x31504645,
          1,
          {{1, WireType::Bytes, FieldCompatibility::Required, {}, "public"},
           {2, WireType::Bytes, FieldCompatibility::Optional, {}, "owner"},
           {3, WireType::Bytes, FieldCompatibility::Optional, {}, "initial"},
           {4, WireType::Bytes, FieldCompatibility::Optional, {}, "owner_initial"}}};
}
inline auto Rules() {
  return std::array{EntityViewFieldPolicy{1, false, false}, EntityViewFieldPolicy{2, true, false},
                    EntityViewFieldPolicy{3, false, true}, EntityViewFieldPolicy{4, true, true}};
}
inline ConnectionID Viewer(bool source_server) { return source_server ? 7 : 8; }
inline EntityViewFrame PolicySource(unsigned index, bool server, unsigned epoch = 1) {
  auto view = ViewState(index, server, epoch);
  const auto seed = (server ? 17U : 71U) + (epoch == 2 ? 100U : 0U);
  for (auto &record : view.entities) {
    record.unknown_fields.clear();
    record.fields.push_back(
        {2, WireType::Bytes, Pattern(2, seed + (record.entity.index == 1 ? 0 : index))});
    record.fields.push_back({3, WireType::Bytes, Pattern(2, seed + index + 10)});
    record.fields.push_back({4, WireType::Bytes, Pattern(4, seed + index + 20)});
  }
  return view;
}
inline std::vector<EntityViewOwnership> Owners(const EntityViewFrame &view, unsigned index) {
  std::vector<EntityViewOwnership> owners;
  for (const auto &record : view.entities)
    owners.push_back(
        {record.entity, record.entity.index == 1 ? (view.epoch == 1 && index == 8 ? 8U : 7U) : 8U});
  std::ranges::reverse(owners);
  return owners;
}
inline const SnapshotField *Field(const EntityViewRecord &record, std::uint16_t id) {
  const auto at = std::find_if(record.fields.begin(), record.fields.end(),
                               [&](const auto &f) { return f.id == id; });
  return at == record.fields.end() ? nullptr : &*at;
}
// Independent reference sequence: actual native host ACK gates select these prior snapshots.
inline EntityViewFrame PolicyExpected(unsigned index, bool server, unsigned epoch = 1) {
  const std::array<int, 12> bases{-1, 0, 0, 1, 3, 4, 5, 6, 7, 8, 9, 9};
  const int base = epoch == 1 ? bases[index] : (index ? 0 : -1);
  const auto prior =
      base < 0 ? EntityViewFrame{} : PolicyExpected(static_cast<unsigned>(base), server, epoch);
  const auto prior_owners =
      base < 0 ? std::vector<EntityViewOwnership>{} : Owners(prior, static_cast<unsigned>(base));
  auto view = PolicySource(index, server, epoch);
  const auto owners = Owners(view, index);
  const auto viewer = Viewer(server);
  for (auto &record : view.entities) {
    const auto owner = std::find_if(owners.begin(), owners.end(),
                                    [&](const auto &o) { return o.entity == record.entity; });
    const auto old = std::find_if(prior.entities.begin(), prior.entities.end(),
                                  [&](const auto &r) { return r.entity == record.entity; });
    const auto old_owner = std::find_if(prior_owners.begin(), prior_owners.end(),
                                        [&](const auto &o) { return o.entity == record.entity; });
    std::vector<SnapshotField> filtered;
    for (const auto &field : record.fields) {
      const bool private_field = field.id == 2 || field.id == 4;
      if (private_field && owner->owner != viewer)
        continue;
      const bool freeze =
          (field.id == 3 || field.id == 4) && old != prior.entities.end() &&
          (!private_field || (old_owner != prior_owners.end() && old_owner->owner == viewer));
      const auto *value = freeze ? Field(*old, field.id) : &field;
      if (value)
        filtered.push_back(*value);
    }
    record.fields = std::move(filtered);
  }
  return view;
}
inline EntityViewFrame SmallSource(unsigned index) {
  EntityViewFrame view{1, index + 1, {}};
  if (index != 4) {
    EntityViewRecord record{{7, 1}, {}, {}};
    for (std::uint16_t field = 1; field <= 4; ++field)
      record.fields.push_back(
          {field, WireType::Bytes, {static_cast<std::byte>(index * 10 + field)}});
    view.entities.push_back(std::move(record));
  }
  return view;
}
inline std::vector<EntityViewOwnership> SmallOwners(const EntityViewFrame &view,
                                                    ConnectionID owner) {
  std::vector<EntityViewOwnership> owners;
  for (const auto &record : view.entities)
    owners.push_back({record.entity, owner});
  return owners;
}
} // namespace entity_policy_test
