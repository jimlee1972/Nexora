#include "EntityViewTestData.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <string_view>
#if defined(_WIN32)
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif
namespace {
long allocation_failure_after = -1;
}
// Test-only, caller-thread allocation failure injection. The stream fixtures create no workers.
#if defined(__GNUC__)
__attribute__((visibility("default")))
#endif
void *
operator new(std::size_t size) {
  if (allocation_failure_after == 0) {
    allocation_failure_after = -1;
    throw std::bad_alloc();
  }
  if (allocation_failure_after > 0)
    --allocation_failure_after;
  if (auto *p = std::malloc(size ? size : 1))
    return p;
  throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
using namespace entity_view_test;
namespace {
EntityViewFrame Tiny(std::uint64_t epoch = 9, std::uint64_t id = 11) {
  return {epoch,
          id,
          {{{7, 2},
            {{1, WireType::Bytes, {std::byte{'b'}}}},
            {{999, WireType::Bytes, {std::byte{0}, std::byte{255}}}}},
           {{1, 3}, {{1, WireType::Bytes, {std::byte{'a'}}}}, {}}}};
}
void Model() {
  auto input = Tiny();
  const auto wire = EncodeEntityViewFrame(Schema(), input);
  Require(!wire.empty(), "actual canonical complete view encoder");
  EntityViewFrame decoded;
  Require(DecodeEntityViewFrame(Schema(), wire, decoded) == EntityViewError::None &&
              decoded.entities[0].entity == NetworkEntityID{1, 3} &&
              decoded.entities[1].entity == NetworkEntityID{7, 2},
          "canonical entity ordering and owning decode");
  Require(EncodeEntityViewFrame(Schema(), decoded) == wire, "exact canonical whole frame bytes");
  input.entities.clear();
  Require(decoded.entities[0].fields[0].payload == std::vector<std::byte>{std::byte{'a'}},
          "input mutation cannot change decoded fields");
  EntityViewReceiver receiver(Schema(), 9);
  auto change = receiver.Apply(wire);
  Require(change.error == EntityViewError::None &&
              change.spawned == std::vector<NetworkEntityID>{{1, 3}, {7, 2}} &&
              receiver.Current() == decoded && receiver.HistoryIndices() == 2,
          "atomic first publication and owning spawn results");
  auto next = decoded;
  next.id = 12;
  next.entities[0].fields[0].payload = {std::byte{'z'}};
  change = receiver.Apply(EncodeEntityViewFrame(Schema(), next));
  Require(change.error == EntityViewError::None &&
              change.updated == std::vector<NetworkEntityID>{{1, 3}} && change.spawned.empty() &&
              change.departed.empty(),
          "same live generation publishes actual field update only");
  const auto retained_change = change;
  next.id = 13;
  next.entities[0].entity.generation = 4;
  change = receiver.Apply(EncodeEntityViewFrame(Schema(), next));
  Require(change.departed == std::vector<NetworkEntityID>{{1, 3}} &&
              change.spawned == std::vector<NetworkEntityID>{{1, 4}} && change.updated.empty(),
          "generation replacement separates departure/spawn");
  next.id = 14;
  next.entities.clear();
  Require(receiver.Apply(EncodeEntityViewFrame(Schema(), next)).departed.size() == 2 &&
              receiver.HistoryIndices() == 2,
          "empty full view removes membership and retains generation high-water");
  auto stale = decoded;
  stale.id = 15;
  Require(receiver.Apply(EncodeEntityViewFrame(Schema(), stale)).error ==
                  EntityViewError::StaleEntity &&
              receiver.Current() == next,
          "lower seen generation refused after absence, frame ID not consumed");
  stale.entities[0].entity.generation = 4;
  change = receiver.Apply(EncodeEntityViewFrame(Schema(), stale));
  Require(change.error == EntityViewError::None && change.spawned.size() == 2,
          "same-generation interest re-entry allowed");
  Require(receiver.Apply(EncodeEntityViewFrame(Schema(), stale)).error ==
              EntityViewError::StaleFrame,
          "duplicate frame ignored without publication");
  stale.epoch = 10;
  stale.id = 1;
  Require(receiver.Apply(EncodeEntityViewFrame(Schema(), stale)).error ==
                  EntityViewError::EpochMismatch &&
              !receiver.ResetEpoch(9),
          "remote payload cannot silently choose new epoch");
  Require(receiver.ResetEpoch(10) && receiver.Current().id == 0 && receiver.HistoryIndices() == 0 &&
              receiver.Apply(EncodeEntityViewFrame(Schema(), stale)).error == EntityViewError::None,
          "explicit fresh epoch resets membership/history");
  Require(retained_change.updated == std::vector<NetworkEntityID>{{1, 3}},
          "owning old change lists outlive reset/publication");
  for (unsigned n = 0; n < 8; ++n) {
    EntityViewReceiver r(Schema(), 1);
    for (unsigned i = 0; i <= n; ++i)
      CheckView(r, {1, i + 1, ViewPayload(i, false)}, i, false, 1);
  }
  auto aliased = Tiny();
  aliased.entities[0].fields[0].payload = wire;
  const auto source = std::span<const std::byte>(aliased.entities[0].fields[0].payload);
  Require(DecodeEntityViewFrame(Schema(), source, aliased) == EntityViewError::None &&
              aliased == decoded,
          "decoder input may alias old output payload storage");
  std::cout << "NETWORK_ENTITY_VIEW_MODEL actual_codec=1 canonical=1 fields=1 foreign=1 copied=1 "
               "atomic=1 diffs=1 generation=1 reentry=1 highwater=1 stale=1 epoch=1 alias=1\n";
}
class BadProvider final : public IInterestProvider {
public:
  unsigned kind{};
  InterestQuery Query(ConnectionID, std::size_t cursor, std::size_t) const override {
    if (kind == 0)
      return {{}, cursor, false};
    if (kind == 1)
      return {{{999, 1}}, cursor + 1, true};
    if (kind == 2)
      return {{{1, 1}, {1, 1}}, cursor + 2, true};
    if (kind == 3)
      return {{{1, 2}}, cursor + 1, true};
    if (kind == 4)
      return {{}, std::numeric_limits<std::size_t>::max(), true};
    return {{}, cursor + 1, false};
  }
};
void AllocationRollback() {
  const auto initial = EncodeEntityViewFrame(Schema(), {1, 1, {Record({1, 1}, 20, 4)}});
  const auto update = EncodeEntityViewFrame(Schema(), {1, 2, {Record({2, 1}, 30, 5)}});
  bool done = false;
  std::size_t failures = 0;
  for (long point = 0; point < 256; ++point) {
    EntityViewReceiver receiver(Schema(), 1);
    Require(receiver.Apply(initial).error == EntityViewError::None, "allocation initial state");
    const auto before = receiver.Current();
    bool threw = false;
    allocation_failure_after = point;
    try {
      const auto result = receiver.Apply(update);
      if (result.error != EntityViewError::None) {
        allocation_failure_after = -1;
        Require(false, "valid allocation candidate");
      }
    } catch (const std::bad_alloc &) {
      threw = true;
    } catch (...) {
      allocation_failure_after = -1;
      throw;
    }
    allocation_failure_after = -1;
    if (!threw) {
      done = true;
      break;
    }
    ++failures;
    Require(receiver.Current() == before && receiver.HistoryIndices() == 1,
            "every failed decode/history/diff allocation preserves complete live receiver");
    Require(receiver.Apply(update).error == EntityViewError::None && receiver.Current().id == 2 &&
                receiver.HistoryIndices() == 2,
            "same receiver/input retries after allocation failure without consuming fences");
  }
  Require(done && failures >= 6, "actual decode/history/diff stages covered in both link modes");
}
void Limits() {
  auto frame = Tiny();
  auto wire = EncodeEntityViewFrame(Schema(), frame);
  EntityViewFrame out = frame;
  const auto sentinel = out;
  for (std::size_t n = 0; n < wire.size(); ++n)
    Require(DecodeEntityViewFrame(Schema(), std::span<const std::byte>(wire).first(n), out) !=
                    EntityViewError::None &&
                out == sentinel,
            "every truncation refuses without partial output");
  for (unsigned offset :
       {0U, 4U, 8U, 10U, 18U, 26U, 34U, 36U, 40U, 48U, 52U, 56U, 60U, 62U, 70U, 78U, 80U, 82U}) {
    auto bad = wire;
    bad[offset] ^= std::byte{128};
    // Epoch/frame identity bits can be valid new identities; inner frame binding must still reject
    // changed frame IDs.
    if (offset == 18)
      continue;
    Require(DecodeEntityViewFrame(Schema(), bad, out) != EntityViewError::None && out == sentinel,
            "strict headers/schema/body identity/count/type/length refusal");
  }
  auto bad = wire;
  bad.push_back(std::byte{});
  Require(DecodeEntityViewFrame(Schema(), bad, out) != EntityViewError::None,
          "trailing data refused");
  frame = {1, 1, {Record({1, 1}, 65449, 3)}};
  frame.entities[0].unknown_fields.clear();
  wire = EncodeEntityViewFrame(Schema(), frame);
  Require(wire.size() == 65536 &&
              DecodeEntityViewFrame(Schema(), wire, out) == EntityViewError::None,
          "exact64KiB complete view cap");
  frame.entities[0].fields[0].payload.push_back(std::byte{});
  Require(EncodeEntityViewFrame(Schema(), frame).empty(),
          "one byte beyond total view cap refused before copied encoding");
  frame = {1, 1, {}};
  for (unsigned i = 0; i < 64; ++i)
    frame.entities.push_back({{i, 1}, {{1, WireType::Bytes, {}}}, {}});
  Require(!EncodeEntityViewFrame(Schema(), frame).empty(), "exact64 live entities accepted");
  frame.entities.push_back({{64, 1}, {{1, WireType::Bytes, {}}}, {}});
  Require(EncodeEntityViewFrame(Schema(), frame).empty(), "65 entities cannot silently truncate");
  frame = Tiny();
  frame.entities[1].entity = {7, 3};
  Require(EncodeEntityViewFrame(Schema(), frame).empty(),
          "same active index with another generation refused");
  for (unsigned kind = 0; kind < 5; ++kind) {
    auto limits = EntityViewLimits{};
    if (kind == 0)
      limits.maximum_bytes = 39;
    if (kind == 1)
      limits.maximum_entities = 65;
    if (kind == 2)
      limits.maximum_fields = 257;
    if (kind == 3)
      limits.maximum_history_indices = 63;
    if (kind == 4)
      limits.maximum_history_indices = 4097;
    Require(EncodeEntityViewFrame(Schema(), Tiny(), limits).empty(), "strict bounded limits");
  }
  EntityViewLimits limited;
  limited.maximum_entities = 1;
  limited.maximum_history_indices = 1;
  EntityViewReceiver history(Schema(), 1, limited);
  auto one = EntityViewFrame{1, 1, {Record({1, 1}, 0, 0)}};
  Require(history.Apply(EncodeEntityViewFrame(Schema(), one, limited)).error ==
              EntityViewError::None,
          "exact history admission");
  one.id = 2;
  one.entities.clear();
  Require(history.Apply(EncodeEntityViewFrame(Schema(), one, limited)).error ==
              EntityViewError::None,
          "absence preserves full history");
  one.id = 3;
  one.entities = {Record({2, 1}, 0, 0)};
  Require(history.Apply(EncodeEntityViewFrame(Schema(), one, limited)).error ==
                  EntityViewError::Capacity &&
              history.Current().id == 2,
          "history pressure refuses rather than forgetting old generations");
  Require(history.ResetEpoch(2), "history explicit fresh epoch");
  one.epoch = 2;
  Require(history.Apply(EncodeEntityViewFrame(Schema(), one, limited)).error ==
              EntityViewError::None,
          "new epoch recovers exhausted history");
  auto world = std::vector<EntityViewRecord>{Record({1, 1}, 0, 0)};
  const auto saved = out;
  for (unsigned kind = 0; kind < 6; ++kind) {
    BadProvider provider;
    provider.kind = kind;
    Require(BuildEntityViewFrame(Schema(), 1, 1, world, provider, 1, out) ==
                    EntityViewError::InvalidInterest &&
                out == saved,
            "unknown/duplicate/stale/nonprogress/overflow/endless provider refuses atomically");
  }
  auto empty = CreateInterestSnapshot({}, {});
  Require(empty &&
              BuildEntityViewFrame(Schema(), 1, 1, world, *empty, 1, out) ==
                  EntityViewError::None &&
              out.entities.empty(),
          "unknown viewer yields empty complete view, no world fallback");
  auto malformed = EncodeEntityViewFrame(Schema(), Tiny());
  malformed.back() = std::byte{0};
  malformed[0] = std::byte{};
  bool allocated = false;
  const auto preflight_schema = Schema();
  allocation_failure_after = 0;
  try {
    const auto result = DecodeEntityViewFrame(preflight_schema, malformed, out);
    allocation_failure_after = -1;
    Require(result != EntityViewError::None, "malformed preflight refuses");
  } catch (const std::bad_alloc &) {
    allocated = true;
  }
  allocation_failure_after = -1;
  Require(!allocated, "structural refusal allocates no payload state");
  AllocationRollback();
  EntityViewReceiver terminal(Schema(), std::numeric_limits<std::uint64_t>::max());
  auto last =
      Tiny(std::numeric_limits<std::uint64_t>::max(), std::numeric_limits<std::uint64_t>::max());
  Require(terminal.Apply(EncodeEntityViewFrame(Schema(), last)).error == EntityViewError::None &&
              !terminal.ResetEpoch(1) &&
              terminal.Apply(EncodeEntityViewFrame(Schema(), last)).error ==
                  EntityViewError::StaleFrame,
          "terminal epoch/frame accepted once without wrap");
  std::cout
      << "NETWORK_ENTITY_VIEW_LIMITS bytes64k=1 entities64=1 history=1 identities=1 malformed=1 "
         "schema=1 cursor=1 no_global=1 preflight=1 allocation_rollback=1 uint64_max=1\n";
}
void Emit(std::string_view mode) {
  auto frame = mode == "empty"     ? EntityViewFrame{1, 1, {}}
               : mode == "maximum" ? Tiny(std::numeric_limits<std::uint64_t>::max(),
                                          std::numeric_limits<std::uint64_t>::max())
                                   : Tiny();
  const auto wire = EncodeEntityViewFrame(Schema(), frame);
  std::cout.write(reinterpret_cast<const char *>(wire.data()),
                  static_cast<std::streamsize>(wire.size()));
}
void Decode() {
  std::vector<std::byte> bytes;
  char c{};
  while (bytes.size() <= 65536 && std::cin.get(c))
    bytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
  auto output = Tiny();
  const auto before = output;
  const auto error = DecodeEntityViewFrame(Schema(), bytes, output);
  if (error == EntityViewError::None)
    std::cout << "OK " << output.epoch << ' ' << output.id << ' ' << output.entities.size() << '\n';
  else {
    Require(output == before, "process refusal preserves owning prior view");
    std::cout << "REFUSED\n";
  }
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string_view mode = argc > 1 ? argv[1] : "model";
#if defined(_WIN32)
    if (mode == "--emit" || mode == "--decode") {
      // The subprocess protocol requires exact binary envelopes and LF replies.
      Require(_setmode(_fileno(stdin), _O_BINARY) != -1 &&
                  _setmode(_fileno(stdout), _O_BINARY) != -1,
              "binary entity view process standard streams");
    }
#endif
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--emit") {
      Require(argc == 3, "wire mode required");
      Emit(argv[2]);
    } else if (mode == "--decode")
      Decode();
    else
      Require(false, "unknown entity view mode");
    return 0;
  } catch (const std::exception &e) {
    allocation_failure_after = -1;
    std::cerr << e.what() << '\n';
    return 1;
  }
}
