#pragma once

#include "Nexora/AIIntegration/NavMeshCharacterFollower.h"

namespace nexora::ai::integration {
enum class NavMeshAgentStatus {
  Idle,
  WaitingForNavigation,
  Planning,
  Following,
  Unreachable,
  Failed,
  Rejected
};
struct NavMeshAgentInput final {
  AgentId agent{};
  runtime::CharacterState *character{}; // Borrowed only for this accepted Update.
  NavMeshFollowSettings settings{};
  bool collision_ready{true};
};
// Explicit association for one UpdateWorld call; legacy input/owner/frame layouts stay unchanged.
struct NavMeshWorldAgentInput final {
  AgentId agent{};
  runtime::CharacterState *character{};
  std::uint64_t root_entity{};
  NavMeshFollowSettings settings{};
  bool collision_ready{true};
};
struct NavMeshAgentFrame final {
  AgentId agent{};
  NavMeshAgentStatus status{NavMeshAgentStatus::Idle};
  NavMeshFollowFrame follow;
};
struct NavMeshNavigationFrame final {
  std::size_t dispatched{}, collected{}, retained_queries{};
  std::vector<NavMeshAgentFrame> agents;
};
// Caller-thread batch owner for one navigation/world lifetime, with one shared async budget.
// No source synchronization, blocking wait, synchronous search, action execution or physics write.
class NEXORA_AI_INTEGRATION_API NavMeshCharacterNavigation final {
public:
  static constexpr std::size_t MaximumAgents = 64;
  static constexpr std::size_t MaximumQueries = 64;
  explicit NavMeshCharacterNavigation(const NavMeshCellStreamer &navigation,
                                      std::size_t query_budget = 8);
  ~NavMeshCharacterNavigation();
  NavMeshCharacterNavigation(const NavMeshCharacterNavigation &) = delete;
  NavMeshCharacterNavigation &operator=(const NavMeshCharacterNavigation &) = delete;
  bool SetGoal(AgentId agent, Vec3 goal);
  bool ClearGoal(AgentId agent);
  bool Remove(AgentId agent);
  bool Retry(AgentId agent);
  // Validate all borrowed actor identities/parameters before mutation. Strictly increasing ticks,
  // running pool required. Missing batch agents suspend/cancel but retain their latest goal.
  [[nodiscard]] std::optional<NavMeshNavigationFrame>
  Update(std::span<const NavMeshAgentInput> agents, double seconds, core::JobSystem &jobs,
         const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
         std::uint64_t tick);
  // Preflight the complete distinct parentless-root/actor batch before allocation/collection.
  // Per-agent follower publication is atomic; shared queries and other agents are not rolled back.
  // Late World refusal reports Rejected and consumes the coordinator tick; retry on a later tick.
  // Ordinary allocation exceptions retain existing partial-batch semantics. No World borrow
  // persists.
  [[nodiscard]] std::optional<NavMeshNavigationFrame>
  UpdateWorld(runtime::World &world, std::span<const NavMeshWorldAgentInput> agents, double seconds,
              core::JobSystem &jobs, const runtime::PhysicsWorld &physics,
              const runtime::CharacterController &controller, std::uint64_t tick);
  [[nodiscard]] std::size_t AgentCount() const noexcept { return agents_.size(); }
  [[nodiscard]] std::size_t RetainedQueries() const noexcept { return tickets_.size(); }
  [[nodiscard]] const NavigationSchedulerStats &QueryStats() const noexcept {
    return queries_.Stats();
  }
  [[nodiscard]] std::optional<std::uint64_t> LastTick() const noexcept { return last_tick_; }

private:
  [[nodiscard]] std::optional<NavMeshNavigationFrame>
  UpdateImpl(std::span<const NavMeshAgentInput> agents, double seconds, core::JobSystem &jobs,
             const runtime::PhysicsWorld &physics, const runtime::CharacterController &controller,
             std::uint64_t tick, runtime::World *world,
             std::span<const std::uint64_t> root_entities);
  struct Key final {
    NavNodeId start{}, end{};
    std::uint64_t generation{};
    Vec3 goal;
    bool operator==(const Key &) const = default;
  };
  struct Agent final {
    explicit Agent(const NavMeshCellStreamer &navigation) : follower(navigation) {}
    NavMeshCharacterFollower follower;
    std::optional<Vec3> goal;
    NavigationRequestId query{};
    bool following{};
    std::optional<Key> failed_key;
    NavMeshAgentStatus failure{NavMeshAgentStatus::Unreachable};
  };
  struct Ticket final {
    AgentId agent{};
    Key key;
    bool cancelled{};
  };
  void CancelQuery(Agent &agent);
  void Reset(Agent &agent);
  const NavMeshCellStreamer &navigation_;
  NavigationQueryScheduler queries_;
  std::map<AgentId, Agent> agents_;
  std::map<NavigationRequestId, Ticket> tickets_;
  std::optional<std::uint64_t> last_tick_;
  const core::JobSystem *pool_{};
};
} // namespace nexora::ai::integration
