#include "BuildConsoleIngress.h"
#include "GameRunConsoleIngress.h"
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace nexora;
using editor::BuildProcessPhase;
using editor::BuildProcessSnapshot;
using editor::preview::GameRunConsoleIngress;
using Context = GameRunConsoleIngress::Context;
constexpr Context scope{3, 7, 1};
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
BuildProcessSnapshot Snapshot(std::string output = "first") {
  BuildProcessSnapshot value;
  value.scope = scope.scope;
  value.operation = scope.operation;
  value.phase = BuildProcessPhase::Running;
  value.output = std::move(output);
  return value;
}
void RawBytesAndIdentity() {
  runtime::RuntimeConsole console{32};
  GameRunConsoleIngress ingress{console};
  auto sample = Snapshot(std::string("A\0", 2) + "\xff\x1b\n\\\"");
  Require(ingress.Poll(sample, scope, {}) && ingress.Poll(sample, scope, {4, 7, 1}) &&
              ingress.Poll(sample, {3, 8, 1}, {3, 8, 1}) && console.Snapshot().empty(),
          "detached, foreign project or mismatched actual process reached Console");
  Require(ingress.Poll(sample, scope, scope), "actual raw-byte shape rejected");
  const auto rows = console.Snapshot();
  Require(rows.size() == 1 && rows[0].category == "GameRunOutput" &&
              rows[0].source == "GameRun project=3 scope=7 operation=1" &&
              rows[0].message == "A\\x00\\xff\\x1b\\x0a\\x5c\\x22" &&
              rows[0].severity == runtime::RuntimeLogSeverity::Info &&
              rows[0].timestamp_nanoseconds && ingress.ConsumedRawBytes() == 7,
          "arbitrary bytes, owning provenance or receipt time changed");
  Require(ingress.Poll(sample, scope, scope) && console.Snapshot().size() == 1,
          "repeated snapshot replayed output");
  sample.output += "ta";
  Require(ingress.Poll(sample, scope, scope) && console.Snapshot().back().message == "ta",
          "first cumulative tail lost");
  sample.output += "il";
  sample.phase = BuildProcessPhase::Exited;
  sample.message = std::string("unused\0metadata", 15);
  Require(ingress.Drain(sample, scope, scope) && console.Snapshot().back().message == "il" &&
              ingress.ConsumedRawBytes() == 11 && rows[0].message.starts_with("A\\x00"),
          "terminal split tail or ignored metadata leaked or lost ownership");
  editor::preview::BuildConsoleIngress build{console};
  Require(build.Poll(sample, 7) && console.Snapshot().back().category == "BuildOutput" &&
              console.Snapshot().back().source == "BuildProcess scope=7 operation=1",
          "published Run provenance changed old Build producer labels");
}
void LossAndValidation() {
  runtime::RuntimeConsole console{64};
  GameRunConsoleIngress ingress{console};
  auto sample = Snapshot("seen");
  Require(ingress.Poll(sample, scope, scope), "initial bytes rejected");
  sample.output = "tail";
  sample.dropped_output_bytes = 9;
  Require(ingress.Poll(sample, scope, scope) && ingress.MissingRawBytes() == 5 &&
              ingress.ConsumedRawBytes() == 8 && console.DroppedCount() == 0 &&
              console.Snapshot()[1].category == "GameRunStatus" &&
              console.Snapshot()[1].severity == runtime::RuntimeLogSeverity::Warning &&
              console.Snapshot()[1].message.find("5 raw bytes") != std::string::npos,
          "upstream byte loss confused with Console record drops");
  const auto count = console.Snapshot().size();
  const auto valid = sample;
  sample.dropped_output_bytes = 8;
  sample.output = "longer tail";
  Require(!ingress.Poll(sample, scope, scope) && console.Snapshot().size() == count,
          "regressed drop cursor with a growing total mutated history");
  for (int kind = 0; kind < 3; ++kind) {
    auto invalid = valid;
    invalid.scope = 8;
    invalid.operation = 2;
    if (kind == 0)
      invalid.output.assign(editor::BuildProcess::kMaximumOutputBytes + 1, 'x');
    if (kind == 1)
      invalid.dropped_output_bytes = std::numeric_limits<std::uint64_t>::max();
    if (kind == 2)
      invalid.phase = static_cast<BuildProcessPhase>(255);
    Require(!ingress.Poll(invalid, {3, 8, 2}, {3, 8, 2}) && console.Snapshot().size() == count &&
                ingress.MissingRawBytes() == 5,
            "unsafe next operation changed accepted history or loss units");
  }
  Require(ingress.Poll(valid, scope, scope) && console.Snapshot().size() == count,
          "malformed new operation reset old accepted cursor");
  sample = valid;
  sample.phase = BuildProcessPhase::Stale;
  Require(ingress.Drain(sample, scope, scope) && console.Snapshot().size() == count,
          "stale final output reached Console");
  runtime::RuntimeConsole disabled{0};
  GameRunConsoleIngress rejected{disabled};
  sample = Snapshot("discard once");
  Require(rejected.Drain(sample, scope, scope) && rejected.ForwardedRecords() == 0 &&
              rejected.ConsumedRawBytes() == 12 && disabled.DroppedCount() == 1 &&
              rejected.Poll(sample, scope, scope) && disabled.DroppedCount() == 1,
          "Console rejection replayed a consumed chunk or became raw-byte loss");
}
void BudgetAndReplacement() {
  runtime::RuntimeConsole console{128};
  GameRunConsoleIngress ingress{console};
  auto sample = Snapshot(std::string(editor::BuildProcess::kMaximumOutputBytes, '\0'));
  Require(ingress.Poll(sample, scope, scope) &&
              ingress.ConsumedRawBytes() == GameRunConsoleIngress::kMaximumRawPerPoll &&
              console.Snapshot().size() == 4 &&
              console.Snapshot().back().message.size() == runtime::RuntimeConsole::kMaxMessageBytes,
          "per-poll work or escaped record bound changed");
  auto older = sample;
  older.output.resize(64 * 1024);
  Require(!ingress.Poll(older, scope, scope) && console.Snapshot().size() == 4 &&
              ingress.ConsumedRawBytes() == GameRunConsoleIngress::kMaximumRawPerPoll,
          "regressed observed total above a partially drained cursor was accepted");
  sample.phase = BuildProcessPhase::Cancelled;
  Require(ingress.Drain(sample, scope, scope) &&
              ingress.ConsumedRawBytes() == editor::BuildProcess::kMaximumOutputBytes &&
              console.Snapshot().size() == 64 && ingress.Poll(sample, scope, scope) &&
              console.Snapshot().size() == 64,
          "bounded retained terminal tail lost or duplicated bytes");
  const Context next{3, 8, 2};
  sample = Snapshot("new run");
  sample.scope = next.scope;
  sample.operation = next.operation;
  Require(ingress.Drain(sample, next, next) && console.Snapshot().back().message == "new run" &&
              console.Snapshot().back().source == "GameRun project=3 scope=8 operation=2",
          "actual next run did not reset its raw cursor");
  const auto count = console.Snapshot().size();
  sample.scope = scope.scope;
  sample.operation = scope.operation;
  Require(!ingress.Poll(sample, scope, scope) && console.Snapshot().size() == count,
          "regressed run/operation replayed old output");
  const Context other{4, 1, 1};
  sample.scope = sample.operation = 1;
  Require(ingress.Poll(sample, other, other) &&
              console.Snapshot().back().source == "GameRun project=4 scope=1 operation=1",
          "new project scope inherited another project's cursor");
}
} // namespace
int main() {
  try {
    RawBytesAndIdentity();
    LossAndValidation();
    BudgetAndReplacement();
    std::cout << "Published Game Run provenance, raw-byte budgets/loss and final drains verified\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
