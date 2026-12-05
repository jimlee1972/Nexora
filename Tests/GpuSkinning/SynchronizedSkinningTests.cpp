#include "NativeQueueTestSupport.h"
#include "Nexora/GpuSkinning/SynchronizedSkinning.h"
#include "Nexora/RHI/Capabilities.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace nexora;
using namespace nexora::gpu_skinning;
namespace {
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void Near(double actual, double expected, double epsilon = 1e-10) {
  Require(std::isfinite(actual) && std::abs(actual - expected) <= epsilon,
          "synchronized CPU/GPU value differs from oracle");
}
template <class F> void Reject(F f) {
  bool rejected = false;
  try {
    f();
  } catch (const std::exception &) {
    rejected = true;
  }
  Require(rejected, "invalid native update admitted");
}
std::array<animation::PoseGraphClip, 2> Clips(unsigned joints = 3, unsigned frames = 5) {
  std::array<animation::PoseGraphClip, 2> clips;
  for (unsigned side = 0; side < 2; ++side) {
    auto &clip = clips[side];
    clip.skeleton = 77;
    clip.clock = {side ? 20U : 10U,
                  side ? 4.0 : 2.0,
                  0,
                  side ? 1.F : 3.F,
                  {{"left", 0}, {"right", side ? 3.0 : .5}}};
    std::vector<animation::JointPose> poses(std::size_t(joints) * frames);
    for (unsigned f = 0; f < frames; ++f)
      for (unsigned j = 0; j < joints; ++j) {
        auto &p = poses[std::size_t(f) * joints + j];
        p.translation = {j ? .01F * float(j % 7) : float(f) * 100, .03F * float(f + side), 0};
        const float angle = .1F * float(f) * (side ? -1.F : 1.F);
        p.rotation = {0, std::sin(angle * .5F), 0, std::cos(angle * .5F)};
        const float scale = 1 + .01F * float(f + side);
        p.scale = {scale, scale, scale};
      }
    Require(clip.poses.Build(joints, poses), "real compressed clip build");
  }
  return clips;
}
void Portable() {
  SynchronizedSkinningPlayer player;
  Require(!player.Preview(0) && !player.SetWeight(10, 1) && !player.SetMask({}), "unbound player");
  auto clips = Clips();
  std::vector<float> mask{0, .5F, 1};
  std::swap(clips[0], clips[1]);
  Require(player.Bind(clips, mask), "own reverse-ordered clips and mask");
  auto preview = player.Preview(.25);
  Require(preview && preview->clocks[0].clip == 10 && preview->clocks[1].clip == 20 &&
              preview->clocks[0].leader && preview->clocks[1].marker_synced,
          "stable ID order and actual marker mapping");
  Near(preview->clocks[0].time, .25);
  Near(preview->clocks[1].time, 1.5);
  Near(preview->primary.Frame(), .5);
  Near(preview->secondary.Frame(), 1.5);
  Near(preview->blend.Factor(), .25);
  Require(player.Preview(.25)->clocks == preview->clocks, "preview never advances clocks");
  mask.assign(3, 1);
  clips = {};
  Require(player.Preview(.25)->blend.Words()[8] == 0 &&
              player.Preview(.25)->primary.Words().size() == rhi::pose_sampling::InputWords,
          "bind owns source bytes and original mask");
  Require(player.SetMask(mask), "replace owning mask");
  mask.clear();
  Require(std::bit_cast<float>(player.Preview(.25)->blend.Words()[8]) == 1,
          "replacement mask owns bytes");
  auto original = player.Preview(.25)->clocks;
  for (double t :
       {-1.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
    Require(!player.Preview(t) && player.Preview(.25)->clocks == original,
            "invalid time preserves clocks");
  Require(player.Preview(std::numeric_limits<double>::max()).has_value(), "huge finite delta");
  for (float w :
       {-1.F, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
    Require(!player.SetWeight(10, w), "invalid weight");
  Require(!player.SetWeight(99, 1) && !player.SetMask({}), "unknown clip/wrong mask size");
  const std::array badmask{0.F, 2.F, 1.F};
  Require(!player.SetMask(badmask), "invalid mask preserves binding");
  Require(player.SetWeight(10, 0) && player.SetWeight(20, 0) && !player.Preview(.25),
          "zero total weight freezes without producing packets");
  Require(player.SetWeight(20, 4), "recover from all-zero weights");
  preview = player.Preview(.5);
  Require(preview && preview->clocks[1].leader && preview->clocks[0].marker_synced,
          "leader switches to larger weight");
  Near(preview->clocks[0].time, 1.0 / 12);
  Near(preview->clocks[1].time, .5);
  Near(preview->blend.Factor(), 1);
  Require(player.SetWeight(10, std::numeric_limits<float>::max()) &&
              player.SetWeight(20, std::numeric_limits<float>::max()),
          "large finite weights");
  preview = player.Preview(.25);
  Require(preview && preview->clocks[0].leader, "tie picks lower clip ID");
  Near(preview->blend.Factor(), .5);
  auto valid = Clips();
  const std::array<float, 3> all{1, 1, 1};
  const auto preserved = player.Preview(.25)->clocks;
  auto BadBind = [&](auto mutate) {
    auto bad = valid;
    mutate(bad);
    Require(!player.Bind(bad, all) && player.Preview(.25)->clocks == preserved,
            "invalid rebind preserves prior complete state");
  };
  BadBind([](auto &c) { c[0].skeleton = 0; });
  BadBind([](auto &c) { c[1].skeleton = 88; });
  BadBind([](auto &c) { c[1].poses = {}; });
  BadBind([](auto &c) { c[1].poses = Clips(2)[1].poses; });
  BadBind([](auto &c) { c[1].clock.clip = c[0].clock.clip; });
  BadBind([](auto &c) { c[0].clock.clip = 0; });
  BadBind([](auto &c) { c[0].clock.duration = 0; });
  BadBind([](auto &c) { c[0].clock.time = 2; });
  BadBind([](auto &c) { c[1].clock.weight = -1; });
  BadBind([](auto &c) { c[0].clock.markers[1].name = "left"; });
  Require(!player.Bind({}, all) && !player.Bind(std::span(valid).first(1), all),
          "exactly two clips");
  valid[1].clock.markers = {{"other", 0}, {"names", 1}};
  Require(player.Bind(valid, all), "phase fallback bind");
  preview = player.Preview(.25);
  Require(preview && !preview->clocks[1].marker_synced, "incompatible markers use phase");
  Near(preview->clocks[1].time, .5);
  auto max = Clips(256);
  std::vector<float> masks(256, 1);
  Require(player.Bind(max, masks), "maximum GPU joint count");
  max = Clips(257);
  masks.push_back(1);
  Require(!player.Bind(max, masks), "CPU-legal257 GPU cap");
  auto oversized = Clips(256, 2049);
  masks.resize(256);
  Require(!player.Bind(oversized, masks), "aggregate compressed sample budget");
  auto outside = Clips();
  auto poses = *outside[0].poses.Sample(0);
  poses[0].translation.x = 1e7F;
  Require(outside[0].poses.Build(3, poses) && !player.Bind(outside, all),
          "CPU pose legal but GPU numeric bounds refuse");
  player.Reset();
  Require(!player.Preview(0) && preview->primary.Words().size() == rhi::pose_sampling::InputWords,
          "reset unbinds and old preview owns its packets");
  std::cout
      << "GPU_SYNC_PACKET markers=1 phase=1 weights=1 ownership=1 atomic_bind=1 cap=1 preview=1\n";
}

// Delegates every operation to the actual native device. One deliberate pre-submit exception
// exercises the real pass cleanup and player clock transaction; it is not a simulated GPU result.
class FaultDevice final : public rhi::Device {
public:
  explicit FaultDevice(rhi::Device &d) : d_(d) {}
  bool fail{};
  rhi::Backend GetBackend() const noexcept override { return d_.GetBackend(); }
  rhi::GraphicsDeviceCapabilities Capabilities() const noexcept override {
    return d_.Capabilities();
  }
  rhi::TextureHandle CreateTexture(const rhi::TextureDescriptor &v) override {
    return d_.CreateTexture(v);
  }
  void DestroyTexture(rhi::TextureHandle v) override { d_.DestroyTexture(v); }
  rhi::BufferHandle CreateBuffer(const rhi::BufferDescriptor &v) override {
    return d_.CreateBuffer(v);
  }
  void WriteBuffer(rhi::BufferHandle h, std::uint64_t o, std::span<const std::byte> b) override {
    d_.WriteBuffer(h, o, b);
  }
  void DestroyBuffer(rhi::BufferHandle h) override { d_.DestroyBuffer(h); }
  rhi::PipelineHandle CreatePipeline(const rhi::PipelineDescriptor &v) override {
    return d_.CreatePipeline(v);
  }
  void DestroyPipeline(rhi::PipelineHandle v) override { d_.DestroyPipeline(v); }
  std::unique_ptr<rhi::CommandList> CreateCommandList(rhi::QueueType q) override {
    return d_.CreateCommandList(q);
  }
  std::uint64_t Submit(rhi::CommandList &c) override {
    if (fail) {
      fail = false;
      throw std::runtime_error("deliberate failure before native submit");
    }
    return d_.Submit(c);
  }
  std::uint64_t SubmitOwned(std::unique_ptr<rhi::CommandList> c) override {
    if (fail) {
      fail = false;
      throw std::runtime_error("deliberate failure before native owned submit");
    }
    return d_.SubmitOwned(std::move(c));
  }
  std::size_t CollectCompletedSubmissions() override { return d_.CollectCompletedSubmissions(); }
  std::uint64_t CompletedSubmissionValue() const noexcept override {
    return d_.CompletedSubmissionValue();
  }
  void WaitForSubmission(std::uint64_t v) override { d_.WaitForSubmission(v); }
  void Present(rhi::TextureHandle v) override { d_.Present(v); }
  void WaitIdle() override { d_.WaitIdle(); }
  rhi::DeviceDiagnostics Diagnostics() const noexcept override { return d_.Diagnostics(); }

private:
  rhi::Device &d_;
};

std::vector<animation::JointPose> Blend(const std::array<animation::PoseGraphClip, 2> &clips,
                                        const SynchronizedSkinningSample &sample) {
  auto a = clips[0].poses.Sample(sample.primary.Frame());
  auto b = clips[1].poses.Sample(sample.secondary.Frame());
  Require(a && b, "independent CPU compressed samples");
  for (std::size_t j = 0; j < a->size(); ++j) {
    const double t =
        float(std::bit_cast<float>(sample.blend.Words()[8 + j]) * sample.blend.Factor());
    auto &p = (*a)[j];
    const auto &q = (*b)[j];
    if (t == 0)
      continue;
    if (t == 1) {
      p = q;
      continue;
    }
    auto mix = [&](float x, float y) { return float((1 - t) * x + t * y); };
    p.translation = {mix(p.translation.x, q.translation.x), mix(p.translation.y, q.translation.y),
                     mix(p.translation.z, q.translation.z)};
    p.scale = {mix(p.scale.x, q.scale.x), mix(p.scale.y, q.scale.y), mix(p.scale.z, q.scale.z)};
    const double dot = double(p.rotation.x) * q.rotation.x + double(p.rotation.y) * q.rotation.y +
                       double(p.rotation.z) * q.rotation.z + double(p.rotation.w) * q.rotation.w;
    const double sign = dot < 0 ? -1 : 1;
    std::array<double, 4> rotation{(1 - t) * p.rotation.x + sign * t * q.rotation.x,
                                   (1 - t) * p.rotation.y + sign * t * q.rotation.y,
                                   (1 - t) * p.rotation.z + sign * t * q.rotation.z,
                                   (1 - t) * p.rotation.w + sign * t * q.rotation.w};
    const double length =
        std::hypot(std::hypot(rotation[0], rotation[1]), std::hypot(rotation[2], rotation[3]));
    p.rotation = {float(rotation[0] / length), float(rotation[1] / length),
                  float(rotation[2] / length), float(rotation[3] / length)};
  }
  return *a;
}

std::vector<std::uint32_t> Read(rhi::Device &d, rhi::BufferHandle b, std::size_t size) {
  std::vector<std::uint32_t> words(size);
  d.ReadBufferForTesting(b, 0, std::as_writable_bytes(std::span(words)));
  return words;
}

void Check(rhi::Device &d, const AnimatedMesh &mesh,
           const std::array<animation::PoseGraphClip, 2> &clips,
           const SynchronizedSkinningSample &sample, std::span<const std::int32_t> parents,
           std::span<const math::Matrix4> inverse, std::span<const SkinVertex> vertices) {
  if (d.Capabilities().owned_deferred_submission_enabled)
    d.WaitForSubmission(mesh.Submission());
  const auto expected = Blend(clips, sample);
  auto pose = Read(d, mesh.PoseBuffer(), rhi::pose_sampling::OutputWords + 16);
  Require(pose[0] == NEXORA_POSE_OUTPUT_MAGIC && pose[1] == expected.size() && !pose[3],
          "GPU pose header");
  for (std::size_t j = 0; j < expected.size(); ++j) {
    const auto &p = expected[j];
    const std::array values{p.translation.x, p.translation.y, p.translation.z, p.rotation.x,
                            p.rotation.y,    p.rotation.z,    p.rotation.w,    p.scale.x,
                            p.scale.y,       p.scale.z};
    for (unsigned c = 0; c < 10; ++c)
      Near(std::bit_cast<float>(pose[4 + j * 12 + c]), values[c], 3e-4);
    Require(!pose[4 + j * 12 + 10] && !pose[4 + j * 12 + 11], "local flags");
  }
  Require(std::all_of(pose.begin() + std::ptrdiff_t(4 + expected.size() * 12), pose.end(),
                      [](auto v) { return v == 0xcdcdcdcdU; }),
          "pose canaries");
  animation::CharacterPoseRuntime runtime;
  Require(runtime.Bind(77, parents, inverse, {3, 0, 0}), "independent CPU hierarchy");
  const auto cpu = runtime.Update(77, expected, 0);
  Require(cpu.has_value(), "CPU in-place palette");
  const auto out = Read(d, mesh.Buffer(), rhi::skinning::OutputWords + 16);
  Require(out[0] == NEXORA_SKIN_OUTPUT_MAGIC && out[1] == vertices.size() && !out[3],
          "GPU vertex header");
  for (std::size_t v = 0; v < vertices.size(); ++v) {
    const auto &vertex = vertices[v];
    const auto &m = cpu->skinning_matrices[vertex.joints[0]];
    std::array<double, 3> position{}, normal{};
    for (unsigned row = 0; row < 3; ++row) {
      position[row] = m[row * 4 + 3];
      for (unsigned col = 0; col < 3; ++col) {
        position[row] += double(m[row * 4 + col]) * vertex.position[col];
        // All authored local scales are positive and uniform, inverse binds identity. Normal
        // orientation equals the normalized linear transform without an inverse implementation.
        normal[row] += double(m[row * 4 + col]) * vertex.normal[col];
      }
    }
    const double length = std::hypot(normal[0], normal[1], normal[2]);
    for (unsigned c = 0; c < 3; ++c) {
      Near(std::bit_cast<float>(out[4 + v * 8 + c]), position[c], 2e-3);
      Near(std::bit_cast<float>(out[4 + v * 8 + 3 + c]), normal[c] / length, 2e-3);
    }
    Require(!out[4 + v * 8 + 6] && !out[4 + v * 8 + 7], "skinned flags");
  }
  Require(std::all_of(out.begin() + std::ptrdiff_t(4 + vertices.size() * 8), out.end(),
                      [](auto v) { return v == 0xcdcdcdcdU; }),
          "vertex canaries");
}

void Native(bool owned_mode = false, bool queues = false) {
#if defined(_WIN32)
  constexpr auto backend = rhi::Backend::Direct3D12;
#elif defined(__APPLE__)
  constexpr auto backend = rhi::Backend::Metal;
#else
  constexpr auto backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceCreationOptions options;
  options.enable_owned_deferred_submission = owned_mode;
  if constexpr (backend == rhi::Backend::Direct3D12)
    options.d3d12_adapter_policy = rhi::D3D12AdapterPolicy::Software;
  auto device = test::CreateQueueDevice(backend, options, queues, 3);
  if (!device)
    return;
  auto &d = *device;
  const auto caps = d.Capabilities();
  Require(caps.owned_deferred_submission_enabled == owned_mode, "explicit owned mode capability");
  Require(!caps.validation_only && caps.software_device, "actual software Vulkan/DX12");
  FaultDevice wrapped(d);
  auto pass = std::make_unique<AnimatedSkinningPass>(wrapped);
  std::optional<SynchronizedSkinnedFrame> output;
  unsigned frames = 0;
  for (unsigned joints : {1U, 65U, 256U}) {
    auto clips = Clips(joints);
    std::vector<std::int32_t> parents(joints, 0);
    parents[0] = -1;
    const std::vector<math::Matrix4> inverse(joints);
    std::vector<SkinVertex> vertices(joints == 256 ? 4096 : 65);
    for (std::size_t i = 0; i < vertices.size(); ++i) {
      vertices[i].position = {.25F, -.5F, float(i % 11) * .01F};
      vertices[i].normal = {1, 2, 3};
      vertices[i].joints[0] = std::uint32_t(i % joints);
    }
    auto mesh = PackAnimatedMesh(77, parents, inverse, vertices, {3, 0, 0});
    Require(mesh.has_value(), "static mesh");
    for (unsigned mode = 0; mode < 3; ++mode) {
      auto source = clips;
      if (mode == 1)
        source[1].clock.markers = {{"other", 0}, {"names", 1}};
      auto cpu_clips = source;
      animation::SynchronizedPoseGraph cpu_graph;
      Require(cpu_graph.SetClips(cpu_clips), "independent complete CPU graph");
      std::vector<float> mask(joints, 1);
      if (mode == 2)
        for (unsigned j = 0; j < joints; ++j)
          mask[j] = float(j % 3) * .5F;
      SynchronizedSkinningPlayer player;
      std::swap(source[0], source[1]);
      Require(player.Bind(source, mask), "own sorted graph sources");
      source = {};
      for (unsigned step = 0; step < 4; ++step) {
        if (step == 1) {
          Require(player.SetWeight(10, 0) && player.SetWeight(20, 4) &&
                      cpu_graph.SetWeight(10, 0) && cpu_graph.SetWeight(20, 4),
                  "leader switch");
        } else if (step == 2) {
          Require(player.SetWeight(10, 2) && player.SetWeight(20, 0) &&
                      cpu_graph.SetWeight(10, 2) && cpu_graph.SetWeight(20, 0),
                  "primary endpoint");
        } else if (step == 3) {
          Require(player.SetWeight(10, 2) && player.SetWeight(20, 2) &&
                      cpu_graph.SetWeight(10, 2) && cpu_graph.SetWeight(20, 2),
                  "stable tie");
        }
        if (mode == 2 && step == 3) {
          for (unsigned j = 0; j < joints; ++j)
            mask[j] = 1 - float(j % 3) * .5F;
          Require(player.SetMask(mask), "own updated GPU joint masks");
        }
        const double dt = step == 3 ? 8.25 : .25;
        const auto sample = player.Preview(dt);
        const auto cpu = cpu_graph.Update(dt);
        Require(sample && cpu &&
                    std::equal(sample->clocks.begin(), sample->clocks.end(), cpu->clocks.begin(),
                               cpu->clocks.end()),
                "GPU schedule follows existing CPU graph clocks");
        if (mode != 2) {
          const auto mixed = Blend(cpu_clips, *sample);
          for (unsigned j = 0; j < joints; ++j) {
            Near(mixed[j].translation.y, cpu->joints[j].translation.y, 1e-6);
            Near(mixed[j].scale.x, cpu->joints[j].scale.x, 1e-6);
          }
        }
        const auto before = d.Diagnostics();
        output = player.Update(*pass, *mesh, dt);
        test::CheckComputeDispatch(d, before, queues);
        const auto after = d.Diagnostics();
        Require(output && output->clocks == sample->clocks &&
                    after.compute_dispatches == before.compute_dispatches + 5 &&
                    after.barriers >= before.barriers + 4 && after.readbacks == before.readbacks,
                "actual five stages, no production readback");
        Require(output->mesh->Frame() == sample->primary.Frame() && output->mesh->Blend() &&
                    output->mesh->Blend()->secondary_frame == sample->secondary.Frame() &&
                    output->mesh->Blend()->factor == sample->blend.Factor(),
                "submitted actual frame coordinates and weight");
        Check(d, *output->mesh, cpu_clips, *sample, parents, inverse, vertices);
        ++frames;
      }
      const auto saved = player.Preview(.25);
      Require(saved.has_value(), "saved future sample");
      Require(!player.Update(*pass, *mesh, -1) && player.Preview(.25)->clocks == saved->clocks,
              "invalid delta preserves committed clocks");
      wrapped.fail = true;
      Reject([&] { (void)player.Update(*pass, *mesh, .25); });
      Require(player.Preview(.25)->clocks == saved->clocks, "native submit error preserves clocks");
      auto wrong = PackAnimatedMesh(88, parents, inverse, vertices);
      Reject([&] { (void)player.Update(*pass, *wrong, .25); });
      Require(player.Preview(.25)->clocks == saved->clocks,
              "dispatch admission error preserves clocks");
      Require(player.SetWeight(10, 0) && player.SetWeight(20, 0), "pause weights");
      const auto paused = d.Diagnostics();
      Require(!player.Update(*pass, *mesh, .25) &&
                  d.Diagnostics().submitted_command_lists == paused.submitted_command_lists,
              "all-zero pause submits nothing");
      player.Reset();
    }
  }
  Require(output && output->mesh->Ready(), "own final submitted frame");
  const auto buffer = output->mesh->Buffer();
  pass.reset();
  Require(Read(d, buffer, 4)[0] == NEXORA_SKIN_OUTPUT_MAGIC,
          "output outlives player, source and pass");
  output.reset();
  d.CollectCompletedSubmissions();
  if (owned_mode) {
    const auto owned_diagnostics = d.Diagnostics();
    Require(owned_diagnostics.owned_deferred_submissions == 36 &&
                owned_diagnostics.owned_deferred_retirements == 36 &&
                owned_diagnostics.owned_deferred_pending == 0 &&
                owned_diagnostics.synchronous_submission_waits == 0,
            "five kernels in each owned frame retire with no synchronous Submit wait");
    std::cout
        << "GPU_SYNC_OWNED submissions=36 retired=36 pending=0 no_submit_wait=1 oracle_guards=1\n";
  }
  std::cout
      << "GPU_SYNC_NATIVE backend=" << unsigned(backend) << " software=" << caps.software_device
      << " frames=" << frames << " successful_dispatches=" << frames * 5
      << " markers=1 phase=1 leader_switch=1 mask=1 cpu_vertices=1 failure_atomic=1 ownership=1\n";
  if (queues)
    test::ReportQueueExecution(*device, 3);
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 &&
        (std::string_view(argv[1]) == "--native" || std::string_view(argv[1]) == "--native-owned" ||
         std::string_view(argv[1]) == "--native-queues"))
      Native(std::string_view(argv[1]) != "--native",
             std::string_view(argv[1]) == "--native-queues");
    else
      Portable();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
  return 0;
}
