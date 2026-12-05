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
std::vector<animation::JointPose> CpuBlend(const Source &a, const Source &b, double fa, double fb,
                                           std::span<const float> mask, float factor) {
  auto x = a.poses.Sample(fa), y = b.poses.Sample(fb);
  Require(x && y, "CPU compressed source samples");
  auto result = *x;
  for (std::size_t j = 0; j < result.size(); ++j) {
    const float t = mask[j] * factor;
    if (t == 0)
      continue;
    if (t == 1) {
      result[j] = (*y)[j];
      continue;
    }
    const auto &p = (*x)[j];
    const auto &q = (*y)[j];
    auto &r = result[j];
    auto mix = [&](float l, float h) { return float(double(l) * (1 - double(t)) + double(h) * t); };
    r.translation = {mix(p.translation.x, q.translation.x), mix(p.translation.y, q.translation.y),
                     mix(p.translation.z, q.translation.z)};
    r.scale = {mix(p.scale.x, q.scale.x), mix(p.scale.y, q.scale.y), mix(p.scale.z, q.scale.z)};
    const double dot = double(p.rotation.x) * q.rotation.x + double(p.rotation.y) * q.rotation.y +
                       double(p.rotation.z) * q.rotation.z + double(p.rotation.w) * q.rotation.w;
    const double sign = dot < 0 ? -1 : 1;
    const std::array<double, 4> rotation{
        double(p.rotation.x) * (1 - double(t)) + sign * q.rotation.x * t,
        double(p.rotation.y) * (1 - double(t)) + sign * q.rotation.y * t,
        double(p.rotation.z) * (1 - double(t)) + sign * q.rotation.z * t,
        double(p.rotation.w) * (1 - double(t)) + sign * q.rotation.w * t};
    const double norm =
        std::hypot(std::hypot(rotation[0], rotation[1]), std::hypot(rotation[2], rotation[3]));
    r.rotation = {float(rotation[0] / norm), float(rotation[1] / norm), float(rotation[2] / norm),
                  float(rotation[3] / norm)};
  }
  return result;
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
  std::vector<float> masks{0, .5F, 1};
  auto blend = PackPoseBlend(77, masks, .75F);
  Require(blend.has_value(), "pack finite factor and joint masks");
  const auto saved = std::vector<std::uint32_t>(blend->Words().begin(), blend->Words().end());
  Require(saved.size() == rhi::pose_blend::InputWords && saved[0] == NEXORA_POSE_BLEND_MAGIC &&
              saved[1] == 1 && saved[2] == 3 && saved[3] == rhi::pose_blend::InputWords &&
              saved[4] == rhi::pose_sampling::OutputWords && !saved[6] && !saved[7],
          "bounded versioned config");
  Require(std::bit_cast<float>(saved[5]) == .75F && !saved[8] &&
              std::bit_cast<float>(saved[9]) == .5F && std::bit_cast<float>(saved[10]) == 1 &&
              std::all_of(saved.begin() + 11, saved.end(), [](auto v) { return v == 0; }),
          "own exact masks/factor and inactive zeros");
  auto copy = *blend;
  auto moved = std::move(*blend);
  masks.clear();
  blend.reset();
  Require(std::equal(saved.begin(), saved.end(), copy.Words().begin()) &&
              std::equal(saved.begin(), saved.end(), moved.Words().begin()),
          "source release/copy/move ownership");
  masks.assign(256, 1);
  Require(PackPoseBlend(77, masks).has_value(), "maximum256 joints");
  masks.push_back(1);
  Require(!PackPoseBlend(77, masks), "cap257 refuses");
  masks = {1};
  Require(!PackPoseBlend(0, masks) && !PackPoseBlend(77, {}), "identity/empty admission");
  for (float value : {-1.F, 1.01F, std::numeric_limits<float>::quiet_NaN(),
                      std::numeric_limits<float>::infinity()}) {
    Require(!PackPoseBlend(77, masks, value), "invalid factor refuses atomically");
    const std::array bad{value};
    Require(!PackPoseBlend(77, bad), "invalid joint mask refuses");
  }
  const std::array zero{-0.F};
  auto canonical = PackPoseBlend(77, zero, -0.F);
  Require(canonical && !canonical->Words()[5] && !canonical->Words()[8],
          "signed zero canonicalization");
  auto validation = rhi::CreateValidationDevice();
  rhi::PipelineDescriptor desc{1, 2, rhi::TextureFormat::Rgba8Unorm, "blend",
                               rhi::PipelineType::Compute};
  desc.compute_shader = rhi::ComputeShaderVariant::PoseMaskedBlend;
  Require(rhi::EffectivePipelineRequirements(desc).minimum_dxil_shader_model ==
              rhi::FeatureVersion{},
          "baseline masked blend recipe");
  Reject([&] { (void)validation->CreatePipeline(desc); });
  std::cout
      << "GPU_BLEND_PACKET mask256=1 factor=1 owning=1 bounds=1 baseline=1 validation_refuses=1\n";
}
void Check(rhi::Device &d, const AnimatedMesh &mesh, const Source &a, const Source &b,
           std::span<const float> mask, float factor, std::span<const std::uint32_t> rawA,
           std::span<const std::uint32_t> rawB) {
  const auto target = CpuBlend(a, b, 1.5, .5, mask, factor);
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
            "nlerp orientation equivalence/flags");
    const float t = mask[j] * factor;
    if (t == 0 || t == 1) {
      const auto source = t == 0 ? rawA : rawB;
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
    const auto packet = PackPoseBlend(77, mask, factor);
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
      b[n] = d.CreateBuffer(
          {n == 3 ? rhi::pose_blend::InputBytes : rhi::pose_sampling::OutputBytes + Guard * 4,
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
    d.Submit(*c);
    return Read(d, b[1], rhi::pose_sampling::OutputWords + Guard);
  }
};
void Native() {
#if defined(_WIN32)
  constexpr auto backend = rhi::Backend::Direct3D12;
#elif defined(__APPLE__)
  constexpr auto backend = rhi::Backend::Metal;
#else
  constexpr auto backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceCreationOptions options;
  if constexpr (backend == rhi::Backend::Direct3D12)
    options.d3d12_adapter_policy = rhi::D3D12AdapterPolicy::Software;
  auto device = rhi::CreateDeviceWithOptions(backend, options);
  auto &d = *device;
  const auto caps = d.Capabilities();
  Require(!caps.validation_only && (!RequireSoftware() || caps.software_device),
          "actual software native compute");
  auto pass = std::make_unique<AnimatedSkinningPass>(d);
  PoseSamplingPass sampler(d);
  std::unique_ptr<AnimatedMesh> result;
  unsigned cases = 0;
  for (unsigned joints : {1U, 65U, 256U}) {
    Source a(joints, joints == 256 ? 4096 : 65), b(joints, 1, false, true);
    const auto mesh = PackAnimatedMesh(77, a.parents, a.inverse, a.vertices, a.root);
    const auto primary = PackPose(77, a.poses, 1.5), secondary = PackPose(77, b.poses, .5);
    Require(mesh && primary && secondary, "own two compressed clips");
    auto sampledA = sampler.Dispatch(*primary), sampledB = sampler.Dispatch(*secondary);
    const auto rawA = Read(d, sampledA->Buffer(), rhi::pose_sampling::OutputWords + Guard),
               rawB = Read(d, sampledB->Buffer(), rhi::pose_sampling::OutputWords + Guard);
    for (unsigned pattern = 0; pattern < 3; ++pattern)
      for (float factor : {0.F, .25F, .5F, .75F, 1.F}) {
        std::vector<float> mask(joints);
        for (unsigned j = 0; j < joints; ++j)
          mask[j] = pattern == 0 ? 0.F : pattern == 1 ? 1.F : float(j % 3) * .5F;
        const auto blend = PackPoseBlend(77, mask, factor);
        Require(blend.has_value(), "mask packet");
        const auto before = d.Diagnostics();
        result = pass->DispatchBlended(*mesh, *primary, *secondary, *blend);
        const auto after = d.Diagnostics();
        Require(after.compute_dispatches == before.compute_dispatches + 5 &&
                    after.barriers >= before.barriers + 4 && after.readbacks == before.readbacks,
                "five actual GPU stages/four dependencies without production readback");
        Require(result->Frame() == 1.5 && result->Blend() &&
                    result->Blend()->secondary_frame == .5 && result->Blend()->factor == factor,
                "own dual-frame metadata");
        Check(d, *result, a, b, mask, factor, rawA, rawB);
        ++cases;
      }
  }
  Source a(64, 65, true), b(64, 1, true, true);
  auto mesh = PackAnimatedMesh(77, a.parents, a.inverse, a.vertices, a.root);
  auto primary = PackPose(77, a.poses, 1.5), secondary = PackPose(77, b.poses, .5);
  std::vector<float> mask(64);
  for (unsigned j = 0; j < 64; ++j)
    mask[j] = float(j % 3) * .5F;
  auto blend = PackPoseBlend(77, mask, .75F);
  auto sampledA = sampler.Dispatch(*primary), sampledB = sampler.Dispatch(*secondary);
  const auto rawA = Read(d, sampledA->Buffer(), rhi::pose_sampling::OutputWords + Guard),
             rawB = Read(d, sampledB->Buffer(), rhi::pose_sampling::OutputWords + Guard);
  const auto deep_before = d.Diagnostics();
  result = pass->DispatchBlended(*mesh, *primary, *secondary, *blend);
  const auto deep_after = d.Diagnostics();
  Require(deep_after.compute_dispatches == deep_before.compute_dispatches + 5 &&
              deep_after.barriers >= deep_before.barriers + 4 &&
              deep_after.readbacks == deep_before.readbacks,
          "deep hierarchy preserves five-stage GPU-only execution");
  Check(d, *result, a, b, mask, .75F, rawA, rawB);
  ++cases;
  const auto wrong = PackPoseBlend(78, mask, .5F);
  Reject([&] { (void)pass->DispatchBlended(*mesh, *primary, *secondary, *wrong); });
  const std::array<float, 1> one{1};
  const auto small = PackPoseBlend(77, one);
  Reject([&] { (void)pass->DispatchBlended(*mesh, *primary, *secondary, *small); });
  auto moved = std::move(*blend);
  Require(!moved.Words().empty(), "moved mask owns words");
  Reject([&] { (void)pass->DispatchBlended(*mesh, *primary, *secondary, *blend); });
  const auto other_identity = PackPose(78, b.poses, .5);
  Reject([&] { (void)pass->DispatchBlended(*mesh, *primary, *other_identity, moved); });
  const auto single_before = d.Diagnostics();
  const auto single = pass->Dispatch(*mesh, *primary);
  const auto single_after = d.Diagnostics();
  Require(single_after.compute_dispatches == single_before.compute_dispatches + 3 &&
              single_after.barriers >= single_before.barriers + 2 &&
              single_after.readbacks == single_before.readbacks,
          "single-clip path retains its original three stages");
  Require(!single->Blend(), "single-clip metadata/dispatch remains independent");
  primary.reset();
  secondary.reset();
  blend.reset();
  mesh.reset();
  pass.reset();
  Check(d, *result, a, b, mask, .75F, rawA, rawB);
  rhi::PipelineDescriptor desc{31, 32, rhi::TextureFormat::Rgba8Unorm, "raw masked pose",
                               rhi::PipelineType::Compute};
  desc.compute_shader = rhi::ComputeShaderVariant::PoseMaskedBlend;
  const auto pipeline = d.CreatePipeline(desc);
  {
    Raw consumer(d, 64, 0);
    auto c = d.CreateCommandList(rhi::QueueType::Graphics);
    c->TransitionBuffer(
        {result->PoseBuffer(), rhi::BufferAccess::StorageReadWrite, rhi::BufferAccess::ShaderRead});
    c->BindPipeline(pipeline);
    c->BindStorageBuffer(0, result->PoseBuffer());
    for (unsigned n = 1; n < 4; ++n)
      c->BindStorageBuffer(n, consumer.b[n]);
    c->Dispatch(64);
    const auto fence = d.Submit(*c);
    Require(!result->RetainUntil(0) && result->RetainUntil(fence) &&
                !result->RetainUntil(result->Submission()) && result->Ready(),
            "actual later blended-pose GPU consumer and fence retention");
    const auto source = Read(d, result->PoseBuffer(), rhi::pose_sampling::OutputWords + Guard),
               copy = Read(d, consumer.b[1], rhi::pose_sampling::OutputWords + Guard);
    Require(std::equal(source.begin(), source.begin() + 4 + 64 * 12, copy.begin()),
            "actual later GPU endpoint consumer preserves blended bytes");
  }
  unsigned guards = 0;
  for (unsigned invalid = 0; invalid < 8; ++invalid) {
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
    default:
      raw.cfg[5] = 0;
      raw.other[1] = 2;
      break;
    }
    raw.Upload();
    const auto out = raw.Run(pipeline);
    Require(out[0] == NEXORA_POSE_OUTPUT_MAGIC && !out[1] && out[3] == 1 &&
                std::all_of(out.begin() + 4, out.end(), [](auto v) { return v == Sentinel; }),
            "malformed global config/source shape refuses even at zero factor");
    ++guards;
  }
  for (unsigned invalid = 0; invalid < 6; ++invalid) {
    Raw raw(d);
    if (invalid == 0)
      raw.cfg[8] = 0x7fc00000U;
    if (invalid == 1)
      raw.cfg[8] = std::bit_cast<std::uint32_t>(1.01F);
    if (invalid == 2)
      raw.other[14] = 2;
    if (invalid == 3)
      for (unsigned n = 7; n < 11; ++n)
        raw.a[n] = 0;
    if (invalid == 4) {
      raw.cfg[8] = 0;
      raw.other[14] = 2;
    }
    if (invalid == 5) {
      raw.cfg[5] = std::bit_cast<std::uint32_t>(1.F);
      raw.a[14] = 2;
    }
    raw.Upload();
    const auto out = raw.Run(pipeline);
    Require(!out[3], "valid global source shape");
    if (invalid < 4)
      Require(out[14] == 2 &&
                  std::all_of(out.begin() + 4, out.begin() + 14, [](auto v) { return v == 0; }),
              "bad contributing mask/quaternion/flags refuses");
    else {
      const auto &expected = invalid == 4 ? raw.a : raw.other;
      Require(!out[14] && !out[15] &&
                  std::equal(out.begin() + 4, out.begin() + 14, expected.begin() + 4),
              "exact selected endpoint ignores inactive per-joint failure");
    }
    Require(std::all_of(out.begin() + 16, out.end(), [](auto v) { return v == Sentinel; }),
            "raw local inactive/canary preserved");
    ++guards;
  }
  {
    Raw raw(d);
    const auto out = raw.Run(pipeline);
    Near(std::bit_cast<float>(out[4]), 2.5, 1e-6, 1e-6);
    Near(std::bit_cast<float>(out[10]), 1, 1e-6, 1e-6);
    Near(std::bit_cast<float>(out[11]), 1.5, 1e-6, 1e-6);
    Require(!out[14], "exact antipodal quaternion nlerp avoids cancellation");
    ++guards;
  }
  {
    Raw raw(d);
    const auto tiny = d.CreateBuffer({16, "undersized blend binding"});
    for (unsigned n = 0; n < 4; ++n) {
      auto c = raw.Bind(pipeline);
      c->BindStorageBuffer(n, tiny);
      Reject([&] { c->Dispatch(1); });
    }
    d.DestroyBuffer(tiny);
    for (auto shape : std::array<std::array<std::uint32_t, 3>, 4>{
             {{0, 1, 1}, {257, 1, 1}, {1, 2, 1}, {1, 1, 2}}}) {
      auto c = raw.Bind(pipeline);
      Reject([&] { c->Dispatch(shape[0], shape[1], shape[2]); });
    }
    auto c = raw.Bind(pipeline);
    c->BindStorageBuffer(2, raw.b[0]);
    Reject([&] { c->Dispatch(1); });
  }
  {
    Raw raw(d);
    auto c = d.CreateCommandList(rhi::QueueType::Graphics);
    c->BindPipeline(pipeline);
    for (unsigned n = 0; n < 3; ++n)
      c->BindStorageBuffer(n, raw.b[n]);
    Reject([&] { c->Dispatch(1); });
  }
  {
    Raw raw(d);
    auto c = raw.Bind(pipeline);
    c->Dispatch(1);
    raw.Upload();
    Reject([&] { d.Submit(*c); });
  }
  {
    Raw raw(d);
    auto c = raw.Bind(pipeline);
    c->Dispatch(1);
    const auto old = raw.b[3];
    d.DestroyBuffer(old);
    raw.b[3] = d.CreateBuffer({rhi::pose_blend::InputBytes, "recreated config"});
    Require(old.index == raw.b[3].index && old.generation != raw.b[3].generation,
            "actual config handle recreation");
    Reject([&] { d.Submit(*c); });
  }
  d.DestroyPipeline(pipeline);
  const auto diag = d.Diagnostics();
  std::cout << "GPU_BLEND_NATIVE backend=" << unsigned(backend)
            << " software=" << caps.software_device << " chain_cases=" << cases
            << " guard_cases=" << guards << " dispatches=" << diag.compute_dispatches
            << " five_stage=1 endpoint_bits=1 gpu_consumer=1\n";
}
} // namespace
int main(int argc, char **argv) {
  try {
    if (argc == 2 && std::string_view(argv[1]) == "--native")
      Native();
    else
      Portable();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
  return 0;
}
