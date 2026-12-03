#include "GameBuildCommand.h"
#include "Nexora/Core/Diagnostics.h"
#include "Nexora/Core/JobSystem.h"
#include "Nexora/Editor/AssetImport.h"
#include "Nexora/Editor/EditorWorkspace.h"
#include "Nexora/Editor/ProjectContent.h"
#include "StartupSplash.h"
#if defined(NEXORA_EDITOR_GRAPHICAL_SHELL)
#include "BuildConsoleIngress.h"
#include "BuildDiagnosticIngress.h"
#include "CoreConsoleIngress.h"
#include "GameBuildCoordinator.h"
#include "GameRunCoordinator.h"
#include "GameViewPreview.h"
#if NEXORA_ASSET_PIPELINE_ENABLED
#include "GameBuildConsoleIngress.h"
#include "GameRunConsoleIngress.h"
#include "LiveGameScript.h"
#include "PackagedPlayContext.h"
#include "ScriptBuildConsoleIngress.h"
#include "ScriptBuildOutputIngress.h"
#if defined(NEXORA_HAS_2D)
#include "PackagedSpriteReimport.h"
#include "PackagedSpriteTextures.h"
#endif
#endif
#include "StarterSceneStorage.h"
#if defined(_WIN32)
#include "WindowsProjectPicker.h"
#include <shellapi.h>
#endif
#if defined(NEXORA_HAS_2D)
#include "GameTwoDTextures.h"
#include "SceneSpriteTextures.h"
#endif
#include "MaterialScenePreview.h"
#include "Nexora/Editor/AdditiveSceneComposition.h"
#include "Nexora/Editor/AdditiveSceneSession.h"
#include "Nexora/Editor/EditorProduction.h"
#include "Nexora/Editor/MeshAssetCatalog.h"
#include "Nexora/Editor/PrefabPlacementInspection.h"
#include "Nexora/Editor/PrefabPlacementOverrides.h"
#include "Nexora/Editor/SceneAuthoring.h"
#include "Nexora/Editor/SceneComparisonJob.h"
#include "Nexora/Editor/SceneFiles.h"
#include "Nexora/Editor/SceneMergePublication.h"
#include "Nexora/Editor/StaticProjectExportJob.h"
#include "Nexora/Editor/ViewportMath.h"
#include "Nexora/EditorImGui/EditorImGui.h"
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
#include "EditorImGuiTestAccess.h"
#include "PrefabWorkflowEvidence.h"
#include "ProjectAssetWorkflowEvidence.h"
#endif
#include "Nexora/Math/Math.h"
#include "Nexora/Presentation/RenderSurface.h"
#include "Nexora/RHI/Device.h"
#include "Nexora/Runtime/EditorSdk.h"
#include "PlayHostMemoryPresenter.h"
#include "PlayInputForwarding.h"
#include "ProjectFiles.h"
#include "ReloadablePlayGameplayModule.h"
#include "SceneFileContinuation.h"
#include "SceneMeshPreview.h"
#include "SceneMovePlanes.h"
#include "ScenePreviewCandidates.h"
#include <future>
#endif

#include "Nexora/Editor/PrefabDocumentSession.h"
#include "Nexora/Editor/ProjectPrefabPlacement.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <numbers>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {
struct ProjectState final {
  nexora::editor::ProjectWorkspace workspace;
  nexora::editor::AssetWorkspace assets;
};

bool OpenProjectWorkspace(const std::filesystem::path &root, nexora::editor::ProjectAccess access,
                          bool create, std::string name, ProjectState &destination,
                          std::string *error) {
  ProjectState candidate;
  if (create) {
    if (!candidate.workspace.Create(root, std::move(name), error))
      return false;
  } else if (!candidate.workspace.Open(root, access, error)) {
    return false;
  }
  destination = std::move(candidate);
  return true;
}

bool LoadProject(const std::filesystem::path &root, nexora::editor::ProjectAccess access,
                 bool create, std::string name, ProjectState &destination, std::string *error) {
  ProjectState candidate;
  if (!OpenProjectWorkspace(root, access, create, std::move(name), candidate, error))
    return false;
  if (!candidate.assets.ImportTree(candidate.workspace.Root() / "Content", {}, {},
                                   candidate.workspace.Writable()
                                       ? nexora::editor::AssetIdentityMode::PersistentReadWrite
                                       : nexora::editor::AssetIdentityMode::PersistentReadOnly,
                                   error))
    return false;
  destination = std::move(candidate);
  return true;
}

#if defined(NEXORA_EDITOR_GRAPHICAL_SHELL)
using nexora::editor::preview::NativeSceneMeshes;
using nexora::editor::preview::NativeSceneProxyCandidates;
using nexora::editor::preview::NativeSceneProxyMesh;
using nexora::editor::preview::PrepareNativeSceneMeshes;

std::optional<nexora::runtime::Transform>
NativeSceneGizmoFrame(const nexora::editor::SceneDocument &scene, bool center_pivot) {
  return scene.SelectionGizmoFrame(center_pivot ? nexora::editor::GizmoPivot::Center
                                                : nexora::editor::GizmoPivot::Pivot);
}

void NativeSceneOperationPivot(const nexora::editor::SceneDocument &scene, bool center_pivot,
                               nexora::editor::GizmoOperation &operation) {
  if (center_pivot) {
    if (const auto frame = NativeSceneGizmoFrame(scene, true)) {
      operation.pivot = nexora::editor::GizmoPivot::Center;
      operation.center = {frame->x, frame->y, frame->z};
      operation.axes = nexora::editor::GizmoAxes(*frame, nexora::editor::GizmoSpace::Local);
    }
  }
}

struct NativeSceneAxisHandle final {
  nexora::editor::ViewportVector axis{};
  nexora::editor::PickCandidate bounds{};
  Nexora::Presentation::SceneInstance instance{};
  std::optional<nexora::editor::preview::MovePlane> plane;
};

std::vector<NativeSceneAxisHandle>
NativeSceneAxisHandles(const nexora::editor::SceneDocument &scene,
                       std::span<const nexora::editor::PickCandidate> candidates, bool local_axes,
                       bool center_pivot, bool include_planes = false) {
  if (scene.Selection().empty())
    return {};
  const auto selected = scene.Selection().front();
  const auto found =
      std::find_if(candidates.begin(), candidates.end(),
                   [selected](const auto &candidate) { return candidate.entity == selected; });
  if (found == candidates.end())
    return {};
  const auto pose = NativeSceneGizmoFrame(scene, center_pivot);
  if (!pose)
    return {};
  const std::array<double, 3> pivot{pose->x, pose->y + 0.5, pose->z};
  const auto axes = nexora::editor::GizmoAxes(
      *pose, local_axes ? nexora::editor::GizmoSpace::Local : nexora::editor::GizmoSpace::World);
  const auto component = [](nexora::editor::ViewportVector vector, std::size_t coordinate) {
    return coordinate == 0 ? vector.x : coordinate == 1 ? vector.y : vector.z;
  };
  std::vector<NativeSceneAxisHandle> handles;
  handles.reserve(include_planes ? 6 : 3);
  for (std::size_t axis = 0; axis < 3; ++axis) {
    NativeSceneAxisHandle handle;
    handle.axis = axes[axis];
    handle.bounds.entity = axis + 1;
    std::array<double, 3> minimum{}, maximum{};
    handle.instance.color[0] = handle.instance.color[1] = handle.instance.color[2] = 0.12F;
    for (std::size_t coordinate = 0; coordinate < 3; ++coordinate) {
      const double position = pivot[coordinate] + 0.95 * component(axes[axis], coordinate);
      const double radius = std::abs(component(axes[0], coordinate)) * (axis == 0 ? 0.42 : 0.05) +
                            std::abs(component(axes[1], coordinate)) * (axis == 1 ? 0.42 : 0.05) +
                            std::abs(component(axes[2], coordinate)) * (axis == 2 ? 0.42 : 0.05);
      minimum[coordinate] = position - radius;
      maximum[coordinate] = position + radius;
      handle.instance.translation[coordinate] = static_cast<float>(position);
      handle.instance.scale[coordinate] = coordinate == axis ? 0.42F : 0.05F;
    }
    handle.instance.color[axis] = 0.95F;
    if (local_axes) {
      handle.instance.rotation[0] = static_cast<float>(pose->qx);
      handle.instance.rotation[1] = static_cast<float>(pose->qy);
      handle.instance.rotation[2] = static_cast<float>(pose->qz);
      handle.instance.rotation[3] = static_cast<float>(pose->qw);
    }
    handle.bounds.min = {minimum[0], minimum[1], minimum[2]};
    handle.bounds.max = {maximum[0], maximum[1], maximum[2]};
    handles.push_back(handle);
  }
  if (include_planes)
    for (const auto &plane : nexora::editor::preview::MovePlaneHandles(*pose, local_axes)) {
      NativeSceneAxisHandle handle;
      handle.bounds = plane.bounds;
      handle.instance = plane.instance;
      handle.plane = plane.plane;
      handles.push_back(handle);
    }
  return handles;
}

std::vector<NativeSceneAxisHandle>
NativeSceneRotationHandles(const nexora::editor::SceneDocument &scene,
                           std::span<const nexora::editor::PickCandidate> candidates,
                           bool local_axes, bool center_pivot) {
  if (scene.Selection().empty())
    return {};
  const auto selected = scene.Selection().front();
  if (std::none_of(candidates.begin(), candidates.end(),
                   [selected](const auto &candidate) { return candidate.entity == selected; }))
    return {};
  const auto pose = NativeSceneGizmoFrame(scene, center_pivot);
  if (!pose)
    return {};
  const auto axes = nexora::editor::GizmoAxes(
      *pose, local_axes ? nexora::editor::GizmoSpace::Local : nexora::editor::GizmoSpace::World);
  const nexora::editor::ViewportVector pivot{pose->x, pose->y + 0.5, pose->z};
  std::vector<NativeSceneAxisHandle> handles;
  constexpr std::size_t segments = 24;
  handles.reserve(3 * segments);
  for (std::size_t axis = 0; axis < 3; ++axis) {
    const auto u = axes[(axis + 1) % 3];
    const auto v = axes[(axis + 2) % 3];
    for (std::size_t segment = 0; segment < segments; ++segment) {
      const double angle = 2.0 * std::numbers::pi * segment / segments;
      NativeSceneAxisHandle handle;
      handle.axis = axes[axis];
      handle.bounds.entity = handles.size() + 1;
      const double coordinates[3]{pivot.x + 1.15 * (std::cos(angle) * u.x + std::sin(angle) * v.x),
                                  pivot.y + 1.15 * (std::cos(angle) * u.y + std::sin(angle) * v.y),
                                  pivot.z + 1.15 * (std::cos(angle) * u.z + std::sin(angle) * v.z)};
      for (std::size_t coordinate = 0; coordinate < 3; ++coordinate) {
        handle.instance.translation[coordinate] = static_cast<float>(coordinates[coordinate]);
        handle.instance.scale[coordinate] = 0.08F;
      }
      handle.instance.color[0] = handle.instance.color[1] = handle.instance.color[2] = 0.12F;
      handle.instance.color[axis] = 0.95F;
      handle.bounds.min = {coordinates[0] - 0.08, coordinates[1] - 0.08, coordinates[2] - 0.08};
      handle.bounds.max = {coordinates[0] + 0.08, coordinates[1] + 0.08, coordinates[2] + 0.08};
      handles.push_back(handle);
    }
  }
  return handles;
}

std::vector<NativeSceneAxisHandle>
NativeSceneScaleHandles(const nexora::editor::SceneDocument &scene,
                        std::span<const nexora::editor::PickCandidate> candidates,
                        nexora::editor::imgui::NativeSceneOrbit orbit, bool center_pivot) {
  auto handles = NativeSceneAxisHandles(scene, candidates, true, center_pivot);
  for (auto &handle : handles) {
    for (std::size_t coordinate = 0; coordinate < 3; ++coordinate) {
      handle.instance.scale[coordinate] = 0.16F;
      // A local cube may be rotated around any axis; sqrt(3) * 0.16 is conservative.
      const double center = handle.instance.translation[coordinate];
      const double radius = std::sqrt(3.0) * 0.16;
      const double low = center - radius, high = center + radius;
      if (coordinate == 0) {
        handle.bounds.min.x = low;
        handle.bounds.max.x = high;
      } else if (coordinate == 1) {
        handle.bounds.min.y = low;
        handle.bounds.max.y = high;
      } else {
        handle.bounds.min.z = low;
        handle.bounds.max.z = high;
      }
    }
  }
  if (handles.size() == 3) {
    const auto pose = NativeSceneGizmoFrame(scene, center_pivot);
    if (pose) {
      NativeSceneAxisHandle uniform;
      uniform.bounds.entity = 4;
      const double direction[3]{std::sin(orbit.yaw) * std::cos(orbit.pitch), std::sin(orbit.pitch),
                                std::cos(orbit.yaw) * std::cos(orbit.pitch)};
      const double pivot[3]{pose->x, pose->y + 0.5, pose->z};
      for (std::size_t coordinate = 0; coordinate < 3; ++coordinate) {
        uniform.instance.translation[coordinate] =
            static_cast<float>(pivot[coordinate] + 0.7 * direction[coordinate]);
        uniform.instance.scale[coordinate] = 0.13F;
      }
      uniform.instance.color[0] = 0.95F;
      uniform.instance.color[1] = 0.95F;
      uniform.instance.color[2] = 0.95F;
      const auto &center = uniform.instance.translation;
      uniform.bounds.min = {center[0] - 0.13, center[1] - 0.13, center[2] - 0.13};
      uniform.bounds.max = {center[0] + 0.13, center[1] + 0.13, center[2] + 0.13};
      handles.push_back(uniform);
    }
  }
  return handles;
}

nexora::editor::ViewportCamera NativeSceneCamera(nexora::editor::imgui::SceneOverviewCamera camera,
                                                 nexora::editor::imgui::NativeSceneOrbit orbit) {
  nexora::editor::ViewportCamera view;
  view.target = {std::clamp(camera.x, -100000.0, 100000.0), orbit.target_y,
                 std::clamp(camera.z, -100000.0, 100000.0)};
  view.position = {view.target.x + orbit.distance * std::sin(orbit.yaw) * std::cos(orbit.pitch),
                   view.target.y + orbit.distance * std::sin(orbit.pitch),
                   view.target.z + orbit.distance * std::cos(orbit.yaw) * std::cos(orbit.pitch)};
  view.vertical_fov_degrees = 0.85 * 180.0 / std::numbers::pi;
  return view;
}

struct NativeScenePickHit final {
  std::optional<nexora::runtime::Id> entity;
  std::optional<nexora::editor::ViewportVector> axis;
  std::optional<std::size_t> scale_axis;
  std::optional<nexora::editor::preview::MovePlane> plane{};
};

NativeScenePickHit PickNativeSceneProxy(const nexora::editor::SceneDocument &scene,
                                        Nexora::Presentation::SceneViewport viewport,
                                        nexora::editor::imgui::SceneOverviewCamera camera,
                                        nexora::editor::imgui::NativeSceneOrbit orbit,
                                        nexora::editor::imgui::NativeScenePickRequest request,
                                        bool local_axes, bool center_pivot,
                                        nexora::editor::imgui::NativeSceneTool tool,
                                        const NativeSceneMeshes &meshes) {
  if (request.x < viewport.x || request.y < viewport.y ||
      request.x >= viewport.x + viewport.width || request.y >= viewport.y + viewport.height)
    return {};
  const auto view = NativeSceneCamera(camera, orbit);
  const auto ray =
      nexora::editor::ViewportPickRay(view, viewport.width, viewport.height,
                                      request.x - viewport.x + 0.5, request.y - viewport.y + 0.5);
  if (!ray)
    return {};
  const auto candidates = NativeSceneProxyCandidates(scene, &meshes);
  std::optional<nexora::editor::PickHit> proxy;
  for (const auto &candidate : candidates) {
    if (!nexora::editor::PickNearest(*ray, std::span(&candidate, 1), 500.0))
      continue;
    const auto pose = scene.WorldTransform(candidate.entity);
    if (!pose)
      continue;
    const auto authored = meshes.entities.find(candidate.entity);
    const auto matrix = scene.WorldMatrix(candidate.entity);
    auto distance =
        authored != meshes.entities.end()
            ? (matrix ? nexora::editor::preview::PickMesh(*ray, *authored->second.geometry, *matrix)
                      : std::nullopt)
            : nexora::editor::PickOrientedBox(
                  *ray, {pose->x, pose->y + 0.5, pose->z},
                  {std::abs(pose->sx) * 0.45, std::abs(pose->sy) * 0.45, std::abs(pose->sz) * 0.45},
                  {pose->qx, pose->qy, pose->qz, pose->qw}, 500.0);
#if defined(NEXORA_HAS_2D)
    if (meshes.sprites && meshes.sprite_ranges.contains(candidate.entity) && matrix) {
      const auto source_distance = nexora::editor::preview::PickSceneSprite(
          *ray, *meshes.sprites->entities.at(candidate.entity), *matrix);
      if (authored == meshes.entities.end())
        distance = source_distance;
      else if (source_distance && (!distance || *source_distance < *distance))
        distance = source_distance;
    }
#endif
    if (distance && (!proxy || *distance < proxy->distance ||
                     (*distance == proxy->distance && candidate.entity < proxy->entity)))
      proxy = nexora::editor::PickHit{candidate.entity, *distance};
  }
  const auto handles =
      (tool == nexora::editor::imgui::NativeSceneTool::Select ||
       tool == nexora::editor::imgui::NativeSceneTool::Hand)
          ? std::vector<NativeSceneAxisHandle>{}
      : tool == nexora::editor::imgui::NativeSceneTool::Rotate
          ? NativeSceneRotationHandles(scene, candidates, local_axes, center_pivot)
      : tool == nexora::editor::imgui::NativeSceneTool::Scale
          ? NativeSceneScaleHandles(scene, candidates, orbit, center_pivot)
          : NativeSceneAxisHandles(scene, candidates, local_axes, center_pivot, true);
  std::optional<nexora::editor::PickHit> exact_gizmo;
  std::optional<nexora::editor::PickHit> padded_gizmo;
  for (const auto &handle : handles) {
    // About two screen pixels at the default camera distance. Thin visible handles need a
    // slightly larger hit volume because a rasterized edge pixel can fall outside the box ray.
    constexpr double pick_padding = 0.10;
    const auto &instance = handle.instance;
    const nexora::editor::ViewportVector center{instance.translation[0], instance.translation[1],
                                                instance.translation[2]};
    const std::array<double, 4> rotation{instance.rotation[0], instance.rotation[1],
                                         instance.rotation[2], instance.rotation[3]};
    const nexora::editor::ViewportVector half_extents{
        std::abs(instance.scale[0]), std::abs(instance.scale[1]), std::abs(instance.scale[2])};
    if (nexora::editor::PickNearest(*ray, std::span(&handle.bounds, 1), 500.0)) {
      const auto distance =
          nexora::editor::PickOrientedBox(*ray, center, half_extents, rotation, 500.0);
      if (distance &&
          (!exact_gizmo || *distance < exact_gizmo->distance ||
           (*distance == exact_gizmo->distance && handle.bounds.entity < exact_gizmo->entity)))
        exact_gizmo = nexora::editor::PickHit{handle.bounds.entity, *distance};
    }
    auto hit_bounds = handle.bounds;
    hit_bounds.min.x -= pick_padding;
    hit_bounds.min.y -= pick_padding;
    hit_bounds.min.z -= pick_padding;
    hit_bounds.max.x += pick_padding;
    hit_bounds.max.y += pick_padding;
    hit_bounds.max.z += pick_padding;
    if (!nexora::editor::PickNearest(*ray, std::span(&hit_bounds, 1), 500.0))
      continue;
    const auto distance = nexora::editor::PickOrientedBox(*ray, center,
                                                          {half_extents.x + pick_padding,
                                                           half_extents.y + pick_padding,
                                                           half_extents.z + pick_padding},
                                                          rotation, 500.0);
    if (distance &&
        (!padded_gizmo || *distance < padded_gizmo->distance ||
         (*distance == padded_gizmo->distance && handle.bounds.entity < padded_gizmo->entity)))
      padded_gizmo = nexora::editor::PickHit{handle.bounds.entity, *distance};
  }
  const auto gizmo = exact_gizmo ? exact_gizmo : padded_gizmo;
  if (gizmo && (!proxy || gizmo->distance < proxy->distance))
    return {.entity = std::nullopt,
            .axis = handles[gizmo->entity - 1].plane
                        ? std::nullopt
                        : std::optional{handles[gizmo->entity - 1].axis},
            .scale_axis = tool == nexora::editor::imgui::NativeSceneTool::Scale
                              ? std::optional<std::size_t>{gizmo->entity - 1}
                              : std::nullopt,
            .plane = handles[gizmo->entity - 1].plane};
  return {.entity = proxy ? std::optional{proxy->entity} : std::nullopt,
          .axis = std::nullopt,
          .scale_axis = std::nullopt};
}

std::optional<std::array<double, 3>> NativeSceneDragDelta(
    Nexora::Presentation::SceneViewport viewport, nexora::editor::imgui::SceneOverviewCamera camera,
    nexora::editor::imgui::NativeSceneOrbit orbit,
    nexora::editor::imgui::NativeSceneDragRequest request, const nexora::runtime::Transform &pose,
    std::optional<nexora::editor::ViewportVector> handle_axis = std::nullopt,
    std::optional<nexora::editor::preview::MovePlane> handle_plane = std::nullopt) {
  if (request.start_x < static_cast<std::int64_t>(viewport.x) ||
      request.start_y < static_cast<std::int64_t>(viewport.y) ||
      request.start_x >= static_cast<std::int64_t>(viewport.x) + viewport.width ||
      request.start_y >= static_cast<std::int64_t>(viewport.y) + viewport.height)
    return std::nullopt;
  const auto view = NativeSceneCamera(camera, orbit);
  const auto pick_ray = [&](std::int32_t x, std::int32_t y) {
    const auto pixel_x = std::clamp(static_cast<double>(x) - viewport.x + 0.5, 0.0,
                                    static_cast<double>(viewport.width));
    const auto pixel_y = std::clamp(static_cast<double>(y) - viewport.y + 0.5, 0.0,
                                    static_cast<double>(viewport.height));
    return nexora::editor::ViewportPickRay(view, viewport.width, viewport.height, pixel_x, pixel_y);
  };
  if (handle_plane) {
    const auto start = pick_ray(request.start_x, request.start_y);
    const auto end = pick_ray(request.end_x, request.end_y);
    return start && end ? nexora::editor::preview::MovePlaneDelta(*start, *end,
                                                                  {pose.x, pose.y + 0.5, pose.z},
                                                                  *handle_plane, request.snap_step)
                        : std::nullopt;
  }
  if (handle_axis || request.vertical) {
    const auto start_ray = pick_ray(request.start_x, request.start_y);
    const auto end_ray = pick_ray(request.end_x, request.end_y);
    if (!start_ray || !end_ray)
      return std::nullopt;
    const nexora::editor::ViewportVector axis_origin{pose.x, pose.y + 0.5, pose.z};
    const auto axis = handle_axis.value_or(nexora::editor::ViewportVector{0.0, 1.0, 0.0});
    const auto start = nexora::editor::AxisDragDistance(*start_ray, axis_origin, axis);
    const auto end = nexora::editor::AxisDragDistance(*end_ray, axis_origin, axis);
    if (!start || !end)
      return std::nullopt;
    const auto delta = nexora::editor::SnapToStep(*end - *start, request.snap_step);
    if (!std::isfinite(delta) || std::abs(delta) > 100000.0)
      return std::nullopt;
    return std::array{axis.x * delta, axis.y * delta, axis.z * delta};
  }
  const auto point_on_plane = [&](std::int32_t x,
                                  std::int32_t y) -> std::optional<nexora::editor::ViewportVector> {
    const auto ray = pick_ray(x, y);
    if (!ray || std::abs(ray->direction.y) < 1e-6)
      return std::nullopt;
    const auto distance = (pose.y - ray->origin.y) / ray->direction.y;
    if (!std::isfinite(distance) || distance < 0.0 || distance > 500.0)
      return std::nullopt;
    return nexora::editor::ViewportVector{ray->origin.x + ray->direction.x * distance, pose.y,
                                          ray->origin.z + ray->direction.z * distance};
  };
  const auto start = point_on_plane(request.start_x, request.start_y);
  const auto end = point_on_plane(request.end_x, request.end_y);
  if (!start || !end)
    return std::nullopt;
  const auto dx = nexora::editor::SnapToStep(end->x - start->x, request.snap_step);
  const auto dz = nexora::editor::SnapToStep(end->z - start->z, request.snap_step);
  if (!std::isfinite(dx) || !std::isfinite(dz) || std::abs(dx) > 100000.0 ||
      std::abs(dz) > 100000.0)
    return std::nullopt;
  return std::array{dx, 0.0, dz};
}

std::optional<double> NativeSceneDragAngle(Nexora::Presentation::SceneViewport viewport,
                                           nexora::editor::imgui::SceneOverviewCamera camera,
                                           nexora::editor::imgui::NativeSceneOrbit orbit,
                                           nexora::editor::imgui::NativeSceneDragRequest request,
                                           const nexora::runtime::Transform &pose,
                                           nexora::editor::ViewportVector axis) {
  if (request.start_x < static_cast<std::int64_t>(viewport.x) ||
      request.start_y < static_cast<std::int64_t>(viewport.y) ||
      request.start_x >= static_cast<std::int64_t>(viewport.x) + viewport.width ||
      request.start_y >= static_cast<std::int64_t>(viewport.y) + viewport.height)
    return std::nullopt;
  const auto view = NativeSceneCamera(camera, orbit);
  const auto ray = [&](std::int32_t x, std::int32_t y) {
    return nexora::editor::ViewportPickRay(view, viewport.width, viewport.height,
                                           std::clamp(static_cast<double>(x) - viewport.x + 0.5,
                                                      0.0, static_cast<double>(viewport.width)),
                                           std::clamp(static_cast<double>(y) - viewport.y + 0.5,
                                                      0.0, static_cast<double>(viewport.height)));
  };
  const auto start = ray(request.start_x, request.start_y);
  const auto end = ray(request.end_x, request.end_y);
  if (!start || !end)
    return std::nullopt;
  return nexora::editor::RotationDragAngle(*start, *end, {pose.x, pose.y + 0.5, pose.z}, axis);
}

std::optional<double> NativeSceneDragScaleFactor(
    Nexora::Presentation::SceneViewport viewport, nexora::editor::imgui::SceneOverviewCamera camera,
    nexora::editor::imgui::NativeSceneOrbit orbit,
    nexora::editor::imgui::NativeSceneDragRequest request, const nexora::runtime::Transform &pose,
    nexora::editor::ViewportVector axis) {
  if (request.start_x < static_cast<std::int64_t>(viewport.x) ||
      request.start_y < static_cast<std::int64_t>(viewport.y) ||
      request.start_x >= static_cast<std::int64_t>(viewport.x) + viewport.width ||
      request.start_y >= static_cast<std::int64_t>(viewport.y) + viewport.height)
    return std::nullopt;
  const auto view = NativeSceneCamera(camera, orbit);
  const auto ray = [&](std::int32_t x, std::int32_t y) {
    return nexora::editor::ViewportPickRay(view, viewport.width, viewport.height,
                                           std::clamp(static_cast<double>(x) - viewport.x + 0.5,
                                                      0.0, static_cast<double>(viewport.width)),
                                           std::clamp(static_cast<double>(y) - viewport.y + 0.5,
                                                      0.0, static_cast<double>(viewport.height)));
  };
  const auto start_ray = ray(request.start_x, request.start_y);
  const auto end_ray = ray(request.end_x, request.end_y);
  if (!start_ray || !end_ray)
    return std::nullopt;
  const nexora::editor::ViewportVector pivot{pose.x, pose.y + 0.5, pose.z};
  const auto start = nexora::editor::AxisDragDistance(*start_ray, pivot, axis);
  const auto end = nexora::editor::AxisDragDistance(*end_ray, pivot, axis);
  return start && end ? nexora::editor::ScaleDragFactor(*start, *end) : std::nullopt;
}

std::optional<double>
NativeSceneDragUniformScaleFactor(Nexora::Presentation::SceneViewport viewport,
                                  nexora::editor::imgui::NativeSceneDragRequest request) {
  if (request.start_x < static_cast<std::int64_t>(viewport.x) ||
      request.start_y < static_cast<std::int64_t>(viewport.y) ||
      request.start_x >= static_cast<std::int64_t>(viewport.x) + viewport.width ||
      request.start_y >= static_cast<std::int64_t>(viewport.y) + viewport.height)
    return std::nullopt;
  return std::exp(
      std::clamp((static_cast<double>(request.start_y) - request.end_y) / 100.0, -4.0, 4.0));
}

double NativeSceneScaleFactorWithSnap(double factor, bool snap) {
  return snap ? std::max(nexora::editor::kMinGizmoScaleFactor,
                         1.0 + nexora::editor::SnapToStep(factor - 1.0, 0.25))
              : factor;
}

double NativeSceneRotationAngleWithSnap(double angle, bool snap) {
  return snap ? nexora::editor::SnapToStep(angle, std::numbers::pi / 12.0) : angle;
}

