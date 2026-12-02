#include "Nexora/Physics2D/Codec.h"
#include <bit>
namespace nexora::physics2d {
namespace {
struct Writer {
  std::vector<std::byte> bytes;
  void U32(std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
      bytes.push_back(std::byte(value >> (8 * i)));
  }
  void U64(std::uint64_t value) {
    U32(static_cast<std::uint32_t>(value));
    U32(static_cast<std::uint32_t>(value >> 32));
  }
  void Float(float value) { U32(std::bit_cast<std::uint32_t>(value)); }
  void Vector(Vec2 value) {
    Float(value.x);
    Float(value.y);
  }
};
struct Reader {
  std::span<const std::byte> bytes;
  std::size_t offset{};
  bool valid{true};
  std::uint32_t U32() {
    if (offset > bytes.size() || bytes.size() - offset < 4) {
      valid = false;
      return 0;
    }
    std::uint32_t value{};
    for (unsigned i = 0; i < 4; ++i)
      value |= std::uint32_t(std::to_integer<unsigned char>(bytes[offset++])) << (8 * i);
    return value;
  }
  std::uint64_t U64() {
    const auto low = U32();
    return low | (std::uint64_t(U32()) << 32);
  }
  float Float() { return std::bit_cast<float>(U32()); }
  Vec2 Vector() {
    const auto x = Float();
    return {x, Float()};
  }
};
} // namespace
std::vector<std::byte> EncodeBody(const BodyDef &d) {
  if (!ValidateBody(d))
    return {};
  Writer w;
  w.U32(0x3242584e);
  w.U32(1);
  w.U32(static_cast<std::uint32_t>(d.type));
  w.U32(std::uint32_t(d.bullet) | (std::uint32_t(d.fixedRotation) << 1) |
        (std::uint32_t(d.enableSleep) << 2) | (std::uint32_t(d.awake) << 3) |
        (std::uint32_t(d.enabled) << 4));
  w.Vector(d.position);
  w.Vector(d.velocity);
  w.Float(d.angle);
  w.Float(d.angularVelocity);
  w.Float(d.linearDamping);
  w.Float(d.angularDamping);
  w.Float(d.gravityScale);
  w.Float(d.sleepThreshold);
  w.U32(static_cast<std::uint32_t>(d.fixtures.size()));
  for (const auto &f : d.fixtures) {
    w.U32(static_cast<std::uint32_t>(f.kind));
    w.Vector(f.center);
    w.Vector(f.halfExtent);
    w.Float(f.radius);
    w.Float(f.angle);
    w.Float(f.density);
    w.Float(f.friction);
    w.Float(f.restitution);
    w.Float(f.rollingResistance);
    w.Float(f.tangentSpeed);
    w.U64(f.filter.category);
    w.U64(f.filter.mask);
    w.U32(std::bit_cast<std::uint32_t>(f.filter.group));
    w.U32(std::uint32_t(f.sensor) | (std::uint32_t(f.loop) << 1));
    w.U32(static_cast<std::uint32_t>(f.vertices.size()));
    for (auto v : f.vertices)
      w.Vector(v);
  }
  return std::move(w.bytes);
}
std::optional<BodyDef> DecodeBody(std::span<const std::byte> bytes) {
  if (bytes.size() < 60 || bytes.size() > 65536)
    return {};
  Reader r{bytes};
  if (r.U32() != 0x3242584e || r.U32() != 1)
    return {};
  BodyDef d;
  d.type = static_cast<BodyType>(r.U32());
  const auto flags = r.U32();
  if (flags > 31)
    return {};
  d.bullet = (flags & 1) != 0;
  d.fixedRotation = (flags & 2) != 0;
  d.enableSleep = (flags & 4) != 0;
  d.awake = (flags & 8) != 0;
  d.enabled = (flags & 16) != 0;
  d.position = r.Vector();
  d.velocity = r.Vector();
  d.angle = r.Float();
  d.angularVelocity = r.Float();
  d.linearDamping = r.Float();
  d.angularDamping = r.Float();
  d.gravityScale = r.Float();
  d.sleepThreshold = r.Float();
  const auto count = r.U32();
  if (count > 64)
    return {};
  d.fixtures.clear();
  d.fixtures.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    Fixture f;
    f.kind = static_cast<ShapeKind>(r.U32());
    f.center = r.Vector();
    f.halfExtent = r.Vector();
    f.radius = r.Float();
    f.angle = r.Float();
    f.density = r.Float();
    f.friction = r.Float();
    f.restitution = r.Float();
    f.rollingResistance = r.Float();
    f.tangentSpeed = r.Float();
    f.filter.category = r.U64();
    f.filter.mask = r.U64();
    f.filter.group = std::bit_cast<std::int32_t>(r.U32());
    const auto shapeFlags = r.U32();
    if (shapeFlags > 3)
      return {};
    f.sensor = (shapeFlags & 1) != 0;
    f.loop = (shapeFlags & 2) != 0;
    const auto points = r.U32();
    if (points > 64)
      return {};
    f.vertices.reserve(points);
    for (std::uint32_t v = 0; v < points; ++v)
      f.vertices.push_back(r.Vector());
    if (!r.valid)
      return {};
    d.fixtures.push_back(std::move(f));
  }
  return r.valid && r.offset == bytes.size() && ValidateBody(d) ? std::optional{std::move(d)}
                                                                : std::nullopt;
}
} // namespace nexora::physics2d
