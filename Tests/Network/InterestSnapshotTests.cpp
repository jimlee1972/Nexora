#include "MessageChannelTestData.h"
#include "Nexora/Network/InterestSnapshot.h"
#include <iostream>
#include <limits>
#include <string>
using namespace message_test;
namespace {
InterestViewer Viewer(ConnectionID connection, std::array<std::int64_t, 3> position,
                      std::uint64_t radius) {
  InterestViewer v;
  v.connection = connection;
  v.position = position;
  v.radius = radius;
  return v;
}
std::vector<NetworkEntityID> Scan(const IInterestProvider &p, ConnectionID connection,
                                  std::size_t budget) {
  std::vector<NetworkEntityID> result;
  std::size_t cursor = 0;
  for (unsigned attempt = 0; attempt < 4097; ++attempt) {
    auto q = p.Query(connection, cursor, budget);
    Require(q.next_cursor >= cursor && q.next_cursor - cursor <= std::min(budget, std::size_t{64}),
            "actual inspected-candidate cursor/work cap");
    result.insert(result.end(), q.entities.begin(), q.entities.end());
    if (q.complete)
      return result;
    Require(q.next_cursor > cursor, "nonterminal positive-budget scan progresses");
    cursor = q.next_cursor;
  }
  throw std::runtime_error("bounded scan deadline");
}
void Model() {
  std::vector<InterestEntity> entities{
      {{3, 1}, {1, 0, 0}, 9, 3, 1}, {{1, 1}, {6, 8, 0}, 2, 3, 0},   {{2, 1}, {100, 0, 0}, 2, 3, 0},
      {{4, 1}, {1, 0, 0}, 2, 4, 1}, {{5, 1}, {100, 0, 0}, 2, 3, 1}, {{6, 1}, {0, 0, 11}, 2, 3, 0},
      {{7, 1}, {0, 0, 0}, 2, 3, 2}};
  auto one = Viewer(1, {0, 0, 0}, 10);
  one.zone = 2;
  one.team = 3;
  one.limit_zone = one.limit_team = one.include_owned = true;
  one.subscriptions = {{2, 1}, {3, 1}, {4, 1}, {2, 1}, {99, 1}, {5, 2}};
  auto two = Viewer(2, {100, 0, 0}, 0);
  two.zone = 2;
  two.team = 3;
  two.limit_zone = two.limit_team = true;
  std::vector<InterestViewer> viewers{Viewer(3, {0, 0, 0}, 1), two, one};
  auto provider = CreateInterestSnapshot(entities, viewers);
  Require(bool(provider), "actual immutable interest factory");
  // Destroy/mutate every source, including nested subscription storage, before using the owner.
  entities.clear();
  for (auto &v : viewers) {
    v.position = {999, 999, 999};
    v.subscriptions.clear();
  }
  viewers.clear();
  const std::vector<NetworkEntityID> expected{{1, 1}, {2, 1}, {5, 1}, {7, 1}};
  for (auto budget : {1U, 2U, 64U, 100U})
    Require(Scan(*provider, 1, budget) == expected,
            "distance/subscription/ownership union within mandatory zone/team gates");
  Require(Scan(*provider, 2, 2) == std::vector<NetworkEntityID>{{2, 1}, {5, 1}},
          "independent zero-radius viewer at coincident far points");
  Require(Scan(*provider, 3, 2) == std::vector<NetworkEntityID>{{3, 1}, {4, 1}, {7, 1}},
          "optional gates disabled without global fallback");
  auto unknown = provider->Query(99, 0, 64);
  Require(unknown.complete && unknown.entities.empty(),
          "unknown connection is empty, never global");
  InterestManager manager;
  auto part = manager.Update(1, *provider, 1);
  Require(!part.complete && part.spawn.empty() && !manager.Contains(1, {1, 1}),
          "partial scan does not publish membership");
  auto peer = manager.Update(2, *provider, 64);
  Require(peer.complete && peer.spawn == std::vector<NetworkEntityID>{{2, 1}, {5, 1}},
          "interleaved viewer scans remain isolated");
  InterestChanges complete;
  for (unsigned n = 0; n < 6; ++n)
    complete = manager.Update(1, *provider, 1);
  Require(complete.complete && complete.spawn == expected && manager.Contains(1, {7, 1}) &&
              !manager.Contains(1, {3, 1}),
          "actual manager publishes full canonical scoped set atomically");
  std::cout
      << "NETWORK_INTEREST_SNAPSHOT_MODEL actual_provider=1 distance=1 closed=1 subscriptions=1 "
         "ownership=1 gates=1 canonical=1 copied=1 independent=1 atomic=1 no_global=1\n";
}
void Limits() {
  std::vector<InterestEntity> entities{{{1, 1}, {0, 0, 0}, 0, 0, 0}};
  std::vector<InterestViewer> viewers{Viewer(1, {0, 0, 0}, 0)};
  for (unsigned kind = 0; kind < 11; ++kind) {
    auto e = entities;
    auto v = viewers;
    if (kind == 0)
      e.resize(4097);
    if (kind == 1)
      v.resize(65);
    if (kind == 2)
      e[0].entity.generation = 0;
    if (kind == 3)
      e[0].entity.index = std::numeric_limits<std::uint32_t>::max();
    if (kind == 4)
      e.push_back({{1, 2}, {0, 0, 0}, 0, 0, 0});
    if (kind == 5)
      e[0].position[0] = 1000000001LL;
    if (kind == 6)
      v[0].position[1] = -1000000001LL;
    if (kind == 7)
      v[0].connection = 0;
    if (kind == 8)
      v.push_back(v[0]);
    if (kind == 9)
      v[0].radius = std::numeric_limits<std::uint64_t>::max();
    if (kind == 10)
      v[0].subscriptions.resize(65, {2, 1});
    Require(!CreateInterestSnapshot(e, v),
            "bounds/identity/coordinates/radius refuse before owner publication");
  }
  viewers[0].subscriptions = {{2, 0}};
  Require(!CreateInterestSnapshot(entities, viewers),
          "invalid subscription refuses even if absent from world");
  viewers[0].subscriptions.clear();
  entities.clear();
  viewers.clear();
  for (unsigned n = 0; n < 4096; ++n)
    entities.push_back({{n, 1}, {0, 0, 0}, 0, 0, 0});
  for (unsigned n = 1; n <= 64; ++n) {
    auto v = Viewer(n, {0, 0, 0}, 0);
    v.subscriptions.resize(64, {0, 1});
    viewers.push_back(v);
  }
  auto maximum = CreateInterestSnapshot(entities, viewers);
  Require(bool(maximum), "exact4096 entities64 viewers64 subscriptions accepted");
  const auto all = Scan(*maximum, 64, std::numeric_limits<std::size_t>::max());
  Require(all.size() == 4096 && all.front() == NetworkEntityID{0, 1} &&
              all.back() == NetworkEntityID{4095, 1},
          "4096 canonical results through actual capped64 scans without cursor overflow");
  auto q = maximum->Query(1, 2, 0);
  Require(q.entities.empty() && !q.complete && q.next_cursor == 2,
          "zero work cannot publish empty scan");
  q = maximum->Query(1, std::numeric_limits<std::size_t>::max(), 64);
  Require(q.entities.empty() && !q.complete &&
              q.next_cursor == std::numeric_limits<std::size_t>::max(),
          "invalid cursor never adds/overflows or completes");
  q = maximum->Query(1, 4096, 64);
  Require(q.entities.empty() && q.complete && q.next_cursor == 4096,
          "exact end cursor completes safely");
  entities = {{{1, 1}, {-1000000000LL, -1000000000LL, -1000000000LL}, 0, 0, 0},
              {{2, 1}, {1000000000LL, -1000000000LL, -1000000000LL}, 0, 0, 0},
              {{3, 1}, {1000000000LL, 1000000000LL, 1000000000LL}, 0, 0, 0}};
  viewers = {Viewer(1, {-1000000000LL, -1000000000LL, -1000000000LL}, 2000000000ULL)};
  auto extreme = CreateInterestSnapshot(entities, viewers);
  Require(bool(extreme) && Scan(*extreme, 1, 64) == std::vector<NetworkEntityID>{{1, 1}, {2, 1}},
          "extreme squared3-axis sum exceeds signed64 but fits unsigned64 without false inclusion");
  auto empty = CreateInterestSnapshot({}, viewers);
  Require(empty && Scan(*empty, 1, 64).empty(),
          "explicit empty world completes with no global membership");
  std::cout << "NETWORK_INTEREST_SNAPSHOT_LIMITS entities4096=1 viewers64=1 subscriptions64=1 "
               "work64=1 identities=1 coordinates=1 radius=1 zero_work=1 cursor_max=1 "
               "unsigned_distance=1 empty=1\n";
}
void Grid(std::size_t budget) {
  Require(budget > 0, "positive trace budget");
  std::vector<InterestEntity> entities;
  for (unsigned i = 0; i < 257; ++i)
    entities.push_back({{i, 1 + i % 3},
                        {std::int64_t(i * 37 % 301) - 150, std::int64_t(i * 19 % 201) - 100,
                         std::int64_t(i * 11 % 101) - 50},
                        i % 3,
                        i % 4,
                        1 + i % 5});
  entities.push_back({{300, 1}, {-1000000000LL, -1000000000LL, -1000000000LL}, 0, 0, 0});
  entities.push_back({{301, 1}, {1000000000LL, -1000000000LL, -1000000000LL}, 0, 0, 0});
  entities.push_back({{302, 1}, {1000000000LL, 1000000000LL, 1000000000LL}, 0, 0, 0});
  auto a = Viewer(1, {0, 0, 0}, 90);
  a.zone = 1;
  a.limit_zone = true;
  a.include_owned = true;
  a.subscriptions = {{2, 3}, {3, 1}, {40, 2}};
  auto b = Viewer(2, {15, -20, 10}, 80);
  b.team = 2;
  b.limit_team = true;
  b.subscriptions = {{2, 3}, {6, 1}, {7, 2}};
  auto c = Viewer(3, {-1000000000LL, -1000000000LL, -1000000000LL}, 2000000000ULL);
  auto provider = CreateInterestSnapshot(entities, std::array{a, b, c});
  Require(bool(provider), "actual independent process grid provider");
  std::cout << '{';
  for (unsigned connection = 1; connection <= 3; ++connection) {
    if (connection > 1)
      std::cout << ',';
    std::cout << '"' << connection << "\":[";
    std::size_t cursor = 0;
    bool first = true;
    while (true) {
      auto q = provider->Query(connection, cursor, budget);
      if (!first)
        std::cout << ',';
      first = false;
      std::cout << '[' << cursor << ',' << q.next_cursor << ',' << int(q.complete) << ",[";
      bool item = true;
      for (auto id : q.entities) {
        if (!item)
          std::cout << ',';
        item = false;
        std::cout << '[' << id.index << ',' << id.generation << ']';
      }
      std::cout << "]]";
      if (q.complete)
        break;
      Require(q.next_cursor > cursor, "trace progresses");
      cursor = q.next_cursor;
    }
    std::cout << ']';
  }
  std::cout << "}\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    const std::string mode = argc > 1 ? argv[1] : "model";
    if (mode == "model")
      Model();
    else if (mode == "limits")
      Limits();
    else if (mode == "--grid") {
      Require(argc == 3, "budget required");
      Grid(static_cast<std::size_t>(std::stoull(argv[2])));
    } else
      Require(false, "unknown interest mode");
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
