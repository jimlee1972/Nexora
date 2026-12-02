namespace source_reimport {
void Write(const std::filesystem::path &path, std::span<const std::byte> bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char *>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
  out.close();
  Check(bool(out), "source reimport fixture write");
}
void Run() {
  const auto root = std::filesystem::canonical(std::filesystem::temp_directory_path()) /
                    ("nexora-packaged-reimport-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  struct Cleanup final {
    std::filesystem::path root;
    ~Cleanup() {
      std::error_code ignored;
      std::filesystem::remove_all(root, ignored);
    }
  } cleanup{root};
  editor::ProjectWorkspace workspace;
  Check(workspace.Create(root, "Source reimport"), "reimport workspace");
  std::filesystem::create_directories(root / "Content");
  auto package = Package();
  package.project = {workspace.Project().id.high, workspace.Project().id.low};
  const auto project = Load(package);
  const auto source_path = root / "Content/Source.nx2sprite";
  const auto atlas_path = root / "Content/Atlas.nx2atlas";
  for (const auto &blob : project->SpriteAssets())
    Write(blob.type == "sprite_atlas" ? atlas_path : source_path, blob.payload);
  editor::AssetWorkspace imported;
  Check(
      imported.ImportTree(root / "Content", {}, {}, editor::AssetIdentityMode::PersistentReadWrite),
      "reimport initial import");
  editor::ProjectContentSession content;
  Check(content.Open(workspace, imported, 17), "reimport Content");
  auto descriptor = editor::ReadGameBuildSource(root, "project.nexora", 256 * 1024, false);
  Check(bool(descriptor), "reimport descriptor baseline");
  editor::preview::PackagedSpriteReimport reimport(*project, content, {*descriptor});
  editor::imgui::EditorImGuiHost ui;
  editor::preview::PackagedPlayContext play(project);
  auto textures = std::make_unique<editor::preview::PackagedSpriteTextures>(ui);
  Check(textures->Prepare(*project, play.SpriteAssets()), "reimport initial textures");
  const auto draw = [&](const auto &, const auto &frame, const auto &owner) {
    Check(bool(owner.Remap(frame)), "source reimport candidate/native owner mismatch");
    return SurfaceStatus::Ready;
  };
  Check(play.RenderComposed(
                {0, 0, 640, 480}, false,
                [&](const auto &scene, const auto &frame) { return draw(scene, frame, *textures); })
            .committed,
        "reimport initial scene publication");
  NexoraTwoDApiV1 api{};
  api.struct_size = sizeof(api);
  NexoraTwoDSourceApiV1 sources{};
  sources.struct_size = sizeof(sources);
  Check(play.Sprites()->Bridge().GetApi(&api) == 0 &&
            api.get_source_api(api.context, &sources) == 0,
        "reimport main services");
  NexoraTwoDSourceInstanceV1 pooled{};
  pooled.transform.rotation.w = 1;
  pooled.transform.scale = {-1, 1, 1};
  pooled.sprite.sprite.flags = 8 | 1;
  pooled.sprite.sprite.color[0] = pooled.sprite.sprite.color[3] = 1;
  pooled.sprite.sprite.size = {1, 1};
  pooled.sprite.source_high = sourceId.high;
  pooled.sprite.source_low = sourceId.low;
  NexoraTwoDInstanceHandle handle{};
  Check(sources.create_instances(sources.context, &pooled, 1, &handle) == 0,
        "reimport stable pool handle");
  const auto world = play.World().InternalWorld().SaveScene(play.Scenes().View().primary);
  const auto original = play.SpriteAssets().Source(sourceId);
  const auto change_source = [&](float pivot) {
    auto source = *original;
    source.pivotX = pivot;
    Write(source_path, twod::EncodeSpriteAsset(source));
    Check(content.Reimport(sourceId), "source reimport publication");
  };
  std::string error;
  const auto stage = [&] { return reimport.Stage(workspace, content, play, *textures, ui, error); };
  // All64 registrations are occupied. A metadata-only update must share its unchanged Atlas.
  const std::array pixel{std::byte{255}, std::byte{0}, std::byte{0}, std::byte{255}};
  std::vector<std::uint64_t> held;
  for (unsigned i = 0; i < 63; ++i) {
    held.push_back(ui.RegisterNativeTexture(1, 1, pixel));
    Check(held.back() != 0, "reimport texture reservation");
  }
  change_source(.25F);
  auto candidate = stage();
  Check(bool(candidate), error.c_str());
  auto stale = *original;
  stale.pivotX = .75F;
  Write(source_path, twod::EncodeSpriteAsset(stale));
  unsigned calls{};
  const auto rejected =
      reimport.Present(*candidate, workspace, content, play, textures, {0, 0, 640, 480}, false,
                       [&](const auto &, const auto &, const auto &) {
                         ++calls;
                         return SurfaceStatus::Ready;
                       });
  candidate.reset();
  Check(rejected.rejected && !calls && reimport.Accepted() == 0 && play.Sprites()->Available() &&
            play.SpriteAssets().Source(sourceId) == original,
        "stale source reached native draw/publication");
  for (const auto failure : {SurfaceStatus::InvalidDescriptor, SurfaceStatus::DeviceLost}) {
    Check(content.Reimport(sourceId), "stale source retry");
    candidate = stage();
    Check(bool(candidate), error.c_str());
    unsigned attempts{};
    const auto failed =
        reimport.Present(*candidate, workspace, content, play, textures, {0, 0, 640, 480}, false,
                         [&](const auto &, const auto &, const auto &) {
                           ++attempts;
                           return failure;
                         });
    candidate.reset();
    Check(failed.rejected && !failed.drawn && failed.status == failure && attempts == 1 &&
              play.SpriteAssets().Source(sourceId) == original && reimport.Accepted() == 0 &&
              nexora::sceneview::CanRedrawRetainedScene(failed.status) ==
                  (failure == SurfaceStatus::InvalidDescriptor),
          "failed native admission published metadata or lost surface recovery status");
  }
  Check(content.Reimport(sourceId), "native admission retry");
  candidate = stage();
  Check(bool(candidate), error.c_str());
  Check(reimport
            .Present(*candidate, workspace, content, play, textures, {0, 0, 640, 480}, false, draw)
            .drawn,
        "same-Atlas update failed at full registration capacity");
  candidate.reset();
  Check(reimport.Accepted() == 1 && play.SpriteAssets().Source(sourceId)->pivotX == .75F,
        "source metadata was not published");
  auto atlas = *play.SpriteAssets().ResolveAtlas(atlasId);
  atlas.rgba[0] = std::byte{0};
  Write(atlas_path, twod::EncodeAtlas(atlas));
  Check(content.Reimport(atlasId), "Atlas reimport");
  const auto before_atlas = play.SpriteAssets().ResolveAtlas(atlasId);
  Check(!stage() && error.find("capacity") != std::string::npos && play.Sprites()->Available() &&
            play.SpriteAssets().ResolveAtlas(atlasId) == before_atlas,
        "capacity failure revoked/published the current texture owner");
  Check(ui.UnregisterTexture(held.back()), "release one candidate texture slot");
  held.pop_back();
  std::uint64_t previous_texture{};
  for (unsigned cycle = 0; cycle < 32; ++cycle) {
    atlas.rgba[0] = static_cast<std::byte>(cycle);
    Write(atlas_path, twod::EncodeAtlas(atlas));
    Check(content.Reimport(atlasId), "repeated Atlas source import");
    candidate = stage();
    Check(bool(candidate), error.c_str());
    Check(
        reimport
            .Present(*candidate, workspace, content, play, textures, {0, 0, 640, 480}, false, draw)
            .drawn,
        "repeated native source publication");
    candidate.reset();
    const auto frame = play.Sprites()->Extract(640, 480);
    const auto mapped = frame ? textures->Remap(*frame) : std::nullopt;
    NexoraTwoDSourceInstanceV1 read{};
    Check(mapped && mapped->statistics.visible == 2 &&
              mapped->batches.front().textureId != previous_texture &&
              reimport.Accepted() == cycle + 2 &&
              play.World().InternalWorld().SaveScene(play.Scenes().View().primary) == world &&
              sources.read_instances(sources.context, &handle, 1, &read) == 0 &&
              read.sprite.source_high == sourceId.high && read.transform.scale.x == -1 &&
              read.sprite.sprite.flags == pooled.sprite.sprite.flags,
          "reimport leaked registrations or changed World/pool identities/values");
    previous_texture = mapped->batches.front().textureId;
  }
  change_source(.25F);
  const auto source_bytes = twod::EncodeSpriteAsset(stale);
  std::filesystem::remove(source_path);
  Check(!stage() && !error.empty() && reimport.Accepted() == 33 && play.Sprites()->Available(),
        "missing source admitted a new catalog");
  Write(source_path, source_bytes);
  Check(content.Reimport(sourceId), "restore missing source");
  auto changed_descriptor = *descriptor->bytes;
  changed_descriptor.push_back(std::byte{' '});
  Write(root / "project.nexora", changed_descriptor);
  Check(!stage() && !error.empty() && reimport.Accepted() == 33 && play.Sprites()->Available(),
        "obsolete project descriptor admitted source publication");
  Write(root / "project.nexora", *descriptor->bytes);
  for (const auto id : held)
    Check(ui.UnregisterTexture(id), "reimport leaked another view's registrations");
  textures.reset();
  std::vector<std::uint64_t> final;
  for (unsigned i = 0; i < 64; ++i) {
    final.push_back(ui.RegisterNativeTexture(1, 1, pixel));
    Check(final.back() != 0, "source retirement leaked a native registration");
  }
  for (const auto id : final)
    Check(ui.UnregisterTexture(id), "final source retirement");
}
void ClipClosure() {
  constexpr runtime::AssetUuid clip_id{110, 1}, added_source{111, 1}, added_atlas{112, 1};
  const auto root = std::filesystem::canonical(std::filesystem::temp_directory_path()) /
                    ("nexora-live-clip-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
      std::error_code ec;
      std::filesystem::remove_all(root, ec);
    }
  } cleanup{root};
  editor::ProjectWorkspace workspace;
  Check(workspace.Create(root, "Live Clip"), "Clip workspace");
  std::filesystem::create_directories(root / "Content");
  auto package = Package();
  package.project = {workspace.Project().id.high, workspace.Project().id.low};
  twod::Clip clip{clip_id, {}, true, {{0, .25, "old-a", sourceId}, {0, .25, "old-b", sourceId}}};
  package.animation_clips = {clip_id};
  package.assets.push_back(
      testscene::Cook(clip_id, "sprite_clip", twod::EncodeClip(clip), {sourceId}));
  const auto project = Load(package);
  const auto clip_path = root / "Content/Animation.nx2clip";
  for (const auto &blob : project->SpriteAssets())
    Write(blob.type == "sprite_atlas"    ? root / "Content/Atlas.nx2atlas"
          : blob.type == "sprite_source" ? root / "Content/Source.nx2sprite"
                                         : clip_path,
          blob.payload);
  twod::Atlas atlas;
  // Locate by type rather than depending on package traversal order.
  for (const auto &blob : project->SpriteAssets())
    if (blob.type == "sprite_atlas")
      atlas = *twod::DecodeAtlas(blob.payload);
  atlas.id = added_atlas;
  atlas.rgba[0] = std::byte{0};
  twod::SpriteAsset source;
  for (const auto &blob : project->SpriteAssets())
    if (blob.type == "sprite_source")
      source = *twod::DecodeSpriteAsset(blob.payload);
  source.id = added_source;
  source.atlas = added_atlas;
  const auto added_path = root / "Content/New.nx2sprite";
  Write(root / "Content/New.nx2atlas", twod::EncodeAtlas(atlas));
  Write(added_path, twod::EncodeSpriteAsset(source));
  editor::AssetWorkspace imported;
  Check(
      imported.ImportTree(root / "Content", {}, {}, editor::AssetIdentityMode::PersistentReadWrite),
      "Clip import");
  editor::ProjectContentSession content;
  Check(content.Open(workspace, imported, 17), "Clip Content");
  const auto descriptor = editor::ReadGameBuildSource(root, "project.nexora", 256 * 1024, false);
  Check(bool(descriptor), "Clip descriptor");
  editor::preview::PackagedSpriteReimport reimport(*project, content, {*descriptor});
  editor::imgui::EditorImGuiHost ui;
  editor::preview::PackagedPlayContext play(project);
  auto textures = std::make_unique<editor::preview::PackagedSpriteTextures>(ui);
  Check(textures->Prepare(*project, play.SpriteAssets()), "Clip textures");
  Check(play.RenderComposed({0, 0, 640, 480}, false,
                            [&](const auto &, const auto &frame) {
                              Check(bool(textures->Remap(frame)), "initial Clip frame");
                              return SurfaceStatus::Ready;
                            })
            .committed,
        "Clip startup");
  const auto entity = play.Scenes().View().instances.front().entities.at(2);
  const auto world = play.World().InternalWorld().SaveScene(play.Scenes().View().primary);
  NexoraTwoDApiV1 api{};
  api.struct_size = sizeof(api);
  NexoraTwoDSourceApiV1 sources{};
  sources.struct_size = sizeof(sources);
  Check(play.Sprites()->Bridge().GetApi(&api) == 0 &&
            api.get_source_api(api.context, &sources) == 0 &&
            api.play_animation(api.context, entity, clip_id.high, clip_id.low, 2) == 0,
        "Clip API");
  std::array<NexoraTwoDEvent, 4> events{};
  NexoraTwoDAnimationResult result{};
  Check(api.advance_animation(api.context, entity, .0625, events.data(),
                              static_cast<std::uint32_t>(events.size()), &result) == 0,
        "Clip phase");
  const auto original = play.SpriteAssets().ResolveClip(clip_id);
  const auto publish = [&] {
    Write(clip_path, twod::EncodeClip(clip));
    Check(content.Reimport(clip_id), "Clip Content publication");
  };
  std::string error;
  const auto stage = [&] { return reimport.Stage(workspace, content, play, *textures, ui, error); };
  clip.frames = {{0, .5, "new-a", added_source}, {0, .5, "new-b", sourceId}};
  publish();
  auto candidate = stage();
  Check(candidate && candidate->provenance->Assets()->Size() == 5 &&
            candidate->textures->Size() == 2,
        error.c_str());
  source.pivotX = .25F;
  Write(added_path, twod::EncodeSpriteAsset(source));
  unsigned calls{};
  auto frame = reimport.Present(*candidate, workspace, content, play, textures, {0, 0, 640, 480},
                                false, [&](const auto &, const auto &, const auto &) {
                                  ++calls;
                                  return SurfaceStatus::Ready;
                                });
  candidate.reset();
  Check(frame.rejected && !calls && reimport.Accepted() == 0 &&
            play.SpriteAssets().ResolveClip(clip_id) == original,
        "stale newly-added dependency reached native publication");
  Check(content.Reimport(added_source), "new dependency publication");
  publish();
  candidate = stage();
  Check(bool(candidate), error.c_str());
  frame = reimport.Present(
      *candidate, workspace, content, play, textures, {0, 0, 640, 480}, false,
      [&](const auto &, const auto &, const auto &) { return SurfaceStatus::DeviceLost; });
  candidate.reset();
  Check(frame.rejected && reimport.Accepted() == 0 &&
            play.SpriteAssets().ResolveClip(clip_id) == original,
        "failed native Clip submission changed the live generation");
  publish();
  candidate = stage();
  Check(bool(candidate), error.c_str());
  const auto draw = [&](const auto &, const auto &sprite_frame, const auto &owner) {
    Check(bool(owner.Remap(sprite_frame)), "Clip native texture ownership mismatch");
    Check(sprite_frame.retainedAtlases.size() == 1 &&
              sprite_frame.retainedAtlases[0].atlas->id ==
                  (reimport.Accepted() ? atlasId : added_atlas),
          "Clip candidate did not draw its migrated frame");
    return SurfaceStatus::Ready;
  };
  Check(reimport
            .Present(*candidate, workspace, content, play, textures, {0, 0, 640, 480}, false, draw)
            .drawn,
        "Clip closure growth failed");
  candidate.reset();
  Check(reimport.Accepted() == 1 && play.SpriteAssets().Source(added_source) &&
            api.advance_animation(api.context, entity, .125, events.data(),
                                  static_cast<std::uint32_t>(events.size()), &result) == 0 &&
            result.event_count == 1 && std::string(events[0].name, events[0].length) == "new-b",
        "Clip migration lost phase/speed/new event semantics");
  clip.frames = {{0, 1, "only-original", sourceId}};
  NexoraTwoDSourceInstanceV1 pooled{};
  pooled.transform.rotation.w = 1;
  pooled.transform.scale = {1, 1, 1};
  pooled.sprite.sprite.size = {1, 1};
  for (auto &channel : pooled.sprite.sprite.color)
    channel = 1;
  pooled.sprite.source_high = added_source.high;
  pooled.sprite.source_low = added_source.low;
  NexoraTwoDInstanceHandle handle{};
  Check(sources.create_instances(sources.context, &pooled, 1, &handle) == 0,
        "hidden pool dependency root");
  publish();
  candidate = stage();
  Check(candidate && candidate->provenance->Assets()->Size() == 5, error.c_str());
  Check(reimport
            .Present(*candidate, workspace, content, play, textures, {0, 0, 640, 480}, false, draw)
            .drawn,
        "Clip edit dropped a dependency still used by a hidden pool value");
  candidate.reset();
  Check(play.SpriteAssets().Source(added_source) &&
            api.destroy_instances(api.context, &handle, 1) == 0,
        "live dependency root lost its stable handle");
  Check(play.World().InternalWorld().SaveScene(play.Scenes().View().primary) == world,
        "Clip update changed the live World");
  const auto transient = play.World().SpawnEntity(play.Scenes().View().primary);
  Check(sources.set_sprite(sources.context, transient, &pooled.sprite) == 0 &&
            play.World().DestroyEntity(transient),
        "destroy transient source owner");
  // Host metadata is reconciled after dispatch, before collecting dependency roots.
  // Its old source is no longer needed by a Clip, scene template, entity or pool value.
  std::filesystem::remove(added_path);
  const auto after_gameplay = play.World().InternalWorld().SaveScene(play.Scenes().View().primary);
  publish();
  candidate = stage();
  Check(bool(candidate), error.c_str());
  Check(reimport
            .Present(*candidate, workspace, content, play, textures, {0, 0, 640, 480}, false, draw)
            .drawn,
        "Clip closure shrink failed");
  candidate.reset();
  Check(reimport.Accepted() == 3 && !play.SpriteAssets().Source(added_source) &&
            !play.SpriteAssets().ResolveAtlas(added_atlas) && textures->Size() == 1 &&
            play.World().InternalWorld().SaveScene(play.Scenes().View().primary) ==
                after_gameplay &&
            api.play_animation(api.context, entity, clip_id.high, clip_id.low, 1) == 0,
        "Clip dependency retirement changed World/API or retained obsolete assets");
}
} // namespace source_reimport
