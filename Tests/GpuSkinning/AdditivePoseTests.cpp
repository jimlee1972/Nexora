#include "NativeQueueTestSupport.h"
#include "Nexora/Animation/AdditivePose.h"
#include "Nexora/GpuSkinning/AnimatedSkinning.h"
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
constexpr std::uint32_t Sentinel = 0xcdcdcdcdU, Guard = 16;
void Require(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
template <class F> void Reject(F f) {
  bool bad = false;
  try {
    f();
  } catch (const std::exception &) {
    bad = true;
  }
  Require(bad, "invalid operation admitted");
}
bool RequireSoftware() {
#if defined(_WIN32)
  char *p = nullptr;
  std::size_t n = 0;
  Require(_dupenv_s(&p, &n, "NEXORA_REQUIRE_SOFTWARE_GPU") == 0, "software setting");
  const bool required = p && *p == '1';
  std::free(p);
  return required;
#else
  const auto *p = std::getenv("NEXORA_REQUIRE_SOFTWARE_GPU");
  return p && *p == '1';
#endif
}
struct Source final {
  std::vector<std::int32_t> parents;
  std::vector<math::Matrix4> inverse;
  std::vector<SkinVertex> vertices;
  animation::AnimationPoseStorage poses;
  math::Vector3 root{2, -1, .5F};
  Source(unsigned joints, unsigned count, bool deep = false, bool overlay = false)
      : parents(joints), inverse(joints), vertices(count) {
    parents[0] = -1;
    for (unsigned j = 1; j < joints; ++j)
      parents[j] = std::int32_t(deep ? j - 1 : (j - 1) / 2);
    for (unsigned j = 0; j < joints; ++j) {
      inverse[j](0, 0) = j % 7 == 0 ? -1.F : .75F;
      inverse[j](1, 1) = 1.25F;
      inverse[j](2, 2) = .5F;
      inverse[j](0, 3) = -.01F * float(j);
    }
    std::vector<animation::JointPose> data(std::size_t(joints) * 4);
    for (unsigned f = 0; f < 4; ++f)
      for (unsigned j = 0; j < joints; ++j) {
        auto &p = data[std::size_t(f) * joints + j];
        p.translation = {j ? float(j % 5) * .01F : float(f) * 100, .02F * float(f), -.01F};
        const float angle = j ? float(int(j % 3) - 1) * .01F * float(f) : 1.2F * float(f);
        p.rotation = {0, std::sin(angle * .5F), 0, std::cos(angle * .5F)};
        p.scale = j ? math::Vector3{1, 1, 1} : math::Vector3{2, 3, 4};
      }
    if (overlay)
      for (unsigned f = 0; f < 4; ++f)
        for (unsigned j = 0; j < joints; ++j) {
          auto &p = data[std::size_t(f) * joints + j];
          p.translation = {j ? -.03F * float(j % 7) : -200.F, .05F * float(f), .02F};
          const float angle = j ? .015F * float(f) : -2.8F;
          p.rotation = j ? math::Quaternion{std::sin(angle * .5F), 0, 0, std::cos(angle * .5F)}
                         : math::Quaternion{0, std::sin(angle * .5F), 0, std::cos(angle * .5F)};
          p.scale = j ? math::Vector3{.99F, 1.01F, 1} : math::Vector3{1.5F, 2, 3};
        }
    Require(poses.Build(joints, data), "build real compressed animation");
    for (unsigned n = 0; n < count; ++n) {
      auto &v = vertices[n];
      v.position = {float(n % 7) * .1F, -.25F, float(n % 13) * .05F};
      v.normal = {1, 2, 2};
      v.joints = {0, joints / 2, joints - 1, joints > 1 ? 1U : 0U};
      v.weights = {.1F, .2F, .3F, .4F};
    }
  }
  animation::CharacterPoseFrame Cpu(double frame) const {
    animation::CharacterPoseRuntime runtime;
    Require(runtime.Bind(77, parents, inverse, root), "CPU hierarchy bind");
    const auto pose = poses.Sample(frame);
    Require(pose.has_value(), "independent CPU compressed sample");
    auto result = runtime.Update(77, *pose, 0);
    Require(result.has_value(), "CPU in-place palette");
    return *result;
  }
};
using Matrix = std::array<float, 16>;
std::array<double, 9> NormalMatrix(const Matrix &matrix) {
  double a[3][6]{};
  for (unsigned row = 0; row < 3; ++row)
    for (unsigned col = 0; col < 3; ++col) {
      a[row][col] = matrix[row * 4 + col];
      a[row][3 + col] = row == col ? 1 : 0;
    }
  for (unsigned col = 0; col < 3; ++col) {
    unsigned pivot = col;
    for (unsigned row = col + 1; row < 3; ++row)
      if (std::abs(a[row][col]) > std::abs(a[pivot][col]))
        pivot = row;
    Require(std::abs(a[pivot][col]) > 1e-12, "independent inverse exists");
    for (unsigned j = 0; j < 6; ++j)
      std::swap(a[pivot][j], a[col][j]);
    const double divisor = a[col][col];
    for (auto &v : a[col])
      v /= divisor;
    for (unsigned row = 0; row < 3; ++row)
      if (row != col) {
        const double factor = a[row][col];
        for (unsigned j = 0; j < 6; ++j)
          a[row][j] -= factor * a[col][j];
      }
  }
  std::array<double, 9> result{};
  for (unsigned row = 0; row < 3; ++row)
    for (unsigned col = 0; col < 3; ++col)
      result[row * 3 + col] = a[col][3 + row];
  return result;
}
struct Expected final {
  std::array<double, 3> position{}, normal{};
  std::uint32_t flags{};
};
Expected Oracle(const SkinVertex &vertex, const animation::CharacterPoseFrame &frame) {
  Expected expected;
  const double sourceLength =
      std::hypot(double(vertex.normal[0]), double(vertex.normal[1]), double(vertex.normal[2]));
  double sum = 0;
  for (auto w : vertex.weights)
    sum += w;
  for (unsigned k = 0; k < 4; ++k)
    if (vertex.weights[k] > 0) {
      const auto &m = frame.skinning_matrices[vertex.joints[k]];
      const auto normal = NormalMatrix(m);
      for (unsigned row = 0; row < 3; ++row) {
        double p = m[row * 4 + 3], n = 0;
        for (unsigned col = 0; col < 3; ++col) {
          p += double(m[row * 4 + col]) * vertex.position[col];
          n += normal[row * 3 + col] * vertex.normal[col] / sourceLength;
        }
        expected.position[row] += vertex.weights[k] / sum * p;
        expected.normal[row] += vertex.weights[k] / sum * n;
      }
    }
  const double length = std::hypot(expected.normal[0], expected.normal[1], expected.normal[2]);
  if (length <= 1e-10) {
    expected.normal = {};
    expected.flags = 1;
  } else
    for (auto &v : expected.normal)
      v /= length;
  return expected;
}
void Near(float actual, double expected, double absolute = 2e-3, double relative = 2e-4) {
  Require(std::isfinite(actual) &&
              std::abs(double(actual) - expected) <= absolute + std::abs(expected) * relative,
          "GPU masked pose/palette/vertex differs from independent CPU oracle");
}
std::vector<std::uint32_t> Read(rhi::Device &d, rhi::BufferHandle buffer, std::size_t count) {
  std::vector<std::uint32_t> result(count);
  d.ReadBufferForTesting(buffer, 0, std::as_writable_bytes(std::span(result)));
  return result;
}
void Portable() {
  std::vector<animation::JointPose> reference(3);
  reference[1].rotation = {.2F, .3F, .4F, .5F};
  std::vector<float> mask{0, .5F, 1};
  const auto packet = PackAdditivePose(77, reference, mask, .75F);
  Require(packet && packet->Words().size() == NEXORA_POSE_ADDITIVE_INPUT_WORDS &&
              packet->Words()[0] == NEXORA_POSE_ADDITIVE_MAGIC && packet->Words()[1] == 1 &&
              packet->Words()[2] == 3 && packet->Words()[3] == NEXORA_POSE_ADDITIVE_INPUT_WORDS &&
              packet->Words()[4] == rhi::pose_sampling::OutputWords && !packet->Words()[6] &&
              !packet->Words()[7],
          "versioned config");
  auto copy = *packet;
  auto assigned = copy;
  assigned = *packet;
  auto moved = std::move(copy);
  Require(std::equal(packet->Words().begin(), packet->Words().end(), assigned.Words().begin()) &&
              std::equal(packet->Words().begin(), packet->Words().end(), moved.Words().begin()),
          "copy/assignment/move ownership");
  for (auto &p : reference) {
    p.rotation.x = -p.rotation.x;
    p.rotation.y = -p.rotation.y;
    p.rotation.z = -p.rotation.z;
    p.rotation.w = -p.rotation.w;
  }
  const auto antipodal = PackAdditivePose(77, reference, mask, .75F);
  Require(antipodal && std::equal(packet->Words().begin(), packet->Words().end(),
                                  antipodal->Words().begin()),
          "canonical antipodal reference bytes");
  Require(std::all_of(packet->Words().begin() + 8 + 3 * 11, packet->Words().end(),
                      [](auto v) { return v == 0; }),
          "inactive config zero");
  reference.assign(256, {});
  mask.assign(256, 1);
  Require(PackAdditivePose(77, reference).has_value(), "implicit mask cap256");
  reference.push_back({});
  Require(!PackAdditivePose(77, reference), "cap257");
  reference.assign(1, {});
  mask = {1};
  Require(!PackAdditivePose(0, reference) && !PackAdditivePose(77, {}) &&
              !PackAdditivePose(77, reference, std::array<float, 2>{1, 1}),
          "identity/shape refusal");
  for (float bad : {-1.F, 1.01F, std::numeric_limits<float>::quiet_NaN(),
                    std::numeric_limits<float>::infinity()}) {
    Require(!PackAdditivePose(77, reference, mask, bad) &&
                !PackAdditivePose(77, reference, std::array{bad}),
            "weight refusal");
  }
  for (unsigned bad = 0; bad < 5; ++bad) {
    auto invalid = reference;
    if (bad == 0)
      invalid[0].translation.x = 1e7F;
    if (bad == 1)
      invalid[0].scale.x = 0;
    if (bad == 2)
      invalid[0].scale.z = 1e7F;
    if (bad == 3)
      invalid[0].rotation = {0, 0, 0, 0};
    if (bad == 4)
      invalid[0].rotation.x = std::numeric_limits<float>::quiet_NaN();
    Require(!PackAdditivePose(77, invalid, mask, 0), "invalid reference refuses even inactive");
  }
  const auto zero = PackAdditivePose(77, reference, std::array{-0.F}, -0.F);
  Require(zero && !zero->Words()[5] && !zero->Words()[8], "signed zero canonical");
  auto validation = rhi::CreateValidationDevice();
  Reject([&] { AnimatedSkinningPass pass(*validation); });
  std::cout << "GPU_ADDITIVE_PACKET reference=1 mask256=1 ownership=1 canonical=1 bounds=1 "
               "validation_refuses=1\n";
}
void Check(rhi::Device &d, const AnimatedMesh &mesh, const Source &a, const Source &b,
           std::span<const animation::JointPose> reference, std::span<const float> mask,
           float factor, std::span<const std::uint32_t> rawA) {
  animation::AdditivePoseLayer layer{
      1, b.poses, {reference.begin(), reference.end()}, {mask.begin(), mask.end()}};
  animation::AdditivePoseMixer mixer;
  Require(mixer.Bind(77, std::span(&layer, 1)), "independent CPU additive binding");
  const auto base = a.poses.Sample(1.5);
  Require(base.has_value(), "CPU base sample");
  const animation::AdditivePoseSample sample{1, .5, factor};
  const auto mixed = mixer.Evaluate(77, *base, std::span(&sample, 1));
  Require(mixed.has_value(), "CPU additive oracle");
  const auto &target = *mixed;
  const auto local = Read(d, mesh.PoseBuffer(), rhi::pose_sampling::OutputWords + Guard);
  Require(local[0] == NEXORA_POSE_OUTPUT_MAGIC && local[1] == target.size() && local[2] == 1 &&
              !local[3],
          "actual blended local pose header");
  for (std::size_t j = 0; j < target.size(); ++j) {
    const auto at = 4 + j * 12;
    const auto &p = target[j];
    const std::array expected{p.translation.x, p.translation.y, p.translation.z, p.rotation.x,
                              p.rotation.y,    p.rotation.z,    p.rotation.w,    p.scale.x,
                              p.scale.y,       p.scale.z};
    for (unsigned c : {0U, 1U, 2U, 7U, 8U, 9U})
      Near(std::bit_cast<float>(local[at + c]), expected[c], 2e-4, 2e-5);
    double plus = 0, minus = 0;
    for (unsigned c = 3; c < 7; ++c) {
      const double q = std::bit_cast<float>(local[at + c]);
      Require(std::isfinite(q), "finite blended quaternion");
      plus = std::max(plus, std::abs(q - expected[c]));
      minus = std::max(minus, std::abs(q + expected[c]));
    }
    Require(std::min(plus, minus) <= 2e-4 && !local[at + 10] && !local[at + 11],
            "additive orientation equivalence/flags");
    const float t = mask[j] * factor;
    if (t == 0) {
      const auto source = rawA;
      Require(std::equal(local.begin() + std::ptrdiff_t(at),
                         local.begin() + std::ptrdiff_t(at + 10),
                         source.begin() + std::ptrdiff_t(at)),
              "GPU endpoint bits preserved for every selected joint");
    }
  }
  Require(std::all_of(local.begin() + std::ptrdiff_t(4 + target.size() * 12), local.end(),
                      [](auto v) { return v == Sentinel; }),
          "blended inactive joints/canaries");
  animation::CharacterPoseRuntime runtime;
  Require(runtime.Bind(77, a.parents, a.inverse, a.root),
          "CPU hierarchy bind after independent blend");
  const auto cpu = runtime.Update(77, target, 0);
  Require(cpu.has_value(), "CPU hierarchy/normal oracle after blend");
  const auto palette = Read(d, mesh.PaletteBuffer(), rhi::skinning::InputWords + Guard);
  for (std::size_t j = 0; j < target.size(); ++j) {
    const auto at = 8 + j * 28;
    const auto &matrix = cpu->skinning_matrices[j];
    const auto normal = NormalMatrix(matrix);
    for (unsigned c = 0; c < 16; ++c)
      Near(std::bit_cast<float>(palette[at + c]), matrix[c]);
    for (unsigned c = 0; c < 9; ++c)
      Near(std::bit_cast<float>(palette[at + 16 + (c / 3) * 4 + c % 3]), normal[c]);
  }
  Require(std::all_of(palette.begin() + std::ptrdiff_t(8 + target.size() * 28),
                      palette.begin() + NEXORA_SKIN_VERTEX_OFFSET,
                      [](auto v) { return v == Sentinel; }) &&
              std::all_of(palette.begin() +
                              std::ptrdiff_t(NEXORA_SKIN_VERTEX_OFFSET + a.vertices.size() * 14),
                          palette.end(), [](auto v) { return v == Sentinel; }),
          "palette/vertex inactive regions and canaries");
  const auto output = Read(d, mesh.Buffer(), rhi::skinning::OutputWords + Guard);
  Require(output[0] == NEXORA_SKIN_OUTPUT_MAGIC && output[1] == a.vertices.size() &&
              output[2] == target.size() && !output[3],
          "actual five-stage final header");
  for (std::size_t n = 0; n < a.vertices.size(); ++n) {
    const auto oracle = Oracle(a.vertices[n], *cpu);
    const auto at = 4 + n * 8;
    for (unsigned c = 0; c < 3; ++c) {
      Near(std::bit_cast<float>(output[at + c]), oracle.position[c]);
      Near(std::bit_cast<float>(output[at + 3 + c]), oracle.normal[c]);
    }
    Require(output[at + 6] == oracle.flags && !output[at + 7],
            "deformed flags/reserved after masked blend");
  }
  Require(std::all_of(output.begin() + std::ptrdiff_t(4 + a.vertices.size() * 8), output.end(),
                      [](auto v) { return v == Sentinel; }),
          "final vertex inactive/canary words");
}
struct Raw final {
  rhi::Device &d;
  std::array<rhi::BufferHandle, 4> b{};
  std::vector<std::uint32_t> a, other, cfg;
  explicit Raw(rhi::Device &device, unsigned joints = 1, float factor = .5F)
      : d(device), a(rhi::pose_sampling::OutputWords), other(a.size()) {
    const std::vector<float> mask(joints, 1);
    const std::vector<animation::JointPose> reference(joints);
    const auto packet = PackAdditivePose(77, reference, mask, factor);
    Require(packet.has_value(), "raw config fixture");
    cfg.assign(packet->Words().begin(), packet->Words().end());
    a[0] = other[0] = NEXORA_POSE_OUTPUT_MAGIC;
    a[1] = other[1] = joints;
    a[2] = other[2] = 1;
    for (unsigned j = 0; j < joints; ++j) {
      const auto at = 4 + j * 12;
      a[at] = std::bit_cast<std::uint32_t>(1.F);
      other[at] = std::bit_cast<std::uint32_t>(4.F);
      a[at + 6] = std::bit_cast<std::uint32_t>(1.F);
      other[at + 3] = std::bit_cast<std::uint32_t>(-0.F);
      other[at + 6] = std::bit_cast<std::uint32_t>(-1.F);
      for (unsigned c = 7; c < 10; ++c) {
        a[at + c] = std::bit_cast<std::uint32_t>(1.F);
        other[at + c] = std::bit_cast<std::uint32_t>(2.F);
      }
    }
    for (unsigned n = 0; n < 4; ++n)
      b[n] = d.CreateBuffer({n == 3 ? std::uint64_t{NEXORA_POSE_ADDITIVE_INPUT_WORDS} * 4
                                    : rhi::pose_sampling::OutputBytes + Guard * 4,
                             "raw pose blend"});
    Upload();
    const std::vector<std::uint32_t> initial(rhi::pose_sampling::OutputWords + Guard, Sentinel);
    d.WriteBuffer(b[1], 0, std::as_bytes(std::span(initial)));
  }
  ~Raw() {
    d.WaitIdle();
    for (auto h : b)
      if (h.generation)
        d.DestroyBuffer(h);
  }
  void Upload() {
    d.WriteBuffer(b[0], 0, std::as_bytes(std::span(a)));
    d.WriteBuffer(b[2], 0, std::as_bytes(std::span(other)));
    d.WriteBuffer(b[3], 0, std::as_bytes(std::span(cfg)));
  }
  std::unique_ptr<rhi::CommandList> Bind(rhi::PipelineHandle p) {
    auto c = d.CreateCommandList(rhi::QueueType::Graphics);
    c->BindPipeline(p);
    for (unsigned n = 0; n < 4; ++n)
      c->BindStorageBuffer(n, b[n]);
    return c;
  }
  std::vector<std::uint32_t> Run(rhi::PipelineHandle p) {
    auto c = Bind(p);
    c->Dispatch(1);
    if (d.Capabilities().native_queue_handoffs_enabled) {
      const auto value = d.SubmitOwned(std::move(c));
      d.WaitForSubmission(value);
    } else {
      d.Submit(*c);
    }
    return Read(d, b[1], rhi::pose_sampling::OutputWords + Guard);
  }
};
void Native(bool owned = false, bool queues = false) {
#if defined(_WIN32)
  constexpr auto backend = rhi::Backend::Direct3D12;
#elif defined(__APPLE__)
  constexpr auto backend = rhi::Backend::Metal;
#else
  constexpr auto backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceCreationOptions options;
  options.enable_owned_deferred_submission = owned;
  if constexpr (backend == rhi::Backend::Direct3D12)
    options.d3d12_adapter_policy = rhi::D3D12AdapterPolicy::Software;
  auto device = test::CreateQueueDevice(backend, options, queues, 4);
  if (!device)
    return;
  auto &d = *device;
  const auto caps = d.Capabilities();
  Require(!caps.validation_only && (!RequireSoftware() || caps.software_device) &&
              caps.owned_deferred_submission_enabled == owned,
          "actual native capability");
  auto pass = std::make_unique<AnimatedSkinningPass>(d);
  PoseSamplingPass sampler(d);
  std::unique_ptr<AnimatedMesh> result;
  unsigned cases = 0;
  auto run = [&](const Source &a, const Source &b, std::span<const animation::JointPose> reference,
                 std::span<const float> mask, float factor) {
    auto mesh = PackAnimatedMesh(77, a.parents, a.inverse, a.vertices, a.root);
    auto base = PackPose(77, a.poses, 1.5), overlay = PackPose(77, b.poses, .5);
    auto config = PackAdditivePose(77, reference, mask, factor);
    Require(mesh && base && overlay && config, "typed additive packets");
    if (cases == 0) {
      const auto wrong = PackAdditivePose(78, reference, mask, factor);
      const auto before = d.Diagnostics().compute_dispatches;
      Reject([&] { (void)pass->DispatchAdditive(*mesh, *base, *overlay, *wrong); });
      auto moving = *config;
      auto ownedConfig = std::move(moving);
      Reject([&] { (void)pass->DispatchAdditive(*mesh, *base, *overlay, moving); });
      Require(!ownedConfig.Words().empty() && d.Diagnostics().compute_dispatches == before,
              "typed additive rejection before recording");
    }
    auto sampled = sampler.Dispatch(*base);
    d.WaitForSubmission(sampled->Submission());
    const auto raw = Read(d, sampled->Buffer(), rhi::pose_sampling::OutputWords + Guard);
    if (cases == 0) {
      const auto legacyConfig = PackPoseBlend(77, mask, 0);
      auto legacy = pass->DispatchBlended(*mesh, *base, *overlay, *legacyConfig);
      d.WaitForSubmission(legacy->Submission());
      const auto copied = Read(d, legacy->PoseBuffer(), rhi::pose_sampling::OutputWords + Guard);
      Require(legacy->Blend() && !legacy->Additive() &&
                  std::equal(raw.begin(), raw.begin() + 4 + mask.size() * 12, copied.begin()),
              "one pass retains independent legacy nlerp pipeline and endpoint bytes");
    }
    const auto before = d.Diagnostics();
    result = pass->DispatchAdditive(*mesh, *base, *overlay, *config);
    test::CheckComputeDispatch(d, before, queues);
    const auto after = d.Diagnostics();
    Require(after.compute_dispatches == before.compute_dispatches + 5 &&
                after.barriers >= before.barriers + 4 && after.readbacks == before.readbacks,
            "five GPU stages, four dependencies, no production readback");
    if (owned)
      Require(after.synchronous_submission_waits == before.synchronous_submission_waits &&
                  after.owned_deferred_submissions == before.owned_deferred_submissions + 1,
              "owned dispatch transfers one list without submit wait");
    Require(result->Additive() && !result->Blend() && result->Additive()->overlay_frame == .5 &&
                result->Additive()->factor == factor && result->Frame() == 1.5,
            "separate owning additive metadata");
    d.WaitForSubmission(result->Submission());
    Check(d, *result, a, b, reference, mask, factor, raw);
    ++cases;
  };
  for (unsigned joints : {1U, 65U, 256U}) {
    Source a(joints, joints == 256 ? 4096 : 65), b(joints, 1, false, true);
    const auto reference = b.poses.Sample(.25);
    Require(reference.has_value(), "authored reference");
    for (unsigned pattern = 0; pattern < 3; ++pattern)
      for (float factor : {0.F, .25F, .5F, .75F, 1.F}) {
        std::vector<float> mask(joints);
        for (unsigned j = 0; j < joints; ++j)
          mask[j] = pattern == 0 ? 0.F : pattern == 1 ? 1.F : float(j % 3) * .5F;
        run(a, b, *reference, mask, factor);
      }
  }
  Source deepA(64, 65, true), deepB(64, 1, true, true);
  const auto deepReference = deepB.poses.Sample(.25);
  Require(deepReference.has_value(), "deep reference");
  const std::vector<float> deepMask(64, .5F);
  run(deepA, deepB, *deepReference, deepMask, .75F);
  for (float angle :
       {3.13959265F, 3.14159265F, 3.14359265F, -3.14359265F, -3.14159265F, -3.13959265F}) {
    Source a(2, 65), b(2, 1);
    std::vector<animation::JointPose> base(8), overlay(8);
    for (unsigned j = 0; j < 8; ++j) {
      base[j].rotation = {0, 0, std::sin(.4F), std::cos(.4F)};
      overlay[j].rotation = {std::sin(angle * .5F), 0, 0, std::cos(angle * .5F)};
      overlay[j].translation = {.25F, -.5F, .75F};
      overlay[j].scale = {.8F, 1.2F, 1.5F};
    }
    Require(a.poses.Build(2, base) && b.poses.Build(2, overlay),
            "noncommuting principal-pi compressed samples");
    const std::vector<animation::JointPose> reference(2);
    const std::array<float, 2> mask{1, 1};
    for (float factor : {.25F, .75F})
      run(a, b, reference, mask, factor);
  }
  Require(cases == 58, "complete additive CPU oracle corpus");
  // A retained result survives all pass/source packets; the later GPU consumer uses its real fence.
  pass.reset();
  rhi::PipelineDescriptor desc{31, 32, rhi::TextureFormat::Rgba8Unorm, "raw additive",
                               rhi::PipelineType::Compute};
  desc.compute_shader = rhi::ComputeShaderVariant::PoseMaskedAdditive;
  auto pipeline = d.CreatePipeline(desc);
  {
    Raw consumer(d, 2, 0);
    auto c = d.CreateCommandList(rhi::QueueType::Graphics);
    c->TransitionBuffer(
        {result->PoseBuffer(), rhi::BufferAccess::StorageReadWrite, rhi::BufferAccess::ShaderRead});
    c->BindPipeline(pipeline);
    c->BindStorageBuffer(0, result->PoseBuffer());
    for (unsigned n = 1; n < 4; ++n)
      c->BindStorageBuffer(n, consumer.b[n]);
    c->Dispatch(2);
    const auto fence = owned ? d.SubmitOwned(std::move(c)) : d.Submit(*c);
    Require(!result->RetainUntil(0) && result->RetainUntil(fence) &&
                !result->RetainUntil(result->Submission()),
            "later consumer retirement fence");
    d.WaitForSubmission(fence);
    Require(result->Ready(), "retained actual GPU completion");
    const auto source = Read(d, result->PoseBuffer(), rhi::pose_sampling::OutputWords + Guard),
               copy = Read(d, consumer.b[1], rhi::pose_sampling::OutputWords + Guard);
    Require(std::equal(source.begin(), source.begin() + 4 + 2 * 12, copy.begin()),
            "real GPU zero-weight consumer copies additive bytes");
  }
  result.reset();
  d.CollectCompletedSubmissions();
  if (owned) {
    const auto diagnostics = d.Diagnostics();
    Require(diagnostics.owned_deferred_submissions == 118 &&
                diagnostics.owned_deferred_retirements == 118 &&
                diagnostics.owned_deferred_pending == 0 &&
                diagnostics.synchronous_submission_waits == 0,
            "all owned sampling/additive/consumer lists retire without submit waits");
    std::cout << "GPU_ADDITIVE_OWNED submissions=118 retired=118 pending=0 no_submit_wait=1 "
                 "oracle_guards=1\n";
  }
  unsigned guards = 0;
  for (unsigned invalid = 0; invalid < 9; ++invalid) {
    Raw raw(d);
    switch (invalid) {
    case 0:
      raw.cfg[0] = 0;
      break;
    case 1:
      raw.cfg[1] = 2;
      break;
    case 2:
      raw.cfg[2] = 257;
      break;
    case 3:
      raw.cfg[3]--;
      break;
    case 4:
      raw.cfg[4]--;
      break;
    case 5:
      raw.cfg[5] = 0x7fc00000U;
      break;
    case 6:
      raw.cfg[7] = 1;
      break;
    case 7:
      raw.cfg[5] = 0;
      raw.other[1] = 2;
      break;
    default:
      d.DestroyBuffer(raw.b[3]);
      raw.b[3] = d.CreateBuffer({rhi::pose_blend::InputBytes, "short additive config"});
      raw.cfg.resize(rhi::pose_blend::InputWords);
      break;
    }
    raw.Upload();
    if (invalid == 8) {
      Reject([&] { (void)raw.Run(pipeline); });
      ++guards;
      continue;
    }
    const auto out = raw.Run(pipeline);
    Require(!out[1] && out[3] == 1 &&
                std::all_of(out.begin() + 4, out.end(), [](auto v) { return v == Sentinel; }),
            "global config/actual extent refuses before indexing reference");
    ++guards;
  }
  for (unsigned invalid = 0; invalid < 9; ++invalid) {
    Raw raw(d);
    switch (invalid) {
    case 0:
      raw.cfg[8] = 0x7fc00000U;
      break;
    case 1:
      raw.cfg[8] = std::bit_cast<std::uint32_t>(1.01F);
      break;
    case 2:
      raw.other[14] = 2;
      break;
    case 3:
      raw.a[10] = 0;
      break;
    case 4:
      raw.cfg[15] = 0;
      break;
    case 5:
      raw.cfg[16] = 0;
      break;
    case 6:
      raw.a[4] = raw.other[4] = std::bit_cast<std::uint32_t>(1e6F);
      raw.cfg[9] = std::bit_cast<std::uint32_t>(-1e6F);
      break;
    case 7:
      raw.a[11] = raw.other[11] = std::bit_cast<std::uint32_t>(1e6F);
      raw.cfg[16] = std::bit_cast<std::uint32_t>(1e-6F);
      break;
    default:
      raw.cfg[8] = 0;
      raw.other[14] = 2;
      raw.cfg[15] = 0;
      break;
    }
    raw.Upload();
    const auto out = raw.Run(pipeline);
    Require(!out[3], "valid additive global shape");
    if (invalid < 8)
      Require(out[14] == 2 &&
                  std::all_of(out.begin() + 4, out.begin() + 14, [](auto v) { return v == 0; }),
              "contributing data or output overflow refuses joint");
    else
      Require(!out[14] && !out[15] &&
                  std::equal(out.begin() + 4, out.begin() + 14, raw.a.begin() + 4),
              "zero weight ignores inactive reference/overlay faults");
    Require(std::all_of(out.begin() + 16, out.end(), [](auto v) { return v == Sentinel; }),
            "inactive/canaries preserved");
    ++guards;
  }
  {
    Raw raw(d);
    const auto tiny = d.CreateBuffer({16, "tiny additive binding"});
    for (unsigned n = 0; n < 4; ++n) {
      auto c = raw.Bind(pipeline);
      c->BindStorageBuffer(n, tiny);
      Reject([&] { c->Dispatch(1); });
    }
    d.DestroyBuffer(tiny);
    auto c = raw.Bind(pipeline);
    c->BindStorageBuffer(2, raw.b[0]);
    Reject([&] { c->Dispatch(1); });
  }
  d.DestroyPipeline(pipeline);
  std::cout << "GPU_ADDITIVE_NATIVE backend=" << unsigned(backend)
            << " software=" << caps.software_device << " chain_cases=" << cases
            << " guard_cases=" << guards
            << " five_stage=1 endpoint_bits=1 principal_pi=1 cpu_vertices=1 gpu_consumer=1\n";
  if (queues)
    test::ReportQueueExecution(*device, 4);
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "--native")
      Native();
    else if (argc == 2 && std::string_view(argv[1]) == "--native-owned")
      Native(true);
    else if (argc == 2 && std::string_view(argv[1]) == "--native-queues")
      Native(true, true);
    else
      Portable();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
