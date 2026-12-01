#include "GameBuildConsoleIngress.h"
#include "ScriptBuildConsoleIngress.h"
#include <iostream>
#include <stdexcept>

namespace {
using namespace nexora;
using editor::GameBuildDiagnostic;
using editor::GameBuildDiagnosticSeverity;
using editor::GameBuildProgress;
using editor::preview::GameBuildConsoleIngress;
using Context = GameBuildConsoleIngress::Context;
constexpr Context scope{3, 8};
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
GameBuildDiagnostic Diagnostic(std::string message = "broken",
                               std::string file = "Scripts/game.zig") {
  return {GameBuildDiagnosticSeverity::Error, std::move(file), std::move(message), 1, 20};
}
void ProducerAndFinalSnapshot() {
  runtime::RuntimeConsole console{32};
  GameBuildConsoleIngress ingress{console};
  auto progress = editor::ObserveGameBuildProgress(
      editor::GameBuildStage::CompileAndTest,
      "Scripts/game.zig:1:20: error: expected expression\n"
      "include.h:3:4: warning: deprecated\ninclude.h:5:6: note: declared here\n");
  const auto input = progress.diagnostics;
  Require(ingress.Poll(progress, scope, scope), "actual structured producer rejected");
  auto rows = console.Snapshot();
  Require(rows.size() == 3 && rows[0].category == "GameBuildDiagnostic" &&
              rows[0].severity == runtime::RuntimeLogSeverity::Error &&
              rows[0].source == "GameBuild project=3 operation=8 | Scripts/game.zig:1:20" &&
              rows[0].timestamp_nanoseconds && rows[0].message == "expected expression" &&
              rows[1].severity == runtime::RuntimeLogSeverity::Warning &&
              rows[2].severity == runtime::RuntimeLogSeverity::Info &&
              progress.diagnostics == input,
          "standalone producer severity/location/scope or ownership changed");
  progress.stage = editor::GameBuildStage::Failed;
  progress.output = "independent final output";
  Require(ingress.Poll(progress, scope, scope) && console.Snapshot().size() == 3,
          "retained terminal progress repeated already observed diagnostics");
  const Context next{3, 9};
  Require(ingress.Poll(progress, next, next) && console.Snapshot().size() == 6,
          "terminal-only completion lost its diagnostics or a new operation reused old identities");
  progress.diagnostics[0].message = "producer storage changed";
  Require(rows[0].message == "expected expression" &&
              console.Snapshot()[0].message == rows[0].message,
          "Console retained a producer borrow");
}
void ScopeAndRollingHistory() {
  runtime::RuntimeConsole console{256};
  GameBuildConsoleIngress ingress{console};
  GameBuildProgress progress;
  progress.diagnostics = {Diagnostic()};
  Require(ingress.Poll(progress, scope, scope), "initial operation rejected");
  Require(ingress.Poll(progress, scope, {3, 9}) && ingress.Poll(progress, scope, {4, 8}) &&
              ingress.Poll(progress, {}, {}) && ingress.Poll(progress, {3, 0}, {3, 0}) &&
              console.Snapshot().size() == 1,
          "foreign/detached/zero operation reached Console");
  Require(!ingress.Poll(progress, {3, 7}, {3, 7}) && console.Snapshot().size() == 1 &&
              ingress.Poll(progress, scope, scope) && console.Snapshot().size() == 1,
          "regressed operation changed history");
  const Context project{4, 1};
  Require(ingress.Poll(progress, project, project) && console.Snapshot().size() == 2 &&
              console.Snapshot().back().source.starts_with("GameBuild project=4 operation=1"),
          "new project did not reset operation identities");
  progress.diagnostics.clear();
  for (int i = 0; i < 32; ++i)
    progress.diagnostics.push_back(Diagnostic("row " + std::to_string(i)));
  Require(ingress.Poll(progress, project, project) && ingress.RememberedDiagnostics() == 32,
          "full snapshot exceeded retained bound");
  progress.diagnostics.pop_back();
  progress.diagnostics.insert(progress.diagnostics.begin(), Diagnostic("new first"));
  const auto count = console.Snapshot().size();
  Require(ingress.Poll(progress, project, project) && console.Snapshot().size() == count + 1 &&
              ingress.Poll(progress, project, project) && console.Snapshot().size() == count + 1 &&
              ingress.RememberedDiagnostics() == 32,
          "rolling/reordered snapshot replayed retained rows");
  progress.diagnostics = {Diagnostic("only current")};
  Require(ingress.Poll(progress, project, project) && ingress.RememberedDiagnostics() == 1,
          "history grew with all build output instead of the current bounded snapshot");
}
void BoundsAndLoss() {
  runtime::RuntimeConsole console{64};
  GameBuildConsoleIngress ingress{console};
  GameBuildProgress progress;
  const std::string prefix = "GameBuild project=3 operation=8 | ";
  progress.diagnostics = {
      Diagnostic(std::string(1024, 'm'),
                 std::string(runtime::RuntimeConsole::kMaxSourceBytes - prefix.size() - 5, 'p'))};
  Require(ingress.Poll(progress, scope, scope) && console.Snapshot()[0].source.size() == 1024 &&
              console.Snapshot()[0].message.size() == 1024,
          "inclusive labeled source/message bounds rejected");
  progress.diagnostics[0].file += 'p';
  progress.diagnostics_truncated = true;
  progress.output_truncated = true;
  Require(ingress.Poll(progress, scope, scope) && console.DroppedCount() == 1 &&
              ingress.SuppressedDiagnostics() == 1 && console.Snapshot().size() == 2 &&
              console.Snapshot().back().category == "GameBuildStatus" &&
              console.Snapshot().back().message.find("suppressed 1 diagnostic records") !=
                  std::string::npos &&
              console.Snapshot().back().message.find("record count unknown") != std::string::npos &&
              console.Snapshot().back().message.find("byte count unknown") != std::string::npos &&
              ingress.Poll(progress, scope, scope) && console.Snapshot().size() == 2 &&
              console.DroppedCount() == 1,
          "known suppression/unknown truncation used false units or replayed feedback");
  const auto valid = progress;
  for (int kind = 0; kind < 5; ++kind) {
    auto invalid = valid;
    if (kind == 0)
      invalid.diagnostics[0].message += 'x';
    if (kind == 1)
      invalid.diagnostics[0].message = std::string("bad\0text", 8);
    if (kind == 2)
      invalid.diagnostics[0].file = std::string(1, static_cast<char>(0xff));
    if (kind == 3)
      invalid.diagnostics.resize(33, Diagnostic());
    if (kind == 4)
      invalid.stage = static_cast<editor::GameBuildStage>(255);
    Require(!ingress.Poll(invalid, {3, 9}, {3, 9}) && ingress.RememberedDiagnostics() == 1 &&
                console.DroppedCount() == 1,
            "malformed snapshot changed accepted scope/history or loss units");
  }
  Require(ingress.Poll(valid, scope, scope) && console.Snapshot().size() == 2,
          "malformed next operation reset the previous accepted scope");
  runtime::RuntimeConsole disabled{0};
  GameBuildConsoleIngress rejected{disabled};
  progress = {};
  progress.diagnostics = {Diagnostic()};
  Require(rejected.Poll(progress, scope, scope) && rejected.ForwardedRecords() == 0 &&
              disabled.DroppedCount() == 1 && rejected.Poll(progress, scope, scope) &&
              disabled.DroppedCount() == 1,
          "Console rejection retried the same standalone identity");
}
void DistinctProducerScopes() {
  runtime::RuntimeConsole console{16};
  GameBuildConsoleIngress game{console};
  editor::preview::ScriptBuildConsoleIngress script{console};
  GameBuildProgress progress;
  progress.diagnostics = {Diagnostic("unlocated", "")};
  Require(game.Poll(progress, scope, scope) && script.Poll(progress, {3, 8, 2}, {3, 8, 2}),
          "independent producers rejected");
  const auto rows = console.Snapshot();
  Require(rows.size() == 2 && rows[0].source == "GameBuild project=3 operation=8" &&
              rows[0].category == "GameBuildDiagnostic" &&
              rows[1].source == "ScriptBuild project=3 play=8 source=2" &&
              rows[1].category == "ScriptDiagnostic",
          "shared projection confused standalone operation with Play/source provenance");
}
} // namespace
int main() {
  try {
    ProducerAndFinalSnapshot();
    ScopeAndRollingHistory();
    BoundsAndLoss();
    DistinctProducerScopes();
    std::cout << "Standalone scoped diagnostics, final snapshots and independent Play projection "
                 "verified\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
