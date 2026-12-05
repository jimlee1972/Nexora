#include "Nexora/AudioPlayback/Preparation.h"
#include <algorithm>
#include <array>
#include <stdexcept>
#include <thread>
#include <vector>
namespace nexora::runtime::audio {
namespace {
bool Terminal(core::JobStatus status) noexcept {
  return status != core::JobStatus::Queued && status != core::JobStatus::Running;
}
void Increment(std::uint64_t &value) noexcept {
  if (value != UINT64_MAX)
    ++value;
}
} // namespace
struct DspPreparationQueue::Implementation final {
  struct Ticket final {
    std::uint32_t rate{};
    DspGraphLimits limits;
    std::vector<DspGraphNode> nodes;
    std::vector<DspGraphEdge> edges;
    std::unique_ptr<DspGraph> result;
    bool worker{};
  };
  struct Work final {
    std::uint64_t id{};
    std::size_t copied{}, prepared{};
    std::shared_ptr<Ticket> ticket;
    core::CancellationSource cancellation;
    core::JobHandle job;
    DspPreparationStatus disposition{DspPreparationStatus::Pending};
  };
  core::JobSystem &jobs;
  const DspPreparationConfig config;
  const std::thread::id thread{std::this_thread::get_id()};
  std::vector<Work> work;
  std::array<DspPreparationResult, History> history{};
  std::size_t history_at{};
  std::uint64_t next{1}, latest{};
  DspPreparationStats stats;
  Implementation(core::JobSystem &pool, DspPreparationConfig options)
      : jobs(pool), config(options) {
    if (jobs.IsWorkerThread() || !config.maximum_pending ||
        config.maximum_pending > MaximumPending || !config.maximum_copied_bytes ||
        config.maximum_copied_bytes > MaximumCopiedBytes || !config.maximum_prepared_bytes ||
        config.maximum_prepared_bytes > MaximumPreparedBytes)
      throw std::invalid_argument("invalid DSP preparation bounds/owner");
    work.reserve(config.maximum_pending);
  }
  ~Implementation() {
    for (auto &w : work)
      w.cancellation.Cancel();
  }
  bool Owner() const noexcept {
    return thread == std::this_thread::get_id() && !jobs.IsWorkerThread();
  }
  auto Find(std::uint64_t id) { return std::ranges::find(work, id, &Work::id); }
  DspPreparationResult State(const Work &w) const {
    const auto status = w.job.Status(); // Core mutex publishes worker result writes.
    const bool terminal = Terminal(status);
    if (w.disposition != DspPreparationStatus::Pending)
      return {w.disposition, w.id, terminal && w.ticket->worker};
    if (!terminal)
      return {DspPreparationStatus::Pending, w.id, false};
    if (status == core::JobStatus::Completed && w.ticket->result)
      return {DspPreparationStatus::Ready, w.id, w.ticket->worker};
    return {status == core::JobStatus::Cancelled ? DspPreparationStatus::Cancelled
                                                 : DspPreparationStatus::Failed,
            w.id, w.ticket->worker};
  }
  void Remember(DspPreparationResult result) noexcept {
    history[history_at] = result;
    history_at = (history_at + 1) % History;
  }
  void Retire(std::size_t index, DspPreparationResult result) {
    stats.copied_bytes -= work[index].copied;
    stats.prepared_bytes -= work[index].prepared;
    Remember(result);
    work.erase(work.begin() + index);
    stats.outstanding = work.size();
  }
  void Collect() {
    for (std::size_t i = 0; i < work.size();) {
      if (!Terminal(work[i].job.Status())) {
        ++i;
        continue;
      }
      const auto result = State(work[i]);
      if (result.status == DspPreparationStatus::Ready) {
        ++i;
        continue;
      }
      if (result.status == DspPreparationStatus::Failed)
        Increment(stats.failed);
      Retire(i, result);
    }
  }
  DspPreparationResult Poll(std::uint64_t id) {
    if (!id)
      return {};
    const auto found = Find(id);
    if (found != work.end())
      return State(*found);
    const auto receipt = std::ranges::find(history, id, &DspPreparationResult::request);
    return receipt == history.end() ? DspPreparationResult{DspPreparationStatus::Unknown, id, false}
                                    : *receipt;
  }
};
DspPreparationQueue::DspPreparationQueue(core::JobSystem &jobs, DspPreparationConfig config)
    : implementation_(std::make_unique<Implementation>(jobs, config)) {}
DspPreparationQueue::~DspPreparationQueue() = default;
DspPreparationResult DspPreparationQueue::Submit(std::uint32_t rate,
                                                 std::span<const DspGraphNode> nodes,
                                                 std::span<const DspGraphEdge> edges,
                                                 DspGraphLimits limits) {
  auto &s = *implementation_;
  if (!s.Owner() || s.next == UINT64_MAX)
    return {DspPreparationStatus::Invalid, 0, false};
  const auto footprint = DspGraph::Inspect(rate, nodes, edges, limits);
  if (!footprint)
    return {DspPreparationStatus::Invalid, 0, false};
  std::size_t copied = nodes.size() * sizeof(DspGraphNode) + edges.size() * sizeof(DspGraphEdge);
  for (const auto &node : nodes)
    if (const auto *ir = std::get_if<DspConvolution>(&node.processor))
      copied += ir->impulse.size() * sizeof(float);
  const auto prepared =
      footprint->delay_bytes + footprint->convolution_bytes + footprint->scratch_bytes;
  s.Collect();
  if (s.work.size() == s.config.maximum_pending ||
      copied > s.config.maximum_copied_bytes - s.stats.copied_bytes ||
      prepared > s.config.maximum_prepared_bytes - s.stats.prepared_bytes) {
    Increment(s.stats.capacity_refusals);
    return {DspPreparationStatus::Capacity, 0, false};
  }
  Implementation::Work next;
  next.id = s.next;
  next.copied = copied;
  next.prepared = prepared;
  next.ticket = std::make_shared<Implementation::Ticket>();
  next.ticket->rate = rate;
  next.ticket->limits = limits;
  next.ticket->nodes.assign(nodes.begin(), nodes.end());
  next.ticket->edges.assign(edges.begin(), edges.end());
  core::JobDescriptor descriptor;
  descriptor.debug_name = "Audio.PrepareDspGraph";
  descriptor.cancellation = next.cancellation.Token();
  descriptor.function = [ticket = next.ticket,
                         pool = &s.jobs](const core::CancellationToken &token) {
    if (token.IsCancellationRequested())
      return;
    ticket->worker = pool->IsWorkerThread();
    auto graph = DspGraph::Create(ticket->rate, ticket->nodes, ticket->edges, ticket->limits);
    if (!token.IsCancellationRequested())
      ticket->result = std::move(graph);
  };
  try {
    next.job = s.jobs.Submit(std::move(descriptor));
  } catch (const std::logic_error &) {
    Increment(s.stats.unavailable);
    return {DspPreparationStatus::Unavailable, 0, false};
  }
  for (auto &old : s.work)
    if (old.disposition == DspPreparationStatus::Pending) {
      old.disposition = DspPreparationStatus::Stale;
      old.cancellation.Cancel();
      Increment(s.stats.superseded);
    }
  s.latest = s.next++;
  s.stats.copied_bytes += copied;
  s.stats.prepared_bytes += prepared;
  s.work.push_back(std::move(next));
  s.stats.outstanding = s.work.size();
  Increment(s.stats.submitted);
  return {DspPreparationStatus::Submitted, s.latest, false};
}
DspPreparationResult DspPreparationQueue::Poll(std::uint64_t id) {
  auto &s = *implementation_;
  if (!s.Owner())
    return {DspPreparationStatus::Invalid, id, false};
  s.Collect();
  return s.Poll(id);
}
DspPreparationResult DspPreparationQueue::Wait(std::uint64_t id) {
  auto &s = *implementation_;
  if (!s.Owner())
    return {DspPreparationStatus::Invalid, id, false};
  const auto found = s.Find(id);
  if (found != s.work.end()) {
    try {
      s.jobs.Wait(found->job);
    } catch (...) {
    }
  }
  s.Collect();
  return s.Poll(id);
}
DspPreparationResult DspPreparationQueue::ApplyLatest(AudioPlayback &audio) {
  return ApplyLatest(audio, 0);
}
DspPreparationResult DspPreparationQueue::ApplyLatest(AudioPlayback &audio,
                                                      std::uint32_t fade_frames) {
  auto &s = *implementation_;
  if (!s.Owner() || fade_frames > MaximumDspFadeFrames)
    return {DspPreparationStatus::Invalid, 0, false};
  s.Collect();
  auto result = s.Poll(s.latest);
  if (result.status != DspPreparationStatus::Ready)
    return result;
  const auto found = s.Find(s.latest);
  if (!audio.SetPreparedDspGraph(found->ticket->result, fade_frames)) {
    result.status = DspPreparationStatus::Incompatible;
    return result;
  }
  result.status = DspPreparationStatus::Applied;
  Increment(s.stats.applied);
  s.Retire(std::size_t(found - s.work.begin()), result);
  return result;
}
bool DspPreparationQueue::Cancel(std::uint64_t id) {
  auto &s = *implementation_;
  if (!s.Owner() || !id)
    return false;
  s.Collect();
  const auto found = s.Find(id);
  if (found == s.work.end())
    return s.Poll(id).status == DspPreparationStatus::Cancelled;
  if (found->disposition == DspPreparationStatus::Stale)
    return false;
  if (found->disposition != DspPreparationStatus::Cancelled) {
    found->disposition = DspPreparationStatus::Cancelled;
    found->cancellation.Cancel();
    Increment(s.stats.cancelled);
  }
  s.Collect();
  return true;
}
void DspPreparationQueue::Collect() {
  if (implementation_->Owner())
    implementation_->Collect();
}
std::uint64_t DspPreparationQueue::LatestRequest() const noexcept {
  return implementation_->latest;
}
DspPreparationStats DspPreparationQueue::Stats() const noexcept { return implementation_->stats; }
} // namespace nexora::runtime::audio
