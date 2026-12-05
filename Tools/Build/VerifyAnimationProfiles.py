"""Verify actual configured target/source graphs for optional Animation profiles."""

import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def verify(root: Path, cmake: str, directory: Path, options: list[str], enabled: bool,
           bridge_enabled: bool) -> None:
    query = directory / ".cmake/api/v1/query"
    query.mkdir(parents=True)
    (query / "codemodel-v2").touch()
    result = subprocess.run(
        [cmake, "-S", str(root), "-B", str(directory), "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Development", "-DBUILD_TESTING=OFF",
         "-DNEXORA_ENABLE_NATIVE_BACKENDS=OFF", "-DNEXORA_ENABLE_WINDOW_PRESENTATION=OFF",
         "-DNEXORA_ENABLE_EDITOR=OFF", "-DNEXORA_ENABLE_ZIG_GAMEPLAY=OFF",
         "-DNEXORA_ENABLE_SLANG=OFF", "-DNEXORA_ENABLE_MIMALLOC=OFF",
         "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON", *options],
        capture_output=True, text=True, check=False,
    )
    if result.returncode:
        raise RuntimeError(f"{directory.name}: configure failed\n{result.stdout}\n{result.stderr}")
    reply = directory / ".cmake/api/v1/reply"
    index = json.loads(next(reply.glob("index-*.json")).read_text())
    model = json.loads((reply / index["reply"]["codemodel-v2"]["jsonFile"]).read_text())
    targets = model["configurations"][0]["targets"]
    by_name = {entry["name"]: entry for entry in targets}
    source_entries = json.loads((directory / "compile_commands.json").read_text())
    animation_sources = [entry for entry in source_entries if "/Engine/Animation/" in entry["file"].replace("\\", "/")]
    if enabled:
        source_names = {Path(entry["file"]).name for entry in animation_sources}
        if "NexoraAnimation" not in by_name or source_names != {"Pose.cpp", "SyncGroup.cpp", "PoseGraph.cpp", "InertialBlend.cpp", "CharacterPoseRuntime.cpp", "RootTranslationTrack.cpp", "RootTranslationWarp.cpp", "ClipEvents.cpp", "AdditivePose.cpp"}:
            raise RuntimeError(f"{directory.name}: enabled Animation target/source missing")
        target = json.loads((reply / by_name["NexoraAnimation"]["jsonFile"]).read_text())
        dependencies = {entry["id"] for entry in target.get("dependencies", [])}
        if dependencies != {by_name["NexoraFoundation"]["id"]}:
            raise RuntimeError(f"{directory.name}: Animation exceeded its Foundation dependency boundary")
        expected_type = "STATIC_LIBRARY" if "-DNEXORA_LINK_MODE=Monolithic" in options else "SHARED_LIBRARY"
        if target["type"] != expected_type:
            raise RuntimeError(f"{directory.name}: incorrect linkage type {target['type']}")
    elif "NexoraAnimation" in by_name or animation_sources:
        raise RuntimeError(f"{directory.name}: disabled Animation target or source leaked into build")
    bridge_sources = [entry for entry in source_entries
                      if "/Engine/AnimationIntegration/" in entry["file"].replace("\\", "/")]
    bridge_name = "NexoraAnimationIntegration"
    cache = (directory / "CMakeCache.txt").read_text()
    expected_flag = "ON" if bridge_enabled else "OFF"
    if f"NEXORA_ENABLE_ANIMATION_RUNTIME_BRIDGE:BOOL={expected_flag}\n" not in cache:
        raise RuntimeError(f"{directory.name}: incorrect bridge feature state")
    if bridge_enabled:
        if bridge_name not in by_name or {Path(e["file"]).name for e in bridge_sources} != {"WarpedCharacterRuntime.cpp","AuthoredCharacterPlayer.cpp","AuthoredCharacterStateMachine.cpp"}:
            raise RuntimeError(f"{directory.name}: enabled bridge target/source missing")
        bridge = json.loads((reply / by_name[bridge_name]["jsonFile"]).read_text())
        dependencies = {entry["id"] for entry in bridge.get("dependencies", [])}
        required = {by_name[name]["id"] for name in ("NexoraAnimation", "NexoraRuntime")}
        if not required.issubset(dependencies):
            raise RuntimeError(f"{directory.name}: bridge does not link its two declared owners")
        runtime = json.loads((reply / by_name["NexoraRuntime"]["jsonFile"]).read_text())
        forbidden = {by_name[name]["id"] for name in ("NexoraAnimation", bridge_name)}
        if forbidden.intersection(entry["id"] for entry in runtime.get("dependencies", [])):
            raise RuntimeError(f"{directory.name}: Runtime acquired a reverse Animation dependency")
        if bridge["type"] != expected_type:
            raise RuntimeError(f"{directory.name}: incorrect bridge linkage type")
    elif bridge_name in by_name or bridge_sources:
        raise RuntimeError(f"{directory.name}: disabled bridge target/source leaked into build")
    print(f"{directory.name}: {'enabled with Foundation only' if enabled else 'target and source stripped'}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--cmake", required=True)
    args = parser.parse_args()
    cases = [
        ("development", [], True, True),
        ("disabled", ["-DNEXORA_ENABLE_ANIMATION_V2=OFF"], False, False),
        ("bridge-disabled", ["-DNEXORA_ENABLE_ANIMATION_RUNTIME_BRIDGE=OFF"], True, False),
        ("simulation-disabled", ["-DNEXORA_ENABLE_GAMEPLAY_SIMULATION=OFF", "-DNEXORA_ENABLE_AI_RUNTIME_BRIDGE=OFF"], True, False),
        ("shipping-minimal", ["-DCMAKE_BUILD_TYPE=Shipping", "-DNEXORA_SHIPPING_PROFILE=Minimal"], False, False),
        ("shipping-full", ["-DCMAKE_BUILD_TYPE=Shipping", "-DNEXORA_SHIPPING_PROFILE=Full", "-DNEXORA_LINK_MODE=Monolithic"], True, True),
        ("shipping-dedicated", ["-DCMAKE_BUILD_TYPE=Shipping", "-DNEXORA_SHIPPING_PROFILE=Dedicated"], False, False),
        ("headless", ["-DNEXORA_HEADLESS=ON"], False, False),
    ]
    with tempfile.TemporaryDirectory(prefix="nexora-animation-") as temporary:
        for name, options, enabled, bridge_enabled in cases:
            verify(args.root.resolve(), args.cmake, Path(temporary) / name, options, enabled,
                   bridge_enabled)

    print('ANIMATION_SYNC_PROFILES graphs=8 animation_sources=9 bridge_sources=3 foundation_only=1 no_reverse_edges=1 stripping=1')
    print('ANIMATION_LAYER_PROFILES graphs=8 animation_sources=9 bridge_sources=3 foundation_only=1 no_reverse_edges=1 stripping=1')
    print('ANIMATION_STATE_PROFILES graphs=8 animation_sources=9 bridge_sources=3 foundation_only=1 no_reverse_edges=1 stripping=1')
    print('ANIMATION_AUTHORED_PROFILES graphs=8 animation_sources=9 bridge_sources=3 foundation_only=1 no_reverse_edges=1 stripping=1')
    print('ANIMATION_EVENT_PROFILES graphs=8 sources=9 foundation_only=1 stripping=1')
    print('ANIMATION_ADDITIVE_PROFILES graphs=8 sources=9 foundation_only=1 stripping=1')


if __name__ == "__main__":
    main()