Nexora::Presentation::SurfaceStatus DrawNativeScenePreview(
    Nexora::Presentation::RenderSurface &surface, const nexora::editor::SceneDocument &scene,
    Nexora::Presentation::SceneViewport viewport, nexora::editor::imgui::SceneOverviewCamera camera,
    nexora::editor::imgui::NativeSceneOrbit orbit, bool local_axes, bool center_pivot,
    nexora::editor::imgui::NativeSceneTool tool, std::optional<std::array<double, 3>> drag_preview,
    std::optional<std::pair<nexora::editor::ViewportVector, double>> rotation_preview,
    std::optional<std::pair<std::size_t, double>> scale_preview, const NativeSceneMeshes &meshes,
    const nexora::editor::MaterialAssetCatalog &materials, std::uint64_t generation,
    bool sampled = false
#if defined(NEXORA_HAS_2D)
    ,
    const nexora::editor::preview::SceneSpriteTextures *sprite_textures = nullptr
#endif
) {
  const auto candidates = NativeSceneProxyCandidates(scene, &meshes);
  std::vector<nexora::runtime::Id> material_entities;
  for (const auto &candidate : candidates)
    if (meshes.entities.contains(candidate.entity))
      material_entities.push_back(candidate.entity);
  auto palette = nexora::editor::preview::PrepareMaterialPalette(scene, materials, generation,
                                                                 material_entities);
  std::vector<Nexora::Presentation::UiTextureUpload> sprite_uploads;
#if defined(NEXORA_HAS_2D)
  std::unordered_map<std::uint64_t, std::uint32_t> sprite_materials;
  if (sprite_textures) {
    sprite_uploads = sprite_textures->Uploads();
    for (const auto &upload : sprite_uploads) {
      if (palette.materials.size() == 64)
        return Nexora::Presentation::SurfaceStatus::Unsupported;
      Nexora::Presentation::SceneMaterial material;
      material.textureId = material.emissionTextureId = upload.textureId;
      material.emission = {1, 1, 1};
      material.unlit = true;
      material.castsShadow = false;
      material.alphaCutoff = .5F;
      sprite_materials.emplace(upload.textureId,
                               static_cast<std::uint32_t>(palette.materials.size()));
      palette.materials.push_back(material);
      palette.authored = true;
    }
  }
#endif
  const auto handles =
      (tool == nexora::editor::imgui::NativeSceneTool::Select ||
       tool == nexora::editor::imgui::NativeSceneTool::Hand)
          ? std::vector<NativeSceneAxisHandle>{}
      : tool == nexora::editor::imgui::NativeSceneTool::Rotate
          ? NativeSceneRotationHandles(scene, candidates, local_axes, center_pivot)
      : tool == nexora::editor::imgui::NativeSceneTool::Scale
          ? NativeSceneScaleHandles(scene, candidates, orbit, center_pivot)
          : NativeSceneAxisHandles(scene, candidates, local_axes, center_pivot, true);
  const std::unordered_set<nexora::runtime::Id> selected(scene.Selection().begin(),
                                                         scene.Selection().end());
  std::optional<nexora::editor::GizmoOperation> operation;
  if (drag_preview) {
    operation.emplace();
    operation->translation = {(*drag_preview)[0], (*drag_preview)[1], (*drag_preview)[2]};
  } else if (rotation_preview) {
    operation.emplace();
    operation->kind = nexora::editor::GizmoOperation::Kind::Rotate;
    operation->axis = rotation_preview->first;
    operation->angle = rotation_preview->second;
  } else if (scale_preview) {
    operation.emplace();
    operation->kind = nexora::editor::GizmoOperation::Kind::Scale;
    const auto [axis, factor] = *scale_preview;
    if (axis == 0)
      operation->factors.x = factor;
    else if (axis == 1)
      operation->factors.y = factor;
    else if (axis == 2)
      operation->factors.z = factor;
    else
      operation->factors = {factor, factor, factor};
  }
  std::optional<std::unordered_map<nexora::runtime::Id, nexora::runtime::Transform>> preview;
  std::optional<std::unordered_map<nexora::runtime::Id, nexora::runtime::TransformMatrix>>
      matrix_preview;
  if (operation) {
    std::vector<nexora::editor::SceneDocument::NodeKey> keys;
    for (const auto id : scene.Selection()) {
      if (const auto key = scene.Key(id))
        keys.push_back(*key);
    }
    NativeSceneOperationPivot(scene, center_pivot, *operation);
    preview = scene.PreviewSelectionGizmo(keys, *operation);
    matrix_preview = scene.PreviewSelectionGizmoMatrices(keys, *operation);
  }
  camera.x = std::clamp(camera.x, -100000.0, 100000.0);
  camera.z = std::clamp(camera.z, -100000.0, 100000.0);
  std::vector<Nexora::Presentation::SceneInstance> instances;
  instances.reserve(candidates.size() + handles.size() + 1);
  Nexora::Presentation::SceneInstance ground{};
  ground.translation[0] = static_cast<float>(camera.x);
  ground.translation[1] = -0.35F;
  ground.translation[2] = static_cast<float>(camera.z);
  ground.scale[0] = ground.scale[2] = 12.0F;
  ground.scale[1] = 0.1F;
  ground.color[0] = 0.24F;
  ground.color[1] = 0.28F;
  ground.color[2] = 0.34F;
  instances.push_back(ground);
  struct AuthoredInstance {
    std::uint64_t resource;
    nexora::runtime::Id entity;
    Nexora::Presentation::SceneInstance instance;
  };
  std::vector<AuthoredInstance> authored_instances;
#if defined(NEXORA_HAS_2D)
  struct SpriteInstance final {
    nexora::runtime::Id entity;
    Nexora::Presentation::SceneInstance instance;
    std::uint32_t material{};
  };
  std::vector<SpriteInstance> source_instances;
#endif
  for (const auto &candidate : candidates) {
    const auto pose = preview ? std::optional{preview->at(candidate.entity)}
                              : scene.WorldTransform(candidate.entity);
    if (!pose)
      continue;
    Nexora::Presentation::SceneInstance instance{};
    instance.translation[0] = static_cast<float>(pose->x);
    instance.translation[1] = static_cast<float>(pose->y + 0.5);
    instance.translation[2] = static_cast<float>(pose->z);
    instance.scale[0] = static_cast<float>(pose->sx * 0.45);
    instance.scale[1] = static_cast<float>(pose->sy * 0.45);
    instance.scale[2] = static_cast<float>(pose->sz * 0.45);
    instance.rotation[0] = static_cast<float>(pose->qx);
    instance.rotation[1] = static_cast<float>(pose->qy);
    instance.rotation[2] = static_cast<float>(pose->qz);
    instance.rotation[3] = static_cast<float>(pose->qw);
    const bool is_selected = selected.contains(candidate.entity);
    instance.color[0] = is_selected ? 1.0F : 0.35F;
    instance.color[1] = is_selected ? 0.75F : 0.65F;
    instance.color[2] = is_selected ? 0.2F : 1.0F;
    if (const auto authored = meshes.entities.find(candidate.entity);
        authored != meshes.entities.end()) {
      const auto matrix = matrix_preview ? std::optional{matrix_preview->at(candidate.entity)}
                                         : scene.WorldMatrix(candidate.entity);
      auto exact = matrix ? nexora::editor::preview::AffineInstance(*matrix) : std::nullopt;
      if (!exact)
        continue;
      std::ranges::copy(instance.color, exact->color);
      if (palette.entities.at(candidate.entity) != 0)
        std::fill(std::begin(exact->color), std::end(exact->color), 1.0F);
      authored_instances.push_back({authored->second.resource, candidate.entity, *exact});
    } else {
#if defined(NEXORA_HAS_2D)
      if (!sprite_textures || !meshes.sprite_ranges.contains(candidate.entity))
#endif
        instances.push_back(instance);
    }
#if defined(NEXORA_HAS_2D)
    if (sprite_textures && meshes.sprites && meshes.sprite_ranges.contains(candidate.entity)) {
      const auto &plane = *meshes.sprites->entities.at(candidate.entity);
      const auto texture = sprite_textures->Resolve(*plane.assets.atlas);
      const auto matrix = matrix_preview ? std::optional{matrix_preview->at(candidate.entity)}
                                         : scene.WorldMatrix(candidate.entity);
      const auto exact = matrix ? nexora::editor::preview::AffineInstance(*matrix) : std::nullopt;
      if (!texture || !sprite_materials.contains(texture) || !exact)
        return Nexora::Presentation::SurfaceStatus::InvalidDescriptor;
      source_instances.push_back({candidate.entity, *exact, sprite_materials.at(texture)});
    }
#endif
  }
  for (const auto &handle : handles) {
    auto instance = handle.instance;
    if (drag_preview)
      for (std::size_t coordinate = 0; coordinate < 3; ++coordinate)
        instance.translation[coordinate] += static_cast<float>((*drag_preview)[coordinate]);
    instances.push_back(instance);
  }
  std::vector<Nexora::Presentation::SceneMeshBatch> batches;
  batches.push_back({0, 36, 0, static_cast<std::uint32_t>(instances.size())});
  for (const auto &[resource, entity, instance] : authored_instances) {
    const auto range = meshes.ranges.at(resource);
    batches.push_back({range.firstIndex, range.indexCount,
                       static_cast<std::uint32_t>(instances.size()), 1,
                       palette.entities.at(entity)});
    instances.push_back(instance);
  }
#if defined(NEXORA_HAS_2D)
  for (const auto &source : source_instances) {
    const auto range = meshes.sprite_ranges.at(source.entity);
    batches.push_back({range.firstIndex, range.indexCount,
                       static_cast<std::uint32_t>(instances.size()), 1, source.material});
    instances.push_back(source.instance);
  }
#endif
  if (instances.size() > 4096 || batches.size() > 4096)
    return Nexora::Presentation::SurfaceStatus::Unsupported;
  const nexora::math::Vector3 target{static_cast<float>(camera.x),
                                     static_cast<float>(orbit.target_y),
                                     static_cast<float>(camera.z)};
  const nexora::math::Vector3 eye{
      target.x + static_cast<float>(orbit.distance * std::sin(orbit.yaw) * std::cos(orbit.pitch)),
      target.y + static_cast<float>(orbit.distance * std::sin(orbit.pitch)),
      target.z + static_cast<float>(orbit.distance * std::cos(orbit.yaw) * std::cos(orbit.pitch))};
  const auto mvp = nexora::math::PerspectiveRadians(
                       0.85F, static_cast<float>(viewport.width) / viewport.height, 0.1F, 500.0F) *
                   nexora::math::LookAt(eye, target);
  Nexora::Presentation::SceneDrawData draw{};
  std::optional<nexora::editor::preview::Geometry> lit_geometry;
  if (palette.authored) {
    lit_geometry = meshes.geometry;
    if (!nexora::editor::preview::PrepareMaterialTangents(*lit_geometry))
      return Nexora::Presentation::SurfaceStatus::InvalidDescriptor;
    draw.pbr = true;
    draw.materials = palette.materials;
    draw.cameraPosition = {eye.x, eye.y, eye.z};
  }
  draw.vertices = lit_geometry ? lit_geometry->vertices : meshes.geometry.vertices;
  draw.retainMeshGeometry = surface.SupportsSceneGeometryResidency();
  draw.indices = meshes.geometry.indices;
  draw.batches = batches;
  draw.instances = instances;
  draw.textureUploads = sprite_uploads;
  draw.viewport = sampled ? Nexora::Presentation::SceneViewport{} : viewport;
  draw.offscreen = draw.sampledByUi = sampled;
  std::memcpy(draw.model_view_projection, mvp.values.data(), sizeof(draw.model_view_projection));
  return surface.DrawScene(draw);
}

