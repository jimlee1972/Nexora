#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <istream>
#include <vector>

namespace nexora::player {
// A data-only movement program. Device zero means an unconditional velocity.
struct PlayerScript {
  struct Rule {
    unsigned device{}, control{};
    std::array<double, 3> velocity{};
  };
  std::uint64_t target{};
  std::vector<Rule> rules;

  bool ReadRules(std::istream &input) {
    unsigned count{};
    if (!(input >> count) || !count || count > 32)
      return false;
    rules.resize(count);
    for (auto &r : rules) {
      if (!(input >> r.device >> r.control) || !Valid(r.device, r.control))
        return false;
      for (double &v : r.velocity)
        if (!(input >> v) || !std::isfinite(v) || std::abs(v) > 10000)
          return false;
    }
    return true;
  }

  static bool Valid(unsigned device, unsigned control) {
    switch (device) {
    case 0:
      return control == 0;
    case 1:
      return control && control <= 255;
    case 2:
      return control < 5;
    case 3:
      return control < 48;
    default:
      return false;
    }
  }
};
} // namespace nexora::player
