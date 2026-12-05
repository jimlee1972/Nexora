#include "NativeQueueTestSupport.h"
#include "Nexora/GpuSkinning/Skinning.h"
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
template <class F> void Reject(F function) {
  bool refused = false;
  try {
    function();
  } catch (const std::exception &) {
    refused = true;
  }
  Require(refused, "invalid operation admitted");
}
bool RequireSoftware() {
#if defined(_WIN32)
  char *value = nullptr;
  std::size_t length = 0;
  Require(_dupenv_s(&value, &length, "NEXORA_REQUIRE_SOFTWARE_GPU") == 0,
          "read required software-adapter setting");
  const bool required = value && *value == '1';
  std::free(value);
  return required;
#else
  const auto *value = std::getenv("NEXORA_REQUIRE_SOFTWARE_GPU");
  return value && *value == '1';
#endif
}
using Matrix = std::array<float, 16>;
Matrix Identity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; }
animation::CharacterPoseFrame Frame(std::size_t count = 4) {
  animation::CharacterPoseFrame frame;
  frame.skeleton = 77;
  frame.joints.resize(count);
  frame.skinning_matrices.assign(count, Identity());
  if (count >= 4) {
    frame.skinning_matrices[1] = {0, -3, 0, 1, 2, 0, 0, 2, 0, 0, 4, -1, 0, 0, 0, 1};
    frame.skinning_matrices[2] = {-1, 0, 0, -3, 0, .5F, 0, 1, 0, 0, 2, 0, 0, 0, 0, 1};
    frame.skinning_matrices[3] = {-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  }
  return frame;
}
std::vector<SkinVertex> Vertices(std::size_t count) {
  std::vector<SkinVertex> result(count);
  for (std::size_t n = 0; n < count; ++n) {
    result[n].position = {float(int(n % 13) - 6) * .25F, float(n % 7) * .5F, float(n % 17) * .125F};
    result[n].normal = {1, .5F, 2};
    result[n].joints = {0, 1, 2, 3};
    result[n].weights = {.1F, .2F, .3F, .4F};
  }
  return result;
}
std::vector<std::uint32_t> Copy(const PackedSkinning &packet) {
  return {packet.Words().begin(), packet.Words().end()};
}
void Portable() {
  auto frame = Frame();
  auto vertices = Vertices(65);
  auto packed = Pack(77, vertices, frame);
  Require(packed && packed->Words().size() == rhi::skinning::InputWords &&
              packed->VertexCount() == 65 && packed->JointCount() == 4,
          "fixed ABI packing");
  const auto saved = Copy(*packed);
  Require(saved[0] == NEXORA_SKIN_INPUT_MAGIC && saved[1] == 1 && saved[2] == 65 && saved[3] == 4 &&
              saved[4] == rhi::skinning::InputWords && saved[5] == rhi::skinning::OutputWords &&
              !saved[6] && !saved[7],
          "versioned bounded header");
  const auto diagonal = Pack(77, std::span(vertices).first(1), frame);
  Require(diagonal.has_value(), "own affine inputs");
  // Known inverse-transpose entries for reflected nonuniform scale, independent of GPU code.
  const auto base = NEXORA_SKIN_HEADER_WORDS + 2 * NEXORA_SKIN_JOINT_WORDS + 16;
  Require(std::bit_cast<float>(saved[base]) == -1 && std::bit_cast<float>(saved[base + 5]) == 2 &&
              std::bit_cast<float>(saved[base + 10]) == .5F,
          "affine normal inverse transpose");
  frame.root_motion = {100, 200, 300};
  Require(Copy(*Pack(77, vertices, frame)) == saved, "gameplay displacement is not applied again");
  vertices[0].position[0] = 99;
  frame.skinning_matrices[0][3] = 123;
  Require(Copy(*packed) == saved, "packet owns caller bytes");
  frame = Frame();
  vertices = Vertices(1);
  auto bad = [&] {
    Require(!Pack(77, vertices, frame), "invalid source rejected without packet");
    Require(Copy(*packed) == saved, "old packet survives rejected request");
  };
  Require(!Pack(0, vertices, frame) && !Pack(78, vertices, frame) && !Pack(77, {}, frame),
          "identity/empty bounds");
  Require(!Pack(77, Vertices(4097), frame) && !Pack(77, vertices, Frame(257)),
          "hard vertex/joint caps");
  auto maximum = Pack(77, Vertices(4096), Frame(256));
  Require(maximum && maximum->VertexCount() == 4096 && maximum->JointCount() == 256,
          "maximum valid capacities");
  vertices[0].weights = {0, 0, 0, 0};
  bad();
  vertices = Vertices(1);
  vertices[0].weights[0] = -1;
  bad();
  vertices = Vertices(1);
  vertices[0].weights[0] = std::numeric_limits<float>::quiet_NaN();
  bad();
  vertices = Vertices(1);
  vertices[0].weights = {.1F, .1F, .1F, .1F};
  bad();
  vertices = Vertices(1);
  vertices[0].joints[0] = 4;
  bad();
  vertices = Vertices(1);
  vertices[0].normal = {0, 0, 0};
  bad();
  vertices = Vertices(1);
  vertices[0].position[0] = std::numeric_limits<float>::infinity();
  bad();
  vertices = Vertices(1);
  vertices[0].weights = {1, 0, 0, 0};
  vertices[0].joints = {0, UINT32_MAX, UINT32_MAX, UINT32_MAX};
  auto zero = Pack(77, vertices, frame);
  Require(zero && zero->Words()[NEXORA_SKIN_VERTEX_OFFSET + 7] == 0,
          "zero-weight invalid indices canonicalized without reads");
  vertices = Vertices(1);
  frame.joints.pop_back();
  bad();
  frame = Frame();
  frame.skinning_matrices[0][12] = .00001F;
  bad();
  frame = Frame();
  frame.skinning_matrices[0][0] = 0;
  bad();
  frame = Frame();
  frame.skinning_matrices[0][0] = 1e-7F;
  bad();
  frame = Frame();
  frame.skinning_matrices[0][3] = 1000001;
  bad();
  frame = Frame();
  frame.skinning_matrices[0][0] = std::numeric_limits<float>::quiet_NaN();
  bad();
  frame = Frame();
  frame.skinning_matrices[0][1] = -0.F;
  Require(Copy(*Pack(77, vertices, frame)) == Copy(*Pack(77, vertices, Frame())),
          "signed zero canonicalization");
  rhi::PipelineDescriptor descriptor{1, 2, rhi::TextureFormat::Rgba8Unorm, "skinning",
                                     rhi::PipelineType::Compute};
  descriptor.compute_shader = rhi::ComputeShaderVariant::LinearBlendSkinning;
  const auto requirements = rhi::EffectivePipelineRequirements(descriptor);
  Require(requirements.minimum_tiers[std::size_t(rhi::GraphicsFeature::Compute)] ==
                  rhi::FeatureVersion{1, 0} &&
              requirements.minimum_dxil_shader_model == rhi::FeatureVersion{},
          "baseline compute admission without modern SM requirement");
  auto validation = rhi::CreateValidationDevice();
  Reject([&] { SkinningPass pass(*validation); });
  Reject([&] { (void)validation->CreatePipeline(descriptor); });
  Require(validation->Diagnostics().compute_dispatches == 0 &&
              validation->Diagnostics().submitted_command_lists == 0,
          "validation never simulates GPU skinning");
}
// Independent Gauss-Jordan normal oracle, rather than the packer's cofactor formula.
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
              std::abs(double(actual) - expected) <= 1e-4 + std::abs(expected) * 2e-5,
          "GPU position/normal differs from independent double oracle");
}
void Check(rhi::Device &device, const SkinnedMesh &mesh, const std::vector<SkinVertex> &vertices,
           const animation::CharacterPoseFrame &frame) {
  if (device.Capabilities().owned_deferred_submission_enabled)
    device.WaitForSubmission(mesh.Submission());
  std::vector<std::uint32_t> words(rhi::skinning::OutputWords + Guard);
  device.ReadBufferForTesting(mesh.Buffer(), 0, std::as_writable_bytes(std::span(words)));
  Require(words[0] == NEXORA_SKIN_OUTPUT_MAGIC && words[1] == vertices.size() &&
              words[2] == frame.skinning_matrices.size() && words[3] == 0,
          "actual native shader header");
  for (std::size_t v = 0; v < vertices.size(); ++v) {
    const auto expected = Oracle(vertices[v], frame);
    const auto at = 4 + v * 8;
    for (unsigned c = 0; c < 3; ++c) {
      Near(std::bit_cast<float>(words[at + c]), expected.position[c]);
      Near(std::bit_cast<float>(words[at + 3 + c]), expected.normal[c]);
    }
    Require(words[at + 6] == expected.flags && words[at + 7] == 0,
            "normal degeneracy/reserved policy");
  }
  Require(std::all_of(words.begin() + static_cast<std::ptrdiff_t>(4 + vertices.size() * 8),
                      words.end(), [](auto v) { return v == Sentinel; }),
          "inactive output and canary words remain untouched");
}
struct Raw final {
  rhi::Device &device;
  std::array<rhi::BufferHandle, 4> buffers{};
  explicit Raw(rhi::Device &d, const PackedSkinning &packet) : device(d) {
    buffers[0] = device.CreateBuffer({rhi::skinning::InputBytes, "raw skin input"});
    buffers[1] = device.CreateBuffer({rhi::skinning::OutputBytes + Guard * 4, "raw skin output"});
    buffers[2] = device.CreateBuffer({16, "raw unused2"});
    buffers[3] = device.CreateBuffer({16, "raw unused3"});
    device.WriteBuffer(buffers[0], 0, std::as_bytes(packet.Words()));
    const std::vector<std::uint32_t> initial(rhi::skinning::OutputWords + Guard, Sentinel);
    device.WriteBuffer(buffers[1], 0, std::as_bytes(std::span(initial)));
  }
  ~Raw() {
    device.WaitIdle();
    for (auto b : buffers)
      if (b.generation)
        device.DestroyBuffer(b);
  }
  std::unique_ptr<rhi::CommandList> Bind(rhi::PipelineHandle pipeline) {
    auto commands = device.CreateCommandList(rhi::QueueType::Graphics);
    commands->BindPipeline(pipeline);
    for (unsigned n = 0; n < 4; ++n)
      commands->BindStorageBuffer(n, buffers[n]);
    return commands;
  }
  std::vector<std::uint32_t> Read() {
    std::vector<std::uint32_t> result(rhi::skinning::OutputWords + Guard);
    device.ReadBufferForTesting(buffers[1], 0, std::as_writable_bytes(std::span(result)));
    return result;
  }
};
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
  auto device = test::CreateQueueDevice(backend, options, queues, 1);
  if (!device)
    return;
  const auto caps = device->Capabilities();
  Require(caps.owned_deferred_submission_enabled == owned_mode, "explicit owned mode capability");
  Require(!caps.validation_only, "actual native API required");
  if (RequireSoftware())
    Require(caps.software_device, "required software native GPU adapter");
  auto Submit = [&](std::unique_ptr<rhi::CommandList> &commands) {
    const auto value =
        owned_mode ? device->SubmitOwned(std::move(commands)) : device->Submit(*commands);
    // The raw guard fixture is the CPU consumer; SubmitOwned itself must not wait.
    if (owned_mode)
      device->WaitForSubmission(value);
    return value;
  };
  auto pass = std::make_unique<SkinningPass>(*device);
  std::uint32_t cases = 0;
  for (auto count : {1U, 63U, 65U, 129U, 4096U}) {
    auto vertices = Vertices(count);
    auto frame = Frame(256);
    frame.skinning_matrices[255] = frame.skinning_matrices[3];
    for (auto &v : vertices)
      v.joints[3] = 255;
    auto packet = Pack(77, vertices, frame);
    Require(packet.has_value(), "native source packet");
    const auto before = device->Diagnostics();
    auto mesh = pass->Dispatch(*packet);
    test::CheckComputeDispatch(*device, before, queues);
    const auto after = device->Diagnostics();
    Require(after.compute_dispatches == before.compute_dispatches + 1 &&
                after.readbacks == before.readbacks && mesh->VertexCount() == count &&
                mesh->Skeleton() == 77,
            "production dispatch performs compute without CPU readback");
    Check(*device, *mesh, vertices, frame);
    ++cases;
  }
  auto vertices = Vertices(1);
  vertices[0].normal = {1, 0, 0};
  vertices[0].weights = {.5F, 0, 0, .5F};
  auto frame = Frame();
  auto packed = Pack(77, vertices, frame);
  Require(packed.has_value(), "normal cancellation packet");
  auto cancelled = pass->Dispatch(*packed);
  Check(*device, *cancelled, vertices, frame);
  ++cases;
  animation::CharacterPoseRuntime runtime;
  const std::array<std::int32_t, 2> parents{-1, 0};
  const std::array<math::Matrix4, 2> inverse{math::Matrix4{}, math::Matrix4{}};
  Require(runtime.Bind(77, parents, inverse), "actual character palette producer");
  std::array<animation::JointPose, 2> poses{};
  poses[0].translation = {2, 1, -1};
  poses[0].scale = {2, 3, 4};
  poses[1].translation = {1, 0, 2};
  auto actual = runtime.Update(77, poses, 0);
  Require(actual && actual->skinning_matrices.size() == 2, "actual CPU hierarchy palette");
  vertices = Vertices(65);
  for (auto &v : vertices) {
    v.joints = {0, 1, 0, 1};
    v.weights = {.25F, .25F, .25F, .25F};
  }
  auto packet = Pack(77, vertices, *actual);
  Require(packet.has_value(), "pack actual character frame");
  auto owned = pass->Dispatch(*packet);
  packet.reset();
  pass.reset();
  Check(*device, *owned, vertices, *actual);
  ++cases;
  Require(!owned->RetainUntil(0) && owned->RetainUntil(owned->Submission()) && owned->Ready(),
          "monotonic retirement on native completion");
  rhi::PipelineDescriptor descriptor{33, 44, rhi::TextureFormat::Rgba8Unorm, "raw skinning",
                                     rhi::PipelineType::Compute};
  descriptor.compute_shader = rhi::ComputeShaderVariant::LinearBlendSkinning;
  const auto pipeline = device->CreatePipeline(descriptor);
  frame = Frame();
  vertices = Vertices(1);
  packed = Pack(77, vertices, frame);
  for (unsigned invalid = 0; invalid < 4; ++invalid) {
    Raw raw(*device, *packed);
    auto data = Copy(*packed);
    if (invalid == 0)
      data[0] = 0;
    if (invalid == 1)
      data[2] = NEXORA_SKIN_MAX_VERTICES + 1;
    if (invalid == 2)
      data[3] = NEXORA_SKIN_MAX_JOINTS + 1;
    if (invalid == 3)
      data[6] = 1;
    device->WriteBuffer(raw.buffers[0], 0, std::as_bytes(std::span(data)));
    auto commands = raw.Bind(pipeline);
    commands->Dispatch(1);
    Submit(commands);
    const auto output = raw.Read();
    Require(output[0] == NEXORA_SKIN_OUTPUT_MAGIC && output[3] == 1 &&
                std::all_of(output.begin() + 4, output.end(), [](auto v) { return v == Sentinel; }),
            "raw magic/count/reserved header guarded on GPU");
  }
  {
    Raw raw(*device, *packed);
    auto data = Copy(*packed);
    data[NEXORA_SKIN_VERTEX_OFFSET + 6] = UINT32_MAX;
    device->WriteBuffer(raw.buffers[0], 0, std::as_bytes(std::span(data)));
    auto commands = raw.Bind(pipeline);
    commands->Dispatch(1);
    Submit(commands);
    const auto output = raw.Read();
    Require(
        output[3] == 0 && output[10] == 2 &&
            std::all_of(output.begin() + 12, output.end(), [](auto v) { return v == Sentinel; }),
        "raw bone index guarded before palette access");
  }
  {
    Raw raw(*device, *packed);
    auto data = Copy(*packed);
    data[NEXORA_SKIN_HEADER_WORDS] = 0x7fc00000U;
    device->WriteBuffer(raw.buffers[0], 0, std::as_bytes(std::span(data)));
    auto commands = raw.Bind(pipeline);
    commands->Dispatch(1);
    Submit(commands);
    const auto output = raw.Read();
    Require(
        output[3] == 0 && output[10] == 2 &&
            std::all_of(output.begin() + 12, output.end(), [](auto v) { return v == Sentinel; }),
        "raw nonfinite matrix guarded on GPU");
  }
  {
    Raw raw(*device, *packed);
    const auto tiny = device->CreateBuffer({16, "undersized input/output"});
    for (unsigned slot = 0; slot < 2; ++slot) {
      auto commands = raw.Bind(pipeline);
      commands->BindStorageBuffer(slot, tiny);
      Reject([&] { commands->Dispatch(1); });
    }
    device->DestroyBuffer(tiny);
  }
  {
    Raw raw(*device, *packed);
    for (auto shape : std::array<std::array<std::uint32_t, 3>, 4>{
             {{0, 1, 1}, {4097, 1, 1}, {1, 2, 1}, {1, 1, 2}}}) {
      auto commands = raw.Bind(pipeline);
      Reject([&] { commands->Dispatch(shape[0], shape[1], shape[2]); });
    }
    auto commands = raw.Bind(pipeline);
    commands->BindStorageBuffer(2, raw.buffers[0]);
    Reject([&] { commands->Dispatch(1); });
  }
  {
    Raw raw(*device, *packed);
    auto commands = device->CreateCommandList(rhi::QueueType::Graphics);
    commands->BindPipeline(pipeline);
    for (unsigned n = 0; n < 3; ++n)
      commands->BindStorageBuffer(n, raw.buffers[n]);
    Reject([&] { commands->Dispatch(1); });
  }
  {
    Raw raw(*device, *packed);
    auto commands = raw.Bind(pipeline);
    commands->Dispatch(1);
    device->WriteBuffer(raw.buffers[0], 0, std::as_bytes(packed->Words()));
    Reject([&] { Submit(commands); });
  }
  {
    Raw raw(*device, *packed);
    auto commands = raw.Bind(pipeline);
    commands->Dispatch(1);
    const auto old = raw.buffers[0];
    device->DestroyBuffer(old);
    raw.buffers[0] = {};
    raw.buffers[0] = device->CreateBuffer({rhi::skinning::InputBytes, "recreated source"});
    Require(raw.buffers[0].index == old.index && raw.buffers[0].generation != old.generation,
            "actual handle recreation");
    Reject([&] { Submit(commands); });
  }
  Require(owned->RetainUntil(device->CompletedSubmissionValue()) &&
              !owned->RetainUntil(owned->Submission()),
          "later same-device consumer retirement is monotonic");
  device->DestroyPipeline(pipeline);
  owned.reset();
  cancelled.reset();
  device->CollectCompletedSubmissions();
  if (owned_mode) {
    const auto owned_diagnostics = device->Diagnostics();
    Require(owned_diagnostics.owned_deferred_submissions == 13 &&
                owned_diagnostics.owned_deferred_retirements == 13 &&
                owned_diagnostics.owned_deferred_pending == 0 &&
                owned_diagnostics.synchronous_submission_waits == 0,
            "all actual oracle and guard commands use owned submission without Submit waits");
    std::cout << "GPU_SKINNING_OWNED submissions=13 retired=13 pending=0 no_submit_wait=1 "
                 "oracle_guards=1\n";
  }
  std::cout << "GPU_SKINNING_NATIVE backend=" << unsigned(backend)
            << " software=" << caps.software_device << " vendor=" << caps.vendor_id
            << " device=" << caps.device_id << " driver=" << caps.driver_version
            << " oracle_cases=" << cases << " guard_cases=6"
            << " dispatches=" << device->Diagnostics().compute_dispatches << '\n';
  if (queues)
    test::ReportQueueExecution(*device, 1);
}
} // namespace
int main(int argc, char **argv) {
  try {
    Require(argc == 1 || (argc == 2 && (std::string_view(argv[1]) == "--native" ||
                                        std::string_view(argv[1]) == "--native-owned" ||
                                        std::string_view(argv[1]) == "--native-queues")),
            "known mode");
    if (argc == 1)
      Portable();
    else
      Native(std::string_view(argv[1]) != "--native",
             std::string_view(argv[1]) == "--native-queues");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