int RunGraphical(std::optional<ProjectState> project,
                 nexora::editor::RecentProjectStore &recent_projects,
                 nexora::editor::ProjectAccess selector_access, std::uint32_t frame_limit,
                 bool native_scene_preview,
                 const std::optional<std::string> &initial_gameplay_library, bool start_play,
                 nexora::editor::app::StartupSplash &splash, bool fallback_scene_overview = false) {
  splash.Stage(nexora::editor::app::StartupStage::Graphics);
  Nexora::Presentation::RenderSurfaceDescriptor surface_descriptor{
      "Nexora Editor",
      1280,
      720,
      true,
      Nexora::Presentation::SurfaceBackend::Automatic,
      Nexora::Presentation::PresentMode::VSync,
      Nexora::Presentation::ColorSpace::Srgb,
      true};
#if defined(_WIN32) || defined(__linux__)
  surface_descriptor.initiallyVisible = false;
#endif
  bool reveal_main_window = !surface_descriptor.initiallyVisible;
  auto created = Nexora::Presentation::CreateRenderSurface(surface_descriptor);
  if (!created) {
    std::cerr << "graphical shell unavailable: " << created.reason << '\n';
    return 1;
  }
  splash.PrepareMainWindow();
  splash.Stage(nexora::editor::app::StartupStage::Workspace);
  nexora::editor::imgui::EditorImGuiHost ui;
  ui.SetUiOutputSrgb(created.surface->Diagnostics().uiTargetEncodesSrgb);
  const auto appearance_path =
      recent_projects.Path().empty()
          ? nexora::editor::RecentProjectStore::DefaultPath().replace_filename("appearance")
          : std::filesystem::path(recent_projects.Path()).replace_filename("appearance");
  std::string appearance_status;
  const auto appearance = nexora::editor::LoadEditorColorTheme(appearance_path, &appearance_status);
  ui.SetColorTheme(appearance.value_or(nexora::editor::EditorColorTheme::Dark), appearance_status);

#if defined(_WIN32)
  ui.SetProjectLocationPicker(
      [](nexora::editor::imgui::ProjectSelectorAction action, std::string &error) {
        return nexora::editor::app::PickProjectLocation(
            action == nexora::editor::imgui::ProjectSelectorAction::Create, error);
      });
#endif
  nexora::editor::TelemetryConsent local_diagnostics;
  std::optional<nexora::foundation::Uuid> reflected_project;
  std::filesystem::path reflected_root;
  const auto load_reflected_metadata = [&](const nexora::editor::ProjectWorkspace &workspace) {
    std::string error;
    const auto metadata = nexora::editor::ReflectedInspector::LoadProject(workspace.Root(), &error);
    // Invalid replacement metadata revokes interpretation; it never reuses an old format.
    static_cast<void>(
        ui.SetReflectedInspector(metadata.value_or(nexora::editor::ReflectedInspector{})));
    reflected_project = workspace.Project().id;
    reflected_root = workspace.Root();
    if (!metadata)
      std::cerr << "Inspector reflection metadata rejected; component bytes preserved.\n";
  };
  nexora::editor::PluginManager extensions;
  std::cerr << "diagnostic privacy: enabled=0 retained=0 storage=none transport=none\n";
  ui.SetNativeScenePreview(native_scene_preview);
  if (initial_gameplay_library)
    ui.SetGameplayLibrary(*initial_gameplay_library);
  nexora::core::JobSystem import_jobs{1};
  import_jobs.Start();
  nexora::editor::AssetImportQueue imports{import_jobs};
  nexora::editor::StaticProjectExportJob static_export{import_jobs};
  nexora::editor::SceneComparisonJob scene_comparison{import_jobs};
  nexora::editor::SceneMergeCandidateJob scene_merge_candidate{import_jobs};
  std::optional<nexora::editor::imgui::SceneMergeUiRequest> scene_merge_binding;
  nexora::editor::SceneMergeCandidateSnapshot scene_merge_view;
  struct PendingSceneMergePublication final {
    nexora::editor::SceneMergePublication capability;
    nexora::editor::imgui::SceneMergePublicationPreview preview;
  };
  std::optional<PendingSceneMergePublication> scene_merge_publication;
  std::uint64_t scene_merge_publication_identity{}, scene_merge_published_review{};

  nexora::editor::BuildProcess build_process{import_jobs};
  nexora::editor::GitStatusProvider git_status{import_jobs};
  nexora::editor::GitDiffProvider git_diff{import_jobs};
  std::uint64_t git_scope = 1;
  bool git_scope_exhausted{};
  nexora::foundation::Uuid git_project_id{};
  std::filesystem::path git_project_root, no_git_root;
  std::uint64_t build_scope = 1;
  nexora::foundation::Uuid build_project_id{};
  std::uint64_t build_reported_operation{};
  nexora::editor::BuildProcessPhase build_reported_phase{};
  nexora::editor::ProjectContentSession content;
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
  std::string extension_test_geometry;
  std::uint64_t extension_test_revision{};
  std::string play_memory_test_geometry, play_memory_test_text;
  std::string scene_merge_test_geometry, build_console_test_geometry;
  std::optional<std::size_t> script_console_visible_evidence;
  std::optional<std::size_t> game_build_console_visible_evidence;
  std::optional<std::size_t> game_run_console_visible_evidence;
  std::optional<std::array<int, 3>> native_scene_presented_test_state;
  std::uint64_t scene_merge_test_review{};
  std::optional<std::size_t> scene_merge_test_name;
#endif
  struct PendingProject final {
    ProjectState candidate;
    nexora::editor::ImportOperationId import{};
    bool created{};
  };
  std::optional<PendingProject> pending_project;
  std::string layout_error;
  const auto load_layout = [&](nexora::editor::ProjectWorkspace &workspace) {
    layout_error.clear();
    if (const auto layout = workspace.LoadEditorLayout(&layout_error);
        layout && !ui.LoadLayout(*layout))
      std::cerr << "ignored invalid editor layout\n";
    else if (!layout_error.empty())
      std::cerr << layout_error << '\n';
  };
  bool gameplay_settings_invalid = false;
  std::string loaded_gameplay_library;
  bool input_settings_deferred = false;
  std::unique_ptr<nexora::editor::ProjectBuildSettingsSession> build_settings;
  const auto load_build_settings = [&](nexora::editor::ProjectWorkspace &workspace) {
    build_settings = std::make_unique<nexora::editor::ProjectBuildSettingsSession>(workspace);
    std::string error;
    const bool ready = build_settings->Reload(&error);
    auto settings = build_settings->Settings().value_or(nexora::editor::ProjectBuildSettings{});
    if (ready && build_settings->Settings() &&
        !build_settings->Reconcile(settings, content.Browser(), &error))
      error = "Repair scene identities before building: " + error;
    ui.SetProjectBuildSettings(workspace, std::move(settings), ready,
                               error.empty() && !build_settings->Settings()
                                   ? "No build settings yet. Add a saved scene and save settings."
                                   : error);
  };
  const auto load_input_settings = [&](nexora::editor::ProjectWorkspace &workspace) {
    input_settings_deferred = workspace.HasRecoveryJournal();
    std::string error;
    const auto bindings = workspace.LoadPlayInputBindings(&error);
    static_cast<void>(
        ui.SetGameInputBindings(bindings.value_or(nexora::editor::PlayInputBindings{}), workspace));
    ui.SetGameInputBindingsStatus(error);
    if (!error.empty())
      std::cerr << "ignored input settings: " << error << '\n';
  };
  const auto load_gameplay_settings = [&](nexora::editor::ProjectWorkspace &workspace) {
    load_build_settings(workspace);
    std::string error;
    const auto saved = workspace.LoadGameplayLibrary(&error);
    gameplay_settings_invalid = !error.empty();
    loaded_gameplay_library = saved.value_or("");
    if (!error.empty())
      std::cerr << "ignored gameplay settings: " << error << '\n';
    ui.SetGameplayLibrary(initial_gameplay_library.value_or(loaded_gameplay_library),
                          content.Browser().ProjectGeneration());
    load_input_settings(workspace);
  };
  std::uint64_t project_generation = 1;
  if (project) {
    if (!content.Open(project->workspace, project->assets, project_generation,
                      project->workspace.Writable(), &layout_error)) {
      std::cerr << layout_error << '\n';
      return 1;
    }
    load_layout(project->workspace);
    load_gameplay_settings(project->workspace);
  }
  nexora::editor::MeshAssetCatalog meshes;
  nexora::editor::MaterialAssetCatalog materials;
  if (project && !materials.PublishContent(content.Browser(), &layout_error))
    std::cerr << "material catalog warning: " << layout_error << '\n';
  if (project && !meshes.PublishContent(content.Browser(), &layout_error))
    std::cerr << "mesh catalog warning: " << layout_error << '\n';
  std::uint64_t mesh_content_revision = content.Browser().Revision();
  std::uint64_t mesh_content_generation = content.Browser().ProjectGeneration();
  nexora::editor::ProductShell shell;
  splash.Stage(nexora::editor::app::StartupStage::Scene);
  nexora::runtime::World world;
  const auto scene_id = world.LoadScene("Main");
  if (!world.Activate(scene_id)) {
    std::cerr << "failed to activate the editor scene\n";
    return 1;
  }
  nexora::editor::SceneDocument primary_scene(world, scene_id);
  std::unique_ptr<nexora::editor::SceneFileSession> primary_scene_files;
  std::unique_ptr<nexora::editor::PrefabDocumentSession> prefab_documents;
  std::optional<nexora::editor::PrefabPropertyReview> prefab_review;
  std::optional<nexora::editor::PrefabRebaseReview> prefab_rebase;
  std::uint64_t prefab_project_scope{};
  std::filesystem::path prefab_project_root;
  nexora::foundation::Uuid prefab_project;
  // The main shell never installs additive documents; supporting Core paths remain isolated.
  std::unique_ptr<nexora::editor::AdditiveSceneSession> scene_documents;
  std::unique_ptr<nexora::editor::AdditiveSceneComposition> scene_composition;
  bool composition_restore_blocked = false;
  std::string composition_restore_error;
  bool composition_was_persisted = false;
  // The presentation host borrows the active document for selection/view state. Source mutation
  // requires scene_authoring_allowed(), in addition to the ImGui reference controls.
  const auto active_scene = [&]() -> nexora::editor::SceneDocument & {
    if (scene_documents)
      if (const auto id = scene_documents->Active())
        if (const auto *document = scene_documents->Document(*id))
          return *const_cast<nexora::editor::SceneDocument *>(document);
    return primary_scene;
  };
  const auto active_files = [&]() -> nexora::editor::SceneFileSession * {
    if (scene_documents)
      if (const auto id = scene_documents->Active())
        if (const auto *files = scene_documents->Files(*id))
          return const_cast<nexora::editor::SceneFileSession *>(files);
    return primary_scene_files.get();
  };
  const auto scene_authoring_allowed = [&] {
    if (!project || !project->workspace.Writable() || composition_restore_blocked)
      return false;
    if (!scene_documents)
      return !project->workspace.HasRecoveryJournal();
    const auto id = scene_documents->Active();
    return id && scene_documents->EditableDocument(*id);
  };
  struct SceneViews final {
    nexora::editor::imgui::SceneOverviewCamera overview;
    nexora::editor::imgui::NativeSceneOrbit orbit;
    bool overview_failed{}, preview_failed{};
  };
  std::unordered_map<std::filesystem::path, SceneViews> retained_scene_views;
  nexora::runtime::PlaySession play(world);
  std::optional<nexora::editor::PrefabPlacementOverrideReview> prefab_instance_review;
  std::optional<nexora::editor::imgui::PrefabPlacementSourceRequest> prefab_instance_scope;
  std::uint64_t prefab_instance_review_serial{};
  std::optional<nexora::editor::PrefabPlacementRebaseReview> prefab_rebase_review;
  std::optional<nexora::editor::imgui::PrefabPlacementSourceRequest> prefab_rebase_scope;
  std::uint64_t prefab_rebase_serial{};
  nexora::core::AsyncLogService core_logs{1024};
  core_logs.Start();
  nexora::runtime::RuntimeConsole console{1024};
  nexora::editor::preview::CoreConsoleIngress console_ingress{core_logs, console, "NexoraEditor"};
  nexora::editor::preview::BuildConsoleIngress build_console_ingress{console};
  nexora::editor::preview::BuildDiagnosticIngress build_diagnostic_ingress{console};
#if NEXORA_ASSET_PIPELINE_ENABLED
  nexora::editor::preview::ScriptBuildConsoleIngress script_build_console_ingress{console};
  nexora::editor::preview::ScriptBuildOutputIngress script_build_output_ingress{core_logs};
  nexora::editor::preview::GameBuildConsoleIngress game_build_console_ingress{console};
  nexora::editor::preview::GameRunConsoleIngress game_run_console_ingress{console};
#endif
  nexora::editor::ProfileSession profile{240};
  std::optional<Nexora::Presentation::SceneViewport> native_scene_viewport_reported;
  std::optional<NativeSceneMeshes> native_scene_meshes;
#if defined(NEXORA_HAS_2D)
  nexora::editor::preview::SceneSpriteTextures scene_sprite_textures;
#endif
  std::shared_ptr<const nexora::editor::MeshAssetCatalog> play_meshes;
  std::optional<nexora::editor::preview::MaterialPalette> play_materials;
  std::optional<Nexora::Presentation::SceneViewport> native_game_viewport_reported;
  std::size_t unavailable_meshes = 0;
  std::optional<std::array<std::size_t, 3>> native_mesh_geometry_reported;
  std::optional<nexora::editor::ViewportVector> native_scene_drag_axis;
  std::optional<nexora::editor::preview::MovePlane> native_scene_drag_plane;
  bool native_scene_drag_rotate = false;
  std::optional<std::size_t> native_scene_drag_scale_axis;
  const auto log = [&](nexora::runtime::RuntimeLogSeverity severity, std::string category,
                       std::string message) {
    auto level = nexora::core::LogLevel::Info;
    switch (severity) {
    case nexora::runtime::RuntimeLogSeverity::Trace:
      level = nexora::core::LogLevel::Trace;
      break;
    case nexora::runtime::RuntimeLogSeverity::Info:
      break;
    case nexora::runtime::RuntimeLogSeverity::Warning:
      level = nexora::core::LogLevel::Warning;
      break;
    case nexora::runtime::RuntimeLogSeverity::Error:
      level = nexora::core::LogLevel::Error;
      break;
    case nexora::runtime::RuntimeLogSeverity::Fatal:
      level = nexora::core::LogLevel::Fatal;
      break;
    }
    core_logs.Write(level, std::move(category), std::move(message));
  };
#if defined(NEXORA_HAS_2D)
  std::pair<std::uint64_t, std::string> scene_sprite_reported;
  std::optional<std::pair<std::uint64_t, Nexora::Presentation::SurfaceStatus>>
      scene_sprite_native_rejection;
  const auto stage_scene_sprites = [&](NativeSceneMeshes &prepared) {
    auto unavailable = prepared.sprites ? prepared.sprites->unavailable : 1;
    bool admitted{};
    try {
      admitted = scene_sprite_textures.Prepare(prepared);
    } catch (const std::exception &) {
      admitted = false;
    }
    if (!admitted) {
      unavailable += prepared.sprite_ranges.size();
      static_cast<void>(scene_sprite_textures.Clear());
      prepared.sprite_ranges.clear();
      prepared.sprites.reset();
    }
    std::string message;
    if (unavailable)
      message = std::to_string(unavailable) + " source previews unavailable; see Console.";
    ui.SetSceneSpriteStatus(message);
    const auto observation = std::pair{project_generation, message};
    if (scene_sprite_reported != observation && unavailable)
      log(nexora::runtime::RuntimeLogSeverity::Warning, "Scene", message);
    scene_sprite_reported = observation;
  };
#endif
  nexora::editor::preview::ReloadablePlayGameplayModule gameplay(
      [&](std::uint32_t level, std::string message) {
        if (std::getenv("NEXORA_SCRIPT_RELOAD_EVIDENCE"))
          std::cerr << "script reload gameplay: " << message << '\n';
        core_logs.Write(static_cast<nexora::core::LogLevel>(level), "Gameplay", std::move(message));
      },
      [&] { core_logs.ReportRejected(); });
#if NEXORA_ASSET_PIPELINE_ENABLED
  std::unique_ptr<nexora::editor::preview::PackagedPlayContext> packaged_play;
  bool packaged_module_pending{};
  const auto packaged_two_d = [&] {
    nexora::editor::preview::PlayTwoDBinding binding;
#if defined(NEXORA_HAS_2D)
    if (packaged_play)
      binding.game = packaged_play->Sprites();
#endif
    return binding;
  };
#if defined(NEXORA_HAS_2D)
  std::unique_ptr<nexora::editor::preview::PackagedSpriteTextures> packaged_sprite_textures;
  std::unique_ptr<nexora::editor::preview::PackagedSpriteReimport> packaged_sprite_reimport;
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
  std::size_t packaged_sprite_visible{};
#endif
#endif
  nexora::editor::preview::LiveGameScript live_script;
#endif
  const auto stop_play = [&] {
#if NEXORA_ASSET_PIPELINE_ENABLED
    const auto stopped_script_play = live_script.Active() ? live_script.Current().play : 0;
    live_script.Stop();
    if (packaged_play)
      packaged_play->Scenes().Stop();
#endif
    gameplay.Unload();
    if (play.State() != nexora::runtime::PlayState::Stopped)
      static_cast<void>(play.Stop());
#if NEXORA_ASSET_PIPELINE_ENABLED
#if defined(NEXORA_HAS_2D)
    packaged_sprite_reimport.reset();
    packaged_sprite_textures.reset();
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
    packaged_sprite_visible = 0;
#endif
#endif
    packaged_play.reset();
    packaged_module_pending = false;
    if (stopped_script_play && std::getenv("NEXORA_SCRIPT_RELOAD_EVIDENCE"))
      std::cerr << "script reload stopped: play=" << stopped_script_play << '\n';
#endif
  };
  struct PlayLifetime final {
    const decltype(stop_play) &stop;
    ~PlayLifetime() { stop(); }
  } play_lifetime{stop_play};
#if NEXORA_ASSET_PIPELINE_ENABLED
  const auto start_script = [&](std::string &error) {
    if (!project || !build_settings || !build_settings->Ready() || !build_settings->Settings() ||
        project->workspace.HasExternalChange()) {
      error = "Reload the project and saved Build Settings before starting scripts.";
      return false;
    }
    auto tools = nexora::editor::preview::InstalledGameBuildTools(&error);
    if (!tools)
      return false;
    std::vector<nexora::editor::GameBuildSource> scope;
    for (const auto &path : {"project.nexora", "project.build.json"}) {
      auto source = nexora::editor::ReadGameBuildSource(project->workspace.Root(), path, 256 * 1024,
                                                        false, &error);
      if (!source || !source->bytes)
        return false;
      if (std::string_view(path) == "project.build.json") {
        const auto settings = nexora::editor::ParseProjectBuildSettings(
            {reinterpret_cast<const char *>(source->bytes->data()), source->bytes->size()}, &error);
        if (!settings || *settings != *build_settings->Settings()) {
          error = "Saved Build Settings changed; reload them before starting scripts.";
          return false;
        }
      }
      scope.push_back(std::move(*source));
    }
    nexora::editor::GameScriptBuildRequest request;
    request.project_root = project->workspace.Root();
    request.temporary_parent = std::filesystem::canonical(std::filesystem::temp_directory_path());
    request.tools = std::move(*tools);
    const auto &manifest = build_settings->Settings()->build.script_manifest;
    request.script_manifest =
        std::filesystem::path(std::u8string(manifest.begin(), manifest.end()));
    return live_script.Start({content.Browser().ProjectGeneration(), play.Generation(), 1},
                             std::move(request), std::move(scope));
  };
  nexora::editor::preview::GameBuildCoordinator game_builder;
  nexora::editor::preview::GameRunCoordinator game_runner;
  std::optional<nexora::editor::imgui::ProjectBuildSettingsRequest> saved_build_request;
  bool saved_play_request{}, execute_saved_play{}, execute_saved_build{}, allow_saved_play{},
      allow_saved_build{}, awaiting_game_save{};
  nexora::foundation::Uuid decision_project, game_build_project;
  std::filesystem::path decision_root, game_build_root, game_build_output;
  std::optional<nexora::editor::SceneDocument::PreparedSave> decision_document, game_build_document;
  std::uint64_t game_build_generation{}, game_build_revision{}, game_build_operation{};
  bool game_build_script{}, game_build_run_after{};
  const auto game_build_console_context = [&] {
    using Context = nexora::editor::preview::GameBuildConsoleIngress::Context;
    return project && project->workspace.Project().id == game_build_project &&
                   project->workspace.Root() == game_build_root
               ? Context{content.Browser().ProjectGeneration(), game_build_operation}
               : Context{};
  };
  nexora::editor::preview::GameRunConsoleIngress::Context game_run_console_scope;
  const auto current_game_run_console_scope = [&] {
    using Context = nexora::editor::preview::GameRunConsoleIngress::Context;
    return project &&
                   game_runner.Current(project->workspace.Project().id,
                                       project->workspace.Root()) &&
                   content.Browser().ProjectGeneration() == game_run_console_scope.project
               ? game_run_console_scope
               : Context{};
  };
  const auto build_owner_current = [&] {
    return project && project->workspace.Project().id == game_build_project &&
           project->workspace.Root() == game_build_root && project->workspace.Writable() &&
           !project->workspace.HasRecoveryJournal() && !project->workspace.HasExternalChange() &&
           play.State() == nexora::runtime::PlayState::Stopped && !content.ReimportBusy() &&
           content.Browser().ProjectGeneration() == game_build_generation &&
           content.Browser().Revision() == game_build_revision && game_build_document &&
           active_scene().MatchesPreparedSave(*game_build_document);
  };
#endif
#if defined(NEXORA_HAS_2D)
  nexora::editor::preview::GameTwoDTextures game_two_d_textures(ui);
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
  std::string game_two_d_test_geometry;
#endif
#endif
  nexora::editor::preview::PlayHostMemoryPresenter play_memory;
  log(nexora::runtime::RuntimeLogSeverity::Info, "Editor", "Graphical session started.");
  const auto view_base = [](const std::filesystem::path &relative) {
    return relative == ".nexora/scenes/Main.scene"
               ? relative
               : std::filesystem::path(".nexora/scenes/views") / relative;
  };
  const auto overview_path = [&](const nexora::editor::ProjectWorkspace &workspace) {
    auto path = workspace.Root() / view_base(*active_files()->CurrentPath());
    path.replace_extension(".overview.camera");
    return path;
  };
  const auto preview_camera_path = [&](const nexora::editor::ProjectWorkspace &workspace) {
    auto path = workspace.Root() / view_base(*active_files()->CurrentPath());
    path.replace_extension(".preview.camera");
    return path;
  };
  bool scene_load_failed = false;
  bool overview_load_failed = false;
  bool preview_camera_load_failed = false;
  const auto load_scene_views = [&] {
    static_cast<void>(ui.SetSceneOverviewCamera({}));
    static_cast<void>(ui.SetNativeSceneOrbit({}));
    overview_load_failed = false;
    preview_camera_load_failed = false;
    const auto current_path = active_files() ? active_files()->CurrentPath() : std::nullopt;
    if (!current_path)
      return;
    if (const auto retained = retained_scene_views.find(*current_path);
        retained != retained_scene_views.end()) {
      static_cast<void>(ui.SetSceneOverviewCamera(retained->second.overview));
      static_cast<void>(ui.SetNativeSceneOrbit(retained->second.orbit));
      overview_load_failed = retained->second.overview_failed;
      preview_camera_load_failed = retained->second.preview_failed;
      return;
    }
    nexora::editor::SceneFileSession view_scope(project->workspace, active_scene());
    if (!view_scope.BindCurrent(view_base(*current_path))) {
      overview_load_failed = preview_camera_load_failed = true;
      log(nexora::runtime::RuntimeLogSeverity::Warning, "Scene",
          "Scene view metadata is unavailable.");
      return;
    }
    const auto camera_path = overview_path(project->workspace);
    std::error_code camera_error;
    const bool camera_exists = std::filesystem::exists(camera_path, camera_error);
    if (camera_error) {
      overview_load_failed = true;
      std::cerr << "scene overview camera could not be inspected: " << camera_error.message()
                << '\n';
    } else if (camera_exists) {
      std::string load_error;
      const auto camera = nexora::editor::CameraPersistence::Load(camera_path, &load_error);
      if (!camera || !camera->orthographic ||
          !ui.SetSceneOverviewCamera({camera->transform.x, camera->transform.z,
                                      std::clamp(320.0 / camera->orthographic_size, 4.0, 256.0)})) {
        overview_load_failed = true;
        std::cerr << "ignored invalid scene overview camera: " << camera_path << ' ' << load_error
                  << '\n';
      }
    }
    const auto preview_path = preview_camera_path(project->workspace);
    camera_error.clear();
    const bool preview_exists = std::filesystem::exists(preview_path, camera_error);
    if (camera_error) {
      preview_camera_load_failed = true;
      std::cerr << "scene preview camera could not be inspected: " << camera_error.message()
                << '\n';
    } else if (preview_exists) {
      std::string load_error;
      const auto camera = nexora::editor::CameraPersistence::Load(preview_path, &load_error);
      if (!camera || camera->orthographic ||
          !ui.SetNativeSceneOrbit(
              {camera->yaw, camera->pitch, camera->movement_speed, camera->transform.y})) {
        preview_camera_load_failed = true;
        std::cerr << "ignored invalid scene preview camera: " << preview_path << ' ' << load_error
                  << '\n';
      }
    }
  };
  const auto open_scene = [&] {
    scene_composition.reset();
    scene_documents.reset();
    composition_restore_blocked = false;
    composition_restore_error.clear();
    retained_scene_views.clear();
    primary_scene_files =
        std::make_unique<nexora::editor::SceneFileSession>(project->workspace, primary_scene);
    // RememberCurrent requires this observation and preserves rejected single-scene settings.
    const auto startup = primary_scene_files->RestoreStartup(primary_scene_files->Token());
    const auto restored = startup;
    if (restored.Applied()) {
      scene_load_failed = false;
      log(nexora::runtime::RuntimeLogSeverity::Info, "Scene", "Restored last scene.");
      load_scene_views();
      return;
    }
    if (restored.status != nexora::editor::SceneFileStatus::NeedsPath) {
      std::cerr << "ignored scene startup settings: " << restored.message << '\n';
      log(nexora::runtime::RuntimeLogSeverity::Warning, "Scene", restored.message);
    }
    constexpr std::string_view initial_path = ".nexora/scenes/Main.scene";
    const auto path = project->workspace.Root() / initial_path;
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    const bool bound = active_files()->BindCurrent(std::filesystem::path(initial_path));
    const bool loaded =
        !error && bound &&
        (!exists || active_files()
                        ->Open(active_files()->Token(), std::filesystem::path(initial_path), true)
                        .Applied());
    if (!loaded) {
      static_cast<void>(active_files()->BindCurrent(std::filesystem::path(initial_path), true));
      scene_load_failed = true;
      const auto encoded = path.generic_u8string();
      const auto message =
          "Scene could not be loaded: " + std::string(encoded.begin(), encoded.end());
      ui.SetSceneSaveResult(message, false);
      log(nexora::runtime::RuntimeLogSeverity::Error, "Scene", message);
      return;
    }
    scene_load_failed = false;
    if (!exists && active_scene().Nodes().empty())
      active_scene().Create("Scene Root");
    log(nexora::runtime::RuntimeLogSeverity::Info, "Scene",
        exists ? "Opened saved scene." : "Created starter scene.");
    load_scene_views();
  };
  if (project)
    open_scene();
  splash.Stage(nexora::editor::app::StartupStage::Workspace);
  std::filesystem::path project_files_root;
  std::future<nexora::editor::app::ProjectFiles> project_files_job;
  auto project_files_next = std::chrono::steady_clock::time_point{};
  std::uint32_t frames = 0;
  int result = 0;
  bool exit_requested = false;
  auto last_play_frame = std::chrono::steady_clock::now();
  double play_accumulator = 0.0;
  auto recovery_choice = nexora::editor::imgui::RecoveryChoice::None;
  std::string selector_result = project ? "bypassed" : "none";
  const auto publish_saved_scene = [&](std::optional<std::filesystem::path> path = std::nullopt) {
    const auto relative = path ? std::move(path) : active_files()->CurrentPath();
    if (!relative || *relative->begin() != "Content")
      return;
    const auto asset_path = relative->lexically_relative("Content");
    const auto encoded = asset_path.generic_u8string();
    const std::string asset_key(encoded.begin(), encoded.end());
    std::string error;
    if (!project->assets.ImportSavedScene(asset_path, &error)) {
      log(nexora::runtime::RuntimeLogSeverity::Warning, "Scene",
          "Scene content import failed: " + error);
      return;
    }
    for (const auto &entry : project->assets.Entries()) {
      if (entry.relative_path != asset_key)
        continue;
      if (content.Browser().Find(entry.id))
        static_cast<void>(content.Browser().PublishArtifact(
            entry.id, entry.artifact_hash, nexora::editor::ThumbnailState::Ready, &error));
      else if (content.Browser().Discover({entry.id,
                                           *relative,
                                           entry.type,
                                           entry.artifact_hash,
                                           nexora::editor::ThumbnailState::Ready,
                                           {}}))
        static_cast<void>(content.Dependencies().Set(entry.id, {}));
      else
        error = "Saved scene could not be published to Content.";
      if (!error.empty())
        log(nexora::runtime::RuntimeLogSeverity::Warning, "Scene", error);
      break;
    }
  };
  const auto remember_scene = [&] {
    if (!project || !project->workspace.Writable() || !active_files() ||
        !active_files()->CurrentPath())
      return;
    const auto remembered = active_files()->RememberCurrent(active_files()->Token());
    if (!remembered.Applied()) {
      std::cerr << "scene startup settings were not saved: " << remembered.message << '\n';
      log(nexora::runtime::RuntimeLogSeverity::Warning, "Scene", remembered.message);
    }
  };
  const auto publish_all_saved_scenes = [&] {
    if (!scene_documents) {
      publish_saved_scene();
      return;
    }
    const auto active = scene_documents->Active();
    const auto original = active && scene_documents->Files(*active)
                              ? std::optional(scene_documents->Files(*active)->Token())
                              : std::nullopt;
    for (const auto &row : scene_documents->Snapshot())
      if (row.owned && scene_documents->Select(row.id, row.token))
        publish_saved_scene();
    if (active && original)
      static_cast<void>(scene_documents->Select(*active, *original));
  };
  nexora::editor::SceneFileToken content_location_token{};
  std::optional<std::filesystem::path> content_location_path;
  std::uint64_t content_location_revision = std::numeric_limits<std::uint64_t>::max();
  const auto refresh_scene_location = [&](bool force = false) {
    if (!project || !active_files() || scene_load_failed)
      return;
    const auto token = active_files()->Token();
    const auto old_path = active_files()->CurrentPath();
    const auto revision = content.Browser().Revision();
    if (!force && token == content_location_token && old_path == content_location_path &&
        revision == content_location_revision)
      return;
    content_location_token = token;
    content_location_revision = revision;
    const auto result = active_files()->SynchronizeContent(token, content);
    content_location_path = active_files()->CurrentPath();
    if (!result.Applied()) {
      ui.SetSceneSaveResult(result.message, false);
      log(nexora::runtime::RuntimeLogSeverity::Warning, "Scene", result.message);
      return;
    }
    if (old_path && content_location_path && old_path != content_location_path) {
      retained_scene_views[*content_location_path] = {
          ui.GetSceneOverviewCamera(), ui.GetNativeSceneOrbit(), overview_load_failed,
          preview_camera_load_failed};
      retained_scene_views.erase(*old_path);
      remember_scene();
    }
  };
  const auto save_scene = [&](bool close_after_save = false) {
    refresh_scene_location(true);
    if (scene_load_failed) {
      ui.SetSceneSaveResult("Scene load failed. Resolve the scene file before saving.", false);
      log(nexora::runtime::RuntimeLogSeverity::Error, "Scene", "Save blocked by failed load.");
      return false;
    }
    if (!scene_authoring_allowed()) {
      ui.SetSceneSaveResult("Scene is read-only. Reopen the project for writing.", false);
      log(nexora::runtime::RuntimeLogSeverity::Warning, "Scene",
          "Save blocked by read-only access.");
      return false;
    }
    if (!active_files())
      return false;
    const auto saved = active_files()->Save(active_files()->Token());
    if (saved.status == nexora::editor::SceneFileStatus::NeedsPath) {
      ui.RequestSceneSaveAs(close_after_save);
      return false;
    }
    if (saved.status == nexora::editor::SceneFileStatus::NeedsOverwrite) {
      nexora::editor::imgui::SceneFileRequest request{
          nexora::editor::imgui::SceneFileAction::SaveAs, active_files()->Token(),
          *active_files()->CurrentPath()};
      request.close_after_save = close_after_save;
      if (!PrepareSceneOverwriteRequest(request, saved, active_files()->CurrentPath()))
        return false;
      ui.SetSceneSaveResult(saved.message, false);
      ui.RequestSceneOverwrite(std::move(request));
      return false;
    }
    if (!saved.Applied()) {
      ui.SetSceneSaveResult(saved.message, false);
      log(nexora::runtime::RuntimeLogSeverity::Error, "Scene", saved.message);
      return false;
    }
    publish_saved_scene();
    remember_scene();
    ui.SetSceneSaveResult("Scene saved.", true);
    log(nexora::runtime::RuntimeLogSeverity::Info, "Scene", "Scene saved.");
    return true;
  };
  const auto has_unsaved_owned_scenes = [&] {
    if (prefab_documents && prefab_documents->Dirty())
      return true;
    if (!scene_documents)
      return primary_scene.Dirty();
    const auto rows = scene_documents->Snapshot();
    return std::ranges::any_of(rows, [](const auto &row) { return row.owned && row.dirty; });
  };
  const auto update_scene_tabs = [&] {
    std::vector<nexora::editor::imgui::SceneTabItem> tabs;
    if (scene_documents) {
      for (const auto &row : scene_documents->Snapshot()) {
        std::string label = "Scene " + std::to_string(row.id);
        if (row.path) {
          const auto bytes = row.path->filename().generic_u8string();
          label.assign(bytes.begin(), bytes.end());
        } else if (const auto *record = world.FindScene(row.id)) {
          label = record->name;
        }
        for (char &byte : label)
          if (static_cast<unsigned char>(byte) < 32 || byte == 127)
            byte = '?';
        if (label.size() > 256) {
          label.resize(256);
          while (!label.empty() && !nexora::foundation::IsValidUtf8(label))
            label.pop_back();
        }
        if (label.empty() || !nexora::foundation::IsValidUtf8(label))
          label = "Scene " + std::to_string(row.id);
        tabs.push_back({row.id, row.token, std::move(label), row.path, row.owned, row.dirty,
                        row.id != scene_id, composition_restore_blocked});
      }
    }
    static_cast<void>(ui.SetSceneTabs(tabs,
                                      scene_documents ? scene_documents->Active().value_or(0) : 0,
                                      static_export.Busy() || composition_restore_blocked));
    if (composition_restore_blocked)
      ui.SetSceneTabStatus(
          "Cannot restore the saved scene set. Repair missing/conflicting sources or "
          "saved scene settings, then reopen the project. " +
              composition_restore_error,
          false);
  };
  const auto synchronize_all_scenes = [&] {
    if (!scene_documents)
      return;
    for (const auto &row : scene_documents->Snapshot()) {
      const auto *files = scene_documents->Files(row.id);
      if (!files)
        continue;
      auto *view_files = const_cast<nexora::editor::SceneFileSession *>(files);
      const auto previous = files->CurrentPath();
      static_cast<void>(view_files->SynchronizeContent(row.token, content));
      if (previous && files->CurrentPath() && previous != files->CurrentPath()) {
        if (const auto found = retained_scene_views.find(*previous);
            found != retained_scene_views.end()) {
          retained_scene_views[*files->CurrentPath()] = found->second;
          retained_scene_views.erase(*previous);
        }
      }
    }
  };
  const auto save_as_active = [&](nexora::editor::SceneFileToken token,
                                  const std::filesystem::path &path, bool replace,
                                  std::optional<nexora::editor::SceneOverwriteToken> overwrite) {
    if (!scene_authoring_allowed() || !active_files())
      return nexora::editor::SceneFileResult{nexora::editor::SceneFileStatus::Rejected,
                                             "This scene is a read-only reference."};
    if (scene_documents)
      return scene_documents->SaveAs(*scene_documents->Active(), token, path, replace, overwrite);
    return active_files()->SaveAs(token, path, replace, overwrite);
  };
  const auto destination_open_elsewhere = [&](const std::filesystem::path &path) {
    if (!scene_documents)
      return false;
    const auto portable_key = [](const std::filesystem::path &value) {
      const auto bytes = value.lexically_normal().generic_u8string();
      std::string key(bytes.begin(), bytes.end());
      std::ranges::transform(key, key.begin(), [](unsigned char byte) {
        return static_cast<char>(byte >= 'A' && byte <= 'Z' ? byte + 32 : byte);
      });
      return key;
    };
    for (const auto &row : scene_documents->Snapshot()) {
      if (row.id == scene_documents->Active() || !row.path)
        continue;
      std::error_code error;
      if (portable_key(path) == portable_key(*row.path) ||
          std::filesystem::equivalent(project->workspace.Root() / path,
                                      project->workspace.Root() / *row.path, error))
        return true;
    }
    return false;
  };
  const auto save_all_scenes = [&] {
    for (const auto &row : scene_documents->Snapshot()) {
      if (row.owned && row.path == std::filesystem::path(".nexora/scenes/Main.scene") &&
          !nexora::editor::app::PrepareStarterSceneStorage(project->workspace))
        return nexora::editor::SceneSaveBatchResult{
            nexora::editor::SceneSaveBatchStatus::Rejected,
            "Cannot prepare the default scene directory. Resolve project recovery or access "
            "conflicts and retry Save All."};
    }
    return scene_documents->SaveAll();
  };
  const auto save_all_and_exit = [&] {
    if (prefab_documents && prefab_documents->Dirty()) {
      ui.OpenPrefabIsolation();
      ui.SetPrefabIsolationStatus("Save your prefab, then choose Save and exit again.", false);
      return false;
    }
    if (composition_restore_blocked) {
      ui.SetSceneSaveResult("Resolve the saved scene set before saving source files.", false);
      return false;
    }
    if (!scene_documents)
      return save_scene(true);
    if (static_export.Busy()) {
      ui.SetSceneSaveResult("Wait for or cancel the project export before saving and exiting.",
                            false);
      return false;
    }
    if (play.State() != nexora::runtime::PlayState::Stopped) {
      stop_play();
      play_meshes.reset();
      play_materials.reset();
      ui.SetNativeGameStatus({});
    }
    for (const auto &row : scene_documents->Snapshot()) {
      if (row.owned && !row.path) {
        if (!scene_documents->Select(row.id, row.token))
          return false;
        load_scene_views();
        ui.SetSceneFileContext(active_files()->Token(), active_files()->CurrentPath(),
                               active_files()->SaveBlocked());
        update_scene_tabs();
        ui.RequestSceneSaveAs(true);
        return false;
      }
    }
    synchronize_all_scenes();
    const auto saved = save_all_scenes();
    if (saved.Published())
      publish_all_saved_scenes();
    ui.SetSceneSaveResult(saved.message, saved.Published());
    return saved.Published();
  };
  unsigned startup_checkpoints{};
  const auto startup_checkpoint = [&](std::string_view phase) {
    if (reveal_main_window && startup_checkpoints < 64 &&
        std::getenv("NEXORA_EDITOR_STARTUP_EVIDENCE")) {
      ++startup_checkpoints;
      std::cerr << "editor startup checkpoint: " << phase << '\n';
    }
  };
  while (!exit_requested && !created.surface->CloseRequested() &&
         (frame_limit == 0 || frames < frame_limit)) {
#if NEXORA_ASSET_PIPELINE_ENABLED && defined(NEXORA_HAS_2D)
    std::optional<nexora::editor::preview::GameScriptCompiler::Result> native_script_reload;
#endif
    console_ingress.Poll();
#if defined(NEXORA_HAS_2D)
    const auto retired_two_d = gameplay.TakeRetiredTwoDTextures();
    if (!retired_two_d.empty() && created.surface->ReleaseSpriteTextures(retired_two_d) !=
                                      Nexora::Presentation::SurfaceStatus::Ready) {
      result = 1;
      break;
    }
#endif
    startup_checkpoint("begin-frame");
    const auto begin_frame_status = created.surface->BeginFrame();
    startup_checkpoint("begin-frame-returned");
    if (created.surface->CloseRequested()) {
      if (project && has_unsaved_owned_scenes() && created.surface->CancelCloseRequest()) {
        ui.RequestCloseConfirmation();
        continue;
      }
      break;
    }
    const auto &frame = created.surface->FrameInfo();
    const auto frame_started = std::chrono::steady_clock::now();
#if NEXORA_ASSET_PIPELINE_ENABLED
    if (game_builder.Busy() && !build_owner_current())
      game_builder.Cancel();
    if (auto observation = game_builder.PollProgress();
        observation && game_builder.Busy() && project &&
        project->workspace.Project().id == game_build_project &&
        project->workspace.Root() == game_build_root) {
      static_cast<void>(game_build_console_ingress.Poll(
          *observation, {game_build_generation, game_build_operation},
          game_build_console_context()));
      ui.SetGameBuildProgress(std::move(*observation));
    }
    if (game_runner.Busy() && (!project || !game_runner.Current(project->workspace.Project().id,
                                                                project->workspace.Root())))
      game_runner.Stop();
    if (game_runner.Busy())
      static_cast<void>(game_run_console_ingress.Poll(
          game_runner.Snapshot(), game_run_console_scope, current_game_run_console_scope()));
    if (auto finished = game_runner.Poll()) {
      static_cast<void>(game_run_console_ingress.Drain(*finished, game_run_console_scope,
                                                       current_game_run_console_scope()));
      if (std::getenv("NEXORA_PROJECT_GAME_BUILD_EVIDENCE")) {
        std::cerr << "game run output begin\n" << finished->output << "\ngame run output end\n";
        std::cerr << "game run result: exit="
                  << (finished->exit_code ? std::to_string(*finished->exit_code) : "none")
                  << " phase=" << static_cast<unsigned>(finished->phase) << '\n';
      }
      const bool current = project && game_runner.Current(project->workspace.Project().id,
                                                          project->workspace.Root());
      const bool success = finished->phase == nexora::editor::BuildProcessPhase::Exited;
      const bool stopped = finished->phase == nexora::editor::BuildProcessPhase::Cancelled;
      const auto message = success               ? std::string("Game closed normally.")
                           : stopped             ? std::string("Game stopped.")
                           : finished->exit_code ? "Game exited with code " +
                                                       std::to_string(*finished->exit_code) + "."
                                                 : "Game could not start: " + finished->message;
      ui.SetGameRunStatus(false, current ? message : "");
      if (current)
        log(success || stopped ? nexora::runtime::RuntimeLogSeverity::Info
                               : nexora::runtime::RuntimeLogSeverity::Warning,
            "Game Run", message);
    }
#endif
    const auto dpi = std::isfinite(frame.dpiScale) ? std::max(frame.dpiScale, 0.25F) : 1.0F;
    startup_checkpoint("prepare-display");
    ui.SetDisplay(static_cast<float>(frame.width) / dpi, static_cast<float>(frame.height) / dpi,
                  dpi);
    startup_checkpoint("prepare-display-returned");
    ui.ProcessEvents(created.surface->Events());
    startup_checkpoint("process-events-returned");
    const auto action = Nexora::Presentation::RecoveryAction(begin_frame_status);
    if (action == Nexora::Presentation::SurfaceAction::Abort) {
      result = 1;
      break;
    }
    if (action != Nexora::Presentation::SurfaceAction::Render || frame.width == 0 ||
        frame.height == 0) {
#if defined(NEXORA_HAS_2D)
      gameplay.SetGameViewport(ui.GameTwoDViewport().value_or(
          ui.NativeGameViewport().value_or(Nexora::Presentation::SceneViewport{})));
#endif
      nexora::editor::preview::ForwardPlayInput(play, gameplay, ui.GameInputFocused(),
                                                created.surface->Events(), ui.GameInputBindings(),
                                                ui.GameInputUser());
      continue;
    }
    ui.UpdateImeCandidate(*created.surface);
    startup_checkpoint("prepare-frame-metrics");
    const auto native_gpu = created.surface->Diagnostics();
    auto gpu_source = nexora::editor::GpuProfileSource::Unavailable;
    switch (native_gpu.gpuTiming.source) {
    case Nexora::Presentation::GpuTimingSource::VulkanTimestamps:
      gpu_source = nexora::editor::GpuProfileSource::VulkanTimestamps;
      break;
    case Nexora::Presentation::GpuTimingSource::Dx12Timestamps:
      gpu_source = nexora::editor::GpuProfileSource::Dx12Timestamps;
      break;
    case Nexora::Presentation::GpuTimingSource::MetalCommandBuffer:
      gpu_source = nexora::editor::GpuProfileSource::MetalCommandBuffer;
      break;
    case Nexora::Presentation::GpuTimingSource::Unavailable:
      break;
    }
    static_cast<void>(profile.ObserveGpuFrame(
        created.surface->UiResourceDomain(), gpu_source, native_gpu.softwareRasterizer,
        {native_gpu.gpuTiming.completedSubmission, native_gpu.gpuTiming.milliseconds}));
    ui.SetConcurrentNativeViews(created.surface->SupportsBoundedSceneViews());
    if (!project)
      static_cast<void>(ui.SetPlayHostMemory(play_memory.Observe(gameplay, nullptr, 0, play)));
#if defined(NEXORA_HAS_2D)
    if (game_two_d_textures.Sync(gameplay.TwoDAssets()))
      ui.SetGameTwoDAvailable(false);
    ui.SetGameTwoDAvailable(bool(gameplay.TwoDAssets()));
#endif
    ui.SetUiOutputSrgb(created.surface->Diagnostics().uiTargetEncodesSrgb);
    startup_checkpoint("prepare-frame-metrics-returned");
    startup_checkpoint("begin-ui");
    ui.BeginFrame();
    startup_checkpoint("begin-ui-returned");
    if (!project && pending_project) {
      if (const auto snapshot = imports.Snapshot(pending_project->import)) {
        std::string status = "Importing project content";
        if (!snapshot->progress.empty()) {
          const auto &progress = snapshot->progress.back();
          if (progress.total != 0)
            status += " (" + std::to_string(progress.completed) + "/" +
                      std::to_string(progress.total) + ")";
        }
        ui.SetProjectSelectorStatus(std::move(status), true);
      }
      if (auto imported = imports.TakeResult(pending_project->import)) {
        if (imported->snapshot.state == nexora::editor::ImportOperationState::Cancelled) {
          ui.SetProjectSelectorError({});
          ui.SetProjectSelectorStatus({}, false);
          pending_project.reset();
        } else if (imported->snapshot.state !=
                       nexora::editor::ImportOperationState::AwaitingPublish ||
                   !imported->workspace) {
          const auto message = imported->snapshot.diagnostics.empty()
                                   ? "Project content import failed."
                                   : imported->snapshot.diagnostics.back().message;
          ui.SetProjectSelectorError(message);
          ui.SetProjectSelectorStatus({}, false);
          pending_project.reset();
        } else {
          pending_project->candidate.assets = std::move(*imported->workspace);
          nexora::editor::ProjectContentSession candidate_content;
          std::string selector_error;
          if (!candidate_content.Open(pending_project->candidate.workspace,
                                      pending_project->candidate.assets, project_generation,
                                      pending_project->candidate.workspace.Writable(),
                                      &selector_error)) {
            ui.SetProjectSelectorError(selector_error.empty() ? "Project content could not open."
                                                              : std::move(selector_error));
            ui.SetProjectSelectorStatus({}, false);
            pending_project.reset();
          } else {
            const bool was_created = pending_project->created;
            project = std::move(pending_project->candidate);
            content = std::move(candidate_content);
            if (!materials.PublishContent(content.Browser(), &selector_error))
              std::cerr << "material catalog warning: " << selector_error << '\n';
            if (!meshes.PublishContent(content.Browser(), &selector_error))
              std::cerr << "mesh catalog warning: " << selector_error << '\n';
            pending_project.reset();
            selector_result = was_created ? "created" : "opened";
            if (!recent_projects.Record(project->workspace, &selector_error))
              std::cerr << "recent-project warning: " << selector_error << '\n';
            load_layout(project->workspace);
            load_gameplay_settings(project->workspace);
            open_scene();
            ui.SetProjectSelectorError({});
            ui.SetProjectSelectorStatus({}, false);
          }
        }
      }
    }
    if (!project) {
      ui.SetPrefabPlacementSourceContext({}, false);
      ui.SetPrefabPlacementOverrideContext(false);
      prefab_instance_review.reset();
      prefab_instance_scope.reset();
      prefab_rebase_review.reset();
      prefab_rebase_scope.reset();
    }
    if (project) {
      const auto now = std::chrono::steady_clock::now();
      if (project_files_job.valid() &&
          project_files_job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
          auto files = project_files_job.get();
          if (project_files_root == project->workspace.Root())
            ui.SetProjectFiles(project_files_root, std::move(files.items), std::move(files.error));
        } catch (const std::exception &) {
          if (project_files_root == project->workspace.Root())
            ui.SetProjectFiles(project_files_root, {},
                               "Project files could not be read. Refresh to retry.");
        }
      }
      const bool refresh_files = ui.TakeProjectFilesRefresh();
      if (!project_files_job.valid() &&
          (refresh_files || project_files_root != project->workspace.Root() ||
           now >= project_files_next)) {
        if (project_files_root != project->workspace.Root())
          ui.SetProjectFiles(project->workspace.Root(), {}, "Loading project files...");
        project_files_root = project->workspace.Root();
        try {
          project_files_job = std::async(std::launch::async, [root = project_files_root] {
            return nexora::editor::app::CaptureProjectFiles(root);
          });
        } catch (const std::exception &) {
          ui.SetProjectFiles(project_files_root, {},
                             "Project files could not be scheduled. Refresh to retry.");
        }
        project_files_next = now + std::chrono::seconds(2);
      }
      if (reflected_project != project->workspace.Project().id ||
          reflected_root != project->workspace.Root())
        load_reflected_metadata(project->workspace);
      refresh_scene_location();
      if (active_files())
        ui.SetSceneFileContext(active_files()->Token(), active_files()->CurrentPath(),
                               scene_load_failed || active_files()->SaveBlocked());
      ui.SetStaticExportStatus(static_export.Snapshot(), static_export.Busy());
      if (active_files() && scene_comparison.Poll(*active_files())) {
        const auto compared = scene_comparison.Snapshot();
        if (compared.result)
          std::cerr << "scene comparison ready fields=" << compared.result->rows.size()
                    << " conflicts=" << compared.result->conflicts << '\n';
        else
          std::cerr << "scene comparison finished: " << compared.message << '\n';
      }
      ui.SetSceneComparisonStatus(scene_comparison.Snapshot(), scene_comparison.Busy());
      const auto merge_scope_current = [&] {
        const auto observation = scene_comparison.Snapshot();
        return scene_merge_binding && active_files() && observation.review &&
               scene_merge_binding->token == active_files()->Token() &&
               observation.token == active_files()->Token() &&
               observation.path == active_files()->CurrentPath() &&
               scene_merge_binding->comparison_operation == observation.operation &&
               scene_merge_binding->candidate.review == observation.review->Identity() &&
               play.State() == nexora::runtime::PlayState::Stopped && !static_export.Busy() &&
               !exit_requested && !composition_restore_blocked &&
               !project->workspace.HasRecoveryJournal() && !project->workspace.HasExternalChange();
      };
      const auto merge_local_current = [&] {
        const auto observation = scene_comparison.Snapshot();
        const auto local = active_scene().PrepareSave();
        return observation.review && observation.review->LocalBytes() && local &&
               local->Bytes() == *observation.review->LocalBytes();
      };
      const bool merge_current = merge_scope_current() && ui.SceneMergeInteractionAllowed();
      if (!merge_current) {
        static_cast<void>(scene_merge_candidate.Cancel());
        scene_merge_view = {};
      }
      if (scene_merge_candidate.Poll(merge_current ? scene_merge_binding->candidate.review : 0)) {
        scene_merge_view = scene_merge_candidate.Snapshot();
        if (scene_merge_view.result && !merge_local_current()) {
          scene_merge_view.result.reset();
          scene_merge_view.phase = nexora::editor::SceneMergeCandidatePhase::Stale;
          scene_merge_view.message = "Local scene changed. Compare revisions again.";
        }
        std::cerr << "scene merge candidate finished: " << scene_merge_view.message << '\n';
      }
      ui.SetSceneMergeCandidateStatus(scene_merge_view, scene_merge_candidate.Busy(),
                                      scene_merge_binding ? scene_merge_binding->draft : 0);
      const auto publication_current = [&] {
        const auto observation = scene_comparison.Snapshot();
        return merge_scope_current() && ui.SceneMergeInteractionAllowed() &&
               scene_authoring_allowed() && !scene_load_failed && !active_files()->SaveBlocked() &&
               observation.review &&
               observation.review->Identity() != scene_merge_published_review &&
               scene_merge_view.result && scene_merge_view.result->bytes &&
               !scene_merge_candidate.Busy();
      };
      ui.SetSceneMergePublicationAllowed(publication_current());
      if (scene_merge_publication &&
          (!publication_current() ||
           !ui.SceneMergePublicationPreviewCurrent(scene_merge_publication->preview))) {
        scene_merge_publication.reset();
        static_cast<void>(ui.SetSceneMergePublicationPreview(std::nullopt));
      }
      update_scene_tabs();
      const bool source_inspection_allowed =
          play.State() == nexora::runtime::PlayState::Stopped && !static_export.Busy() &&
          !exit_requested && !composition_restore_blocked &&
          !project->workspace.HasRecoveryJournal() && !project->workspace.HasExternalChange();
      ui.SetPrefabPlacementSourceContext(project->workspace.Root(), source_inspection_allowed);
      if (prefab_instance_scope &&
          (prefab_instance_scope->root != project->workspace.Root() || !active_files() ||
           prefab_instance_scope->source != active_files()->Token() ||
           active_scene().Key(prefab_instance_scope->node.id) != prefab_instance_scope->node ||
           active_scene().Selection().size() != 1 ||
           active_scene().Selection().front() != prefab_instance_scope->node.id)) {
        prefab_instance_review.reset();
        prefab_instance_scope.reset();
      }
      ui.SetPrefabPlacementOverrideContext(source_inspection_allowed && scene_authoring_allowed() &&
                                           active_files() && !active_files()->SaveBlocked());
      if (prefab_rebase_scope &&
          (prefab_rebase_scope->root != project->workspace.Root() || !active_files() ||
           prefab_rebase_scope->source != active_files()->Token() ||
           active_scene().Key(prefab_rebase_scope->node.id) != prefab_rebase_scope->node ||
           active_scene().Selection().size() != 1 ||
           active_scene().Selection().front() != prefab_rebase_scope->node.id)) {
        prefab_rebase_review.reset();
        prefab_rebase_scope.reset();
      }
      // Project activation may have completed after BeginFrame. Bind its diagnostics before
      // DrawProductShell can accept the first Play command, including a failed initial load.
      static_cast<void>(ui.SetPlayHostMemory(play_memory.Observe(
          gameplay, &project->workspace, content.Browser().ProjectGeneration(), play)));
      ui.DrawProductShell(shell, &active_scene(), &project->workspace, &content, &recent_projects,
                          &imports, &console, &play, &profile, &meshes, &materials);
#if defined(NEXORA_HAS_2D)
      if (const auto asset_edit = ui.TakeTwoDAssetEditingRequest()) {
        const bool authorized = created.surface->Input().focused && source_inspection_allowed &&
                                scene_authoring_allowed() && !content.ReimportBusy()
#if NEXORA_ASSET_PIPELINE_ENABLED
                                && !game_builder.Busy() && !game_runner.Busy()
#endif
            ;
        const auto asset_edit_result = nexora::editor::SaveTwoDAssetFile(
            project->workspace, content, asset_edit->editing, authorized);
        ui.SetTwoDAssetEditingResult(
            asset_edit->identity,
            asset_edit_result.state == nexora::editor::TwoDAssetEditingState::Saved,
            std::string(nexora::editor::TwoDAssetEditingMessage(asset_edit_result.error)));
      }
      if (const auto edit = ui.TakeSpriteSourceEditingRequest()) {
        const bool authorized = created.surface->Input().focused && source_inspection_allowed &&
                                scene_authoring_allowed() && !content.ReimportBusy()
#if NEXORA_ASSET_PIPELINE_ENABLED
                                && !game_builder.Busy() && !game_runner.Busy()
#endif
            ;
        const auto source_edit_result = nexora::editor::SaveSpriteSourceFile(
            project->workspace, content, edit->editing, authorized);
        ui.SetSpriteSourceEditingResult(
            edit->identity,
            source_edit_result.state == nexora::editor::SpriteSourceEditingState::Saved,
            std::string(nexora::editor::SpriteSourceEditingMessage(source_edit_result.error)));
      }
      if (const auto request = ui.TakeSpriteSourceCreationRequest()) {
        using namespace nexora::editor;
        const bool authorized = created.surface->Input().focused && source_inspection_allowed &&
                                scene_authoring_allowed() && !content.ReimportBusy()
#if NEXORA_ASSET_PIPELINE_ENABLED
                                && !game_builder.Busy() && !game_runner.Busy()
#endif
            ;
        const auto creation_result =
            CreateSpriteSourceFile(project->workspace, content, request->creation, authorized);
        const bool file_created = creation_result.state == SpriteSourceCreationState::Created;
        std::string message(SpriteSourceCreationMessage(creation_result.error));
        if (file_created) {
          try {
            auto candidate_assets = project->assets;
            std::string error;
            if (!candidate_assets.ImportSavedSpriteSource(
                    creation_result.path.lexically_relative("Content"), creation_result.asset,
                    content, &error))
              throw std::runtime_error(error);
            const auto *entry = candidate_assets.Find(creation_result.asset);
            if (!entry || !entry->twod)
              throw std::runtime_error("The saved source has no imported payload.");
            auto browser = content.Browser();
            auto dependencies = content.Dependencies();
            if (!browser.Discover({entry->id,
                                   creation_result.path,
                                   entry->type,
                                   entry->artifact_hash,
                                   ThumbnailState::Ready,
                                   {},
                                   {},
                                   entry->twod}) ||
                !dependencies.Set(entry->id, std::array{request->creation.source.atlas}))
              throw std::runtime_error("Content could not admit the saved source.");
            const auto encoded_path = creation_result.path.generic_u8string();
            message = "Sprite source created and imported: ";
            message.append(encoded_path.begin(), encoded_path.end());
            project->assets = std::move(candidate_assets);
            content.Browser() = std::move(browser);
            content.Dependencies() = std::move(dependencies);
          } catch (const std::exception &error) {
            message = "Sprite source file created; import failed. Reopen the project to retry: ";
            message += error.what();
          }
        }
        ui.SetSpriteSourceCreationResult(request->identity, file_created, std::move(message));
      }
#endif
      if (const auto request = ui.TakePrefabPlacementSourceRequest()) {
        const auto selection = active_scene().Selection();
        const bool live = source_inspection_allowed && active_files() &&
                          request->root == project->workspace.Root() &&
                          request->source == active_files()->Token() && selection.size() == 1 &&
                          selection.front() == request->node.id &&
                          active_scene().Key(request->node.id) == request->node;
        if (live) {
          const auto inspected = nexora::editor::PrefabPlacementInspector::Inspect(
              project->workspace, active_scene(), request->node);
          if (inspected && inspected->Instance() == request->instance &&
              inspected->Source() == request->retained &&
              inspected->SourceNode() == request->source_node &&
              std::ranges::equal(inspected->SourceScope(), request->scope) &&
              active_files()->Token() == request->source) {
            const bool displayed = ui.SetPrefabPlacementSourceReport(
                {*request, inspected->Resolved(), inspected->PublishedRevision(),
                 inspected->ScopedSource(), inspected->MappedNodes()});
            if (displayed)
              std::cerr << "prefab source inspected resolved=" << inspected->Resolved()
                        << " retained=" << inspected->Source().revision
                        << " published=" << inspected->PublishedRevision().value_or(0) << '\n';
          }
        }
      }
      if (const auto request = ui.TakePrefabPlacementOverrideRequest()) {
        using Action = nexora::editor::imgui::PrefabPlacementOverrideAction;
        using Overrides = nexora::editor::PrefabPlacementOverrides;
        const auto &scope = request->scope;
        const auto selection = active_scene().Selection();
        bool current = source_inspection_allowed && active_files() &&
                       scope.root == project->workspace.Root() &&
                       scope.source == active_files()->Token() && selection.size() == 1 &&
                       selection.front() == scope.node.id &&
                       active_scene().Key(scope.node.id) == scope.node;
        const auto placements = active_scene().PrefabPlacements();
        const auto placement = std::ranges::find(
            placements, scope.instance, &nexora::editor::SceneDocument::PrefabPlacement::instance);
        if (placement == placements.end())
          current = false;
        else {
          const auto node =
              std::ranges::find(placement->nodes, scope.node.id,
                                &nexora::editor::SceneDocument::PrefabPlacementNode::target);
          current =
              current &&
              scope.retained ==
                  nexora::editor::PrefabRevisionReference{placement->source, placement->revision} &&
              node != placement->nodes.end() && node->source_node == scope.source_node &&
              std::ranges::equal(node->scope, scope.scope);
        }
        std::string error;
        const auto source_compatible =
            [&](const nexora::editor::PrefabPlacementOverrideReview &review) {
              return placement != placements.end() &&
                     review.PublishedRevision() == scope.retained.revision &&
                     scope.retained.revision != std::numeric_limits<std::uint64_t>::max() &&
                     std::ranges::all_of(placement->nodes,
                                         [](const auto &node) { return node.scope.empty(); }) &&
                     std::ranges::none_of(review.Rows(),
                                          &nexora::editor::PrefabPlacementOverrideRow::structural);
            };
        if (request->action == Action::Review) {
          prefab_instance_review.reset();
          prefab_instance_scope.reset();
          auto reviewed =
              current ? Overrides::Prepare(project->workspace, active_scene(), scope.node, &error)
                      : std::nullopt;
          if (reviewed &&
              prefab_instance_review_serial != std::numeric_limits<std::uint64_t>::max()) {
            nexora::editor::imgui::PrefabPlacementOverrideReport report{
                scope,
                ++prefab_instance_review_serial,
                reviewed->PublishedRevision(),
                {reviewed->Rows().begin(), reviewed->Rows().end()},
                source_compatible(*reviewed)};
            if (ui.SetPrefabPlacementOverrideReport(std::move(report))) {
              std::cerr << "prefab instance reviewed rows=" << reviewed->Rows().size()
                        << " retained=" << reviewed->Source().revision
                        << " published=" << reviewed->PublishedRevision().value_or(0) << '\n';
              prefab_instance_scope = scope;
              prefab_instance_review = std::move(reviewed);
            } else
              error = "Prefab review scope changed before display.";
          } else if (error.empty())
            error = "Prefab review is stale, unavailable or exceeds its budget.";
        } else {
          const bool authorized = current && scene_authoring_allowed() && active_files() &&
                                  !active_files()->SaveBlocked() && prefab_instance_scope &&
                                  *prefab_instance_scope == scope && prefab_instance_review &&
                                  request->review == prefab_instance_review_serial;
          const bool targeted = request->action == Action::RevertSelected;
          bool applied{};
          if (request->action == Action::ApplySelectedToSource) {
            bool supported =
                authorized && source_compatible(*prefab_instance_review) && !request->rows.empty();
            if (supported)
              for (const auto index : request->rows) {
                if (index >= prefab_instance_review->Rows().size()) {
                  supported = false;
                  break;
                }
                const auto &row = prefab_instance_review->Rows()[index];
                if (!row.property || !row.scope.empty() || row.source != scope.retained ||
                    (row.field.starts_with("opaque/") && (!row.retained || !row.local))) {
                  supported = false;
                  break;
                }
              }
            std::optional<nexora::editor::PrefabAsset> published;
            try {
              if (supported)
                published = Overrides::ApplySelectedToSource(project->workspace, active_scene(),
                                                             *prefab_instance_review, request->rows,
                                                             true, &error);
            } catch (const std::bad_alloc &) {
              error = "Source publication could not be confirmed. Inspect the current source and "
                      "archive before retrying.";
            }
            applied = published.has_value();
            if (current && placement != placements.end())
              static_cast<void>(ui.SetPrefabPlacementSourceReport(
                  {scope, applied, published ? std::optional(published->revision) : std::nullopt,
                   applied ? std::optional(scope.retained) : std::nullopt,
                   placement->nodes.size()}));
            prefab_rebase_review.reset();
            prefab_rebase_scope.reset();
            if (applied)
              std::cerr << "prefab instance source applied retained=" << scope.retained.revision
                        << " published=" << published->revision << " rows=" << request->rows.size()
                        << '\n';
            else if (error.empty())
              error = "Source application is unavailable for this captured selection. Inspect the "
                      "source before retrying.";
          } else if (request->action == Action::Revert || targeted) {
            applied = authorized &&
                      (targeted ? Overrides::RevertSelected(project->workspace, active_scene(),
                                                            *prefab_instance_review, request->rows,
                                                            true, &error)
                                : Overrides::Revert(project->workspace, active_scene(),
                                                    *prefab_instance_review, true, &error));
          } else
            error = "Unsupported prefab instance action.";
          if (applied) {
            if (targeted)
              std::cerr << "prefab instance selected revert retained=" << scope.retained.revision
                        << " rows=" << request->rows.size() << '\n';
            else if (request->action == Action::Revert)
              std::cerr << "prefab instance reverted retained=" << scope.retained.revision << '\n';
            ui.SetPrefabPlacementOverrideError({});
          } else if (error.empty())
            error = "Prefab revert lost current review or authoring authorization.";
          prefab_instance_review.reset();
          prefab_instance_scope.reset();
        }
        if (!error.empty()) {
          ui.SetPrefabPlacementOverrideError(error);
          std::cerr << "prefab instance action rejected: " << error << '\n';
        }
      }
      if (const auto request = ui.TakePrefabPlacementRebaseRequest()) {
        using Action = nexora::editor::imgui::PrefabPlacementRebaseAction;
        using Rebase = nexora::editor::PrefabPlacementRebase;
        const auto &scope = request->scope;
        const auto selection = active_scene().Selection();
        bool current = source_inspection_allowed && active_files() &&
                       scope.root == project->workspace.Root() &&
                       scope.source == active_files()->Token() && selection.size() == 1 &&
                       selection.front() == scope.node.id &&
                       active_scene().Key(scope.node.id) == scope.node;
        const auto placements = active_scene().PrefabPlacements();
        const auto placement = std::ranges::find(
            placements, scope.instance, &nexora::editor::SceneDocument::PrefabPlacement::instance);
        if (placement == placements.end())
          current = false;
        else {
          const auto node =
              std::ranges::find(placement->nodes, scope.node.id,
                                &nexora::editor::SceneDocument::PrefabPlacementNode::target);
          current =
              current &&
              scope.retained ==
                  nexora::editor::PrefabRevisionReference{placement->source, placement->revision} &&
              node != placement->nodes.end() && node->source_node == scope.source_node &&
              std::ranges::equal(node->scope, scope.scope);
        }
        std::string error;
        if (request->action == Action::Review) {
          prefab_rebase_review.reset();
          prefab_rebase_scope.reset();
          auto reviewed =
              current ? Rebase::Prepare(project->workspace, active_scene(), scope.node, &error)
                      : std::nullopt;
          if (reviewed && prefab_rebase_serial != std::numeric_limits<std::uint64_t>::max()) {
            nexora::editor::imgui::PrefabPlacementRebaseReport report{
                scope,
                ++prefab_rebase_serial,
                reviewed->PublishedSource().revision,
                {reviewed->Rows().begin(), reviewed->Rows().end()}};
            if (ui.SetPrefabPlacementRebaseReport(std::move(report))) {
              std::cerr << "prefab source rebase reviewed retained=" << reviewed->Source().revision
                        << " published=" << reviewed->PublishedSource().revision
                        << " conflicts=" << reviewed->Unresolved() << '\n';
              prefab_rebase_scope = scope;
              prefab_rebase_review = std::move(reviewed);
            } else
              error = "Prefab source rebase scope changed before display.";
          } else if (error.empty())
            error = "A newer compatible prefab source review is unavailable.";
        } else {
          const bool authorized = current && scene_authoring_allowed() && active_files() &&
                                  !active_files()->SaveBlocked() && prefab_rebase_scope &&
                                  *prefab_rebase_scope == scope && prefab_rebase_review &&
                                  request->review == prefab_rebase_serial;
          const auto resolved =
              authorized ? Rebase::Resolve(*prefab_rebase_review, request->choices, &error)
                         : std::nullopt;
          if (resolved &&
              Rebase::Apply(project->workspace, active_scene(), *resolved, true, &error)) {
            std::cerr << "prefab source rebase applied retained=" << scope.retained.revision
                      << " published=" << resolved->PublishedSource().revision
                      << " choices=" << request->choices.size() << '\n';
            ui.SetPrefabPlacementRebaseError({});
          } else if (error.empty())
            error = "Prefab source rebase lost current review or authoring authorization.";
          prefab_rebase_review.reset();
          prefab_rebase_scope.reset();
        }
        if (!error.empty()) {
          ui.SetPrefabPlacementRebaseError(error);
          std::cerr << "prefab source rebase rejected: " << error << '\n';
        }
      }
      if (ui.TakeReflectedMetadataReloadRequest())
        load_reflected_metadata(project->workspace);
      std::string extension_error;
      static_cast<void>(extensions.BindProject(project->workspace, &extension_error));
      extensions.Poll();
      nexora::editor::imgui::ExtensionManagerObservation extension_view;
      extension_view.project = extensions.Project();
      extension_view.root = extensions.Root();
      extension_view.scope = extensions.Scope();
      extension_view.permissions = extensions.AllowedPermissions();
      extension_view.publishers = extensions.Publishers();
      extension_view.packages = extensions.Snapshot();
      extension_view.review = extensions.ReviewSnapshot();
      extension_view.rejected_files = extensions.RejectedFiles();
      extension_view.restart_required = extensions.RestartRequired();
      static_cast<void>(ui.SetExtensionManagerObservation(std::move(extension_view)));
      const bool extension_settings_allowed =
          ui.ExtensionManagerInteractionAllowed() &&
          play.State() == nexora::runtime::PlayState::Stopped && !static_export.Busy() &&
          !composition_restore_blocked && !project->workspace.HasRecoveryJournal() &&
          !project->workspace.HasExternalChange();
      ui.DrawExtensionManager(extension_settings_allowed,
                              extension_settings_allowed && project->workspace.Writable());
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
      if (std::getenv("NEXORA_EXTENSION_UI_TEST_GEOMETRY")) {
        std::ostringstream positions;
        positions << "extensions dpi=" << dpi << " revision=" << extension_test_revision
                  << " controls=";
        const auto record = [&](std::string_view key) {
          if (const auto point =
                  nexora::editor::imgui::EditorImGuiTestAccess::ExtensionManagerPosition(ui, key))
            positions << key << ':' << (*point)[0] << ',' << (*point)[1] << ';';
        };
        for (const auto key :
             {"trust-tab", "publisher", "public-key", "trust-key", "permission-0", "permission-1",
              "permission-2", "permission-3", "permission-4", "permission-5", "apply-permissions",
              "packages-tab", "package-path", "review", "refresh", "install", "cancel-review"})
          record(key);
        for (const auto &publisher : extensions.Publishers())
          record(publisher.publisher + "/revoke");
        for (const auto &package : extensions.Snapshot()) {
          const auto identity = package.manifest.id + "/" + package.manifest.version;
          for (const auto suffix : {"/enable", "/disable", "/remove"})
            record(identity + suffix);
        }
        auto geometry = positions.str();
        if (geometry.size() <= 16384 && geometry != extension_test_geometry) {
          extension_test_geometry = std::move(geometry);
          std::cerr << extension_test_geometry << '\n';
        }
      }
#endif
      if (auto request = ui.TakeExtensionManagerRequest()) {
        using Action = nexora::editor::imgui::ExtensionManagerAction;
        bool applied = false;
        if (request->project != project->workspace.Project().id ||
            request->root != project->workspace.Root() || request->scope != extensions.Scope() ||
            (!extension_settings_allowed && request->action != Action::CancelReview)) {
          extension_error = "Extension action is stale, or Play/export/recovery is active.";
        } else {
          switch (request->action) {
          case Action::SetPublisher:
            applied = extensions.SetPublisher(request->id, request->public_key);
            break;
          case Action::RevokePublisher:
            applied = extensions.RemovePublisher(request->id);
            break;
          case Action::SetPermissions:
            applied = extensions.SetAllowedPermissions(request->permissions);
            break;
          case Action::Review: {
            auto path = request->package_path;
            if (!path.is_absolute())
              path = project->workspace.Root() / path;
            applied = extensions.Review(project->workspace, path, &extension_error);
            break;
          }
          case Action::Install:
            applied = extensions.Install(project->workspace, request->scope, request->configuration,
                                         &extension_error);
            break;
          case Action::Refresh:
            applied = extensions.Refresh(project->workspace, &extension_error);
            break;
          case Action::Enable:
            applied = extensions.Enable(project->workspace, request->id, request->version,
                                        &extension_error);
            break;
          case Action::Disable:
            applied = extensions.Disable(request->id, request->version);
            break;
          case Action::Remove:
            applied = extensions.Remove(project->workspace, request->id, request->version,
                                        &extension_error);
            break;
          case Action::CancelReview:
            extensions.CancelReview();
            applied = true;
            break;
          }
        }
        ui.SetExtensionManagerStatus(
            applied ? "Extension operation completed."
            : extension_error.empty()
                ? "Extension operation rejected; configuration and source preserved."
                : extension_error);
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
        if (std::getenv("NEXORA_EXTENSION_UI_TEST_GEOMETRY")) {
          ++extension_test_revision;
          std::cerr << "extensions action=" << static_cast<unsigned>(request->action)
                    << " applied=" << applied << " revision=" << extension_test_revision << '\n';
        }
#endif
      }
      if (auto request = ui.TakeSceneTabRequest()) {
        std::string error;
        bool applied = false;
        const bool current = scene_documents && active_files() && !composition_restore_blocked &&
                             request->source == active_files()->Token() &&
                             play.State() == nexora::runtime::PlayState::Stopped &&
                             !static_export.Busy() && !project->workspace.HasRecoveryJournal() &&
                             !project->workspace.HasExternalChange();
        if (!current) {
          error = "Scene action is stale, or Play/export/recovery is active.";
        } else {
          const auto old_path = active_files()->CurrentPath();
          if (old_path)
            retained_scene_views[*old_path] = {ui.GetSceneOverviewCamera(),
                                               ui.GetNativeSceneOrbit(), overview_load_failed,
                                               preview_camera_load_failed};
          using TabAction = nexora::editor::imgui::SceneTabAction;
          switch (request->action) {
          case TabAction::Select:
            applied = scene_documents->Select(request->target, request->target_token, &error);
            break;
          case TabAction::New:
            applied = scene_documents->New("Untitled", &error).has_value();
            break;
          case TabAction::OpenOwned:
          case TabAction::OpenReference:
            applied = scene_documents
                          ->Open(request->path, request->action == TabAction::OpenOwned, {}, &error)
                          .has_value();
            break;
          case TabAction::Close:
            if (request->target == scene_id) {
              error = "The primary scene stays open for the project session.";
              break;
            }
            if (!scene_documents->Files(request->target) ||
                scene_documents->Files(request->target)->Token() != request->target_token) {
              error = "Close action belongs to an expired document.";
              break;
            }
            if (request->save_before_close) {
              synchronize_all_scenes();
              const auto saved = save_all_scenes();
              if (!saved.Published()) {
                error = saved.message;
                break;
              }
              publish_all_saved_scenes();
            }
            applied = scene_documents->Remove(request->target, request->target_token,
                                              request->discard_dirty, &error);
            break;
          case TabAction::SaveAll: {
            synchronize_all_scenes();
            const auto saved = save_all_scenes();
            applied = saved.Published();
            if (applied)
              publish_all_saved_scenes();
            error = saved.message;
            break;
          }
          }
          if (applied) {
            native_scene_meshes.reset();
            native_scene_drag_axis.reset();
            native_scene_drag_plane.reset();
            native_scene_drag_rotate = false;
            native_scene_drag_scale_axis.reset();
            native_scene_viewport_reported.reset();
            scene_load_failed = false;
            load_scene_views();
            if (active_files())
              ui.SetSceneFileContext(active_files()->Token(), active_files()->CurrentPath(),
                                     active_files()->SaveBlocked());
            update_scene_tabs();
          }
        }
        ui.SetSceneTabStatus(applied ? (error.empty() ? "Scene action completed." : error) : error,
                             applied);
      }
      if (ui.TakeSceneComparisonCancelRequest())
        static_cast<void>(scene_comparison.Cancel());
      if (const auto request = ui.TakeSceneComparisonRequest(); request && active_files()) {
        std::string comparison_error;
        if (*request != active_files()->Token() ||
            play.State() != nexora::runtime::PlayState::Stopped)
          comparison_error = "Scene comparison request has an old scope or active Play session.";
        else if (scene_comparison.Start(*active_files(), &comparison_error))
          std::cerr << "scene comparison started\n";
        if (!comparison_error.empty())
          ui.SetSceneComparisonStatus(
              {0,
               nexora::editor::SceneComparisonPhase::Failed,
               *request,
               active_files()->CurrentPath().value_or(std::filesystem::path{}),
               comparison_error,
               {}},
              scene_comparison.Busy());
      }
      if (ui.TakeSceneMergeCandidateCancelRequest())
        static_cast<void>(scene_merge_candidate.Cancel());
      if (auto request = ui.TakeSceneMergeCandidateRequest()) {
        const auto observation = scene_comparison.Snapshot();
        std::string merge_error;
        const bool current =
            active_files() && observation.review &&
            observation.phase == nexora::editor::SceneComparisonPhase::Ready &&
            request->token == active_files()->Token() && observation.token == request->token &&
            observation.path == active_files()->CurrentPath() &&
            request->comparison_operation == observation.operation &&
            request->candidate.review == observation.review->Identity() &&
            ui.SceneMergeInteractionAllowed() &&
            play.State() == nexora::runtime::PlayState::Stopped && !static_export.Busy() &&
            !exit_requested && !composition_restore_blocked &&
            !project->workspace.HasRecoveryJournal() && !project->workspace.HasExternalChange();
        if (!current || !merge_local_current())
          merge_error = "Candidate request is stale or blocked. Compare revisions again.";
        else if (scene_merge_candidate.Start(*observation.review, request->candidate, &merge_error))
          std::cerr << "scene merge candidate started choices=" << request->candidate.choices.size()
                    << '\n';
        if (!scene_merge_candidate.Busy() || merge_error.empty()) {
          scene_merge_binding = std::move(request);
          scene_merge_view = scene_merge_candidate.Snapshot();
          if (!merge_error.empty())
            scene_merge_view = {0,
                                scene_merge_binding->candidate.review,
                                nexora::editor::SceneMergeCandidatePhase::Failed,
                                merge_error,
                                {}};
        }
      }
      if (auto request = ui.TakeSceneMergePublicationRequest()) {
        scene_merge_publication.reset();
        const auto observation = scene_comparison.Snapshot();
        std::string publication_error;
        const bool same_draft =
            scene_merge_binding && request->token == scene_merge_binding->token &&
            request->comparison_operation == scene_merge_binding->comparison_operation &&
            request->draft == scene_merge_binding->draft &&
            request->candidate.review == scene_merge_binding->candidate.review;
        if (!publication_current() || !same_draft || !observation.review ||
            scene_merge_publication_identity == std::numeric_limits<std::uint64_t>::max()) {
          publication_error =
              "Publication review is stale or unavailable. Compare revisions again.";
        } else {
          try {
            auto prepared = nexora::editor::SceneMergePublisher::Prepare(
                *active_files(), *observation.review, request->candidate, scene_authoring_allowed(),
                &publication_error);
            if (prepared && prepared->CandidateBytes() == *scene_merge_view.result->bytes) {
              nexora::editor::imgui::SceneMergePublicationPreview preview{
                  1,
                  ++scene_merge_publication_identity,
                  request->token,
                  request->comparison_operation,
                  request->candidate.review,
                  request->draft,
                  prepared->Source(),
                  prepared->CandidateBytes().size()};
              if (ui.SetSceneMergePublicationPreview(preview))
                scene_merge_publication.emplace(
                    PendingSceneMergePublication{std::move(*prepared), std::move(preview)});
              else
                publication_error = "Publication confirmation scope changed. Review again.";
            } else if (publication_error.empty())
              publication_error = "Validated candidate changed. Compare revisions again.";
          } catch (const std::exception &) {
            publication_error =
                "Publication could not be prepared. The source file was not replaced.";
          }
        }
        if (!publication_error.empty())
          ui.SetSceneMergePublicationStatus(std::move(publication_error));
      }
      if (auto decision = ui.TakeSceneMergePublicationDecision()) {
        const bool confirmed = decision->confirmed && scene_merge_publication &&
                               publication_current() &&
                               decision->scope == scene_merge_publication->preview;
        std::optional<nexora::editor::SceneMergePublishResult> outcome;
        if (confirmed) {
          try {
            outcome.emplace(nexora::editor::SceneMergePublisher::Publish(
                *active_files(), scene_merge_publication->capability, scene_authoring_allowed()));
          } catch (const std::exception &) {
            // The publisher allocates/validates only before native replacement. Display work is
            // outside this catch so a later UI allocation cannot relabel a committed publication.
            ui.SetSceneMergePublicationStatus(
                "Publication failed before replacement. The source file was kept.");
          }
        } else {
          ui.SetSceneMergePublicationStatus(
              decision->confirmed ? "Publication confirmation is stale. Compare revisions again."
                                  : "Publication cancelled. The source file was kept.");
        }
        scene_merge_publication.reset();
        if (outcome) {
          using PublishStatus = nexora::editor::SceneMergePublishStatus;
          if (outcome->Published() || outcome->status == PublishStatus::PublicationUncertain) {
            scene_merge_published_review = decision->scope.review;
            ui.SetSceneMergePublicationAllowed(false);
          }
          std::cerr << "scene merge publication outcome=" << static_cast<unsigned>(outcome->status)
                    << '\n';
          auto publication_message = std::move(outcome->message);
          if (outcome->Published() || outcome->status == PublishStatus::PublicationUncertain) {
            const auto archive_text = outcome->archive.generic_u8string();
            publication_message +=
                " Backup: " + std::string(archive_text.begin(), archive_text.end());
          }
          ui.SetSceneMergePublicationStatus(std::move(publication_message));
        }
      }
      if (input_settings_deferred && !project->workspace.HasRecoveryJournal())
        load_input_settings(project->workspace);
      refresh_scene_location();
      auto build_request = ui.TakeProjectBuildSettingsRequest();
#if NEXORA_ASSET_PIPELINE_ENABLED
      const auto decision_current = [&] {
        return decision_document && decision_project == project->workspace.Project().id &&
               decision_root == project->workspace.Root() &&
               active_scene().MatchesPreparedSave(*decision_document);
      };
      if (awaiting_game_save && (!decision_current() || !ui.SceneFileDialogBusy())) {
        awaiting_game_save = false;
        saved_play_request = false;
        saved_build_request.reset();
        decision_document.reset();
      }
      if (execute_saved_build) {
        execute_saved_build = false;
        build_request = std::move(saved_build_request);
        saved_build_request.reset();
        allow_saved_build = true;
      }
      if (auto decision = ui.TakeSavedGameDecision()) {
        bool proceed =
            decision_current() && *decision != nexora::editor::imgui::SavedGameDecision::Cancel;
        if (proceed && *decision == nexora::editor::imgui::SavedGameDecision::Save) {
          proceed = save_scene(false);
          awaiting_game_save = !proceed && ui.SceneFileDialogBusy();
        }
        if (proceed) {
          if (saved_play_request) {
            execute_saved_play = true;
            allow_saved_play = true;
          } else if (saved_build_request) {
            build_request = std::move(saved_build_request);
            allow_saved_build = true;
          }
        }
        if (!awaiting_game_save) {
          saved_play_request = false;
          saved_build_request.reset();
          decision_document.reset();
        }
      }
      if (auto finished = game_builder.Poll()) {
        std::string error = std::move(finished->error);
        auto progress = game_builder.Progress();
        // A worker may finish between frames without another ordinary progress observation.
        // Consume its final owning snapshot before UI moves it or publication changes the stage.
        static_cast<void>(game_build_console_ingress.Poll(
            progress, {game_build_generation, game_build_operation}, game_build_console_context()));
        progress.stage = nexora::editor::GameBuildStage::Publishing;
        const bool published = finished->prepared &&
                               finished->prepared->Publish(game_build_output, game_builder.Token(),
                                                           build_owner_current, &error);
        if (std::getenv("NEXORA_PROJECT_GAME_BUILD_EVIDENCE")) {
          std::cerr << "game build result: " << (published ? "published" : error) << '\n';
          if (published)
            std::cerr << "game build receipt: "
                      << nexora::editor::preview::BuildJsonPath(
                             finished->prepared->Receipt()->directory)
                      << '\n';
        }
        if (published) {
          const auto module = game_build_output / nexora::runtime::kGameModuleFilename;
          const auto relative =
              module.lexically_relative(project->workspace.Root()).generic_u8string();
          ui.SetGameplayLibrary(game_build_script ? std::string(relative.begin(), relative.end())
                                                  : "");
        }
        if (published && game_build_run_after) {
          const bool running =
              game_runner.Start(game_build_project, game_build_root, game_build_output, &error);
          if (running) {
            const auto started_run = game_runner.Snapshot();
            game_run_console_scope = {game_build_generation, started_run.scope,
                                      started_run.operation};
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
            if (std::getenv("NEXORA_GAME_RUN_CONSOLE_EVIDENCE"))
              std::cerr << "gamerun console admitted project=" << game_run_console_scope.project
                        << " scope=" << started_run.scope << " operation=" << started_run.operation
                        << '\n';
#endif
          }
          ui.SetGameRunStatus(running, running ? "Running the published game."
                                               : "Game built; launch failed: " + error);
        }
        if (project && project->workspace.Project().id == game_build_project &&
            project->workspace.Root() == game_build_root) {
          progress.stage = published ? nexora::editor::GameBuildStage::Published
                           : game_builder.Token().IsCancellationRequested()
                               ? nexora::editor::GameBuildStage::Cancelled
                               : nexora::editor::GameBuildStage::Failed;
          ui.SetGameBuildProgress(std::move(progress));
          ui.SetGameBuildStatus(false, published ? "Game built successfully." : error);
        } else
          ui.SetGameBuildStatus(false, "");
        log(published ? nexora::runtime::RuntimeLogSeverity::Info
                      : nexora::runtime::RuntimeLogSeverity::Warning,
            "Game Build", published ? "Standalone game published." : error);
      }
#endif
      if (auto request = std::move(build_request)) {
        if (std::getenv("NEXORA_PROJECT_GAME_BUILD_EVIDENCE"))
          std::cerr << "game build request {\"frame\":" << frames
                    << ",\"action\":" << static_cast<unsigned>(request->action) << ",\"save\":"
                    << (request->action == nexora::editor::imgui::ProjectBuildSettingsAction::Save
                            ? "true"
                            : "false")
                    << ",\"settings\":"
                    << nexora::editor::preview::BuildSettingsObservationJson(
                           request->settings.build)
                    << "}\n";
        const bool game_action =
            request->action == nexora::editor::imgui::ProjectBuildSettingsAction::BuildSceneOnly ||
            request->action == nexora::editor::imgui::ProjectBuildSettingsAction::BuildScript ||
            request->action == nexora::editor::imgui::ProjectBuildSettingsAction::CancelBuild ||
            request->action == nexora::editor::imgui::ProjectBuildSettingsAction::StopGame;
        if (game_action) {
#if NEXORA_ASSET_PIPELINE_ENABLED
          if (request->action == nexora::editor::imgui::ProjectBuildSettingsAction::StopGame) {
            game_runner.Stop();
            ui.SetGameRunStatus(game_runner.Busy(), "Stopping the published game.");
          } else if (request->action ==
                     nexora::editor::imgui::ProjectBuildSettingsAction::CancelBuild) {
            game_builder.Cancel();
            ui.SetGameBuildStatus(game_builder.Busy(),
                                  "Cancelling; waiting for build tools to stop.");
          } else if (request->project != project->workspace.Project().id ||
                     request->root != project->workspace.Root() || game_builder.Busy() ||
                     game_runner.Busy() || play.State() != nexora::runtime::PlayState::Stopped ||
                     !project->workspace.Writable() || project->workspace.HasRecoveryJournal()) {
            ui.SetGameBuildStatus(game_builder.Busy(), "Game build scope is unavailable or busy.");
          } else if (active_scene().Dirty() && !allow_saved_build) {
            decision_project = request->project;
            decision_root = request->root;
            decision_document = active_scene().PrepareSave();
            saved_build_request = std::move(request);
            ui.RequestSavedGameDecision();
          } else {
            allow_saved_build = false;
            std::string error;
            const auto relative = std::filesystem::path(
                std::u8string(request->output.begin(), request->output.end()));
            const bool output_safe = nexora::editor::ReadGameBuildSource(
                                         project->workspace.Root(),
                                         relative / "__nexora_output_probe__", 0, true, &error)
                                         .has_value();
            auto capture = output_safe ? nexora::editor::CaptureGameBuild(project->workspace,
                                                                          content.Browser(), meshes,
                                                                          materials, &error)
                                       : std::nullopt;
            auto tools =
                capture ? nexora::editor::preview::InstalledGameBuildTools(&error) : std::nullopt;
            if (tools && (!build_settings || !build_settings->Settings() ||
                          request->settings != *build_settings->Settings())) {
              tools.reset();
              error = "Save or reload the Build Settings draft before building.";
            }
            if (tools) {
              game_build_root = project->workspace.Root();
              game_build_project = project->workspace.Project().id;
              game_build_output = game_build_root / relative;
              std::error_code output_error;
              std::filesystem::create_directories(game_build_output.parent_path(), output_error);
              game_build_document = active_scene().PrepareSave();
              game_build_generation = content.Browser().ProjectGeneration();
              game_build_revision = content.Browser().Revision();
              game_build_script =
                  request->action == nexora::editor::imgui::ProjectBuildSettingsAction::BuildScript;
              game_build_run_after = request->run_after_build;
              nexora::editor::GameBuildRequest operation;
              operation.project_root = game_build_root;
              operation.temporary_parent =
                  std::filesystem::canonical(std::filesystem::temp_directory_path());
              operation.capture = std::move(*capture);
              operation.tools = std::move(*tools);
              operation.mode = game_build_script ? nexora::editor::GameBuildMode::ScriptProject
                                                 : nexora::editor::GameBuildMode::SceneOnly;
              operation.script_manifest =
                  std::filesystem::path(std::u8string(request->path.begin(), request->path.end()));
              const bool started =
                  !output_error && game_build_document && game_builder.Start(std::move(operation));
              if (started) {
                ++game_build_operation;
                ui.SetGameBuildProgress(nexora::editor::ObserveGameBuildProgress(
                    nexora::editor::GameBuildStage::Cooking));
              }
              ui.SetGameBuildStatus(started, started
                                                 ? "Building saved project scenes in background..."
                                                 : "Could not start game build.");
            } else
              ui.SetGameBuildStatus(false, error);
          }
#else
          ui.SetGameBuildStatus(false, "Game builds require the Asset Pipeline feature.");
#endif
        } else {
          std::string error;
          auto draft = std::move(request->settings);
          const bool current =
              build_settings && request->project == project->workspace.Project().id &&
              request->root == project->workspace.Root() &&
              play.State() == nexora::runtime::PlayState::Stopped && !static_export.Busy();
          bool applied = false;
          if (!current) {
            error = "Build settings request belongs to another project or an active operation.";
            draft =
                build_settings
                    ? build_settings->Settings().value_or(nexora::editor::ProjectBuildSettings{})
                    : nexora::editor::ProjectBuildSettings{};
          } else if (request->action == nexora::editor::imgui::ProjectBuildSettingsAction::Reload) {
            applied = build_settings->Reload(&error);
            draft = build_settings->Settings().value_or(nexora::editor::ProjectBuildSettings{});
            if (applied && build_settings->Settings())
              applied = build_settings->Reconcile(draft, content.Browser(), &error);
          } else if (!project->workspace.Writable() || project->workspace.HasRecoveryJournal()) {
            error = "Build settings require a writable project with resolved recovery.";
          } else if (request->action ==
                     nexora::editor::imgui::ProjectBuildSettingsAction::AddScene) {
            if (request->path.starts_with("Content/"))
              publish_saved_scene(
                  std::filesystem::path(std::u8string(request->path.begin(), request->path.end())));
            const auto entry = build_settings->Enroll(request->path, content.Browser(), &error);
            if (entry &&
                draft.scenes.size() < nexora::editor::ProjectBuildSettings::kMaximumScenes &&
                std::ranges::none_of(draft.scenes, [&](const auto &row) {
                  return row.id == entry->id || row.path == entry->path;
                })) {
              if (draft.scenes.empty())
                draft.start_scene = entry->id;
              draft.scenes.push_back(*entry);
              applied = true;
            } else if (error.empty())
              error = "Scene is already included or the 256-scene limit is reached.";
          } else {
            applied = build_settings->Save(draft, content.Browser(), &error);
            if (applied)
              draft = *build_settings->Settings();
          }
          if (std::getenv("NEXORA_PROJECT_GAME_BUILD_EVIDENCE"))
            std::cerr << "game build settings result {\"frame\":" << frames
                      << ",\"action\":" << static_cast<unsigned>(request->action) << ",\"save\":"
                      << (request->action == nexora::editor::imgui::ProjectBuildSettingsAction::Save
                              ? "true"
                              : "false")
                      << ",\"current\":" << (current ? "true" : "false")
                      << ",\"applied\":" << (applied ? "true" : "false")
                      << ",\"error\":" << nexora::editor::preview::BuildJsonText(error)
                      << ",\"settings\":"
                      << nexora::editor::preview::BuildSettingsObservationJson(draft.build)
                      << "}\n";
          ui.SetProjectBuildSettings(
              project->workspace, std::move(draft), build_settings && build_settings->Ready(),
              applied ? (request->action == nexora::editor::imgui::ProjectBuildSettingsAction::Save
                             ? "Build settings saved to project.build.json."
                             : "Build scene list updated. Save to apply changes.")
                      : error);
          log(applied ? nexora::runtime::RuntimeLogSeverity::Info
                      : nexora::runtime::RuntimeLogSeverity::Warning,
              "Build Settings", applied ? "Build scene settings updated." : error);
        }
      }
      if (auto request = ui.TakeGameInputBindingsSaveRequest()) {
        std::string error;
        const bool current = request->project == project->workspace.Project().id &&
                             request->root == project->workspace.Root() &&
                             play.State() == nexora::runtime::PlayState::Stopped;
        const bool saved =
            current && project->workspace.SavePlayInputBindings(request->bindings, &error);
        if (!saved && error.empty())
          error = "Input settings request belongs to another project or active Play session.";
        ui.SetGameInputBindingsStatus(saved ? "Input bindings saved to project." : error);
        log(saved ? nexora::runtime::RuntimeLogSeverity::Info
                  : nexora::runtime::RuntimeLogSeverity::Error,
            "Input", saved ? "Project input bindings saved." : error);
      }
      if (ui.TakeGpuExportRequest()) {
        std::string error;
        const auto observation = profile.GpuTiming();
        const bool saved = project->workspace.ExportGpuTimingJson(
            observation.source, observation.software_rasterizer, profile.GpuSamples(),
            profile.GpuDroppedCount(), &error);
        ui.SetProfileExportStatus(saved ? "Saved .nexora/gpu-timing.json" : error);
        log(saved ? nexora::runtime::RuntimeLogSeverity::Info
                  : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler", saved ? "Native GPU timing trace exported." : error);
      }
      if (auto request = ui.TakeChromeTraceImportRequest()) {
        std::string error;
        const bool current = request->project == project->workspace.Project().id &&
                             request->root == project->workspace.Root();
        auto capture = current
                           ? project->workspace.ImportChromeTraceJson(request->selection, &error)
                           : std::nullopt;
        const bool loaded = capture && ui.SetImportedChromeTrace(std::move(*capture));
        if (!loaded && error.empty())
          error = "Chrome trace request belongs to another project or has an invalid capture.";
        ui.SetProfileExportStatus(loaded ? "Loaded external Chrome trace intervals (static)."
                                         : error);
        log(loaded ? nexora::runtime::RuntimeLogSeverity::Info
                   : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler", loaded ? "External Chrome trace imported; live capture unchanged." : error);
      }
      if (ui.TakeGpuImportRequest()) {
        std::string error;
        auto capture = project->workspace.ImportGpuTimingJson(&error);
        const bool loaded = capture && ui.SetImportedGpuCapture(std::move(*capture));
        if (!loaded && error.empty())
          error = "Imported GPU timing snapshot was rejected.";
        ui.SetProfileExportStatus(loaded ? "Loaded .nexora/gpu-timing.json (static)" : error);
        log(loaded ? nexora::runtime::RuntimeLogSeverity::Info
                   : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler",
            loaded ? "Native GPU timing trace imported; live capture unchanged." : error);
      }
      if (auto request = ui.TakeMeshMemoryExportRequest()) {
        std::string error;
        const bool current = request->project == project->workspace.Project().id &&
                             request->root == project->workspace.Root();
        const bool saved =
            current && project->workspace.ExportMeshMemoryJson(
                           profile.MeshMemorySamples(), profile.MeshMemoryDroppedCount(), &error);
        if (!saved && error.empty())
          error = "Mesh memory export request belongs to another project.";
        ui.SetProfileExportStatus(saved ? "Saved .nexora/mesh-memory.json" : error);
        log(saved ? nexora::runtime::RuntimeLogSeverity::Info
                  : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler", saved ? "Retained mesh memory trace exported." : error);
      }
      if (auto request = ui.TakeMeshMemoryImportRequest()) {
        std::string error;
        const bool current = request->project == project->workspace.Project().id &&
                             request->root == project->workspace.Root();
        auto capture = current ? project->workspace.ImportMeshMemoryJson(&error) : std::nullopt;
        const bool loaded =
            capture && ui.SetImportedMeshMemoryCapture(*request, std::move(*capture));
        if (!loaded && error.empty())
          error = "Mesh memory import scope or snapshot was rejected.";
        ui.SetProfileExportStatus(loaded ? "Loaded .nexora/mesh-memory.json (static)" : error);
        log(loaded ? nexora::runtime::RuntimeLogSeverity::Info
                   : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler", loaded ? "Retained mesh memory imported; live capture unchanged." : error);
      }
      if (ui.TakeMemoryExportRequest()) {
        std::string error;
        const bool saved = project->workspace.ExportProcessMemoryJson(
            profile.MemorySamples(), profile.MemoryDroppedCount(), &error);
        ui.SetProfileExportStatus(saved ? "Saved .nexora/process-memory.json" : error);
        log(saved ? nexora::runtime::RuntimeLogSeverity::Info
                  : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler", saved ? "Process memory trace exported." : error);
      }
      if (ui.TakeMemoryImportRequest()) {
        std::string error;
        auto capture = project->workspace.ImportProcessMemoryJson(&error);
        const bool loaded = capture && ui.SetImportedMemoryCapture(std::move(*capture));
        if (!loaded && error.empty())
          error = "Imported process memory snapshot was rejected.";
        ui.SetProfileExportStatus(loaded ? "Loaded .nexora/process-memory.json (static)" : error);
        log(loaded ? nexora::runtime::RuntimeLogSeverity::Info
                   : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler", loaded ? "Process memory trace imported; live capture unchanged." : error);
      }
      if (ui.TakeProfileCsvImportRequest()) {
        std::string error;
        auto imported = project->workspace.ImportEditorFrameProcessingCsv(&error);
        const bool loaded = imported && ui.SetImportedProfileCapture(std::move(*imported));
        if (!loaded && error.empty())
          error = "Imported CSV snapshot was rejected.";
        ui.SetProfileExportStatus(loaded ? "Loaded .nexora/frame-processing.csv (static)" : error);
        log(loaded ? nexora::runtime::RuntimeLogSeverity::Info
                   : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler", loaded ? "Frame processing CSV imported; live capture unchanged." : error);
      }
      if (ui.TakeProfileJsonImportRequest()) {
        std::string error;
        auto imported = project->workspace.ImportEditorFrameProcessingJson(&error);
        const bool loaded = imported && ui.SetImportedProfileCapture(std::move(*imported));
        if (!loaded && error.empty())
          error = "Imported JSON snapshot was rejected.";
        ui.SetProfileExportStatus(loaded ? "Loaded .nexora/frame-processing.json (static)" : error);
        log(loaded ? nexora::runtime::RuntimeLogSeverity::Info
                   : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler", loaded ? "Frame processing JSON imported; live capture unchanged." : error);
      }
      if (ui.TakeProfileExportRequest()) {
        std::string error;
        const bool exported = project->workspace.ExportEditorFrameProcessing(
            profile.Samples(), profile.DroppedCount(), &error);
        ui.SetProfileExportStatus(exported ? "Saved .nexora/frame-processing.csv" : error);
        log(exported ? nexora::runtime::RuntimeLogSeverity::Info
                     : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler", exported ? "Frame processing CSV exported." : error);
      }
      if (ui.TakeProfileJsonExportRequest()) {
        std::string error;
        const bool exported = project->workspace.ExportEditorFrameProcessingJson(
            profile.Samples(), profile.DroppedCount(), &error);
        ui.SetProfileExportStatus(exported ? "Saved .nexora/frame-processing.json" : error);
        log(exported ? nexora::runtime::RuntimeLogSeverity::Info
                     : nexora::runtime::RuntimeLogSeverity::Error,
            "Profiler", exported ? "Frame processing JSON exported." : error);
      }
      if (auto review = ui.TakePlayApplyRequest()) {
        std::string error;
        const auto status =
            scene_authoring_allowed() && !project->workspace.HasRecoveryJournal()
                ? nexora::editor::ApplyReviewedPlayTransforms(active_scene(), play, *review, &error)
                : nexora::editor::PlayTransformApplyStatus::Failed;
        if (status == nexora::editor::PlayTransformApplyStatus::Applied) {
          stop_play();
          play_meshes.reset();
          play_materials.reset();
          native_game_viewport_reported.reset();
          ui.SetNativeGameStatus({});
          play_accumulator = 0;
          ui.SetGameplayStatus("Play transforms applied. Undo restores the Editor values.");
          log(nexora::runtime::RuntimeLogSeverity::Info, "PIE",
              "Play transforms applied as one Undo step.");
        } else {
          if (error.empty())
            error = "Project write access or recovery prevents applying Play transforms.";
          ui.SetGameplayStatus(error);
          log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", error);
        }
      }
      auto play_command = ui.TakePlayCommand();
      if (start_play && frames >= 3 && play.State() == nexora::runtime::PlayState::Stopped) {
        start_play = false;
        play_command = nexora::editor::imgui::PlayCommand::Start;
      }
#if NEXORA_ASSET_PIPELINE_ENABLED
      if (execute_saved_play) {
        play_command = nexora::editor::imgui::PlayCommand::Start;
        execute_saved_play = false;
      }
#endif
      switch (play_command) {
      case nexora::editor::imgui::PlayCommand::Start: {
#if NEXORA_ASSET_PIPELINE_ENABLED
        const bool script_mode =
            build_settings && build_settings->Ready() && build_settings->Settings() &&
            build_settings->Settings()->build.mode == nexora::editor::GameBuildMode::ScriptProject;
        if (std::filesystem::exists(project->workspace.Root() / "project.build.json")) {
          std::string error;
          if (active_scene().Dirty() && !allow_saved_play) {
            saved_play_request = true;
            decision_project = project->workspace.Project().id;
            decision_root = project->workspace.Root();
            decision_document = active_scene().PrepareSave();
            ui.RequestSavedGameDecision();
            break;
          }
          allow_saved_play = false;
          auto capture = nexora::editor::CaptureGameBuild(project->workspace, content.Browser(),
                                                          meshes, materials, &error);
          auto bytes =
              capture ? nexora::editor::CookGameProject(capture->project, &error) : std::nullopt;
          auto loaded =
              bytes ? nexora::runtime::DecodeGameProjectPackage(*bytes, &error) : std::nullopt;
#if !defined(NEXORA_HAS_2D)
          if (loaded && !loaded->SpriteAssets().empty()) {
            error = "Configured Sprite Play requires TwoD support.";
            loaded.reset();
          }
#endif
          if (!loaded) {
            ui.SetGameplayStatus(error);
            log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", error);
            break;
          }
          std::unique_ptr<nexora::editor::preview::PackagedPlayContext> context;
#if defined(NEXORA_HAS_2D)
          std::unique_ptr<nexora::editor::preview::PackagedSpriteTextures> textures;
          std::unique_ptr<nexora::editor::preview::PackagedSpriteReimport> reimport;
#endif
          try {
            const auto package =
                std::make_shared<const nexora::runtime::LoadedGameProject>(std::move(*loaded));
            context = std::make_unique<nexora::editor::preview::PackagedPlayContext>(package);
#if defined(NEXORA_HAS_2D)
            if (context->HasSprites()) {
              textures = std::make_unique<nexora::editor::preview::PackagedSpriteTextures>(ui);
              if (!textures->Prepare(*package, context->SpriteAssets()))
                throw std::runtime_error(
                    "Configured Play Sprite textures exceed preview capacity.");
              if (!nexora::editor::GameBuildSourcesCurrent(project->workspace.Root(),
                                                           capture->sources, &error))
                throw std::runtime_error(error);
              reimport = std::make_unique<nexora::editor::preview::PackagedSpriteReimport>(
                  *package, content, std::move(capture->sources));
            }
#endif
          } catch (const std::exception &failure) {
            ui.SetGameplayStatus(failure.what());
            log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", failure.what());
            break;
          }
          if (play.StartExternal(context->World().InternalWorld(), 1.0 / 60.0,
                                 [&](nexora::runtime::World &, double seconds) {
                                   if (!gameplay.FixedUpdate(seconds))
                                     return false;
#if defined(NEXORA_HAS_2D)
                                   if (packaged_play && packaged_play->Sprites()) {
                                     packaged_play->World().InternalWorld().EndFrame();
                                     return packaged_play->Sprites()->Bridge().AdvanceSimulation(
                                         seconds);
                                   }
#endif
                                   return true;
                                 })) {
            packaged_play = std::move(context);
#if defined(NEXORA_HAS_2D)
            packaged_sprite_textures = std::move(textures);
            packaged_sprite_reimport = std::move(reimport);
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
            packaged_sprite_visible = 0;
#endif
#endif
            packaged_module_pending = !script_mode && !ui.GameplayLibrary().empty();
            play_meshes.reset();
            play_materials.reset();
            play_accumulator = 0;
            last_play_frame = std::chrono::steady_clock::now();
            ui.SetGameplayStatus("Starting configured project scene.");
            if (script_mode && !start_script(error)) {
              stop_play();
              ui.SetGameplayStatus(error);
              log(nexora::runtime::RuntimeLogSeverity::Error, "Script", error);
            }
          }
          break;
        }
        if (script_mode) {
          ui.SetGameplayStatus("Saved ScriptProject settings are missing; reload Build Settings.");
          break;
        }
#endif
        auto frozen_meshes = nexora::editor::preview::FreezeGameMeshes(
            meshes, content.Browser().ProjectGeneration());
        if (!frozen_meshes) {
          ui.SetGameplayStatus("Play mesh snapshot is unavailable; refresh the project assets.");
          log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", "Play mesh snapshot failed.");
          break;
        }
        auto frozen_materials = nexora::editor::preview::FreezeGameMaterials(
            active_scene(), materials, content.Browser().ProjectGeneration());
        if (!frozen_materials) {
          ui.SetGameplayStatus(
              "Play material snapshot is unavailable; refresh the project assets.");
          log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", "Play material snapshot failed.");
          break;
        }
        nexora::editor::preview::PlayTwoDBinding two_d;
#if defined(NEXORA_HAS_2D)
        {
          std::string error;
          auto captured = nexora::editor::preview::CapturePlayTwoD(
              project->workspace, content, active_scene(), scene_authoring_allowed(), error,
              ui.GameplayLibrary().empty()
                  ? nexora::editor::preview::PlayTwoDCapture::AuthoredSources
                  : nexora::editor::preview::PlayTwoDCapture::ProjectAssets);
          if (!captured) {
            ui.SetGameplayStatus(error);
            log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", error);
            break;
          }
          two_d = std::move(*captured);
        }
#endif
        if (play.Start(1.0 / 60.0, [&](nexora::runtime::World &, double seconds) {
              return gameplay.FixedUpdate(seconds);
            })) {
          std::string gameplay_error;
#if defined(NEXORA_HAS_2D)
          if (!nexora::editor::preview::MatchesPlayTwoD(two_d, active_scene(), gameplay_error) ||
              (two_d.assets &&
               !two_d.assets->Matches(project->workspace, content, scene_authoring_allowed(),
                                      &gameplay_error))) {
            static_cast<void>(play.Stop());
            ui.SetGameplayStatus(gameplay_error);
            log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", gameplay_error);
            break;
          }
          if (ui.GameplayLibrary().empty() && two_d.authoring &&
              !gameplay.BindAuthoredPreview(*play.PlayWorld(), two_d)) {
            static_cast<void>(play.Stop());
            ui.SetGameplayStatus("Authored Sprite preview could not bind to the Play clone.");
            log(nexora::runtime::RuntimeLogSeverity::Error, "PIE",
                "Authored Sprite preview binding failed.");
            break;
          }
#endif
          if (!ui.GameplayLibrary().empty() &&
              !gameplay.LoadRelative(*play.PlayWorld(), project->workspace.Root(),
                                     ui.GameplayLibrary(), gameplay_error, frozen_meshes, two_d)) {
            static_cast<void>(play.Stop());
            ui.SetGameplayStatus(gameplay_error);
            log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", gameplay_error);
            break;
          }
          ui.SetGameplayStatus(gameplay.IsLoaded() ? "Gameplay module running."
                               : gameplay.IsBoundTo(play.PlayWorld())
                                   ? "Inspection only: authored Sprite sources are available in 2D."
                                   : "Inspection only: no gameplay library selected.");
          play_meshes = std::move(frozen_meshes);
          play_materials = std::move(frozen_materials);
          play_accumulator = 0.0;
          last_play_frame = std::chrono::steady_clock::now();
          log(nexora::runtime::RuntimeLogSeverity::Info, "PIE", "Isolated Play World started.");
        }
        break;
      }
      case nexora::editor::imgui::PlayCommand::Pause:
        static_cast<void>(play.Pause());
        break;
      case nexora::editor::imgui::PlayCommand::Resume:
        last_play_frame = std::chrono::steady_clock::now();
        static_cast<void>(play.Resume());
        break;
      case nexora::editor::imgui::PlayCommand::Step:
        if (!play.Step() && play.LastPauseReason() == nexora::runtime::PauseReason::RuntimeFailure)
          log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", "Gameplay fixed step failed.");
        break;
      case nexora::editor::imgui::PlayCommand::Stop:
        stop_play();
        ui.SetGameplayStatus("Play stopped.");
        play_meshes.reset();
        play_materials.reset();
        native_game_viewport_reported.reset();
        ui.SetNativeGameStatus({});
        play_accumulator = 0.0;
        log(nexora::runtime::RuntimeLogSeverity::Info, "PIE", "Play World discarded.");
        break;
      case nexora::editor::imgui::PlayCommand::None:
        break;
      }
#if NEXORA_ASSET_PIPELINE_ENABLED
      if (live_script.Active()) {
        const auto key = live_script.Current();
        if (play.State() == nexora::runtime::PlayState::Stopped ||
            key.project != content.Browser().ProjectGeneration() || key.play != play.Generation() ||
            live_script.Root() != project->workspace.Root()) {
          live_script.Stop();
        } else {
          live_script.Tick(std::chrono::steady_clock::now());
          if (auto notice = live_script.TakeNotice()) {
            ui.SetGameplayStatus(*notice);
            log(nexora::runtime::RuntimeLogSeverity::Info, "Script", std::move(*notice));
          }
          if (auto progress = live_script.PollProgress()) {
            if (std::getenv("NEXORA_SCRIPT_RELOAD_EVIDENCE"))
              std::cerr << "script reload progress: stage="
                        << static_cast<unsigned>(progress->stage)
                        << " source=" << live_script.Current().source << '\n';
            ui.SetGameplayStatus(std::string(nexora::editor::GameBuildStageLabel(progress->stage)) +
                                 " in background.");
            const auto script_key = live_script.Current();
            const nexora::editor::preview::ScriptBuildConsoleIngress::Context script_context{
                script_key.project, script_key.play, script_key.source};
            static_cast<void>(
                script_build_output_ingress.Poll(*progress, script_context, script_context));
            static_cast<void>(
                script_build_console_ingress.Poll(*progress, script_context, script_context));
          }
          // Cold/source-free admission precedes gameplay dispatch, including while paused.
          // A source-bearing replacement waits for final native Scene/Sprite/GUI admission.
          if (packaged_play && packaged_play->Ready() && play.PlayWorld()) {
            if (auto compiled = live_script.TakeResult()) {
#if defined(NEXORA_HAS_2D)
              if (gameplay.IsLoaded() && packaged_play->HasSprites() && packaged_sprite_textures) {
                native_script_reload = std::move(compiled);
              } else
#endif
              {
                std::string error = std::move(compiled->error);
                bool applied = false;
                const bool replacing = gameplay.IsLoaded();
                if (compiled->key == live_script.Current() && compiled->prepared &&
                    live_script.ScopeCurrent(&error)) {
                  applied = gameplay.IsLoaded()
                                ? gameplay.ReloadPrepared(std::move(*compiled->prepared), error)
                                : gameplay.LoadPrepared(
                                      *play.PlayWorld(), std::move(*compiled->prepared), error, {},
                                      packaged_two_d(), packaged_play->Scenes().Api(),
                                      packaged_play->ReloadHooks());
                }
                if (error.empty() && !applied)
                  error = "Script compilation failed or its result became obsolete.";
                const auto message =
                    applied ? std::string(replacing ? "Gameplay scripts reloaded; state preserved."
                                                    : "Gameplay scripts running.")
                            : error;
                ui.SetGameplayStatus(message);
                if (std::getenv("NEXORA_SCRIPT_RELOAD_EVIDENCE"))
                  std::cerr << "script reload admission: project=" << compiled->key.project
                            << " play=" << compiled->key.play << " source=" << compiled->key.source
                            << " applied=" << applied << " generation=" << gameplay.Generation()
                            << " message=" << message << '\n';
                log(applied ? nexora::runtime::RuntimeLogSeverity::Info
                            : nexora::runtime::RuntimeLogSeverity::Warning,
                    "Script", message);
              }
            }
          }
        }
      }
#endif
#if defined(NEXORA_HAS_2D)
      gameplay.SetGameViewport(ui.GameTwoDViewport().value_or(
          ui.NativeGameViewport().value_or(Nexora::Presentation::SceneViewport{})));
#endif
      nexora::editor::preview::ForwardPlayInput(play, gameplay, ui.GameInputFocused(),
                                                created.surface->Events(), ui.GameInputBindings(),
                                                ui.GameInputUser());
      const auto play_now = std::chrono::steady_clock::now();
      const double elapsed =
          std::clamp(std::chrono::duration<double>(play_now - last_play_frame).count(), 0.0, 0.25);
      last_play_frame = play_now;
      if (play.State() == nexora::runtime::PlayState::Playing) {
        static_cast<void>(gameplay.AdvanceDebugLines(elapsed));
        play_accumulator += elapsed;
        for (int tick = 0; tick < 4 && play_accumulator >= 1.0 / 60.0; ++tick) {
          if (!play.Tick()) {
            log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", "Gameplay fixed update failed.");
            break;
          }
          play_accumulator -= 1.0 / 60.0;
        }
        play_accumulator = std::min(play_accumulator, 4.0 / 60.0);
        if (play.State() == nexora::runtime::PlayState::Playing && !gameplay.Update(elapsed)) {
          static_cast<void>(play.ReportRuntimeFailure());
          ui.SetGameplayStatus("Gameplay update failed; Play paused. Stop to reload the module.");
          log(nexora::runtime::RuntimeLogSeverity::Error, "PIE", "Gameplay update failed.");
        }
      } else {
        play_accumulator = 0.0;
      }
      if (play.State() == nexora::runtime::PlayState::Paused &&
          play.LastPauseReason() == nexora::runtime::PauseReason::RuntimeFailure)
        ui.SetGameplayStatus("Gameplay callback failed; Play paused. Stop to reload the module.");
      if (mesh_content_revision != content.Browser().Revision() ||
          mesh_content_generation != content.Browser().ProjectGeneration()) {
        std::string mesh_error;
        if (!materials.PublishContent(content.Browser(), &mesh_error))
          log(nexora::runtime::RuntimeLogSeverity::Error, "Content", mesh_error);
        if (!meshes.PublishContent(content.Browser(), &mesh_error))
          log(nexora::runtime::RuntimeLogSeverity::Error, "Content", mesh_error);
        mesh_content_revision = content.Browser().Revision();
        mesh_content_generation = content.Browser().ProjectGeneration();
      }
      // Commit this frame's native authoring input before Save or Save-and-exit.
      if (const auto viewport = ui.NativeScenePreviewViewport()) {
        native_scene_meshes =
            PrepareNativeSceneMeshes(active_scene(), meshes, content, project_generation);
#if defined(NEXORA_HAS_2D)
        stage_scene_sprites(*native_scene_meshes);
#endif
        const std::array geometry_counts{native_scene_meshes->entities.size(),
                                         native_scene_meshes->geometry.vertices.size(),
                                         native_scene_meshes->geometry.indices.size()};
        if (geometry_counts[0] != 0 && native_mesh_geometry_reported != geometry_counts) {
          native_mesh_geometry_reported = geometry_counts;
          std::cerr << "native mesh geometry: meshes=" << geometry_counts[0]
                    << " vertices=" << geometry_counts[1] << " indices=" << geometry_counts[2]
                    << '\n';
        }
        if (native_scene_meshes->unavailable != unavailable_meshes) {
          unavailable_meshes = native_scene_meshes->unavailable;
          if (unavailable_meshes != 0)
            log(nexora::runtime::RuntimeLogSeverity::Warning, "Scene",
                std::to_string(unavailable_meshes) +
                    " mesh objects use proxies because their assets are unavailable, exceed "
                    "preview "
                    "limits, or their transforms cannot be displayed.");
        }
        if (const auto request = ui.NativeScenePick()) {
          const auto hit = PickNativeSceneProxy(
              active_scene(), *viewport, ui.GetSceneOverviewCamera(), ui.GetNativeSceneOrbit(),
              *request, ui.NativeSceneLocalAxes(), ui.NativeSceneCenterPivot(),
              ui.GetNativeSceneTool(), *native_scene_meshes);
          const bool additive = request->additive && !hit.axis && !hit.plane && !hit.scale_axis;
          if (additive)
            ui.CancelNativeSceneTransform();
          native_scene_drag_axis = hit.axis;
          native_scene_drag_plane = hit.plane;
          native_scene_drag_rotate =
              native_scene_drag_axis &&
              ui.GetNativeSceneTool() == nexora::editor::imgui::NativeSceneTool::Rotate;
          native_scene_drag_scale_axis =
              ui.GetNativeSceneTool() == nexora::editor::imgui::NativeSceneTool::Scale
                  ? hit.scale_axis
                  : std::nullopt;
          if (hit.entity) {
            std::vector<nexora::runtime::Id> selection;
            const bool already_selected =
                std::find(active_scene().Selection().begin(), active_scene().Selection().end(),
                          *hit.entity) != active_scene().Selection().end();
            if (additive || already_selected)
              selection.assign(active_scene().Selection().begin(),
                               active_scene().Selection().end());
            const auto existing = std::find(selection.begin(), selection.end(), *hit.entity);
            if (existing == selection.end())
              selection.push_back(*hit.entity);
            else if (additive)
              selection.erase(existing);
            static_cast<void>(active_scene().Select(selection));
          } else if (!hit.axis && !hit.plane && !hit.scale_axis && !additive) {
            static_cast<void>(active_scene().Select(std::span<const nexora::runtime::Id>{}));
          }
        }
        if (const auto drag = ui.NativeSceneDrag();
            drag && scene_authoring_allowed() && !active_scene().Selection().empty()) {
          const auto pose = NativeSceneGizmoFrame(active_scene(), ui.NativeSceneCenterPivot());
          if (pose) {
            std::vector<nexora::editor::SceneDocument::NodeKey> keys;
            for (const auto id : active_scene().Selection()) {
              if (const auto key = active_scene().Key(id))
                keys.push_back(*key);
            }
            if (keys.size() == active_scene().Selection().size()) {
              if (native_scene_drag_scale_axis && native_scene_drag_axis) {
                const auto factor =
                    *native_scene_drag_scale_axis == 3
                        ? NativeSceneDragUniformScaleFactor(*viewport, *drag)
                        : NativeSceneDragScaleFactor(*viewport, ui.GetSceneOverviewCamera(),
                                                     ui.GetNativeSceneOrbit(), *drag, *pose,
                                                     *native_scene_drag_axis);
                if (factor) {
                  const double snapped = NativeSceneScaleFactorWithSnap(*factor, drag->vertical);
                  if (std::abs(snapped - 1.0) > 1e-6) {
                    nexora::editor::GizmoOperation scale;
                    scale.kind = nexora::editor::GizmoOperation::Kind::Scale;
                    if (*native_scene_drag_scale_axis == 0)
                      scale.factors.x = snapped;
                    else if (*native_scene_drag_scale_axis == 1)
                      scale.factors.y = snapped;
                    else if (*native_scene_drag_scale_axis == 2)
                      scale.factors.z = snapped;
                    else
                      scale.factors = {snapped, snapped, snapped};
                    NativeSceneOperationPivot(active_scene(), ui.NativeSceneCenterPivot(), scale);
                    static_cast<void>(active_scene().ApplySelectionGizmo(keys, scale));
                  }
                }
              } else if (native_scene_drag_rotate && native_scene_drag_axis) {
                const auto angle = NativeSceneDragAngle(*viewport, ui.GetSceneOverviewCamera(),
                                                        ui.GetNativeSceneOrbit(), *drag, *pose,
                                                        *native_scene_drag_axis);
                if (angle) {
                  const double snapped = NativeSceneRotationAngleWithSnap(*angle, drag->vertical);
                  if (std::abs(snapped) > 1e-6) {
                    nexora::editor::GizmoOperation rotation;
                    rotation.kind = nexora::editor::GizmoOperation::Kind::Rotate;
                    rotation.axis = *native_scene_drag_axis;
                    rotation.angle = snapped;
                    NativeSceneOperationPivot(active_scene(), ui.NativeSceneCenterPivot(),
                                              rotation);
                    static_cast<void>(active_scene().ApplySelectionGizmo(keys, rotation));
                  }
                }
              } else if (ui.GetNativeSceneTool() == nexora::editor::imgui::NativeSceneTool::Move) {
                const auto delta = NativeSceneDragDelta(
                    *viewport, ui.GetSceneOverviewCamera(), ui.GetNativeSceneOrbit(), *drag, *pose,
                    native_scene_drag_axis, native_scene_drag_plane);
                if (delta)
                  static_cast<void>(active_scene().TranslateSelection(keys, (*delta)[0],
                                                                      (*delta)[1], (*delta)[2]));
              }
            }
          }
          native_scene_drag_axis.reset();
          native_scene_drag_plane.reset();
          native_scene_drag_rotate = false;
          native_scene_drag_scale_axis.reset();
        }
        if (const auto request = ui.TakeNativeSceneSelectAllRequest(); request && active_files()) {
          const auto candidates = NativeSceneProxyCandidates(active_scene(), &*native_scene_meshes);
          static_cast<void>(nexora::editor::preview::SelectNativeSceneCandidates(
              active_scene(), active_files()->Token(), *request, candidates));
        }
        if (const auto request = ui.TakeNativeSceneFrameAllRequest();
            request && active_files() && *request == active_files()->Token()) {
          const auto candidates = NativeSceneProxyCandidates(active_scene(), &*native_scene_meshes);
          static_cast<void>(ui.ApplyNativeSceneFrameAll(*request, candidates));
        }
      }
      if (ui.TakeSceneSaveRequest())
        static_cast<void>(save_scene());
      if (auto request = ui.TakeSceneFileRequest(); request && active_files()) {
        using FileStatus = nexora::editor::SceneFileStatus;
        using FileAction = nexora::editor::imgui::SceneFileAction;
        nexora::editor::SceneFileResult file_result;
        const bool reading = request->action == FileAction::Open && !request->save_current;
        bool can_apply = (reading || scene_authoring_allowed()) &&
                         request->token == active_files()->Token() &&
                         (request->action == FileAction::SaveAs ||
                          play.State() == nexora::runtime::PlayState::Stopped) &&
                         !static_export.Busy();
        if (request->action == FileAction::Open && destination_open_elsewhere(request->path))
          can_apply = false;
#if NEXORA_ASSET_PIPELINE_ENABLED
        const bool resume_game_after_save =
            awaiting_game_save && decision_current() && request->action == FileAction::SaveAs;
#endif
        const auto old_path = active_files()->CurrentPath();
        const SceneViews old_views{ui.GetSceneOverviewCamera(), ui.GetNativeSceneOrbit(),
                                   overview_load_failed, preview_camera_load_failed};
        const bool retain_views = old_path && !scene_load_failed && !active_files()->SaveBlocked();
        if (!can_apply)
          file_result = {
              FileStatus::Rejected,
              "Scene action is stale, read-only, busy, or its destination is already open."};
        if (can_apply && request->save_current) {
          file_result = request->save_path
                            ? save_as_active(request->token, *request->save_path,
                                             request->replace_existing, request->overwrite_token)
                            : active_files()->Save(request->token, request->overwrite_token);
          can_apply = file_result.Applied();
          if (can_apply) {
            publish_saved_scene();
            remember_scene();
            scene_load_failed = false;
            if (const auto saved_path = active_files()->CurrentPath())
              retained_scene_views[*saved_path] = old_views;
          }
        }
        if (can_apply) {
          switch (request->action) {
          case FileAction::New:
            file_result = active_files()->New(request->token, request->discard_unsaved);
            break;
          case FileAction::Open:
            file_result =
                active_files()->Open(request->token, request->path, request->discard_unsaved);
            break;
          case FileAction::SaveAs:
            file_result = save_as_active(request->token, request->path, request->replace_existing,
                                         request->overwrite_token);
            break;
          }
        }
        if (file_result.status == FileStatus::NeedsOverwrite) {
          ui.SetSceneSaveResult(file_result.message, false);
          if (PrepareSceneOverwriteRequest(*request, file_result, active_files()->CurrentPath()))
            ui.RequestSceneOverwrite(std::move(*request));
        } else if (file_result.status == FileStatus::NeedsUnsavedChoice)
          ui.RequestSceneUnsavedChoice(std::move(*request));
        else {
          ui.SetSceneSaveResult(file_result.message, file_result.Applied());
          log(file_result.Applied() ? nexora::runtime::RuntimeLogSeverity::Info
                                    : nexora::runtime::RuntimeLogSeverity::Error,
              "Scene", file_result.message);
          if (file_result.Applied()) {
            if (request->action == FileAction::SaveAs ||
                (request->action == FileAction::Open && project->workspace.Writable()))
              publish_saved_scene();
            if (request->action != FileAction::New)
              remember_scene();
            if (retain_views)
              retained_scene_views[*old_path] = old_views;
            scene_load_failed = false;
            if (request->action != FileAction::SaveAs)
              load_scene_views();
#if NEXORA_ASSET_PIPELINE_ENABLED
            if (resume_game_after_save) {
              awaiting_game_save = false;
              execute_saved_play = saved_play_request;
              allow_saved_play = saved_play_request;
              execute_saved_build = saved_build_request.has_value();
              saved_play_request = false;
              decision_document.reset();
            }
#endif
            if (request->close_after_save)
              exit_requested = save_all_and_exit();
          } else if (request->close_after_save) {
            ui.RequestSceneSaveAs(true, request->path);
          }
        }
      }
      const auto close_choice = ui.TakeCloseChoice();
      if (close_choice == nexora::editor::imgui::CloseChoice::SaveAndExit) {
        exit_requested = save_all_and_exit();
      } else if (close_choice == nexora::editor::imgui::CloseChoice::DiscardAndExit)
        exit_requested = true;
      if (const auto choice = ui.TakeRecoveryChoice();
          choice != nexora::editor::imgui::RecoveryChoice::None)
        recovery_choice = choice;
      if (auto request = ui.TakeStaticExportRequest()) {
        std::string error;
        bool accepted = false;
        if (request->cancel) {
          accepted = static_export.Cancel();
          if (!accepted)
            error = "No pending StaticView export to cancel.";
        } else if (active_files() && request->token == active_files()->Token() &&
                   active_files()->CurrentPath() && !scene_load_failed &&
                   !active_files()->SaveBlocked() &&
                   play.State() == nexora::runtime::PlayState::Stopped && !exit_requested &&
                   recovery_choice == nexora::editor::imgui::RecoveryChoice::None) {
          nexora::runtime::AssetUuid scene_asset;
          for (const auto &item : content.Browser().Items())
            if (item.type == ".scene" && item.path == *active_files()->CurrentPath()) {
              scene_asset = item.id;
              break;
            }
          accepted = static_export.Start(project->workspace, active_scene(), content, meshes,
                                         materials, scene_asset, &error);
        } else {
          error = "StaticView export request is stale or authoring is blocked.";
        }
        if (!accepted) {
          ui.SetStaticExportStatus(
              {0, nexora::editor::StaticExportPhase::Failed, error, {}, {}, {}, 0, {}, 0},
              static_export.Busy());
          log(nexora::runtime::RuntimeLogSeverity::Error, "Export", error);
        } else {
          ui.SetStaticExportStatus(static_export.Snapshot(), static_export.Busy());
        }
      }
      if (static_export.Poll(project->workspace, active_scene(), content, meshes, materials)) {
        const auto status = static_export.Snapshot();
        ui.SetStaticExportStatus(status, false);
        log(status.phase == nexora::editor::StaticExportPhase::Published
                ? nexora::runtime::RuntimeLogSeverity::Info
                : nexora::runtime::RuntimeLogSeverity::Warning,
            "Export", status.message);
      }
    } else {
      ui.DrawProjectSelector(&recent_projects, selector_access);
      if (reflected_project) {
        reflected_project.reset();
        reflected_root.clear();
        static_cast<void>(ui.SetReflectedInspector(nexora::editor::ReflectedInspector{}));
      }
      if (!extensions.Root().empty())
        extensions.Detach();
      if (ui.TakeProjectSelectorCancel() && pending_project) {
        static_cast<void>(imports.Cancel(pending_project->import));
        ui.SetProjectSelectorStatus("Cancelling project import", true);
      }
      if (auto request = ui.TakeProjectSelectorRequest()) {
        if (pending_project) {
          ui.SetProjectSelectorError("A project import is already running.");
        } else if (request->action == nexora::editor::imgui::ProjectSelectorAction::Preview) {
          std::string preview_error;
          const auto preview =
              nexora::editor::ProjectWorkspace::PreviewUpgrade(request->root, &preview_error);
          if (preview &&
              ui.SetProjectUpgradePreview(nexora::editor::imgui::ProjectUpgradeObservation{
                  request->root, preview->root, preview->project.id, preview->project.name,
                  preview->project.schema_version,
                  nexora::editor::ProjectDescriptor::kSchemaVersion,
                  preview->original_descriptor.size(), preview->documents.size(),
                  preview->state == nexora::editor::ProjectUpgradeState::Required})) {
            ui.SetProjectSelectorError({});
            std::cerr << "project upgrade preview ready from=" << preview->project.schema_version
                      << " required="
                      << (preview->state == nexora::editor::ProjectUpgradeState::Required)
                      << " documents=" << preview->documents.size() << '\n';
          } else {
            static_cast<void>(ui.SetProjectUpgradePreview(std::nullopt));
            ui.SetProjectSelectorError(preview_error.empty()
                                           ? "Project preview is stale or cannot be displayed."
                                           : std::move(preview_error));
            std::cerr << "project upgrade preview failed\n";
          }
        } else if (request->action != nexora::editor::imgui::ProjectSelectorAction::Open &&
                   request->action != nexora::editor::imgui::ProjectSelectorAction::Create) {
          ui.SetProjectSelectorError("Unsupported project request.");
        } else {
          ProjectState candidate;
          std::string selector_error;
          const bool create_project =
              request->action == nexora::editor::imgui::ProjectSelectorAction::Create;
          if (!OpenProjectWorkspace(request->root, request->access, create_project,
                                    std::move(request->name), candidate, &selector_error)) {
            ui.SetProjectSelectorError(selector_error.empty() ? "Project activation failed."
                                                              : std::move(selector_error));
          } else {
            const auto import =
                imports.Start({project_generation, candidate.workspace.Root() / "Content",
                               candidate.workspace.Writable()
                                   ? nexora::editor::AssetIdentityMode::PersistentReadWrite
                                   : nexora::editor::AssetIdentityMode::PersistentReadOnly},
                              &selector_error);
            if (import == 0) {
              ui.SetProjectSelectorError(selector_error.empty() ? "Project import could not start."
                                                                : std::move(selector_error));
            } else {
              ui.SetProjectSelectorError({});
              ui.SetProjectSelectorStatus("Importing project content", true);
              pending_project = PendingProject{std::move(candidate), import, create_project};
            }
          }
        }
      }
    }
    const auto consent_before = local_diagnostics.Enabled();
    const auto events_before = local_diagnostics.Events().size();
    ui.DrawDiagnosticPrivacy(local_diagnostics, project ? project->workspace.Project().id
                                                        : nexora::foundation::Uuid{});
    if (consent_before != local_diagnostics.Enabled())
      std::cerr << "diagnostic consent changed enabled=" << local_diagnostics.Enabled()
                << " retained=" << local_diagnostics.Events().size() << '\n';
    else if (events_before && local_diagnostics.Events().empty())
      std::cerr << "diagnostic queue cleared retained=0\n";
    if (project) {
      const auto scope = content.Browser().ProjectGeneration();
      if (!prefab_documents || prefab_project_scope != scope ||
          prefab_project_root != project->workspace.Root() ||
          prefab_project != project->workspace.Project().id) {
        prefab_documents =
            std::make_unique<nexora::editor::PrefabDocumentSession>(project->workspace);
        prefab_review.reset();
        prefab_rebase.reset();
        prefab_project_scope = scope;
        prefab_project_root = project->workspace.Root();
        prefab_project = project->workspace.Project().id;
      }
      const auto observation = [&] {
        nexora::editor::imgui::PrefabIsolationObservation value;
        value.project = prefab_project;
        value.project_scope = prefab_project_scope;
        value.owner_generation = prefab_documents->Generation();
        value.asset = prefab_documents->AssetId();
        value.base = prefab_documents->BaseReference();
        if (const auto *document = prefab_documents->Document()) {
          value.open = true;
          value.document_generation = document->Generation();
          value.dirty = prefab_documents->Dirty();
        }
        if (const auto previous = prefab_documents->SourceBaseline();
            previous && previous->id == value.asset)
          value.revision = previous->revision;
        if (active_files())
          value.source = active_files()->Token();
        value.writable = project->workspace.Writable();
        value.scene_writable =
            scene_authoring_allowed() && active_files() && !active_files()->SaveBlocked();
        return value;
      };
      const bool allowed =
          play.State() == nexora::runtime::PlayState::Stopped && !static_export.Busy() &&
          !exit_requested && !composition_restore_blocked &&
          !project->workspace.HasRecoveryJournal() && !project->workspace.HasExternalChange();
      static_cast<void>(ui.SetPrefabIsolation(observation()));
      ui.DrawPrefabIsolation(prefab_documents->Document(), prefab_documents->EditableDocument(),
                             project->workspace, allowed);
      if (const auto request = ui.TakePrefabIsolationRequest()) {
        const auto current = observation();
        const auto &expected = request->scope;
        const bool live = allowed && expected.project == current.project &&
                          expected.project_scope == current.project_scope &&
                          expected.owner_generation == current.owner_generation &&
                          expected.document_generation == current.document_generation &&
                          expected.asset == current.asset && expected.source == current.source &&
                          expected.revision == current.revision && expected.base == current.base &&
                          expected.scene_writable == current.scene_writable;
        std::string error;
        bool applied = false;
        if (!live) {
          prefab_review.reset();
          prefab_rebase.reset();
          ui.SetPrefabReview(std::nullopt);
          error = "Prefab action is stale, or Play/export/close/recovery is active.";
        } else {
          using Action = nexora::editor::imgui::PrefabIsolationAction;
          switch (request->action) {
          case Action::Create:
            if (scene_authoring_allowed())
              applied = prefab_documents->Create(request->target, active_scene(),
                                                 request->discard_dirty, &error);
            else
              error = "The active scene cannot authorize prefab creation.";
            break;
          case Action::Instantiate: {
            if (!current.scene_writable || current.dirty || !current.revision ||
                request->target != current.asset || !scene_authoring_allowed()) {
              error = "Save the prefab and select a writable active scene before instantiating.";
              break;
            }
            auto prepared = nexora::editor::ProjectPrefabPlacement::Prepare(
                project->workspace, current.asset, active_scene(), &error);
            if (!prepared || prepared->Source().revision != current.revision) {
              if (prepared)
                error =
                    "Published prefab changed; reopen its current version before instantiating.";
              break;
            }
            nexora::foundation::Uuid instance;
            try {
              std::random_device random;
              instance = {(static_cast<std::uint64_t>(random()) << 32) | random(),
                          (static_cast<std::uint64_t>(random()) << 32) | random()};
            } catch (const std::exception &) {
              error = "Placement identity could not be generated; preserve the scene.";
              break;
            }
            if (scene_authoring_allowed() && active_files() &&
                active_files()->Token() == expected.source)
              applied = nexora::editor::ProjectPrefabPlacement::Instantiate(
                            project->workspace, active_scene(), *prepared, instance, true, &error)
                            .has_value();
            else
              error = "The active scene cannot authorize prefab placement.";
            break;
          }
          case Action::Open:
            applied = prefab_documents->Open(request->target, request->discard_dirty, &error);
            break;
          case Action::Variant:
            applied = prefab_documents->Variant(request->target, &error);
            break;
          case Action::Save:
            applied = prefab_documents->Save(
                [] {
                  try {
                    std::random_device random;
                    const auto high = (static_cast<std::uint64_t>(random()) << 32) | random();
                    const auto low = (static_cast<std::uint64_t>(random()) << 32) | random();
                    return nexora::foundation::Uuid{high, low};
                  } catch (const std::exception &) {
                    return nexora::foundation::Uuid{};
                  }
                },
                &error);
            break;
          case Action::Close:
            applied = prefab_documents->Close(request->discard_dirty, &error);
            break;
          case Action::Review:
            prefab_review = prefab_documents->Review(&error);
            applied = prefab_review.has_value();
            if (prefab_review)
              ui.SetPrefabReview(prefab_review->Changes(), prefab_review->CanRevert(),
                                 prefab_review->Selections(), prefab_review->Targeted(),
                                 prefab_review->CanApplyToSource());
            else
              ui.SetPrefabReview(std::nullopt);
            break;
          case Action::Revert:
            if (prefab_review)
              applied = prefab_documents->Revert(*prefab_review, allowed, &error);
            else
              error = "Review the current prefab changes before reverting properties.";
            break;
          case Action::ApplyToSource:
            if (prefab_review) {
              const auto published = prefab_documents->ApplyToSource(*prefab_review, true, &error);
              applied = published.has_value();
            } else {
              error = "Review an unchanged saved variant before applying properties to its source.";
            }
            break;
          case Action::ReviewRebase:
            prefab_rebase = prefab_documents->ReviewRebase(&error);
            applied = prefab_rebase.has_value();
            if (prefab_rebase)
              ui.SetPrefabRebaseReview(prefab_rebase->Changes(), prefab_rebase->PreviousReference(),
                                       prefab_rebase->NextReference(), prefab_rebase->Conflicts(),
                                       {}, prefab_rebase->CanApply(), prefab_rebase->Unresolved());
            else
              ui.SetPrefabRebaseReview(std::nullopt);
            break;
          case Action::ResolveRebase:
            if (prefab_rebase)
              prefab_rebase =
                  prefab_documents->ResolveRebase(*prefab_rebase, request->choices, &error);
            else
              error = "Review the latest source before preparing conflict choices.";
            applied = prefab_rebase.has_value();
            if (prefab_rebase)
              ui.SetPrefabRebaseReview(prefab_rebase->Changes(), prefab_rebase->PreviousReference(),
                                       prefab_rebase->NextReference(), prefab_rebase->Conflicts(),
                                       request->choices, prefab_rebase->CanApply(),
                                       prefab_rebase->Unresolved());
            else
              ui.SetPrefabRebaseReview(std::nullopt);
            break;
          case Action::Rebase:
            if (prefab_rebase)
              applied = prefab_documents->Rebase(*prefab_rebase, true, &error);
            else
              error = "Prepare a current source rebase and resolve every conflicting group.";
            break;
          case Action::SelectReview:
            if (prefab_review)
              prefab_review =
                  prefab_documents->SelectReview(*prefab_review, request->selected, &error);
            else
              error = "Review the current source before preparing selected properties.";
            applied = prefab_review.has_value();
            if (prefab_review)
              ui.SetPrefabReview(prefab_review->Changes(), prefab_review->CanRevert(),
                                 prefab_review->Selections(), prefab_review->Targeted(),
                                 prefab_review->CanApplyToSource());
            else
              ui.SetPrefabReview(std::nullopt);
            break;
          }
        }
        const bool keep_properties =
            request->action == nexora::editor::imgui::PrefabIsolationAction::Review ||
            request->action == nexora::editor::imgui::PrefabIsolationAction::SelectReview;
        const bool keep_rebase =
            request->action == nexora::editor::imgui::PrefabIsolationAction::ReviewRebase ||
            request->action == nexora::editor::imgui::PrefabIsolationAction::ResolveRebase;
        if (!keep_properties)
          prefab_review.reset();
        if (!keep_rebase)
          prefab_rebase.reset();
        if (!keep_properties && !keep_rebase)
          ui.SetPrefabReview(std::nullopt);
        ui.SetPrefabIsolationStatus(applied ? "Prefab action completed." : error, applied);
        const auto reported = observation();
        std::cerr << "prefab action=" << static_cast<unsigned>(request->action)
                  << " applied=" << applied << " asset=" << reported.asset.ToString()
                  << " revision=" << reported.revision << " dirty=" << reported.dirty << '\n';
      }
    } else {
      prefab_documents.reset();
      prefab_review.reset();
      prefab_rebase.reset();
      static_cast<void>(ui.SetPrefabIsolation(std::nullopt));
    }
    const auto build_project =
        project ? project->workspace.Project().id : nexora::foundation::Uuid{};
    if (build_project != build_project_id) {
      build_project_id = build_project;
      ++build_scope;
    }
    const bool build_allowed = project && project->workspace.Writable() &&
                               !project->workspace.HasExternalChange() &&
                               !project->workspace.HasRecoveryJournal() &&
                               play.State() == nexora::runtime::PlayState::Stopped &&
                               !exit_requested && !composition_restore_blocked;
    ui.DrawBuildProcess(build_process, project ? build_scope : 0,
                        project ? project->workspace.Root() : std::filesystem::path{},
                        build_allowed);
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
    if (std::getenv("NEXORA_GAME_RUN_CONSOLE_EVIDENCE")) {
      const auto visible = nexora::editor::imgui::EditorImGuiTestAccess::ConsoleVisibleCount(ui);
      if (game_run_console_visible_evidence != visible) {
        game_run_console_visible_evidence = visible;
        std::cerr << "gamerun console ui visible=" << visible << '\n';
      }
    }
    if (std::getenv("NEXORA_GAME_BUILD_DIAGNOSTIC_TEST_EVIDENCE")) {
      const auto visible = nexora::editor::imgui::EditorImGuiTestAccess::ConsoleVisibleCount(ui);
      if (game_build_console_visible_evidence != visible) {
        game_build_console_visible_evidence = visible;
        std::cerr << "gamebuild console ui visible=" << visible << '\n';
      }
    }
    if (std::getenv("NEXORA_SCRIPT_DIAGNOSTIC_TEST_EVIDENCE")) {
      const auto visible = nexora::editor::imgui::EditorImGuiTestAccess::ConsoleVisibleCount(ui);
      if (script_console_visible_evidence != visible) {
        script_console_visible_evidence = visible;
        std::cerr << "script console ui visible=" << visible << '\n';
      }
    }
    if (const char *path = std::getenv("NEXORA_PROJECT_TREE_TEST_PATH")) {
      if (const auto point =
              nexora::editor::imgui::EditorImGuiTestAccess::ProjectFilePosition(ui, path))
        std::cerr << "project tree scene point=" << (*point)[0] << ',' << (*point)[1] << '\n';
    }
    if (std::getenv("NEXORA_SCENE_MERGE_UI_TEST_GEOMETRY")) {
      using Access = nexora::editor::imgui::EditorImGuiTestAccess;
      std::ostringstream geometry;
      geometry << "build console ui";
      const auto hex = [&](std::string_view bytes) {
        constexpr char digits[] = "0123456789abcdef";
        for (const unsigned char byte : bytes)
          geometry << digits[byte >> 4] << digits[byte & 15];
      };
      constexpr std::array names{"executable_hex", "cwd_hex", "argv0_hex", "argv1_hex"};
      for (std::size_t field = 0; field < names.size(); ++field) {
        geometry << ' ' << names[field] << '=';
        hex(Access::BuildCommandText(ui, field));
      }
      geometry << " argv_count=" << Access::BuildArgumentCount(ui);
      for (std::size_t control = 0; control < 8; ++control)
        if (const auto point = Access::BuildControlPosition(ui, control))
          geometry << " control" << control << '=' << (*point)[0] * dpi << ',' << (*point)[1] * dpi;
      auto value = geometry.str();
      if (value != build_console_test_geometry) {
        build_console_test_geometry = std::move(value);
        std::cerr << build_console_test_geometry << '\n';
      }
    }
#endif
    const auto current_git_project =
        project ? project->workspace.Project().id : nexora::foundation::Uuid{};
    const auto &current_git_root = project ? project->workspace.Root() : no_git_root;
    bool git_context_ready = !git_scope_exhausted;
    if (git_project_id != current_git_project || git_project_root != current_git_root) {
      try {
        auto staged_root = current_git_root;
        if (git_scope == std::numeric_limits<std::uint64_t>::max()) {
          git_scope_exhausted = true;
          git_status.Shutdown();
          git_diff.Shutdown();
        } else
          ++git_scope;
        git_project_id = current_git_project;
        git_project_root = std::move(staged_root);
        git_context_ready = !git_scope_exhausted;
      } catch (const std::bad_alloc &) {
        git_context_ready = false;
        static_cast<void>(git_status.Poll(0));
        static_cast<void>(git_diff.Poll(0));
      }
    }
    const bool git_refresh_allowed = project && !exit_requested && !composition_restore_blocked &&
                                     !project->workspace.HasRecoveryJournal() &&
                                     play.State() == nexora::runtime::PlayState::Stopped;
    ui.DrawGitStatus(git_status, git_diff, project && git_context_ready ? git_scope : 0,
                     current_git_root, git_refresh_allowed);
    const auto build_observation = build_process.Snapshot();
    static_cast<void>(build_console_ingress.Poll(build_observation, project ? build_scope : 0));
    static_cast<void>(build_diagnostic_ingress.Poll(build_observation, project ? build_scope : 0));
    if (build_observation.operation != build_reported_operation ||
        build_observation.phase != build_reported_phase) {
      build_reported_operation = build_observation.operation;
      build_reported_phase = build_observation.phase;
      std::cerr << "build process phase=" << static_cast<unsigned>(build_observation.phase)
                << " operation=" << build_observation.operation << " exit=";
      if (build_observation.exit_code)
        std::cerr << *build_observation.exit_code;
      else
        std::cerr << "unavailable";
      std::cerr << " artifact_verified=0\n";
    }
#if defined(NEXORA_HAS_2D)
    if (const auto viewport = ui.GameTwoDViewport(); viewport && gameplay.TwoDAssets()) {
      auto sprites =
          gameplay.ExtractTwoDFrame(viewport->width, viewport->height, [&](const auto &atlas) {
            return game_two_d_textures.Resolve(atlas);
          });
      if (!sprites) {
        ui.SetGameTwoDStatus("2D preview unavailable; check scene data and preview limits.");
      } else {
        bool hud_ready = true;
        if (const auto hud = gameplay.TwoDFrame({0, 0, viewport->width, viewport->height}, false))
          hud_ready = game_two_d_textures.AppendUi(*sprites, hud->data);
        const auto &sprite_frame = *sprites;
        const Nexora::Presentation::UiDrawData packet{
            sprite_frame.vertices,
            std::as_bytes(std::span(sprite_frame.indices)),
            sprite_frame.batches,
            {},
            true};
        if (!hud_ready || !ui.DrawGameTwoDSprites(packet))
          ui.SetGameTwoDStatus("2D preview could not be displayed.");
        else
          ui.SetGameTwoDStatus(sprite_frame.statistics.unavailable
                                   ? std::to_string(sprite_frame.statistics.unavailable) +
                                         " 2D sprites have unavailable assets."
                                   : "");
      }
    }
#endif
    // A surface-level loss (the window vanished, the swapchain went out of date) is recoverable and
    // is resolved by the next BeginFrame, which also pumps a pending close request. Anything else,
    // device loss included, is a real failure.
    const auto surface_recoverable = [](Nexora::Presentation::SurfaceStatus status) {
      const auto recovery = Nexora::Presentation::RecoveryAction(status);
      return recovery == Nexora::Presentation::SurfaceAction::RecreateSurface ||
             recovery == Nexora::Presentation::SurfaceAction::Suspend;
    };
#if NEXORA_ASSET_PIPELINE_ENABLED
    const auto finish_packaged_frame = [&](const auto &packaged_frame,
                                           Nexora::Presentation::SceneViewport viewport) {
      if (packaged_frame.rejected)
        log(nexora::runtime::RuntimeLogSeverity::Warning, "PIE", packaged_frame.error);
      if (packaged_frame.status != Nexora::Presentation::SurfaceStatus::Ready) {
        ui.SetGameplayStatus(packaged_frame.error);
        if (surface_recoverable(packaged_frame.status))
          return false;
        stop_play();
      } else {
        ui.SetNativeGameStatus({});
        if (!native_game_viewport_reported || native_game_viewport_reported->x != viewport.x ||
            native_game_viewport_reported->y != viewport.y ||
            native_game_viewport_reported->width != viewport.width ||
            native_game_viewport_reported->height != viewport.height) {
          std::cerr << "native game viewport: " << viewport.x << ' ' << viewport.y << ' '
                    << viewport.width << ' ' << viewport.height << '\n';
          native_game_viewport_reported = viewport;
        }
        if (packaged_frame.committed)
          std::cerr << "packaged play scene committed: " << packaged_play->Scenes().View().primary
                    << " camera=" << packaged_play->Scenes().View().camera << '\n';
        if (packaged_module_pending && packaged_play->Ready()) {
          std::string error;
          packaged_module_pending = false;
          if (!gameplay.LoadRelative(*play.PlayWorld(), project->workspace.Root(),
                                     ui.GameplayLibrary(), error, {}, packaged_two_d(),
                                     packaged_play->Scenes().Api(), packaged_play->ReloadHooks())) {
            stop_play();
            ui.SetGameplayStatus(error);
          } else
            ui.SetGameplayStatus("Configured scene and gameplay module running.");
        } else if (packaged_frame.committed && ui.GameplayLibrary().empty() &&
                   !gameplay.IsLoaded()) {
          ui.SetGameplayStatus("Configured scene running without a gameplay module.");
        }
      }
      return true;
    };
#endif
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
    std::optional<std::array<int, 3>> native_scene_drawn_test_state;
#endif
    const auto draw_authoring = [&](bool sampled
#if defined(NEXORA_HAS_2D)
                                    ,
                                    const nexora::editor::preview::SceneSpriteTextures *textures
#endif
                                ) {
      const auto viewport = ui.NativeScenePreviewViewport();
      if (!viewport || !project || !native_scene_meshes)
        return Nexora::Presentation::SurfaceStatus::InvalidDescriptor;
      std::optional<std::array<double, 3>> drag_preview;
      std::optional<std::pair<nexora::editor::ViewportVector, double>> rotation_preview;
      std::optional<std::pair<std::size_t, double>> scale_preview;
      if (const auto drag = ui.NativeSceneDragPreview();
          drag && !active_scene().Selection().empty()) {
        const auto pose = NativeSceneGizmoFrame(active_scene(), ui.NativeSceneCenterPivot());
        if (pose) {
          if (native_scene_drag_scale_axis && native_scene_drag_axis) {
            const auto factor =
                *native_scene_drag_scale_axis == 3
                    ? NativeSceneDragUniformScaleFactor(*viewport, *drag)
                    : NativeSceneDragScaleFactor(*viewport, ui.GetSceneOverviewCamera(),
                                                 ui.GetNativeSceneOrbit(), *drag, *pose,
                                                 *native_scene_drag_axis);
            if (factor)
              scale_preview = std::pair{*native_scene_drag_scale_axis,
                                        NativeSceneScaleFactorWithSnap(*factor, drag->vertical)};
          } else if (native_scene_drag_rotate && native_scene_drag_axis) {
            if (const auto angle = NativeSceneDragAngle(*viewport, ui.GetSceneOverviewCamera(),
                                                        ui.GetNativeSceneOrbit(), *drag, *pose,
                                                        *native_scene_drag_axis))
              rotation_preview =
                  std::pair{*native_scene_drag_axis,
                            NativeSceneRotationAngleWithSnap(*angle, drag->vertical)};
          } else if (ui.GetNativeSceneTool() == nexora::editor::imgui::NativeSceneTool::Move) {
            drag_preview = NativeSceneDragDelta(*viewport, ui.GetSceneOverviewCamera(),
                                                ui.GetNativeSceneOrbit(), *drag, *pose,
                                                native_scene_drag_axis, native_scene_drag_plane);
          }
        }
      }
      const auto local_axes = ui.NativeSceneLocalAxes();
      const auto center_pivot = ui.NativeSceneCenterPivot();
      const auto tool = ui.GetNativeSceneTool();
      const auto draw_status = DrawNativeScenePreview(
          *created.surface, active_scene(), *viewport, ui.GetSceneOverviewCamera(),
          ui.GetNativeSceneOrbit(), local_axes, center_pivot, tool, drag_preview, rotation_preview,
          scale_preview, *native_scene_meshes, materials, project_generation, sampled
#if defined(NEXORA_HAS_2D)
          ,
          textures
#endif
      );
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
      if (draw_status == Nexora::Presentation::SurfaceStatus::Ready &&
          std::getenv("NEXORA_SCENE_MERGE_UI_TEST_GEOMETRY"))
        native_scene_drawn_test_state =
            std::array{static_cast<int>(tool), local_axes ? 1 : 0, center_pivot ? 1 : 0};
#endif
      return draw_status;
    };
    const auto finish_authoring = [&](Nexora::Presentation::SurfaceStatus scene_status,
                                      Nexora::Presentation::SceneViewport viewport) {
      ui.SetNativeScenePreviewAvailable(scene_status !=
                                        Nexora::Presentation::SurfaceStatus::Unsupported);
      if (fallback_scene_overview &&
          scene_status == Nexora::Presentation::SurfaceStatus::Unsupported) {
        ui.SetNativeScenePreview(false);
        fallback_scene_overview = false;
      }
      if (scene_status == Nexora::Presentation::SurfaceStatus::Ready &&
          (!native_scene_viewport_reported || native_scene_viewport_reported->x != viewport.x ||
           native_scene_viewport_reported->y != viewport.y ||
           native_scene_viewport_reported->width != viewport.width ||
           native_scene_viewport_reported->height != viewport.height)) {
        std::cerr << "native scene viewport: " << viewport.x << ' ' << viewport.y << ' '
                  << viewport.width << ' ' << viewport.height << '\n';
        native_scene_viewport_reported = viewport;
      }
    };
    bool authoring_scene_composed{};
#if defined(NEXORA_HAS_2D)
    if (!project || !ui.NativeScenePreviewViewport()) {
      static_cast<void>(scene_sprite_textures.Clear());
      ui.SetSceneSpriteStatus({});
      if (native_scene_meshes) {
        native_scene_meshes->sprite_ranges.clear();
        native_scene_meshes->sprites.reset();
      }
    } else {
      if (!native_scene_meshes || !native_scene_meshes->sprites ||
          !nexora::editor::preview::SceneSpritePlanesMatch(*native_scene_meshes->sprites,
                                                           active_scene(), content.Browser())) {
        native_scene_meshes =
            PrepareNativeSceneMeshes(active_scene(), meshes, content, project_generation);
        stage_scene_sprites(*native_scene_meshes);
      }
      if (!native_scene_meshes->sprite_ranges.empty()) {
        const auto scene_status = draw_authoring(true, &scene_sprite_textures);
        if (scene_status == Nexora::Presentation::SurfaceStatus::Ready) {
          const auto image = created.surface->SceneTexture();
          if (!image || !ui.DrawSceneImage(*image)) {
            result = 1;
            break;
          }
          authoring_scene_composed = true;
          scene_sprite_native_rejection.reset();
          finish_authoring(scene_status, *ui.NativeScenePreviewViewport());
        } else if (nexora::sceneview::CanRedrawRetainedScene(scene_status)) {
          static_cast<void>(scene_sprite_textures.Clear());
          native_scene_meshes->sprites.reset();
          native_scene_meshes->sprite_ranges.clear();
          ui.SetSceneSpriteStatus("Sprite source preview is unavailable; see Console.");
          const auto rejection = std::pair{project_generation, scene_status};
          if (scene_sprite_native_rejection != rejection)
            log(nexora::runtime::RuntimeLogSeverity::Warning, "Scene",
                "Native Sprite cutout admission rejected; retained the source-free proxy view.");
          scene_sprite_native_rejection = rejection;
        } else {
          if (surface_recoverable(scene_status))
            continue;
          result = 1;
          break;
        }
      }
    }
#endif
    std::optional<Nexora::Presentation::SurfaceStatus> packaged_ui_status;
#if NEXORA_ASSET_PIPELINE_ENABLED && defined(NEXORA_HAS_2D)
    if (packaged_play && packaged_sprite_textures && play.PlayWorld()) {
      const auto visible = ui.NativeGameViewport();
      const auto viewport = visible.value_or(Nexora::Presentation::SceneViewport{0, 0, 1, 1});
      const auto draw = [&](const Nexora::Presentation::SceneDrawData &scene,
                            const nexora::twod::SpriteFrame &sprites,
                            const nexora::editor::preview::PackagedSpriteTextures &textures) {
        using Nexora::Presentation::SurfaceStatus;
        // A rejected native UI submission cannot be appended/replayed in this ImGui frame.
        if (packaged_ui_status)
          return *packaged_ui_status;
        auto mapped = textures.Remap(sprites);
        if (!mapped)
          return SurfaceStatus::Unsupported;
        if (visible) {
          Nexora::Presentation::SceneTextureReference image;
          if (!scene.instances.empty()) {
            auto offscreen = scene;
            offscreen.viewport = {};
            offscreen.offscreen = offscreen.sampledByUi = true;
            const auto prepared = created.surface->DrawScene(offscreen);
            if (prepared != SurfaceStatus::Ready)
              return prepared;
            const auto reference = created.surface->SceneTexture();
            if (!reference)
              return SurfaceStatus::Unsupported;
            image = *reference;
          }
          const Nexora::Presentation::UiDrawData packet{mapped->vertices,
                                                        std::as_bytes(std::span(mapped->indices)),
                                                        mapped->batches,
                                                        {},
                                                        true};
          if (!ui.DrawGameScene(image, packet))
            return SurfaceStatus::InvalidDescriptor;
        }
        // Registers every package Atlas, including culled/hidden sources, before publication.
        // Native RenderUi owns the texture copies and the single Scene/Sprite/GUI pass.
        // Mark the attempt before either fallible operation: an allocation exception must
        // never cause a second EndFrame or replay of a rejected candidate's GUI packet.
        packaged_ui_status = SurfaceStatus::Unsupported;
        static_cast<void>(ui.EndFrame());
        packaged_ui_status = ui.Render(*created.surface, frame.width, frame.height);
        return *packaged_ui_status;
      };
      nexora::editor::preview::PackagedPlayContext::Frame composed;
      std::unique_ptr<nexora::editor::preview::PackagedSpriteReimport::Candidate> candidate;
      std::string reimport_error;
      try {
        if (native_script_reload) {
          auto &compiled = *native_script_reload;
          std::string error = std::move(compiled.error);
          bool applied = false;
          const auto current = [&] {
            return project && live_script.Active() &&
                   play.State() != nexora::runtime::PlayState::Stopped &&
                   compiled.key == live_script.Current() &&
                   compiled.key.project == content.Browser().ProjectGeneration() &&
                   compiled.key.play == play.Generation() && live_script.ScopeCurrent(&error);
          };
          if (current() && compiled.prepared && gameplay.IsLoaded()) {
            composed = packaged_play->RenderReload(
                viewport, created.surface->SupportsSceneGeometryResidency(),
                [&](const auto &scene, const auto &sprites) {
                  // Candidate callbacks and CPU extraction have completed. Check source/scope
                  // and artifact bytes immediately before recording this owning native frame.
                  if (!current() || !gameplay.ReloadCandidateCurrent(&error))
                    return Nexora::Presentation::SurfaceStatus::Unsupported;
                  return draw(scene, sprites, *packaged_sprite_textures);
                },
                [&] {
                  applied = gameplay.ReloadPrepared(std::move(*compiled.prepared), error);
                  return applied;
                });
          }
          if (error.empty() && !applied)
            error = "Script compilation failed or its result became obsolete.";
          const auto message =
              applied ? std::string("Gameplay scripts reloaded; state preserved.") : error;
          ui.SetGameplayStatus(message);
          if (std::getenv("NEXORA_SCRIPT_RELOAD_EVIDENCE"))
            std::cerr << "script reload admission: project=" << compiled.key.project
                      << " play=" << compiled.key.play << " source=" << compiled.key.source
                      << " applied=" << applied << " generation=" << gameplay.Generation()
                      << " message=" << message << '\n';
          log(applied ? nexora::runtime::RuntimeLogSeverity::Info
                      : nexora::runtime::RuntimeLogSeverity::Warning,
              "Script", message);
        } else if (project && packaged_sprite_reimport) {
          candidate =
              packaged_sprite_reimport->Stage(project->workspace, content, *packaged_play,
                                              *packaged_sprite_textures, ui, reimport_error);
          if (candidate) {
            composed = packaged_sprite_reimport->Present(
                *candidate, project->workspace, content, *packaged_play, packaged_sprite_textures,
                viewport, created.surface->SupportsSceneGeometryResidency(), draw);
            if (!composed.drawn)
              reimport_error = composed.error;
          }
        }
      } catch (const std::exception &failure) {
        reimport_error = failure.what();
        composed.status = Nexora::Presentation::SurfaceStatus::Unsupported;
        composed.rejected = true;
        composed.error = reimport_error;
      }
      // Drain the preparation before ordinary scene processing or Stop can release its owner.
      candidate.reset();
      if (!composed.drawn && !packaged_ui_status &&
          (composed.status == Nexora::Presentation::SurfaceStatus::Ready ||
           nexora::sceneview::CanRedrawRetainedScene(composed.status)))
        composed = packaged_play->RenderComposed(
            viewport, created.surface->SupportsSceneGeometryResidency(),
            [&](const auto &scene, const auto &sprites) {
              return draw(scene, sprites, *packaged_sprite_textures);
            });
      if (!reimport_error.empty()) {
        ui.SetGameplayStatus(reimport_error);
        log(nexora::runtime::RuntimeLogSeverity::Warning, "Sprite reimport", reimport_error);
      }
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
      packaged_sprite_visible = composed.drawn ? composed.visible_sprites : 0;
#endif
      if (!finish_packaged_frame(composed, viewport))
        continue;
    }
#endif
    const auto compose_game_image = [&](const Nexora::Presentation::SceneDrawData &source,
                                        bool visible) {
      using Nexora::Presentation::SurfaceStatus;
      if (!visible || source.instances.empty())
        return SurfaceStatus::Ready;
      auto image_draw = source;
      image_draw.viewport = {};
      image_draw.offscreen = image_draw.sampledByUi = true;
      const auto status = created.surface->DrawScene(image_draw);
      if (status != SurfaceStatus::Ready)
        return status;
      const auto image = created.surface->SceneTexture();
      Nexora::Presentation::UiDrawData image_packet{};
      image_packet.indices32Bit = true;
      return image && ui.DrawGameScene(*image, image_packet) ? SurfaceStatus::Ready
                                                             : SurfaceStatus::InvalidDescriptor;
    };
#if NEXORA_ASSET_PIPELINE_ENABLED
    if (packaged_play && play.PlayWorld() && !packaged_play->HasSprites()) {
      const auto visible = ui.NativeGameViewport();
      const auto viewport = visible.value_or(Nexora::Presentation::SceneViewport{0, 0, 1, 1});
      const auto packaged_frame = packaged_play->RenderWithUi(
          viewport, created.surface->SupportsSceneGeometryResidency(),
          [&](const Nexora::Presentation::SceneDrawData &draw) {
            // A rejected/ended GUI frame cannot be appended or replayed for retained content.
            if (packaged_ui_status)
              return *packaged_ui_status;
            const auto status = compose_game_image(draw, visible.has_value());
            if (status != Nexora::Presentation::SurfaceStatus::Ready)
              return status;
            packaged_ui_status = Nexora::Presentation::SurfaceStatus::Unsupported;
            static_cast<void>(ui.EndFrame());
            packaged_ui_status = ui.Render(*created.surface, frame.width, frame.height);
            return *packaged_ui_status;
          });
      if (!finish_packaged_frame(packaged_frame, viewport))
        continue;
    }
#endif
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
    std::optional<float> game_draw_admitted_test_x;
#endif
    if (const auto viewport = ui.NativeGameViewport();
        !packaged_ui_status && viewport && play.PlayWorld() && play_meshes && play_materials &&
        (!ui.NativeScenePreviewViewport() || created.surface->SupportsBoundedSceneViews())) {
      auto game = nexora::editor::preview::BuildGameFrame(
          *play.PlayWorld(), play.Inspect(), *play_meshes,
          static_cast<float>(viewport->width) / viewport->height, ui.GameCameraSelection(),
          &*play_materials);
      nexora::editor::preview::AppendGameDebugLines(game, gameplay.DebugLines());
      if (!game.camera || game.instances.empty()) {
        ui.SetNativeGameStatus(
            !game.camera ? "Add an active camera to the scene before Play."
                         : "No resolved mesh geometry or debug lines in the active Play scenes.");
      } else {
        auto draw = game.DrawData(*viewport);
        // Debug geometry changes with lifetime/camera; use the fence-owned upload path rather
        // than retaining each transient combination in the immutable geometry cache.
        draw.retainMeshGeometry =
            !game.debug_lines && created.surface->SupportsSceneGeometryResidency();
        const auto status = compose_game_image(draw, true);
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
        if (status == Nexora::Presentation::SurfaceStatus::Ready &&
            std::getenv("NEXORA_NATIVE_GAME_PRESENT_TEST_GEOMETRY") && game.instances.size() == 1) {
          const auto &instance = game.instances.front();
          game_draw_admitted_test_x =
              instance.model_transform ? (*instance.model_transform)[3] : instance.translation[0];
        }
#endif
        ui.SetNativeGameStatus(
            (game.unavailable_debug_lines ? std::to_string(game.unavailable_debug_lines) +
                                                " debug lines could not be displayed. "
                                          : "") +
                (game.unavailable
                     ? std::to_string(game.unavailable) +
                           " mesh renderers could not be displayed (asset, budget, or transform). "
                     : "") +
                (game.unavailable_materials ? std::to_string(game.unavailable_materials) +
                                                  " materials use fallback shading."
                                            : ""),
            status != Nexora::Presentation::SurfaceStatus::Unsupported);
        if (status == Nexora::Presentation::SurfaceStatus::Ready &&
            (!native_game_viewport_reported || native_game_viewport_reported->x != viewport->x ||
             native_game_viewport_reported->y != viewport->y ||
             native_game_viewport_reported->width != viewport->width ||
             native_game_viewport_reported->height != viewport->height)) {
          std::cerr << "native game viewport: " << viewport->x << ' ' << viewport->y << ' '
                    << viewport->width << ' ' << viewport->height << '\n';
          native_game_viewport_reported = *viewport;
        }
        if (status != Nexora::Presentation::SurfaceStatus::Ready &&
            status != Nexora::Presentation::SurfaceStatus::Unsupported) {
          if (surface_recoverable(status))
            continue;
          result = 1;
          break;
        }
      }
    }
    startup_checkpoint("end-ui");
    if (!packaged_ui_status)
      static_cast<void>(ui.EndFrame());
    startup_checkpoint("end-ui-returned");
    if (const auto theme = ui.TakeColorThemeRequest()) {
      appearance_status.clear();
      if (!nexora::editor::SaveEditorColorTheme(appearance_path, *theme, &appearance_status)) {
        appearance_status = "Theme applied for this session; could not save: " + appearance_status;
        std::cerr << appearance_status << '\n';
      }
      ui.SetColorTheme(*theme, appearance_status);
    }

#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
    if (std::getenv("NEXORA_SOURCE_MARKER_TEST_GEOMETRY")) {
      using Access = nexora::editor::imgui::EditorImGuiTestAccess;
      static std::string previous_source_marker;
      std::ostringstream marker;
      marker << "source marker ready=";
      bool recorded = false;
      if (project && ui.SceneCanvasViewport()) {
        const auto &scene = active_scene();
        for (const auto &node : scene.Nodes()) {
          const auto key = scene.Key(node.id);
          const auto point = key ? Access::SceneMarkerPosition(ui, *key) : std::nullopt;
          if (!point)
            continue;
          const auto selection = scene.Selection();
          marker << "1 id=" << node.id << " point=" << (*point)[0] * dpi << ',' << (*point)[1] * dpi
                 << " selected="
                 << (std::find(selection.begin(), selection.end(), node.id) != selection.end())
                 << " selection_count=" << selection.size();
          recorded = true;
          break;
        }
      }
      if (!recorded)
        marker << '0';
      if (marker.str() != previous_source_marker) {
        previous_source_marker = marker.str();
        std::cerr << previous_source_marker << " frame=" << Access::SceneShortcutInput(ui).frame
                  << '\n';
      }
    }
    if (std::getenv("NEXORA_PREFAB_WORKFLOW_EVIDENCE")) {
      static std::string previous_prefab;
      const auto observation = nexora::editor::test::PrefabWorkflowEvidence(
          ui, prefab_documents ? prefab_documents->Document() : nullptr, dpi);
      if (observation != previous_prefab) {
        previous_prefab = observation;
        std::cerr << observation << " frame="
                  << nexora::editor::imgui::EditorImGuiTestAccess::PrefabInput(ui).frame << '\n';
      }
    }
    if (std::getenv("NEXORA_SCENE_MERGE_UI_TEST_GEOMETRY")) {
      using Access = nexora::editor::imgui::EditorImGuiTestAccess;
      const auto captured = Access::SceneComparisonStatus(ui);
      const auto identity = captured.review ? captured.review->Identity() : 0;
      if (identity != scene_merge_test_review) {
        scene_merge_test_review = identity;
        scene_merge_test_name.reset();
        if (captured.result)
          for (std::size_t i = 0; i < captured.result->rows.size(); ++i) {
            const auto &row = captured.result->rows[i];
            if (row.stable_path.ends_with("/name") && row.base && row.local && row.remote) {
              scene_merge_test_name = i;
              break;
            }
          }
      }
      std::ostringstream geometry;
      geometry << "scene merge ui review=" << identity;
      const auto shell_state = Access::Inspect(ui);
      geometry << " context_ready="
               << bool(project && active_files() && active_files()->CurrentPath() &&
                       !scene_load_failed && !active_files()->SaveBlocked())
               << " focused=" << shell_state.app_focused
               << " selector=" << shell_state.project_selector_visible;
      const auto shortcut = Access::SceneShortcutInput(ui);
      geometry << " comparison_admitted=" << shortcut.comparison_allowed
               << " history_admitted=" << shortcut.history_allowed
               << " text_input=" << shortcut.want_text << " keys=";
      for (const bool key : shortcut.keys)
        geometry << key;
      geometry << " play_keys=";
      for (const bool key : shortcut.play_keys)
        geometry << key;
      geometry << " play_admitted=" << shortcut.play_allowed
               << " play_requests=" << shortcut.play_shortcut_requests
               << " play_command=" << static_cast<int>(shortcut.play_command)
               << " play_state=" << static_cast<int>(play.State());
      // Copied digit state acknowledges native Ctrl+1 delivery without invoking panel focus.
      geometry << " scene_key=" << Access::ScenePreviewKeys(ui)[4];
      geometry << " file_keys=";
      for (const bool key : shortcut.file_keys)
        geometry << key;
      geometry << " file_open_admitted=" << shortcut.file_open_allowed
               << " file_open_requests=" << shortcut.file_open_requests
               << " file_dialog=" << shortcut.file_dialog
               << " file_path_ready=" << shortcut.file_path_ready
               << " file_path_active=" << shortcut.file_path_active << " file_path_hex=";
      constexpr char file_hex[] = "0123456789abcdef";
      for (const char value : shortcut.file_path_text) {
        if (value == '\0')
          break;
        const auto byte = static_cast<unsigned char>(value);
        geometry << file_hex[byte >> 4] << file_hex[byte & 15];
      }
      if (shortcut.file_path_ready) {
        if (const auto point = Access::SceneFilePosition(ui, 4))
          geometry << " file_path_point=" << (*point)[0] * dpi << ',' << (*point)[1] * dpi;
      }
      geometry << " pointer=" << shortcut.pointer[0] * dpi << ',' << shortcut.pointer[1] * dpi
               << " down=" << shortcut.down << " undo=" << shortcut.undo_attempts << ","
               << shortcut.undo_applied;
      geometry << " buttons=";
      for (const bool button : shortcut.buttons)
        geometry << button;
      geometry << " native_tool=" << static_cast<int>(ui.GetNativeSceneTool())
               << " native_scale_axis="
               << (native_scene_drag_scale_axis ? static_cast<int>(*native_scene_drag_scale_axis)
                                                : -1)
               << " native_drag_preview=" << bool(ui.NativeSceneDragPreview());
      geometry << " game_hovered=" << shortcut.game_hovered
               << " game_clicked=" << shortcut.game_clicked
               << " game_capture_admitted=" << shortcut.game_capture_allowed
               << " game_focused=" << shortcut.game_focused
               << " game_capture_requests=" << shortcut.game_capture_requests;

      const auto record = [&](const char *name, std::optional<std::array<float, 2>> point) {
        if (point)
          geometry << ' ' << name << '=' << (*point)[0] * dpi << ',' << (*point)[1] * dpi;
      };
      record("scene_select_tool",
             Access::NativeSceneToolPosition(ui, nexora::editor::imgui::NativeSceneTool::Select));
      record("scene_hand_tool",
             Access::NativeSceneToolPosition(ui, nexora::editor::imgui::NativeSceneTool::Hand));
      record("game_diagnostics", Access::GameToolbarPosition(ui, 0));
      if (const auto rect = Access::GameDiagnosticsRect(ui)) {
        record("game_diagnostics_min", std::array{(*rect)[0], (*rect)[1]});
        record("game_diagnostics_max", std::array{(*rect)[2], (*rect)[3]});
      }
      record("appearance_settings", Access::AppearancePosition(ui, 0));
      record("appearance_menu", Access::AppearancePosition(ui, 1));
      record("appearance_dark", Access::AppearancePosition(ui, 2));
      record("appearance_light", Access::AppearancePosition(ui, 3));
      record("scene_select_all", Access::SceneSelectAllPosition(ui));
      record("diagnostic_consent", Access::DiagnosticPosition(ui, 0));
      record("diagnostic_clear", Access::DiagnosticPosition(ui, 1));
      record("close_save", Access::CloseControlPosition(ui, 0));
      record("close_discard", Access::CloseControlPosition(ui, 1));
      record("close_cancel", Access::CloseControlPosition(ui, 2));
      record("reflected_enabled", Access::ReflectedPropertyPosition(ui, "enabled"));
      record("reflected_amount", Access::ReflectedPropertyPosition(ui, "nested.amount"));
      record("sprite_source_combo", Access::InspectorSpriteSourcePosition(ui, 0));
      record("sprite_source_first", Access::InspectorSpriteSourcePosition(ui, 1));
      record("sprite_source_clear", Access::InspectorSpriteSourcePosition(ui, 2));
      record("sprite_source_details", Access::InspectorSpriteSourcePosition(ui, 3));
      record("sprite_create_menu", Access::SpriteSourceCreationMenu(ui));
      record("sprite_edit_menu", Access::SpriteSourceEditingMenu(ui));
      record("atlas_edit_menu", Access::TwoDAssetEditingMenu(ui, true));
      record("clip_edit_menu", Access::TwoDAssetEditingMenu(ui, false));
      for (std::size_t index = 0; index < 21; ++index)
        if (const auto rect = Access::TwoDAssetEditingRect(ui, index)) {
          const auto name = "asset_edit_" + std::to_string(index);
          record(name.c_str(),
                 std::array{((*rect)[0] + (*rect)[2]) * .5F, ((*rect)[1] + (*rect)[3]) * .5F});
        }
      if (const auto rect = Access::TwoDAssetEditingRect(ui, 19)) {
        record("asset_preview_min", std::array{(*rect)[0], (*rect)[1]});
        record("asset_preview_max", std::array{(*rect)[2], (*rect)[3]});
      }
      if (const auto rect = Access::TwoDAssetEditingRect(ui, 20)) {
        record("asset_editor_min", std::array{(*rect)[0], (*rect)[1]});
        record("asset_editor_max", std::array{(*rect)[2], (*rect)[3]});
      }
#if defined(NEXORA_HAS_2D)
      if (project)
        for (const auto &item : content.Browser().Items())
          if (item.twod && item.twod->Atlas()) {
            record("sprite_create_atlas", Access::ContentAssetPosition(ui, item.id));
            break;
          }
      if (project)
        for (const auto &item : content.Browser().Items())
          if (item.twod && item.twod->Clip()) {
            record("asset_edit_clip", Access::ContentAssetPosition(ui, item.id));
            break;
          }
      if (project)
        for (const auto &item : content.Browser().Items())
          if (item.twod && item.twod->SpriteSource()) {
            record("sprite_create_source", Access::ContentAssetPosition(ui, item.id));
            break;
          }
#endif
      for (std::size_t index = 0; index < 3; ++index) {
        const auto name = "sprite_content_rename_" + std::to_string(index);
        record(name.c_str(), Access::ContentRenamePosition(ui, index));
      }
      for (std::size_t index = 0; index < 15; ++index)
        if (const auto rect = Access::SpriteSourceCreationRect(ui, index)) {
          const auto name = "sprite_create_" + std::to_string(index);
          record(name.c_str(),
                 std::array{((*rect)[0] + (*rect)[2]) * .5F, ((*rect)[1] + (*rect)[3]) * .5F});
        }
      record("array_add", Access::ReflectedArrayControlPosition(ui, 301, "samples", "Add"));
      record("array_clear", Access::ReflectedArrayControlPosition(ui, 301, "samples", "Clear"));
      record("array_insert_0",
             Access::ReflectedArrayControlPosition(ui, 301, "samples", "Insert", 0));
      record("array_remove_0",
             Access::ReflectedArrayControlPosition(ui, 301, "samples", "Remove", 0));
      record("array_down_0", Access::ReflectedArrayControlPosition(ui, 301, "samples", "Down", 0));
      record("array_up_1", Access::ReflectedArrayControlPosition(ui, 301, "samples", "Up", 1));
      for (std::size_t index = 0; index < 3; ++index) {
        const auto name = "array_value_" + std::to_string(index);
        const auto path = "samples[" + std::to_string(index) + ']';
        record(name.c_str(), Access::ReflectedPropertyPosition(ui, path));
        if (const auto bounds = Access::ReflectedPropertyBounds(ui, path)) {
          record((name + "_min").c_str(), std::array{(*bounds)[0], (*bounds)[1]});
          record((name + "_max").c_str(), std::array{(*bounds)[2], (*bounds)[3]});
        }
      }
      geometry << " rebase_keys=";
      for (const bool key : Access::PrefabRebaseKeys(ui))
        geometry << key;
      record("rebase_review", Access::PrefabRebasePosition(ui, 0));
      record("rebase_apply", Access::PrefabRebasePosition(ui, 1));
      record("rebase_confirm", Access::PrefabRebasePosition(ui, 2));
      record("rebase_cancel", Access::PrefabRebasePosition(ui, 3));
      if (const auto *report = Access::PrefabRebaseReport(ui))
        for (std::size_t row = 0; row < report->rows.size(); ++row)
          if (report->rows[row].conflict) {
            record("rebase_keep_local",
                   Access::PrefabPlacementRebaseChoicePosition(ui, row, false));
            break;
          }
      record("source_inspect", Access::PrefabSourceInspectionPosition(ui));
      record("override_review", Access::PrefabOverridePosition(ui, 0));
      record("override_revert", Access::PrefabOverridePosition(ui, 1));
      record("override_confirm", Access::PrefabOverridePosition(ui, 2));
      record("override_cancel", Access::PrefabOverridePosition(ui, 3));
      record("override_selected", Access::PrefabOverridePosition(ui, 4));
      record("override_source_apply", Access::PrefabOverridePosition(ui, 5));
      if (const auto *report = Access::PrefabOverrideReport(ui))
        for (std::size_t row = 0; row < report->rows.size(); ++row) {
          const auto name = "override_row_" + std::to_string(row);
          record(name.c_str(), Access::PrefabOverrideRowPosition(ui, row));
        }
      if (project) {
        const auto &scene = active_scene();
        for (const auto &node : scene.Nodes()) {
          if (node.parent)
            continue;
          if (const auto key = scene.Key(node.id))
            record("source_node", Access::SceneMarkerPosition(ui, *key));
          const auto selection = scene.Selection();
          geometry << " source_selected="
                   << (std::find(selection.begin(), selection.end(), node.id) != selection.end())
                   << " source_selection_count=" << selection.size();
          break;
        }
      }
      if (identity && ui.SceneMergeInteractionAllowed()) {
        record("validate", Access::SceneMergePosition(ui, 0));
        if (scene_merge_test_name)
          record("disk", Access::SceneMergeChoicePosition(ui, *scene_merge_test_name, 2));
        record("cancel", Access::SceneMergePosition(ui, 1));
      }
      record("publication_review", Access::SceneMergePublicationPosition(ui, 0));
      record("publication_confirm", Access::SceneMergePublicationPosition(ui, 1));
      record("publication_cancel", Access::SceneMergePublicationPosition(ui, 2));
      geometry << " publication_preview=" << bool(scene_merge_publication);
      geometry << " validated=" << bool(Access::SceneMergeStatus(ui).result);
      if (geometry.str() != scene_merge_test_geometry) {
        scene_merge_test_geometry = geometry.str();
        std::cerr << scene_merge_test_geometry << " frame=" << shortcut.frame << '\n';
      }
      if (std::getenv("NEXORA_SPRITE_SOURCE_INSPECTOR_TEST_EVIDENCE")) {
        std::cerr << "sprite inspector frame=" << shortcut.frame << '\n';
        const auto details = Access::InspectorSpriteSourceDetails(ui);
        static std::string previous_details;
        if (details != previous_details) {
          std::cerr << "sprite inspector details=" << std::quoted(std::string(details)) << '\n';
          previous_details = details;
        }
        const auto status = Access::SpriteSourceCreationStatus(ui);
        static std::string previous_creation_status;
        if (status != previous_creation_status) {
          std::cerr << "sprite creation status=" << std::quoted(std::string(status)) << '\n';
          previous_creation_status = status;
        }
      }
    }
    if (std::getenv("NEXORA_PROJECT_GAME_BUILD_EVIDENCE")) {
      using Access = nexora::editor::imgui::EditorImGuiTestAccess;
      static std::string previous_build_observation;
      std::ostringstream observation;
      const auto input = Access::SceneShortcutInput(ui);
      observation << "game build ui busy=" << Access::ProjectGameBuildBusy(ui)
                  << " running=" << Access::ProjectGameRunBusy(ui)
                  << " diagnostics=" << Access::ProjectGameBuildDiagnosticCount(ui)
                  << " focused=" << input.focused << " down=" << input.down
                  << " pointer=" << input.pointer[0] * dpi << ',' << input.pointer[1] * dpi;
#if NEXORA_ASSET_PIPELINE_ENABLED
      const auto run_output = game_runner.Busy() ? game_runner.Snapshot().output : std::string{};
      observation << " player_ready="
                  << (run_output.find("player native ready: presented_frames=2") !=
                      std::string::npos);
      observation << " startup_callback_entered="
                  << (run_output.find("nexora startup-stop callback entered") != std::string::npos);
#endif
      if (const auto stage = Access::ProjectGameBuildStage(ui))
        observation << " phase=" << static_cast<unsigned>(*stage);
      for (std::size_t index = 0; index < 16; ++index)
        if (const auto position = Access::ProjectBuildSettingsPosition(ui, index))
          observation << " p" << index << '=' << (*position)[0] * dpi << ','
                      << (*position)[1] * dpi;
      observation << " animation_count=" << Access::BuildAnimationRoots(ui).size();
      for (std::size_t index = 0; index < 2; ++index)
        if (const auto position = Access::BuildAnimationPosition(ui, index))
          observation << " clip_" << (index == 0 ? "open" : "close") << '=' << (*position)[0] * dpi
                      << ',' << (*position)[1] * dpi;
      for (const bool remove : {false, true})
        for (const auto &[id, position] : Access::BuildAnimationAssetPositions(ui, remove))
          observation << " clip_" << (remove ? "remove_" : "add_") << id.ToString() << '='
                      << position[0] * dpi << ',' << position[1] * dpi;
      if (observation.str() != previous_build_observation) {
        previous_build_observation = observation.str();
        std::cerr << previous_build_observation << " frame=" << frames << '\n';
      }
      const auto snapshot = Access::ProjectBuildSettingsSnapshot(ui);
      const auto draft_observation =
          std::string("{\"open\":") + (snapshot.open ? "true" : "false") +
          ",\"ready\":" + (snapshot.ready ? "true" : "false") +
          ",\"draft\":" + nexora::editor::preview::BuildSettingsObservationJson(snapshot.draft) +
          ",\"fields\":" + nexora::editor::preview::BuildSettingsObservationJson(snapshot.fields) +
          ",\"status\":" + nexora::editor::preview::BuildJsonText(snapshot.status) + '}';
      static std::string previous_draft_observation;
      if (draft_observation != previous_draft_observation) {
        previous_draft_observation = draft_observation;
        std::cerr << "game build draft {\"frame\":" << frames << ",\"value\":" << draft_observation
                  << "}\n";
      }
    }
    if (std::getenv("NEXORA_PROJECT_ASSET_WORKFLOW_EVIDENCE")) {
      static std::string previous_workflow;
      const auto observation = nexora::editor::test::ProjectAssetWorkflowEvidence(
          ui, project ? &project->workspace : nullptr, project ? &content : nullptr,
          project ? &active_scene() : nullptr, dpi);
      if (observation != previous_workflow) {
        previous_workflow = observation;
        std::cerr << observation << " frame="
                  << nexora::editor::imgui::EditorImGuiTestAccess::SceneShortcutInput(ui).frame
                  << '\n';
      }
    }

#if defined(NEXORA_HAS_2D)
#if NEXORA_ASSET_PIPELINE_ENABLED
    if (std::getenv("NEXORA_PACKAGED_SPRITE_UI_TEST_EVIDENCE")) {
      const auto input = nexora::editor::imgui::EditorImGuiTestAccess::SceneShortcutInput(ui);
      std::ostringstream value;
      value << "packaged sprite ui state=" << static_cast<unsigned>(play.State())
            << " steps=" << play.Stats().manual_steps
            << " textures=" << (packaged_sprite_textures ? packaged_sprite_textures->Size() : 0)
            << " visible=" << packaged_sprite_visible
            << " commits=" << (packaged_play ? packaged_play->Commits() : 0) << " reimports="
            << (packaged_sprite_reimport ? packaged_sprite_reimport->Accepted() : 0)
            << " module=" << gameplay.IsLoaded() << " focused=" << input.focused
            << " admitted=" << input.play_allowed << " captured=" << ui.GameInputFocused();
      if (const auto viewport = ui.NativeGameViewport())
        value << " viewport=" << viewport->x << ',' << viewport->y << ',' << viewport->width << ','
              << viewport->height;
      static std::string previous;
      if (value.str() != previous) {
        previous = value.str();
        std::cerr << previous << '\n';
      }
    }
#endif
    if (std::getenv("NEXORA_GAME_TWOD_UI_TEST_EVIDENCE")) {
      using Access = nexora::editor::imgui::EditorImGuiTestAccess;
      std::ostringstream observation;
      observation << "game 2d ui state=" << static_cast<unsigned>(play.State())
                  << " steps=" << play.Stats().manual_steps
                  << " textures=" << game_two_d_textures.Size() << " module=" << gameplay.IsLoaded()
                  << " bound=" << gameplay.IsBoundTo(play.PlayWorld());
      const auto point = [&](const char *name, std::optional<std::array<float, 2>> position) {
        if (position)
          observation << ' ' << name << '=' << (*position)[0] * dpi << ',' << (*position)[1] * dpi;
      };
      point("combo", Access::GameViewPosition(ui, std::nullopt));
      point("three", Access::GameViewPosition(ui, false));
      point("two", Access::GameViewPosition(ui, true));
      if (const auto rect = ui.GameTwoDViewport())
        observation << " viewport=" << rect->x << ',' << rect->y << ',' << rect->width << ','
                    << rect->height;
      if (observation.str() != game_two_d_test_geometry) {
        game_two_d_test_geometry = observation.str();
        std::cerr << game_two_d_test_geometry << '\n';
      }
    }
#endif
    if (std::getenv("NEXORA_PLAY_MEMORY_UI_TEST_EVIDENCE")) {
      using Access = nexora::editor::imgui::EditorImGuiTestAccess;
      std::ostringstream geometry;
      geometry << "play memory ui dpi=" << dpi;
      if (const auto point = Access::PlayMemoryButton(ui))
        geometry << " button=" << (*point)[0] << ',' << (*point)[1];
      if (const auto rect = Access::PlayMemoryRect(ui))
        geometry << " window=" << (*rect)[0] << ',' << (*rect)[1] << ',' << (*rect)[2] << ','
                 << (*rect)[3];
      if (const auto observation = Access::PlayMemory(ui))
        geometry << " scope_session=" << observation->play_generation
                 << " current=" << observation->current.has_value();
      if (geometry.str() != play_memory_test_geometry) {
        play_memory_test_geometry = geometry.str();
        std::cerr << play_memory_test_geometry << '\n';
      }
      const auto text = Access::PlayMemoryText(ui);
      if (text != play_memory_test_text) {
        play_memory_test_text = text;
        if (!text.empty())
          std::cerr << "play memory text begin\n" << text << "\nplay memory text end\n";
      }
    }
#endif
    startup_checkpoint("render-ui");
    if (const auto render_status = packaged_ui_status
                                       ? *packaged_ui_status
                                       : ui.Render(*created.surface, frame.width, frame.height);
        render_status != Nexora::Presentation::SurfaceStatus::Ready) {
      if (surface_recoverable(render_status))
        continue;
      result = created.surface->CloseRequested() ? 0 : 1;
      break;
    }
    if (project && !authoring_scene_composed) {
      if (const auto viewport = ui.NativeScenePreviewViewport()) {
        const auto scene_status = draw_authoring(false
#if defined(NEXORA_HAS_2D)
                                                 ,
                                                 nullptr
#endif
        );
        finish_authoring(scene_status, *viewport);
        if (scene_status != Nexora::Presentation::SurfaceStatus::Ready &&
            scene_status != Nexora::Presentation::SurfaceStatus::Unsupported) {
          if (surface_recoverable(scene_status))
            continue;
          result = 1;
          break;
        }
      }
    }
    startup_checkpoint("render-ui-returned");
    const auto frame_processed = std::chrono::steady_clock::now();
    startup_checkpoint("present");
    const auto end_status = created.surface->EndFrame();
    startup_checkpoint("present-returned");
    // A hidden DX12 swapchain can return OCCLUDED after submitting/completing
    // its first real draw. Reveal once, instead of waiting for visibility that
    // only this owner can provide. Other errors retain normal recovery.
    if (end_status != Nexora::Presentation::SurfaceStatus::Ready &&
        !(reveal_main_window && end_status == Nexora::Presentation::SurfaceStatus::Occluded)) {
      if (surface_recoverable(end_status))
        continue;
      result = created.surface->CloseRequested() ? 0 : 1;
      break;
    }
    splash.Ready();
    if (reveal_main_window) {
      if (created.surface->Show(true) != Nexora::Window::WindowError::None) {
        std::cerr << "prepared Editor main window could not be shown\n";
        result = 1;
        break;
      }
      reveal_main_window = false;
#if defined(_WIN32)
      if (GetEnvironmentVariableW(L"NEXORA_EDITOR_STARTUP_EVIDENCE", nullptr, 0))
        std::cerr << "editor splash: main-window-shown\n";
#endif
    }
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
    if (end_status == Nexora::Presentation::SurfaceStatus::Ready && native_scene_drawn_test_state &&
        native_scene_presented_test_state != native_scene_drawn_test_state) {
      native_scene_presented_test_state = native_scene_drawn_test_state;
      const auto &state = *native_scene_drawn_test_state;
      // These are the successful authoring draw's inputs, before late EndFrame shortcuts.
      // Surface EndFrame admitted presentation; independent native pixels still prove visibility.
      std::cerr << "native scene presented tool=" << state[0] << " local=" << state[1]
                << " center=" << state[2] << " frame=" << static_cast<std::uint64_t>(frames) + 1
                << '\n';
    }
    if (game_draw_admitted_test_x) {
      // EndFrame admitted this draw to the presentation queue; this does not prove scanout.
      std::ostringstream observation;
      observation.precision(std::numeric_limits<float>::max_digits10);
      observation << "native game draw admitted frame=" << static_cast<std::uint64_t>(frames) + 1
                  << " x=" << *game_draw_admitted_test_x;
      std::cerr << observation.str() << '\n';
    }
#endif
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS) && defined(NEXORA_HAS_2D)
    if (std::getenv("NEXORA_SCENE_SPRITE_UI_TEST_EVIDENCE")) {
      using Access = nexora::editor::imgui::EditorImGuiTestAccess;
      const auto input = Access::SceneShortcutInput(ui);
      const auto camera = ui.GetSceneOverviewCamera();
      const auto orbit = ui.GetNativeSceneOrbit();
      std::ostringstream observation;
      observation.precision(12);
      observation << "scene sprite ui state=" << static_cast<unsigned>(play.State()) << " sources="
                  << (native_scene_meshes ? native_scene_meshes->sprite_ranges.size() : 0)
                  << " atlases=" << scene_sprite_textures.Size()
                  << " composed=" << authoring_scene_composed << " focused=" << input.focused
                  << " admitted=" << input.play_allowed << " camera=" << camera.x << ',' << camera.z
                  << ',' << orbit.yaw << ',' << orbit.pitch << ',' << orbit.distance << ','
                  << orbit.target_y << " selected=";
      for (const auto id : active_scene().Selection())
        observation << id << ',';
      observation << " keys=";
      for (const bool down : Access::ScenePreviewKeys(ui))
        observation << down;
      observation << " pointer=" << input.pointer[0] * dpi << ',' << input.pointer[1] * dpi
                  << " down=" << input.buttons[0] << " right=" << input.buttons[1]
                  << " history=" << input.history_allowed << " dirty=" << active_scene().Dirty();
      if (!active_scene().Selection().empty())
        if (const auto pose = active_scene().Transform(active_scene().Selection().front()))
          observation << " pose=" << pose->x << ',' << pose->y << ',' << pose->z;

      if (const auto viewport = ui.NativeScenePreviewViewport())
        observation << " viewport=" << viewport->x << ',' << viewport->y << ',' << viewport->width
                    << ',' << viewport->height;
      for (const auto &upload : scene_sprite_textures.Uploads())
        observation << " texture=" << upload.textureId;
      observation << " revision=" << content.Browser().Revision();
      observation << " search_hex=";
      constexpr char search_hex[] = "0123456789abcdef";
      for (const unsigned char byte : Access::ContentSearchText(ui))
        observation << search_hex[byte >> 4] << search_hex[byte & 15];
      const auto point = [&](const char *name, std::optional<std::array<float, 2>> value) {
        if (value)
          observation << ' ' << name << '=' << (*value)[0] * dpi << ',' << (*value)[1] * dpi;
      };
      point("scene_help", Access::SceneToolbarPosition(ui, 2));
      point("reimport", Access::ContentWorkflowPosition(ui, true));
      point("search", Access::ContentSearchPosition(ui));
      for (const auto &item : content.Browser().Items())
        if (item.path.extension() == ".nx2atlas") {
          point("atlaspoint", Access::ContentAssetPosition(ui, item.id));
          break;
        }
      for (const auto &item : content.Browser().Items())
        if (item.twod && item.twod->SpriteSource())
          if (const auto position = Access::ContentAssetPosition(ui, item.id)) {
            point("sourcepoint", position);
            break;
          }

      static std::string previous;
      if (observation.str() != previous) {
        previous = observation.str();
        std::cerr << previous << '\n';
      }
    }
#endif
    static_cast<void>(profile.Add(
        {static_cast<std::uint64_t>(frames) + 1,
         std::chrono::duration<double, std::milli>(frame_processed - frame_started).count(), 0.0,
         0}));
    // OS observation belongs to the application, after a successfully presented frame. The
    // owner throttles reads independently of frame rate; drawing widgets only copies its result.
    static_cast<void>(profile.SampleProcessMemory(std::chrono::steady_clock::now()));
    const auto retained_meshes = created.surface->Diagnostics().sceneGeometryResidency;
    static_cast<void>(profile.ObserveMeshMemory(
        created.surface->UiResourceDomain(), std::chrono::steady_clock::now(),
        retained_meshes.available
            ? std::optional<std::uint64_t>{retained_meshes.nativeAllocationBytes}
            : std::nullopt,
        retained_meshes.available ? std::optional<std::uint64_t>{retained_meshes.retainedCpuBytes}
                                  : std::nullopt));
    if (frames % 60 == 0) {
      const bool was_empty = local_diagnostics.Events().empty();
      if (local_diagnostics.Record(nexora::editor::LocalDiagnosticEvent::FramePresented) &&
          was_empty)
        std::cerr << "diagnostic queue retained=" << local_diagnostics.Events().size() << '\n';
    }
    ++frames;
  }
  if (result == 0 && project && project->workspace.Writable() &&
      !project->workspace.HasRecoveryJournal() &&
      (!gameplay_settings_invalid || initial_gameplay_library ||
       ui.GameplayLibrary() != loaded_gameplay_library)) {
    std::string error;
    if (!project->workspace.SaveGameplayLibrary(ui.GameplayLibrary(), &error))
      std::cerr << "gameplay settings were not saved: " << error << '\n';
  }
  if (project && project->workspace.Writable() &&
      !project->workspace.SaveEditorLayout(ui.SaveLayout(), &layout_error))
    std::cerr << layout_error << '\n';
  if (active_files() && active_files()->CurrentPath() && !scene_load_failed)
    retained_scene_views[*active_files()->CurrentPath()] = {
        ui.GetSceneOverviewCamera(), ui.GetNativeSceneOrbit(), overview_load_failed,
        preview_camera_load_failed};
  if (project && project->workspace.Writable())
    for (const auto &[relative, saved_views] : retained_scene_views) {
      nexora::editor::SceneFileSession scope(project->workspace, active_scene());
      const auto metadata = view_base(relative);
      if (!scope.BindCurrent(metadata) ||
          (saved_views.overview_failed && saved_views.preview_failed))
        continue;
      auto camera_path = project->workspace.Root() / metadata;
      camera_path.replace_extension(".overview.camera");
      std::error_code directory_error;
      std::filesystem::create_directories(camera_path.parent_path(), directory_error);
      if (directory_error) {
        std::cerr << "scene overview camera directory could not be created: "
                  << directory_error.message() << '\n';
      } else {
        const auto view = saved_views.overview;
        if (!saved_views.overview_failed) {
          nexora::editor::SceneCameraState camera;
          camera.transform.x = view.x;
          camera.transform.z = view.z;
          camera.orthographic = true;
          camera.orthographic_size = 320.0 / view.pixels_per_unit;
          std::string camera_error;
          if (!nexora::editor::CameraPersistence::Save(camera_path, camera, &camera_error))
            std::cerr << "scene overview camera could not be saved: " << camera_error << '\n';
        }
        if (!saved_views.preview_failed) {
          const auto orbit = saved_views.orbit;
          nexora::editor::SceneCameraState camera;
          camera.transform.x = view.x;
          camera.transform.y = orbit.target_y;
          camera.transform.z = view.z;
          camera.pitch = orbit.pitch;
          camera.yaw = orbit.yaw;
          camera.movement_speed = orbit.distance;
          std::string camera_error;
          auto preview_path = project->workspace.Root() / metadata;
          preview_path.replace_extension(".preview.camera");
          if (!nexora::editor::CameraPersistence::Save(preview_path, camera, &camera_error))
            std::cerr << "scene preview camera could not be saved: " << camera_error << '\n';
        }
      }
    }

  local_diagnostics.Set(false);
  extensions.Detach();
  std::cerr << "diagnostic privacy close: enabled=0 retained=0\n";
  static_cast<void>(static_export.Cancel());
  if (std::getenv("NEXORA_SCRIPT_RELOAD_EVIDENCE"))
    std::cerr << "script reload exit: reason="
              << (exit_requested                         ? "application-close"
                  : created.surface->CloseRequested()    ? "native-close"
                  : frame_limit && frames >= frame_limit ? "frame-limit"
                  : result                               ? "surface-error"
                                                         : "loop-ended")
              << " result=" << result << " frames=" << frames << '\n';
  static_cast<void>(build_process.Cancel());
  git_status.Shutdown();
  git_diff.Shutdown();
  imports.Shutdown();
  scene_comparison.Shutdown();
  scene_merge_candidate.Shutdown();
#if NEXORA_ASSET_PIPELINE_ENABLED
  game_builder.Shutdown();
  const auto closing_game_run_scope = current_game_run_console_scope();
  const auto closing_game_run = game_runner.Snapshot();
  static_cast<void>(game_run_console_ingress.Drain(closing_game_run, game_run_console_scope,
                                                   closing_game_run_scope));
  game_runner.Shutdown();
  static_cast<void>(game_run_console_ingress.DrainShutdown(closing_game_run, game_runner.Snapshot(),
                                                           closing_game_run_scope,
                                                           current_game_run_console_scope()));
#endif
  static_export.Shutdown();
  build_process.Shutdown();
  const auto final_build = build_process.Snapshot();
  for (std::size_t i = 0; i < nexora::editor::BuildProcess::kMaximumOutputBytes / (16 * 1024);
       ++i) {
    static_cast<void>(build_console_ingress.Poll(final_build, project ? build_scope : 0));
    static_cast<void>(build_diagnostic_ingress.Poll(final_build, project ? build_scope : 0));
  }
  stop_play();
#if defined(NEXORA_HAS_2D)
  game_two_d_textures.Clear();
#endif
  if (play.State() != nexora::runtime::PlayState::Stopped)
    static_cast<void>(play.Stop());
  if (result == 0 && project && project->workspace.Writable() && scene_composition &&
      !composition_restore_blocked &&
      (composition_was_persisted || scene_documents->Snapshot().size() > 1)) {
    std::string error;
    if (!scene_composition->Save(&error))
      std::cerr << "scene set was not saved: " << error << '\n';
  }
  core_logs.Stop();
  console_ingress.Poll();
  const auto console_records = console.Snapshot();
#if defined(NEXORA_EDITOR_EXTENSION_UI_TEST_ACCESS)
  const bool build_record_evidence = std::getenv("NEXORA_BUILD_DIAGNOSTIC_TEST_EVIDENCE");
  const bool script_record_evidence = std::getenv("NEXORA_SCRIPT_DIAGNOSTIC_TEST_EVIDENCE");
  const bool game_build_record_evidence = std::getenv("NEXORA_GAME_BUILD_DIAGNOSTIC_TEST_EVIDENCE");
  const bool game_run_record_evidence = std::getenv("NEXORA_GAME_RUN_CONSOLE_EVIDENCE");
  if (build_record_evidence || script_record_evidence || game_build_record_evidence ||
      game_run_record_evidence) {
    const auto hex = [](std::string_view bytes) {
      constexpr char digits[] = "0123456789abcdef";
      for (const unsigned char byte : bytes)
        std::cerr << digits[byte >> 4] << digits[byte & 15];
    };
    for (const auto &record : console_records) {
      const bool build_record = build_record_evidence && (record.category == "BuildDiagnostic" ||
                                                          record.category == "BuildOutput");
      const bool script_record =
          script_record_evidence &&
          (record.category == "ScriptDiagnostic" || record.category == "ScriptBuildStatus" ||
           record.category == "Script Build");
      const bool game_build_record =
          game_build_record_evidence &&
          (record.category == "GameBuildDiagnostic" || record.category == "GameBuildStatus" ||
           record.category == "Game Build");
      const bool game_run_record =
          game_run_record_evidence &&
          (record.category == "GameRunOutput" || record.category == "GameRunStatus" ||
           record.category == "Game Run");
      if (!build_record && !script_record && !game_build_record && !game_run_record)
        continue;
      std::cerr << (game_run_record     ? "gamerun"
                    : game_build_record ? "gamebuild"
                    : script_record     ? "script"
                                        : "build")
                << " console record category=" << record.category
                << " severity=" << static_cast<unsigned>(record.severity) << " source_hex=";
      hex(record.source);
      std::cerr << " message_hex=";
      hex(record.message);
      std::cerr << '\n';
    }
  }
#if NEXORA_ASSET_PIPELINE_ENABLED
  if (game_run_record_evidence)
    std::cerr << "gamerun console evidence: records=" << game_run_console_ingress.ForwardedRecords()
              << " consumed_raw_bytes=" << game_run_console_ingress.ConsumedRawBytes()
              << " missing_raw_bytes=" << game_run_console_ingress.MissingRawBytes()
              << " retained=" << console_records.size() << " dropped=" << console.DroppedCount()
              << '\n';
#endif
#endif
  std::cerr << "console build evidence: records=" << build_console_ingress.ForwardedRecords()
            << " consumed_raw_bytes=" << build_console_ingress.ConsumedRawBytes()
            << " missing_raw_bytes=" << build_console_ingress.MissingRawBytes() << " retained="
            << std::ranges::count(console_records, std::string("BuildOutput"),
                                  &nexora::runtime::RuntimeLogRecord::category)
            << '\n';
  std::cerr << "console producer evidence: source=core_async_log forwarded="
            << console_ingress.ForwardedCount() << " retained=" << console_records.size()
            << " dropped=" << console.DroppedCount() << " gameplay_retained="
            << std::ranges::count(console_records, std::string("Gameplay"),
                                  &nexora::runtime::RuntimeLogRecord::category)
            << '\n';
  const auto diagnostics = created.surface->Diagnostics();
  const auto gpu_timing = profile.GpuTiming();
  std::cout << "GPU timing evidence: scope=native_command_buffer_interval unit=milliseconds source="
            << static_cast<unsigned>(gpu_timing.source)
            << " software=" << gpu_timing.software_rasterizer
            << " completed=" << gpu_timing.completed_submission
            << " retained=" << profile.GpuSamples().size()
            << " dropped=" << profile.GpuDroppedCount() << " latest=";
  if (gpu_timing.milliseconds)
    std::cout << *gpu_timing.milliseconds;
  else
    std::cout << "unavailable";
  std::cout << '\n';
  const auto process_memory = profile.ProcessMemory();
  std::cerr << "process memory evidence: scope=current_process_resident_set unit=bytes attempts="
            << process_memory.attempts << " successful=" << process_memory.successful_samples
            << " latest=";
  if (process_memory.resident_bytes)
    std::cerr << *process_memory.resident_bytes;
  else
    std::cerr << "unavailable";
  std::cerr << " observed_peak=";
  if (process_memory.observed_peak_bytes)
    std::cerr << *process_memory.observed_peak_bytes;
  else
    std::cerr << "unavailable";
  std::cerr << '\n';
  const auto remaining_documents = scene_documents
                                       ? scene_documents->Snapshot()
                                       : std::vector<nexora::editor::AdditiveDocumentView>{};
  std::cerr << "graphical evidence: acquired=" << diagnostics.acquiredFrames
            << " presented=" << diagnostics.presentedFrames
            << " ui_draws=" << diagnostics.nativeUiDrawCalls
            << " ui_uploads=" << diagnostics.nativeUiTextureUploads
            << " ui_rejected=" << diagnostics.nativeUiRejectedTextures
            << " scene_draws=" << diagnostics.sceneDrawCalls << " recovery="
            << (recovery_choice == nexora::editor::imgui::RecoveryChoice::Recover   ? "recover"
                : recovery_choice == nexora::editor::imgui::RecoveryChoice::Discard ? "discard"
                                                                                    : "none")
            << " selector=" << selector_result << " access="
            << (project ? (project->workspace.Writable() ? "read-write" : "read-only") : "none")
            << " schema=" << (project ? project->workspace.Project().schema_version : 0)
            << " upgrade="
            << (!project ? "none"
                : project->workspace.UpgradeState() == nexora::editor::ProjectUpgradeState::Applied
                    ? "applied"
                : project->workspace.UpgradeState() == nexora::editor::ProjectUpgradeState::Required
                    ? "required"
                    : "current")
            << " recents=" << recent_projects.Entries().size()
            << " scene_nodes=" << active_scene().Nodes().size()
            << " scene_selected=" << active_scene().Selection().size()
            << " scene_documents=" << (primary_scene_files ? 1 : 0) << " scene_references="
            << std::ranges::count(remaining_documents, false,
                                  &nexora::editor::AdditiveDocumentView::owned)
            << " pie_ticks=" << play.Stats().fixed_ticks
            << " pie_steps=" << play.Stats().manual_steps << '\n';
#if defined(NEXORA_HAS_2D)
  if (!scene_sprite_textures.Clear() ||
      scene_sprite_textures.Retire(*created.surface) != Nexora::Presentation::SurfaceStatus::Ready)
    result = 1;
#endif
  if (created.surface->DrainAndDestroy() != Nexora::Presentation::SurfaceStatus::Ready)
    result = 1;
  return result;
}
#endif

std::filesystem::path ArgumentPath(std::string_view text) {
  std::u8string utf8;
  utf8.reserve(text.size());
  for (const unsigned char byte : text)
    utf8.push_back(static_cast<char8_t>(byte));
  return std::filesystem::path(utf8);
}

std::string JsonString(std::string_view text) {
  constexpr std::string_view hex = "0123456789abcdef";
  std::string result = "\"";
  for (const unsigned char byte : text) {
    if (byte == '"' || byte == '\\') {
      result += '\\';
      result += static_cast<char>(byte);
    } else if (byte < 32) {
      result += "\\u00";
      result += hex[byte >> 4];
      result += hex[byte & 15];
    } else {
      result += static_cast<char>(byte);
    }
  }
  return result + '"';
}

int RunImpl(int argc, char **argv) try {
  if (argc > 1 && std::string_view(argv[1]).starts_with("--build-game="))
    return nexora::editor::preview::RunGameBuildCommand(argc, argv);
  std::filesystem::path project;
  std::filesystem::path report;
  std::filesystem::path recent_projects_path;
  bool graphical = false;
  bool read_only = false;
  bool native_scene_preview = false;
  bool fallback_scene_overview = false;
  bool start_play = false;
  std::optional<std::string> gameplay_library;
  std::optional<std::string> create_project;
  std::optional<std::string> project_name;
  bool has_project = false;
  std::uint32_t frame_limit = 0;
  for (int index = 1; index < argc; ++index) {
    const std::string_view argument(argv[index]);
    if (argument.starts_with("--project=")) {
      has_project = true;
      project = ArgumentPath(argument.substr(10));
    } else if (argument.starts_with("--create-project=")) {
      if (create_project) {
        std::cerr << "--create-project must be specified only once\n";
        return 2;
      }
      create_project = argument.substr(17);
    } else if (argument.starts_with("--project-name=")) {
      if (project_name) {
        std::cerr << "--project-name must be specified only once\n";
        return 2;
      }
      project_name = argument.substr(15);
    } else if (argument.starts_with("--report="))
      report = ArgumentPath(argument.substr(9));
    else if (argument.starts_with("--recent-projects="))
      recent_projects_path = ArgumentPath(argument.substr(18));
    else if (argument == "--graphical")
      graphical = true;
    else if (argument == "--play")
      start_play = true;
    else if (argument == "--read-only")
      read_only = true;
    else if (argument.starts_with("--gameplay-library="))
      gameplay_library = argument.substr(19);
    else if (argument == "--native-scene-preview")
      native_scene_preview = true;
    else if (argument.starts_with("--frames=")) {
      const auto digits = argument.substr(9);
      const auto [end, status] =
          std::from_chars(digits.data(), digits.data() + digits.size(), frame_limit);
      if (digits.empty() || status != std::errc{} || end != digits.data() + digits.size()) {
        std::cerr << "--frames expects a non-negative 32-bit integer\n";
        return 2;
      }
    } else if (argument == "--help") {
      std::cout << "NexoraEditor [--project=PATH | --create-project=PATH --project-name=NAME] "
                   "[--read-only] [--report=PATH] [--graphical] "
                   "[--frames=N] [--recent-projects=PATH] [--native-scene-preview] [--play] "
                   "[--gameplay-library=RELATIVE_PATH]\n";
      return 0;
    } else {
      std::cerr << "unknown argument: " << argument << '\n';
      return 2;
    }
  }
#if defined(NEXORA_EDITOR_GRAPHICAL_SHELL)
  // Choose the interactive default only after every explicit CLI option has been parsed.
  if (!has_project && !create_project && report.empty()) {
    graphical = true;
    fallback_scene_overview = !native_scene_preview;
    native_scene_preview = true;
  }
#endif
  if (create_project) {
    if (has_project || read_only || create_project->empty() || !project_name ||
        project_name->empty()) {
      std::cerr << "--create-project requires a nonempty PATH and --project-name=NAME; "
                   "it cannot be combined with --project or --read-only\n";
      return 2;
    }
    project = ArgumentPath(*create_project);
  } else if (project_name) {
    std::cerr << "--project-name requires --create-project\n";
    return 2;
  }
  if ((has_project && project.empty()) || (project.empty() && !graphical)) {
    std::cerr << "--project or --create-project is required unless --graphical opens the project "
                 "selector\n";
    return 2;
  }
  if (gameplay_library && gameplay_library->size() >= 1024) {
    std::cerr << "--gameplay-library must be shorter than 1024 UTF-8 bytes\n";
    return 2;
  }
  if (gameplay_library && !graphical) {
    std::cerr << "--gameplay-library requires --graphical\n";
    return 2;
  }
  if (native_scene_preview && !graphical) {
    std::cerr << "--native-scene-preview requires --graphical\n";
    return 2;
  }
  if (start_play && (!graphical || !has_project)) {
    std::cerr << "--play requires --graphical and --project\n";
    return 2;
  }
#if !defined(NEXORA_EDITOR_GRAPHICAL_SHELL)
  if (graphical) {
    std::cerr << "graphical shell was not enabled at build time\n";
    return 2;
  }
#endif
  nexora::editor::app::StartupSplash splash(graphical);
  splash.Stage(nexora::editor::app::StartupStage::Settings);
  std::string error;
  nexora::editor::RecentProjectStore recent_projects;
  if (recent_projects_path.empty())
    recent_projects_path = nexora::editor::RecentProjectStore::DefaultPath();
  if (!recent_projects.Open(recent_projects_path, &error))
    std::cerr << "recent-project warning: " << error << '\n';
  std::optional<ProjectState> project_state;
  if (!project.empty()) {
    splash.Stage(nexora::editor::app::StartupStage::Project);
    ProjectState opened;
    if (!LoadProject(project,
                     read_only ? nexora::editor::ProjectAccess::ReadOnly
                               : nexora::editor::ProjectAccess::ReadWrite,
                     create_project.has_value(), project_name.value_or(""), opened, &error)) {
      std::cerr << "content indexing or project " << (create_project ? "creation" : "open")
                << " failed: " << error << '\n';
      return 1;
    }
    project_state = std::move(opened);
    if (!recent_projects.Record(project_state->workspace, &error))
      std::cerr << "recent-project warning: " << error << '\n';
  }
#if defined(NEXORA_EDITOR_GRAPHICAL_SHELL)
  if (graphical)
    return RunGraphical(std::move(project_state), recent_projects,
                        read_only ? nexora::editor::ProjectAccess::ReadOnly
                                  : nexora::editor::ProjectAccess::ReadWrite,
                        frame_limit, native_scene_preview, gameplay_library, start_play, splash,
                        fallback_scene_overview);
#else
  static_cast<void>(frame_limit);
  static_cast<void>(native_scene_preview);
  static_cast<void>(fallback_scene_overview);
#endif
  if (!project_state) {
    std::cerr << "--project is required\n";
    return 2;
  }
  const std::string json =
      "{\n  \"application\": \"NexoraEditor\",\n  \"project\": " +
      JsonString(project_state->workspace.Project().name) +
      ",\n  \"panels\": " + std::to_string(nexora::editor::ProductShell::Panels().size()) +
      ",\n  \"assets\": " + std::to_string(project_state->assets.Entries().size()) +
      ",\n  \"access\": \"" + (project_state->workspace.Writable() ? "read-write" : "read-only") +
      "\",\n  \"schema\": " + std::to_string(project_state->workspace.Project().schema_version) +
      "\n}\n";
  if (report.empty())
    std::cout << json;
  else {
    std::ofstream output(report);
    if (!output || !(output << json))
      return 1;
  }
  return 0;
} catch (const std::exception &error) {
  nexora::core::WriteDiagnostic(nexora::core::LogLevel::Error, "Editor", error.what());
  std::cerr << "Editor command failed: " << error.what() << '\n';
  return 1;
}
int Run(int argc, char **argv) {
  return nexora::core::RunDiagnosed("NexoraEditor", [&] { return RunImpl(argc, argv); });
}
} // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t **argv) try {
  std::vector<std::string> strings;
  std::vector<char *> arguments;
  strings.reserve(static_cast<std::size_t>(argc));
  for (int i = 0; i < argc; ++i) {
    const auto utf8 = std::filesystem::path(argv[i]).u8string();
    strings.emplace_back(utf8.begin(), utf8.end());
  }
  for (auto &text : strings)
    arguments.push_back(text.data());
  return Run(argc, arguments.data());
} catch (const std::exception &error) {
  std::cerr << "Editor command encoding failed: " << error.what() << '\n';
  return 2;
}
#if defined(NEXORA_EDITOR_GRAPHICAL_SHELL)
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  if (std::getenv("NEXORA_EDITOR_STARTUP_EVIDENCE"))
    std::cerr << "editor GUI startup: console_attached=" << (GetConsoleWindow() != nullptr) << '\n';
  int argc{};
  auto **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv)
    return 2;
  const int result = wmain(argc, argv);
  LocalFree(argv);
  return result;
}
#endif
#else
int main(int argc, char **argv) { return Run(argc, argv); }
#endif
