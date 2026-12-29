#include "../../Apps/Common/TextureStreaming.h"
#include "Project.h"
#include "SaveLease.h"
#include <chrono>
#include <iostream>

namespace {
using namespace nexora;
void Check(bool value, const char *message) {
  if (!value)
    throw std::runtime_error(message);
}
void U32(twod::Bytes &bytes, std::uint32_t value) {
  for (unsigned n = 0; n < 4; ++n)
    bytes.push_back(static_cast<std::byte>(value >> (n * 8)));
}
void Float(twod::Bytes &bytes, float value) { U32(bytes, std::bit_cast<std::uint32_t>(value)); }
void Streaming() {
  using Upload = Nexora::Presentation::UiTextureUpload;
  const std::array<std::byte, 4> pixels{};
  const Upload a{1, 1, 1, 4, pixels, true, true}, b{2, 1, 1, 4, pixels, true, true},
      c{3, 1, 1, 4, pixels, true, true};
  {
    player::TextureStreaming quality;
    std::array<std::byte, 256> source{};
    source.fill(std::byte{42});
    const std::array page{Upload{15, 8, 8, 32, source, false, true}};
    for (unsigned level : {0U, 1U, 2U, 1U, 0U}) {
      Check(quality.SetReduced(
                level, [](const auto &ids) { return ids.size() == 1 && ids.front() == 15; }),
            "quality retirement");
      auto selected = quality.Prepare(page, 256, 256);
      Check(selected.ready && selected.bytes == (256U >> (2 * level)) &&
                selected.uploads.at(0).width == (8U >> level) &&
                selected.uploads.at(0).pixels[0] == std::byte{42},
            "incorrect mip");
      quality.Recorded(selected);
    }
  }
  player::TextureStreaming cache;
  const std::array first{a, b};
  auto plan = cache.Prepare(first, 4, 8);
  Check(!plan.ready && plan.bytes == 4 && plan.uploads.front().textureId == 1, "warmup budget");
  cache.Recorded(plan);
  plan = cache.Prepare(first, 4, 8);
  Check(plan.ready && plan.bytes == 4 && plan.uploads.front().textureId == 2, "second upload");
  cache.Recorded(plan);
  Check(cache.ResidentBytes() == 8 && cache.Prepare(std::array{a}, 4, 8).bytes == 0, "cache hit");
  Check(cache.PressureBatch() == std::vector<std::uint64_t>{2, 1} && cache.ResidentBytes() == 8,
        "pressure must retire oldest first and preserve ownership until release");
  plan = cache.Prepare(std::array{c}, 4, 8);
  Check(!plan.ready && plan.bytes == 0 && plan.evict == std::vector<std::uint64_t>{2},
        "LRU eviction");
  cache.Forget(plan.evict);
  plan = cache.Prepare(std::array{c, a}, 4, 8);
  Check(plan.ready && plan.bytes == 4, "cache refill");
  cache.Recorded(plan);
  Check(cache.Prepare(std::array{a, c}, 4, 8).bytes == 0, "pinned working set");
  bool rejected = false;
  try {
    (void)cache.Prepare(std::array{a, b, c}, 4, 8);
  } catch (const std::runtime_error &) {
    rejected = true;
  }
  Check(rejected && cache.ResidentBytes() == 8, "oversized working set");
  Check(!cache.SetReduced(true, [](const auto &) { return false; }) && !cache.Reduced() &&
            cache.ResidentBytes() == 8,
        "failed retirement changed mip");
  Check(cache.SetReduced(true, [](const auto &ids) { return ids.size() == 2; }), "mip transition");
  std::array<std::byte, 64> atlas{};
  atlas[0] = std::byte{127};
  atlas[3] = std::byte{255};
  const std::array visible{Upload{7, 4, 4, 16, atlas, false, true}};
  plan = cache.Prepare(visible, 64, 64);
  Check(plan.bytes == 16 && plan.uploads.front().width == 2 &&
            plan.uploads.front().pixels[0] == std::byte{127} &&
            plan.uploads.front().pixels[3] == std::byte{64},
        "reduced mip lost alpha or exceeded cache");
  cache.Recorded(plan);
  Check(cache.SetReduced(false, [](const auto &ids) { return ids.size() == 1 && ids[0] == 7; }) &&
            cache.Prepare(visible, 64, 64).bytes == 64,
        "full-resolution reload");
  using Nexora::Presentation::SurfaceStatus;
  struct Surface {
    SurfaceStatus result{SurfaceStatus::DeviceLost};
    std::vector<std::uint64_t> retired;
    SurfaceStatus RestartBudgetFrame(std::span<const std::uint64_t> ids) {
      retired.assign(ids.begin(), ids.end());
      return result;
    }
  } surface;
  cache.Recorded(cache.Prepare(std::array{a}, 64, 128));
  plan = cache.Prepare(visible, 64, 128);
  std::uint64_t evictions{};
  Check(cache.Restart(surface, plan, visible, 64, 128, evictions) == SurfaceStatus::DeviceLost &&
            cache.ResidentBytes() == 4 && !cache.Reduced() && plan.bytes == 64 && !evictions,
        "failed restart committed an Atlas transition");
  surface.result = SurfaceStatus::Ready;
  Check(cache.Restart(surface, plan, visible, 64, 128, evictions) == SurfaceStatus::Ready &&
            surface.retired == std::vector<std::uint64_t>{1, 7} && evictions == 1 &&
            cache.Reduced() && cache.ResidentBytes() == 0 && plan.ready && plan.bytes == 16 &&
            plan.uploads.front().pixels[3] == std::byte{64},
        "retry retained partial uploads or reused full mip");
  cache.Recorded(plan);
  cache.Recorded(cache.Prepare(std::array{b}, 64, 128));
  plan = cache.Prepare(visible, 64, 128);
  Check(cache.Restart(surface, plan, visible, 64, 128, evictions) == SurfaceStatus::Ready &&
            surface.retired == std::vector<std::uint64_t>{2} && evictions == 2 &&
            cache.ResidentBytes() == 16 && plan.ready && !plan.bytes,
        "reduced retry evicted a visible generation");
  cache.Recorded(cache.Prepare(std::array{b}, 64, 128));
  plan = cache.Prepare(visible, 64, 128);
  surface.result = SurfaceStatus::BudgetExceeded;
  Check(cache.Restart(surface, plan, visible, 64, 128, evictions) ==
                SurfaceStatus::BudgetExceeded &&
            cache.ResidentBytes() == 16 && evictions == 2,
        "failed reacquire kept stale residents");
  Check(!cache.SetReduced(true, [](const auto &) { return false; }),
        "ignored uncertain retirement");
  Check(cache.SetReduced(true,
                         [&](const auto &ids) {
                           return ids == std::vector<std::uint64_t>{2} && !cache.ResidentCount(ids);
                         }) &&
            cache.Prepare(std::array{b}, 64, 128).bytes != 0,
        "failed reacquire skipped reload");
}
void GameStreaming() {
  using Upload = Nexora::Presentation::UiTextureUpload;
  player::TextureStreaming cache;
  std::array<std::byte, 64> pixels{};
  auto packet = [&](unsigned start) {
    std::array<Upload, 64> items{};
    for (unsigned i = 0; i < items.size(); ++i)
      items[i] = {start + i, 4, 4, 16, pixels, true, true};
    return cache.Prepare(items, 4096, 65536);
  };
  for (unsigned first : {1, 65, 129}) {
    auto plan = packet(first);
    Check(plan.ready && plan.bytes == 4096, "partial game packet");
    cache.Recorded(plan);
  }
  Check(!cache.BeginGameFrame(false, [](const auto &) { return false; }) &&
            cache.ResidentBytes() == 192 * 64,
        "failed game trim changed ownership");
  Check(cache.BeginGameFrame(false,
                             [](const auto &ids) { return ids.size() == 64 && ids.front() == 1; }),
        "game packet headroom");
  auto candidate = packet(193);
  Check(candidate.ready && candidate.bytes == 4096, "candidate not admitted");
  cache.Rejected(candidate);
  auto retained = packet(129);
  Check(retained.ready && retained.bytes == 0, "retained scene lost its textures");
  cache.Recorded(retained);
  Check(cache.BeginGameFrame(
            false, [](const auto &ids) { return ids.size() == 64 && ids.front() == 193; }),
        "rejected generation prefix survived");
  Check(cache.BeginGameFrame(true, [](const auto &ids) { return ids.size() == 128; }),
        "game mip switch");
  auto reduced = packet(129);
  Check(reduced.ready && reduced.bytes == 1024, "game mip not reduced");
  cache.Recorded(reduced);
  Check(packet(129).bytes == 0, "duplicate game mip upload");
  Check(cache.BeginGameFrame(false, [](const auto &ids) { return ids.size() == 64; }) &&
            packet(129).bytes == 4096,
        "game mip not restored");
}
void BlockAtlases(const std::filesystem::path &root) {
  using Upload = Nexora::Presentation::UiTextureUpload;
  std::vector<std::byte> file(128 + 40);
  auto put = [&](std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
      file[at + i] = static_cast<std::byte>(value >> (8 * i));
  };
  put(0, 0x20534444);
  put(4, 124);
  put(8, 0xa1007);
  put(12, 4);
  put(16, 8);
  put(28, 4);
  put(76, 32);
  put(80, 4);
  put(84, 0x31545844);
  put(108, 0x401008);
  // 8x4, 4x2, 2x1 and 1x1 use five BC1 blocks.
  put(20, 16);
  file[144] = std::byte{15};
  {
    std::ofstream out(root / "3-9.dds", std::ios::binary);
    out.write(reinterpret_cast<const char *>(file.data()),
              static_cast<std::streamsize>(file.size()));
  }
  player::TextureStreaming cache(root);
  std::array<std::byte, 128> raw{};
  std::array visible{Upload{44, 8, 4, 32, raw, false, true, 3, 9}};
  const auto poll = [&] {
    auto pending = cache.Prepare(visible, 64, 128);
    Check(!pending.ready && pending.uploads.empty(), "Atlas queued");
    for (unsigned i = 0; i < 5000 && !pending.ready; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      pending = cache.Prepare(visible, 64, 128);
    }
    return pending;
  };
  auto full = poll();
  Check(full.bytes == 40 && full.uploads.at(0).ValidLevels() == 4, "DDS Atlas upload");
  cache.Recorded(full);
  Check(cache.SetReduced(1, [](const auto &ids) { return ids.size() == 1; }), "DDS retirement");
  auto reduced = poll();
  Check(reduced.bytes == 24 && reduced.uploads.at(0).ValidLevels() == 3 &&
            reduced.uploads.at(0).pixels.front() == std::byte{15},
        "DDS mip selection");
  visible[0].textureId++;
  visible[0].atlasLow = 10;
  auto missing = poll();
  Check(missing.ready && missing.bytes == 32 && !missing.uploads.at(0).blockBytes,
        "missing companion fallback");
  std::ofstream(root / "3-11.dds", std::ios::binary).put('x');
  visible[0].textureId++;
  visible[0].atlasLow = 11;
  bool failed = false;
  try {
    (void)poll();
  } catch (const std::invalid_argument &) {
    failed = true;
  }
  Check(failed, "worker parse error lost");
  const auto reject = [&] {
    try {
      (void)rhi::BlockTexture::Parse(file);
    } catch (const std::invalid_argument &) {
      return;
    }
    throw std::runtime_error("bad block container accepted");
  };
  file.pop_back();
  reject();
  file.assign(224, std::byte{});
  put(0, 0x58544bab);
  put(4, 0xbb303220);
  put(8, 0xa1a0a0d);
  put(12, 137);
  put(16, 1);
  put(20, 2);
  put(24, 2);
  put(36, 1);
  put(40, 2);
  put(48, 128);
  put(52, 60);
  put(128, 60);
  put(80, 208);
  put(88, 16);
  put(96, 16);
  put(104, 192);
  put(112, 16);
  put(120, 16);
  file[208] = std::byte{42};
  auto ktx = rhi::BlockTexture::Parse(file);
  Check(ktx.encoding == rhi::TextureEncoding::BC3 && ktx.levels.size() == 2 &&
            ktx.levels.front().front() == std::byte{42},
        "KTX2 level order");
  put(104, 208);
  reject();
  put(104, 192);
  put(84, 1);
  reject();
  put(84, 0);
  put(44, 1);
  reject();
}
void Run(const std::filesystem::path &root) {
  GameStreaming();
  Streaming();
  std::filesystem::create_directories(root);
  BlockAtlases(root);
  {
    player::SaveLease first(root);
    bool rejected{};
    try {
      player::SaveLease second(root);
    } catch (const std::runtime_error &) {
      rejected = true;
    }
    Check(rejected, "duplicate save writer");
  }
  { player::SaveLease reacquired(root); }
  const auto module = root / "gameplay.dll";
  {
    std::ofstream output(module);
    output << "path admission only";
  }
  const auto manifest = root / "game.nx2game";
  const std::string base = "NEXORA_2D_GAME 1\nid \"com.example\"\ntitle \"A game\"\nscene "
                           "\"Main\"\nmodule \"gameplay.dll\"\naudio \"off\"\n";
  const auto load = [&](const std::string &text) {
    {
      std::ofstream output(manifest);
      output << text;
    }
    return player::GameProject::Load(manifest);
  };
  Check(load(base).module == std::filesystem::canonical(module) && load(base).audio == "off",
        "valid descriptor");
  Check(load(base).width == 640 && load(base).height == 480, "legacy display default");
  Check(load(base).pool_instances == 1024 && load(base).content_limits.assets == 256,
        "legacy asset capacities");
  const auto partial = load(base + "optional_voice \"absent.wav\"\n");
  Check(partial.assets.size() == 1 && partial.assets.front().optionalVoice &&
            partial.assets.front().deferred,
        "optional voice must preserve its catalog slot");
  const auto configured = load(base + "capacity 512 100663296 134217728 67108864 4096\n"
                                      "deferred_atlas \"gameplay.dll\"\n");
  Check(configured.pool_instances == 4096 && configured.assets.size() == 1 &&
            configured.assets[0].deferred && configured.assets[0].kind == "atlas",
        "deferred asset catalog");
  for (const auto kind : {"sprite", "deferred_sprite"}) {
    const auto source = load(base + kind + " \"gameplay.dll\"\n");
    Check(source.assets.size() == 1 && source.assets[0].kind == "sprite" &&
              source.assets[0].deferred == std::string_view(kind).starts_with("deferred_"),
          "Sprite source descriptor");
  }
  const auto indexed =
      load(base + "streaming 4096 8192\ndeferred_sprite \"gameplay.dll\" 2 3 1 1 4\n");
  Check(indexed.cacheBytes == 8192 && indexed.uploadBytes == 4096 &&
            indexed.assets.front().metadata.dependencies == std::vector<twod::AssetId>{{1, 4}},
        "stream index");
  const auto display = load(base + "display 1920 1080 windowed 1\n");
  Check(display.width == 1920 && display.height == 1080 && !display.borderless && display.resizable,
        "configured display");
  Check(load(base + "display 1920 1080 borderless 0\n").borderless, "borderless display");
#if !defined(_WIN32)
  (void)load(base);
  std::filesystem::create_directory_symlink(root, root / "alias");
  const auto aliased = player::GameProject::Load(root / "alias/game.nx2game");
  Check(aliased.module == std::filesystem::canonical(module) &&
            aliased.root == std::filesystem::canonical(root),
        "project directory alias normalization");
#endif
  const std::string catalogEntry = "scene_asset 1 2 \"Main\" \"main.scene\"\n";
  {
    std::ofstream scene(root / "main.scene");
    scene << "path admission only";
  }
  Check(load(base + catalogEntry).scenes.size() == 1, "authored scene catalog");
  for (const auto &invalid :
       {base + catalogEntry + catalogEntry, base + "scene_asset 0 0 \"Main\" \"main.scene\"\n",
        base + "scene_asset 1 2 \"Other\" \"main.scene\"\n",
        base + "scene_asset 1 2 \"../Main\" \"main.scene\"\n",
        base + "scene_asset 1 2 \"Main\" \"../main.scene\"\n",
        base + "scene_asset 1 2 \"Main\" \"main.scene\" trailing\n"}) {
    bool rejected = false;
    try {
      static_cast<void>(load(invalid));
    } catch (...) {
      rejected = true;
    }
    Check(rejected, "invalid authored scene catalog admitted");
  }
  for (const auto &bad : {base + "streaming 4 3\n",
                          base + "streaming 4 8\ndeferred_clip \"gameplay.dll\" 1 2 1\n",
                          base + "streaming 4 8\nstreaming 4 8\n",
                          base + "capacity 0 67108864 134217728 67108864 1024\n",
                          base + "capacity 256 67108864 1 67108864 1024\n",
                          base + "capacity 256 67108864 134217728 67108864 100001\n",
                          base + "capacity 256 67108864 134217728 67108864 1024 trailing\n",
                          base + "deferred_wave 1 \"gameplay.dll\"\n",
                          base + "unknown \"value\"\n",
                          base + "sprite \"../gameplay.dll\"\n",
                          base + "deferred_sprite \"missing.nxcook\"\n",
                          base + "sprite \"gameplay.dll\"\ndeferred_sprite \"gameplay.dll\"\n",
                          base + "id \"duplicate\"\n",
                          base + "tile_atlas 0 0\n",
                          base + "display 0 1080 windowed 1\n",
                          base + "display 16385 1080 windowed 1\n",
                          base + "display -1 1080 windowed 1\n",
                          base + "display 1920 1080 exclusive 1\n",
                          base + "display 1920.5 1080 windowed 1\n",
                          base + "display 1920 1080 windowed 2\n",
                          base + "display 1920 1080 windowed 1\ndisplay 640 480 windowed 1\n",
                          base + "font 33 \"gameplay.dll\"\n",
                          base + "wave 1 \"../gameplay.dll\"\n",
                          base + "wave 1 \"gameplay.dll:stream\"\n",
                          base + "wave 1 \"gameplay.dll\"\nwave 1 \"gameplay.dll\"\n"}) {
    bool rejected{};
    try {
      (void)load(bad);
    } catch (const std::exception &) {
      rejected = true;
    }
    Check(rejected, "malformed descriptor admitted");
  }
  twod::Bytes font;
  for (char c : std::string_view("NXFONT1\0", 8))
    font.push_back(static_cast<std::byte>(c));
  U32(font, 1);
  U32(font, 1);
  Float(font, 1);
  Float(font, 1);
  U32(font, 1);
  U32(font,
      0x4e2d); // Real binary parser coverage for a CJK codepoint, not a font appearance claim.
  for (float v : {1.F, 0.F, 0.F, 1.F, 1.F, 0.F, 0.F, 1.F, 1.F})
    Float(font, v);
  font.insert(font.end(), 4, std::byte{255});
  const auto decoded = player::ReadGameFont(font, 1);
  Check(decoded.glyphs.size() == 1 && decoded.glyphs[0].codepoint == 0x4e2d &&
            decoded.rgba.size() == 4,
        "font binary layout");
  twod::GameplayUi ui;
  Check(ui.RegisterFont(decoded), "decoded font admission");
  for (unsigned mode = 0; mode < 3; ++mode) {
    auto bad = font;
    if (mode == 0)
      bad.pop_back();
    if (mode == 1)
      bad[0] = std::byte{};
    if (mode == 2)
      bad[8] = std::byte{};
    bool rejected{};
    try {
      (void)player::ReadGameFont(bad, 1);
    } catch (const std::exception &) {
      rejected = true;
    }
    Check(rejected, "malformed font admitted");
  }
  for (const auto scope : {"../escape", "CON", "a/b", "a:", ".hidden", "tail."}) {
    bool rejected{};
    try {
      (void)runtime::UserGameplaySaveDirectory(scope);
    } catch (const std::invalid_argument &) {
      rejected = true;
    }
    Check(rejected, "invalid save scope admitted");
  }
  const auto saves = runtime::UserGameplaySaveDirectory("com.example");
  Check(saves.is_absolute() && saves.filename() == "saves" &&
            saves.parent_path().filename() == "game-com.example",
        "per-user save scope");
}
} // namespace
int main() {
  const auto root = std::filesystem::temp_directory_path() /
                    ("nexora-project-manifest-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  try {
    Run(root);
    std::filesystem::remove_all(root);
    return 0;
  } catch (const std::exception &error) {
    std::filesystem::remove_all(root);
    std::cerr << error.what() << '\n';
    return 1;
  }
}
