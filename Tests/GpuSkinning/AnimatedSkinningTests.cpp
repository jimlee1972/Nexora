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
  Source(unsigned joints, unsigned count, bool deep = false)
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
std::vector<std::uint32_t> Copy(const PackedAnimatedMesh &p) {
  return {p.Words().begin(), p.Words().end()};
}
void Portable() {
  Source s(3, 65);
  auto packet = PackAnimatedMesh(77, s.parents, s.inverse, s.vertices, s.root);
  Require(packet.has_value(), "pack static skeleton mesh");
  const auto saved = Copy(*packet);
  Require(saved.size() == rhi::pose_palette::InputWords && saved[0] == NEXORA_PALETTE_INPUT_MAGIC &&
              saved[1] == 1 && saved[2] == 3 && saved[3] == 65 && !saved[7] && !saved[11],
          "bounded static header");
  Require(saved[12] == UINT32_MAX && saved[32] == 0 && saved[52] == 0,
          "topological parents encoded");
  const auto at = NEXORA_PALETTE_VERTEX_OFFSET;
  Require(std::abs(std::bit_cast<float>(saved[at + 3]) - 1.F / 3) < 1e-6F &&
              std::abs(std::bit_cast<float>(saved[at + 4]) - 2.F / 3) < 1e-6F,
          "actual normalized source normal");
  auto copy = *packet;
  auto moved = std::move(*packet);
  s.vertices.clear();
  s.inverse.clear();
  s.parents.clear();
  packet.reset();
  Require(Copy(copy) == saved && Copy(moved) == saved, "own static inputs survive release/move");
  s = Source(256, 4096);
  Require(PackAnimatedMesh(77, s.parents, s.inverse, s.vertices, s.root).has_value(),
          "maximum capacities");
  Source deepest(64, 1, true);
  Require(PackAnimatedMesh(77, deepest.parents, deepest.inverse, deepest.vertices).has_value(),
          "depth64 valid");
  Source tooDeep(65, 1, true);
  Require(!PackAnimatedMesh(77, tooDeep.parents, tooDeep.inverse, tooDeep.vertices),
          "depth65 refuses before GPU");
  auto bad = [&] {
    Require(!PackAnimatedMesh(77, s.parents, s.inverse, s.vertices, s.root),
            "invalid source refuses atomically");
    Require(Copy(copy) == saved, "old packet preserved");
  };
  Require(!PackAnimatedMesh(0, s.parents, s.inverse, s.vertices) &&
              !PackAnimatedMesh(77, {}, s.inverse, s.vertices),
          "nonzero identities and count");
  s.parents[0] = 0;
  bad();
  s = Source(3, 1);
  s.parents[1] = 1;
  bad();
  s = Source(3, 1);
  s.parents[2] = -1;
  bad();
  s = Source(3, 1);
  s.inverse.pop_back();
  bad();
  s = Source(3, 1);
  s.inverse[0](3, 0) = 1;
  bad();
  s = Source(3, 1);
  s.inverse[0](0, 0) = 0;
  bad();
  s = Source(3, 1);
  s.inverse[0](0, 0) = 1000001;
  bad();
  s = Source(3, 1);
  s.root.x = std::numeric_limits<float>::quiet_NaN();
  bad();
  s = Source(3, 1);
  s.vertices[0].weights = {0, 0, 0, 0};
  bad();
  s = Source(3, 1);
  s.vertices[0].joints[0] = 3;
  bad();
  s = Source(3, 1);
  s.vertices.clear();
  bad();
  auto validation = rhi::CreateValidationDevice();
  Reject([&] { AnimatedSkinningPass pass(*validation); });
  rhi::PipelineDescriptor desc{1, 2, rhi::TextureFormat::Rgba8Unorm, "palette",
                               rhi::PipelineType::Compute};
  desc.compute_shader = rhi::ComputeShaderVariant::PoseHierarchyPalette;
  Require(rhi::EffectivePipelineRequirements(desc).minimum_dxil_shader_model ==
              rhi::FeatureVersion{},
          "baseline recipe");
  Reject([&] { (void)validation->CreatePipeline(desc); });
  std::cout << "GPU_ANIMATED_PACKET topology=1 depth64=1 inverse_bind=1 vertices=1 owning=1 "
               "validation_refuses=1\n";
}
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
void Near(float actual, double expected) {
  Require(std::isfinite(actual) &&
              std::abs(double(actual) - expected) <= 2e-3 + std::abs(expected) * 2e-4,
          "GPU chain differs from independent CPU hierarchy/skinning oracle");
}
std::vector<std::uint32_t> Read(rhi::Device &d, rhi::BufferHandle h, std::size_t words) {
  std::vector<std::uint32_t> result(words);
  d.ReadBufferForTesting(h, 0, std::as_writable_bytes(std::span(result)));
  return result;
}
void CheckOutput(rhi::Device &d, rhi::BufferHandle buffer, const Source &s, double frame) {
  const auto cpu = s.Cpu(frame);
  const auto words = Read(d, buffer, rhi::skinning::OutputWords + Guard);
  Require(words[0] == NEXORA_SKIN_OUTPUT_MAGIC && words[1] == s.vertices.size() &&
              words[2] == s.parents.size() && words[3] == 0,
          "actual chained skinning output header");
  for (std::size_t n = 0; n < s.vertices.size(); ++n) {
    const auto oracle = Oracle(s.vertices[n], cpu);
    const auto at = 4 + n * 8;
    for (unsigned c = 0; c < 3; ++c) {
      Near(std::bit_cast<float>(words[at + c]), oracle.position[c]);
      Near(std::bit_cast<float>(words[at + 3 + c]), oracle.normal[c]);
    }
    Require(words[at + 6] == oracle.flags && words[at + 7] == 0, "deformation flags/reserved");
  }
  Require(std::all_of(words.begin() + std::ptrdiff_t(4 + s.vertices.size() * 8), words.end(),
                      [](auto v) { return v == Sentinel; }),
          "inactive vertices and skinning canaries");
}
void Check(rhi::Device &d, const AnimatedMesh &mesh, const Source &s, double frame) {
  CheckOutput(d, mesh.Buffer(), s, frame);
  const auto cpu = s.Cpu(frame);
  const auto words = Read(d, mesh.PaletteBuffer(), rhi::skinning::InputWords + Guard);
  Require(words[0] == NEXORA_SKIN_INPUT_MAGIC && words[2] == s.vertices.size() &&
              words[3] == s.parents.size(),
          "actual GPU hierarchy palette header");
  for (std::size_t j = 0; j < s.parents.size(); ++j) {
    const auto at = 8 + j * 28;
    const auto &m = cpu.skinning_matrices[j];
    const auto normal = NormalMatrix(m);
    for (unsigned c = 0; c < 16; ++c)
      Near(std::bit_cast<float>(words[at + c]), m[c]);
    for (unsigned c = 0; c < 9; ++c)
      Near(std::bit_cast<float>(words[at + 16 + (c / 3) * 4 + c % 3]), normal[c]);
    Require(words[at + 19] == 0 && words[at + 23] == 0 && words[at + 27] == 0,
            "GPU normal rows padded");
  }
  Require(std::all_of(words.begin() + std::ptrdiff_t(8 + s.parents.size() * 28),
                      words.begin() + NEXORA_SKIN_VERTEX_OFFSET,
                      [](auto v) { return v == Sentinel; }),
          "inactive palette untouched");
  Require(std::all_of(words.begin() +
                          std::ptrdiff_t(NEXORA_SKIN_VERTEX_OFFSET + s.vertices.size() * 14),
                      words.end(), [](auto v) { return v == Sentinel; }),
          "inactive uploaded vertices and palette canaries");
  const auto pose = Read(d, mesh.PoseBuffer(), rhi::pose_sampling::OutputWords + Guard);
  Require(pose[0] == NEXORA_POSE_OUTPUT_MAGIC && pose[1] == s.parents.size() && pose[3] == 0,
          "actual initial GPU sampling stage");
  Require(std::all_of(pose.begin() + std::ptrdiff_t(4 + s.parents.size() * 12), pose.end(),
                      [](auto v) { return v == Sentinel; }),
          "local pose inactive/canary preserved through chain");
}
struct Raw final {
  rhi::Device &d;
  std::array<rhi::BufferHandle, 6> b{};
  Raw(rhi::Device &device, const Source &s) : d(device) {
    const auto packet = PackAnimatedMesh(77, s.parents, s.inverse, s.vertices, s.root);
    Require(packet.has_value(), "raw base packet");
    const std::array<std::uint64_t, 6> sizes{rhi::pose_palette::InputBytes,
                                             rhi::skinning::InputBytes + Guard * 4,
                                             rhi::pose_sampling::OutputBytes,
                                             rhi::skinning::OutputBytes + Guard * 4,
                                             16,
                                             16};
    for (unsigned n = 0; n < 6; ++n)
      b[n] = d.CreateBuffer({sizes[n], "raw animated stage"});
    d.WriteBuffer(b[0], 0, std::as_bytes(packet->Words()));
    for (unsigned n : {1U, 3U}) {
      const std::vector<std::uint32_t> initial(std::size_t(sizes[n] / 4), Sentinel);
      d.WriteBuffer(b[n], 0, std::as_bytes(std::span(initial)));
    }
    std::vector<std::uint32_t> pose(rhi::pose_sampling::OutputWords);
    pose[0] = NEXORA_POSE_OUTPUT_MAGIC;
    pose[1] = std::uint32_t(s.parents.size());
    pose[2] = 1;
    const auto sampled = s.poses.Sample(.5);
    Require(sampled.has_value(), "raw shader input fixture");
    for (std::size_t j = 0; j < sampled->size(); ++j) {
      const auto &p = (*sampled)[j];
      const std::array values{p.translation.x, p.translation.y, p.translation.z, p.rotation.x,
                              p.rotation.y,    p.rotation.z,    p.rotation.w,    p.scale.x,
                              p.scale.y,       p.scale.z};
      for (unsigned c = 0; c < 10; ++c)
        pose[4 + j * 12 + c] = std::bit_cast<std::uint32_t>(values[c]);
    }
    d.WriteBuffer(b[2], 0, std::as_bytes(std::span(pose)));
  }
  ~Raw() {
    d.WaitIdle();
    for (auto h : b)
      if (h.generation)
        d.DestroyBuffer(h);
  }
  std::unique_ptr<rhi::CommandList> Bind(rhi::PipelineHandle pipeline) {
    auto c = d.CreateCommandList(rhi::QueueType::Graphics);
    c->BindPipeline(pipeline);
    for (unsigned n = 0; n < 4; ++n)
      c->BindStorageBuffer(n, b[n < 3 ? n : 4]);
    return c;
  }
  void Run(rhi::PipelineHandle palette, rhi::PipelineHandle skin, unsigned joints) {
    auto c = Bind(palette);
    c->Dispatch(joints);
    c->TransitionBuffer({b[1], rhi::BufferAccess::StorageReadWrite, rhi::BufferAccess::ShaderRead});
    c->BindPipeline(skin);
    c->BindStorageBuffer(0, b[1]);
    c->BindStorageBuffer(1, b[3]);
    c->BindStorageBuffer(2, b[4]);
    c->BindStorageBuffer(3, b[5]);
    c->Dispatch(1);
    d.Submit(*c);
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
  std::unique_ptr<AnimatedMesh> result;
  unsigned cases = 0;
  for (unsigned joints : {1U, 3U, 65U, 256U})
    for (unsigned vertices : {1U, 65U, 4096U})
      for (double frame : {0., .5, 1.5, 3.}) {
        Source s(joints, vertices);
        auto mesh = PackAnimatedMesh(77, s.parents, s.inverse, s.vertices, s.root);
        auto pose = PackPose(77, s.poses, frame);
        Require(mesh && pose, "typed chain inputs");
        const auto before = d.Diagnostics();
        result = pass->Dispatch(*mesh, *pose);
        const auto after = d.Diagnostics();
        Require(after.compute_dispatches == before.compute_dispatches + 3 &&
                    after.barriers >= before.barriers + 2 && after.readbacks == before.readbacks,
                "three actual compute stages and explicit barriers without production readback");
        Check(d, *result, s, frame);
        ++cases;
      }
  Source deep(64, 65, true);
  auto mesh = PackAnimatedMesh(77, deep.parents, deep.inverse, deep.vertices, deep.root);
  auto pose = PackPose(77, deep.poses, 1.5);
  result = pass->Dispatch(*mesh, *pose);
  Check(d, *result, deep, 1.5);
  ++cases;
  auto mismatch = PackPose(78, deep.poses, 1.5);
  Reject([&] { (void)pass->Dispatch(*mesh, *mismatch); });
  auto moved = std::move(*mesh);
  Require(!moved.Words().empty(), "moved packet owns bytes");
  Reject([&] { (void)pass->Dispatch(*mesh, *pose); });
  auto moved_pose = std::move(*pose);
  Require(!moved_pose.Words().empty(), "moved pose owns bytes");
  Reject([&] { (void)pass->Dispatch(moved, *pose); });
  mesh.reset();
  pose.reset();
  pass.reset();
  Check(d, *result, deep, 1.5);
  rhi::PipelineDescriptor desc{31, 32, rhi::TextureFormat::Rgba8Unorm, "raw palette",
                               rhi::PipelineType::Compute};
  desc.compute_shader = rhi::ComputeShaderVariant::PoseHierarchyPalette;
  const auto palette = d.CreatePipeline(desc);
  desc.layout_hash = 33;
  desc.shader_hash = 34;
  desc.compute_shader = rhi::ComputeShaderVariant::LinearBlendSkinning;
  const auto skin = d.CreatePipeline(desc);
  {
    Raw consumer(d, deep);
    auto c = d.CreateCommandList(rhi::QueueType::Graphics);
    c->TransitionBuffer({result->PaletteBuffer(), rhi::BufferAccess::StorageReadWrite,
                         rhi::BufferAccess::ShaderRead});
    c->BindPipeline(skin);
    c->BindStorageBuffer(0, result->PaletteBuffer());
    c->BindStorageBuffer(1, consumer.b[3]);
    c->BindStorageBuffer(2, consumer.b[4]);
    c->BindStorageBuffer(3, consumer.b[5]);
    c->Dispatch(result->VertexCount());
    const auto value = d.Submit(*c);
    Require(!result->RetainUntil(0) && result->RetainUntil(value) &&
                !result->RetainUntil(result->Submission()) && result->Ready(),
            "actual later GPU consumer retention after owner pass release");
    CheckOutput(d, consumer.b[3], deep, 1.5);
  }
  unsigned guards = 0;
  Source base(2, 1);
  base.vertices[0].joints = {1, 1, 1, 1};
  for (unsigned invalid = 0; invalid < 8; ++invalid) {
    Raw raw(d, base);
    const auto packet = PackAnimatedMesh(77, base.parents, base.inverse, base.vertices, base.root);
    auto data = Copy(*packet);
    switch (invalid) {
    case 0:
      data[0] = 0;
      break;
    case 1:
      data[1] = 2;
      break;
    case 2:
      data[2] = 257;
      break;
    case 3:
      data[3] = 4097;
      break;
    case 4:
      data[4]--;
      break;
    case 5:
      data[8] = 0x7fc00000U;
      break;
    case 6:
      data[7] = 1;
      break;
    default: {
      const std::uint32_t wrong = 1;
      d.WriteBuffer(raw.b[2], 4, std::as_bytes(std::span(&wrong, 1)));
    } break;
    }
    d.WriteBuffer(raw.b[0], 0, std::as_bytes(std::span(data)));
    raw.Run(palette, skin, 2);
    const auto out = Read(d, raw.b[3], rhi::skinning::OutputWords + Guard);
    Require(out[0] == NEXORA_SKIN_OUTPUT_MAGIC && !out[1] && out[3] == 1 &&
                std::all_of(out.begin() + 4, out.end(), [](auto v) { return v == Sentinel; }),
            "invalid global palette/pose header fails closed downstream");
    ++guards;
  }
  for (unsigned invalid = 0; invalid < 4; ++invalid) {
    Raw raw(d, base);
    const auto packet = PackAnimatedMesh(77, base.parents, base.inverse, base.vertices, base.root);
    auto data = Copy(*packet);
    const auto joint = NEXORA_PALETTE_HEADER_WORDS + NEXORA_PALETTE_JOINT_WORDS;
    if (invalid == 0)
      data[joint] = 1;
    if (invalid == 1) {
      const std::uint32_t flags = 2;
      d.WriteBuffer(raw.b[2], (4 + 12 + 10) * 4, std::as_bytes(std::span(&flags, 1)));
    }
    if (invalid == 2)
      data[joint + 4] = 0x7fc00000U;
    if (invalid == 3)
      data[joint + 4] = 0;
    d.WriteBuffer(raw.b[0], 0, std::as_bytes(std::span(data)));
    raw.Run(palette, skin, 2);
    const auto out = Read(d, raw.b[3], rhi::skinning::OutputWords + Guard);
    Require(out[3] == 0 && out[10] == 2 && out[11] == 0 &&
                std::all_of(out.begin() + 4, out.begin() + 10, [](auto v) { return v == 0; }) &&
                std::all_of(out.begin() + 12, out.end(), [](auto v) { return v == Sentinel; }),
            "raw parent/pose/inverse failure propagates to vertex flags2");
    ++guards;
  }
  {
    Source s(65, 1);
    for (unsigned j = 1; j < 65; ++j)
      s.parents[j] = std::int32_t((j - 1) / 2);
    s.vertices[0].joints = {64, 64, 64, 64};
    Raw raw(d, s);
    auto data = Copy(*PackAnimatedMesh(77, s.parents, s.inverse, s.vertices, s.root));
    for (unsigned j = 1; j < 65; ++j)
      data[NEXORA_PALETTE_HEADER_WORDS + j * NEXORA_PALETTE_JOINT_WORDS] = j - 1;
    d.WriteBuffer(raw.b[0], 0, std::as_bytes(std::span(data)));
    raw.Run(palette, skin, 65);
    const auto out = Read(d, raw.b[3], rhi::skinning::OutputWords + Guard);
    Require(out[10] == 2, "raw hierarchy depth65 terminates and refuses");
    ++guards;
  }
  {
    Raw raw(d, base);
    const auto tiny = d.CreateBuffer({16, "undersized palette binding"});
    for (unsigned n = 0; n < 3; ++n) {
      auto c = raw.Bind(palette);
      c->BindStorageBuffer(n, tiny);
      Reject([&] { c->Dispatch(2); });
    }
    d.DestroyBuffer(tiny);
    for (auto shape : std::array<std::array<std::uint32_t, 3>, 4>{
             {{0, 1, 1}, {4097, 1, 1}, {1, 2, 1}, {1, 1, 2}}}) {
      auto c = raw.Bind(palette);
      Reject([&] { c->Dispatch(shape[0], shape[1], shape[2]); });
    }
    auto c = raw.Bind(palette);
    c->BindStorageBuffer(3, raw.b[2]);
    Reject([&] { c->Dispatch(2); });
  }
  {
    Raw raw(d, base);
    auto c = d.CreateCommandList(rhi::QueueType::Graphics);
    c->BindPipeline(palette);
    for (unsigned n = 0; n < 3; ++n)
      c->BindStorageBuffer(n, raw.b[n]);
    Reject([&] { c->Dispatch(2); });
  }
  {
    Raw raw(d, base);
    auto c = raw.Bind(palette);
    c->Dispatch(2);
    const std::uint32_t one = 1;
    d.WriteBuffer(raw.b[2], 4, std::as_bytes(std::span(&one, 1)));
    Reject([&] { d.Submit(*c); });
  }
  {
    Raw raw(d, base);
    auto c = raw.Bind(palette);
    c->Dispatch(2);
    const auto old = raw.b[2];
    d.DestroyBuffer(old);
    raw.b[2] = d.CreateBuffer({rhi::pose_sampling::OutputBytes, "recreated pose"});
    Require(old.index == raw.b[2].index && old.generation != raw.b[2].generation,
            "real pose handle generation");
    Reject([&] { d.Submit(*c); });
  }
  d.DestroyPipeline(palette);
  d.DestroyPipeline(skin);
  const auto diag = d.Diagnostics();
  std::cout << "GPU_ANIMATED_NATIVE backend=" << unsigned(backend)
            << " software=" << caps.software_device << " oracle_cases=" << cases
            << " guard_cases=" << guards << " dispatches=" << diag.compute_dispatches
            << " three_stage=1 gpu_consumer=1\n";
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
