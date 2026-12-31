"""Subprocess contract checks against the actual authoring library."""

import base64
import io
import json
import runpy
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path
from unittest import mock

HOST = Path(sys.argv.pop(1)).resolve()
CLIENT = Path(__file__).with_name("nexora.py")
PHYSICS = "--physics" in sys.argv
if PHYSICS:
    sys.argv.remove("--physics")


class Commands(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.base = [
            sys.executable,
            "-I",
            str(CLIENT),
            "--host",
            str(HOST),
            "--root",
            str(self.root),
        ]

    def cli(self, command, args=None, writable=True, error=None):
        options = self.base + (["--write"] if writable else []) + command.split()
        if args is not None:
            options.extend(["--args", json.dumps(args)])
        run = subprocess.run(options, check=False, capture_output=True, timeout=30)
        self.assertEqual(run.returncode, 1 if error else 0, (run.stdout, run.stderr))
        value = json.loads(run.stdout)
        self.assertEqual(value["ok"], not error)
        if error:
            self.assertEqual(value["code"], error)
            return None
        return value.get("result", value)

    def test_replacement_handoff(self):
        client = runpy.run_path(str(CLIENT))
        session = client["SessionFile"](self.root / "replacement.nxsession")
        payload = b"R2 5 \x00\n\xff a 1 0"
        data = {
            "format": "NexoraSession2",
            "launch": "a" * 64,
            "replacement": "b" * 64,
            "world": payload.hex(),
            "state": "3 0 0",
            "tick": 3,
            "steps": [],
            "media": [],
        }
        saved = session.publish("0", data, False)
        self.assertTrue(saved["ok"])
        revision, record = session.read()
        self.assertEqual(session.replacement_version(record["world"]), 2)
        self.assertEqual(session.replacement_version(memoryview(payload)), 2)
        self.assertEqual(session.replacement_version(b"R1 1 0"), 1)
        self.assertEqual(session.replacement_version(b"1 0"), 0)
        for g in (3, 10, 33):
            payload3 = f"R3 {g} 3 ".encode() + b"x z 1"
            self.assertEqual(session.replacement_version(payload3), g)
            self.assertEqual(session.replacement_version(payload3.hex()), g)
        for damaged in (
            b"R2 0  1",
            b"R2 04 abcd 1",
            b"R2 5 abcd 1",
            b"R2 1 a ",
            b"R3 1 a 1",
            b"R3 2 1 a 1",
            b"R3 34 1 a 1",
            b"R3 03 1 a 1",
            b"R2 1048577 a 1",
        ):
            with self.assertRaises(ValueError):
                session.publish(revision, dict(data, world=damaged.hex()), False)
            with self.assertRaises(ValueError):
                session.replacement_version(memoryview(damaged))
        self.assertEqual(session.read()[0], revision)

    def test_reload_chain_identity(self):
        client = runpy.run_path(str(CLIENT))
        digest = client["file_digest"]
        a = self.root / "second.so"
        b = self.root / "third.so"
        a.write_bytes(b"second")
        b.write_bytes(b"third")
        self.assertIsNone(digest(()))
        self.assertEqual(digest((a,)), digest(a))
        expected = digest((a, b))
        self.assertNotEqual(expected, digest((b, a)))
        b.write_bytes(b"changed")
        self.assertNotEqual(expected, digest((a, b)))

    def test_session_media_compaction(self):
        client = runpy.run_path(str(CLIENT))
        session = client["SessionFile"](self.root / "controls.nxsession")

        def step(name, **args):
            return {"name": name, "arguments": args}

        media = {"project": "Demo", "asset": "01234567-89ab-cdef-0123-456789abcdef"}
        changed = dict(media, asset="11234567-89ab-cdef-0123-456789abcdef")
        steps = [
            step("audio_source", source="9", **media),
            step("material_texture", slot=0, **media),
            step("audio_source", source="4", **media),
            step("material_reset", slot=0),
            step("audio_source", source="9", **changed),
            step("material_texture", slot=2, **changed),
        ]
        digests = ["a" * 64, "b" * 64, "c" * 64, None, "d" * 64, "e" * 64]
        bindings = client["active_session_media"](steps, digests)
        self.assertEqual(bindings, [(steps[i], digests[i]) for i in (4, 2, 5)])
        data = {
            "format": "NexoraSession1",
            "launch": "a" * 64,
            "world": "31",
            "state": "3 0 0",
            "tick": 3,
            "compact": True,
            "steps": [v[0] for v in bindings],
            "media": [v[1] for v in bindings],
        }
        session.publish("0", data, False)
        revision, record = session.read()
        self.assertEqual(record, data)
        for extra in (
            {"compact": 1},
            {"steps": steps, "media": digests},
            {"steps": [steps[0], steps[0]], "media": digests[:2]},
            {"steps": [steps[3]], "media": [None]},
        ):
            with self.assertRaises(ValueError):
                session.publish(revision, dict(data, **extra), False)
        self.assertEqual(session.read()[0], revision)

    def test_large_session_boundary(self):
        client = runpy.run_path(str(CLIENT))
        session = client["SessionFile"](self.root / "player.nxsession")
        world = bytearray(client["SESSION_INLINE_BYTES"] + 23)
        world[:3] = b"R1 "
        world[-5:] = b"\r\n\x00\xff!"
        wire = io.BytesIO()
        client["write_world"](wire, world)
        wire.write(b"next command\n")
        wire.seek(0)
        self.assertEqual(client["read_world"](wire, len(world)), world)
        self.assertEqual(wire.readline(), b"next command\n")
        for size in [len(world), client["SESSION_WORLD_BYTES"] + 1, True]:
            with self.assertRaises(ValueError):
                client["read_world"](io.BytesIO(b"01"), size)
        data = {
            "format": "NexoraSession3",
            "launch": "a" * 64,
            "replacement": "b" * 64,
            "world": world,
            "state": "7 0 1",
            "tick": 7,
            "steps": [],
            "media": [],
        }
        preview = session.publish("0", data, True)
        self.assertTrue(preview["ok"])
        self.assertFalse(session.path.exists())
        result = session.publish("0", data, False)
        self.assertEqual(preview, result)
        token, restored = session.read()
        self.assertEqual(token, result["result"]["sessionRevision"])
        self.assertEqual(restored, data)
        # This small metadata record occupies one padded block before the raw world.
        with session.path.open("rb") as stream:
            self.assertEqual(stream.read(len(session.magic)), session.magic)
            self.assertEqual(int.from_bytes(stream.read(4), "little"), 4096)
            metadata = stream.read(4096)
            self.assertEqual(json.loads(metadata)["worldBytes"], len(world))
            self.assertTrue(metadata.endswith(b" "))
            self.assertEqual(stream.read(), world)
        self.assertEqual(session.publish("0", data, False)["code"], "conflict")
        raw = bytearray(session.path.read_bytes())
        raw[-1] ^= 1
        with self.assertRaises(ValueError):
            session.decode(raw)
        with self.assertRaises(ValueError):
            session.decode(raw[:-1])
        del data["replacement"]
        with self.assertRaises(ValueError):
            session.publish(token, data, False)
        self.assertEqual(session.read()[0], token)
        world[:3] = b"1 0"
        self.assertTrue(session.publish(token, data, False)["ok"])
        self.assertEqual(session.read()[1], data)

    def test_large_handoff_inspect_and_replace(self):
        client = runpy.run_path(str(CLIENT))
        session = client["SessionFile"](self.root / "reload.nxsession")
        maximum = client["SESSION_HANDOFF_BYTES"]
        chunk = client["SESSION_CHUNK_BYTES"]
        world = bytearray(client["SESSION_INLINE_BYTES"] + chunk + 7)
        marker = f"R2 {maximum} ".encode("ascii")
        world[: len(marker)] = marker
        end = len(marker) + maximum
        world[end : end + 3] = b" 0 "
        data = {
            "format": "NexoraSession3",
            "launch": "a" * 64,
            "replacement": "b" * 64,
            "world": world,
            "state": "9 0 1",
            "tick": 9,
            "steps": [],
            "media": [],
        }
        result = session.publish("0", data, False)
        revision = result["result"]["sessionRevision"]
        summary = {"format": "NexoraSession3", "tick": 9}
        self.assertEqual(session.read(metadata_only=True), (revision, summary))
        self.assertEqual(session.read(), (revision, data))
        self.assertEqual(session.publish(revision, data, True), result)
        raw = session.path.read_bytes()
        self.assertEqual(client["replay_revision"](raw), revision)

        class LimitedRead(io.BytesIO):
            def read(self, size=-1):
                if not 0 <= size <= chunk:
                    raise AssertionError("unbounded session read")
                return super().read(size)

        stream = LimitedRead(raw)
        self.assertEqual(session.read_contents(stream, len(raw), True)[0], revision)
        self.assertEqual(stream.tell(), len(raw))
        # Keep a valid checksum over a malformed maximum-size R2 handoff.
        # Metadata-only reads must look beyond the first chunk to reject it.
        world[end] = 0
        header = dict(data)
        header.pop("world")
        header["worldBytes"] = len(world)
        header["checksum"] = session.checksum(header, world)
        encoded = client["encode"](header).encode("ascii")
        with session.path.open("wb") as file:
            file.write(session.magic)
            file.write(len(encoded).to_bytes(4, "little"))
            file.write(encoded)
            file.write(world)
        with self.assertRaises(ValueError):
            session.read(metadata_only=True)
        world[end] = 32
        # Corrupt only the final, partial chunk. Neither inspection nor an
        # attempted overwrite may silently accept the damaged prior file.
        session.path.write_bytes(raw[:-1] + b"!")
        for preview in (True, False):
            with self.assertRaises(ValueError):
                session.publish(revision, data, preview)
        with self.assertRaises(ValueError):
            session.read(metadata_only=True)
        self.assertEqual(session.path.read_bytes()[-1:], b"!")
        self.assertFalse(session.path.with_suffix(".nxsession.lock").exists())
        session.path.write_bytes(raw)
        world[-1] = 10
        next_save = session.publish(revision, data, False)
        self.assertNotEqual(next_save["result"]["sessionRevision"], revision)
        self.assertEqual(session.read()[1], data)

    def test_incremental_session_stage(self):
        cli = runpy.run_path(str(CLIENT))
        size = cli["SESSION_CHUNK_BYTES"]
        stage = cli["stage_session"]
        file = io.BytesIO(b"h" + b"a" * size + b"b" * size + b"old tail")
        data = b"a" * size + b"c" * size + b"new"
        stats = stage(file, b"h", data, True)
        self.assertEqual(file.getvalue(), b"h" + data)
        self.assertEqual(stats["writtenBytes"], size + 3)
        self.assertEqual(stats["reusedBytes"], size + 1)
        file = io.BytesIO()
        self.assertEqual(stage(file, b"h", data, False)["reusedBytes"], 0)
        self.assertEqual(file.getvalue(), b"h" + data)

    def test_pipeline_statistics(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        sample = {"submission": 3, "milliseconds": 1.0}
        counters = {
            "submission": 3,
            "scope": "frame",
            "vertex_invocations": 8,
            "fragment_invocations": 64,
            "compute_invocations": 0,
        }
        gpu = {
            "last_submission": 3,
            "samples": [sample],
            "pipeline_statistics": counters,
        }
        summarize(gpu)
        self.assertEqual(counters["fragments_per_vertex"], 8)
        self.assertIsNone(counters["shader_occupancy_percent"])
        for change in (
            {"submission": 2},
            {"vertex_invocations": True},
            {"compute_invocations": -1},
            {"fragment_invocations": 1 << 64},
            {"scope": "render_pass"},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, pipeline_statistics=counters | change))
        partial = counters | {
            "scope": "render_pass",
            "compute_invocations": None,
            "vertex_invocations": 0,
        }
        summarize(dict(gpu, pipeline_statistics=partial))
        self.assertIsNone(partial["fragments_per_vertex"])

    def test_raster_counters(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        stats = {
            "scope": "frame",
            "submission": 2,
            "vertex_invocations": 6,
            "fragment_invocations": 10,
            "compute_invocations": 3,
            "clipper_invocations": 2,
            "clipper_primitives_out": 3,
            "fragments_passed": None,
        }
        sample = {"submission": 2, "milliseconds": 1, "pipeline_statistics": stats}
        gpu = {"last_submission": 2, "samples": [sample], "backend": "vulkan"}
        summarize(gpu)
        self.assertEqual(stats["primitives_per_clipper_invocation"], 1.5)
        self.assertEqual(gpu["counter_coverage"]["clipper_primitives_out"], 1)
        self.assertEqual(gpu["counter_coverage"]["fragments_passed"], 0)
        for change in (
            {"clipper_invocations": True},
            {"clipper_primitives_out": -1},
            {"fragments_passed": 0},
            {"clipper_invocations": 1 << 64},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, pipeline_statistics=stats | change))
        stats.update(
            scope="render_pass",
            compute_invocations=None,
            fragments_passed=0,
            clipper_invocations=0,
        )
        gpu["backend"] = "metal"
        summarize(gpu)
        self.assertEqual(gpu["counter_coverage"]["fragments_passed"], 1)
        self.assertIsNone(stats["primitives_per_clipper_invocation"])
        stats.update(clipper_invocations=2, clipper_primitives_out=None)
        summarize(gpu)
        self.assertIsNone(stats["primitives_per_clipper_invocation"])
        self.assertEqual(gpu["counter_coverage"]["clipper_primitives_out"], 0)

    def test_metal_trace(self):
        client = runpy.run_path(str(CLIENT))
        player = client["Player"](HOST, CLIENT, metal_trace_directory=self.root)
        readonly = client["Commands"](self.root, HOST, False, player)
        writable = client["Commands"](self.root, HOST, True, player)
        disabled = client["Commands"](
            self.root, HOST, True, client["Player"](HOST, CLIENT)
        )
        tool = "profiler_metal_trace"
        self.assertNotIn(tool, {t["name"] for t in disabled.tools()})
        self.assertEqual(disabled.call(tool, {})["code"], "trace_disabled")
        self.assertIn(tool, {t["name"] for t in readonly.tools()})
        self.assertIn(tool, {t["name"] for t in writable.tools()})
        self.assertEqual(
            writable.call(tool, {"path": "overwrite.gputrace"})["code"],
            "invalid_argument",
        )
        label = "NX-M-123456789abcdef0-2"
        report = {
            "status": "RENDERED_STATIC_VIEW",
            "native_rendering": True,
            "gameplay_loaded": False,
            "drained": True,
            "delivered_frames": 2,
            "presented_frames": 2,
            "software_rasterizer": False,
            "gpu": {
                "backend": "metal",
                "last_submission": 2,
                "timing_source": "metal-command-buffer",
                "metal_trace_submission": 2,
                "samples": [
                    {"submission": 2, "capture_label": label, "milliseconds": 1}
                ],
            },
        }

        def capture(command, **kwargs):
            self.assertEqual(kwargs["env"]["MTL_CAPTURE_ENABLED"], "1")
            self.assertIn("--backend=metal", command)
            self.assertIn("--gpu-profile", command)
            output = Path(command[-1].removeprefix("--metal-trace="))
            self.assertEqual(output.parent.parent, self.root.resolve())
            output.mkdir()
            (output / "data").write_bytes(b"fixture")
            return subprocess.CompletedProcess(command, 0, json.dumps(report).encode())

        with mock.patch.object(subprocess, "run", side_effect=capture):
            args = {"frames": 2}
            first = readonly.call(tool, args)["result"]["metal_trace"]
            second = writable.call(tool, args)["result"]["metal_trace"]
            self.assertNotEqual(first["path"], second["path"])
            self.assertEqual(first["capture_label"], label)
            self.assertTrue((self.root / first["path"] / "data").is_file())
            report["gpu"]["metal_trace_submission"] = 1
            self.assertEqual(writable.call(tool, args)["code"], "player_protocol")

    def test_pix_trace(self):
        client = runpy.run_path(str(CLIENT))
        player = client["Player"](HOST, CLIENT, pix_trace_directory=self.root)
        commands = client["Commands"](self.root, HOST, False, player)
        tool = "profiler_pix_trace"
        names = {t["name"] for t in commands.tools()}
        self.assertIn(tool, names)
        self.assertNotIn("profiler_metal_trace", names)
        self.assertEqual(
            commands.call("profiler_metal_trace", {})["code"], "trace_disabled"
        )
        self.assertEqual(
            commands.call(tool, {"backend": "metal"})["code"], "invalid_argument"
        )
        label = "NX-P-123456789abcdef0-2"
        gpu = {
            "backend": "dx12",
            "timing_source": "dx12-timestamps",
            "last_submission": 2,
            "pix_trace_submission": 2,
            "samples": [{"submission": 2, "capture_label": label, "milliseconds": 1}],
        }
        report = {
            "status": "RENDERED_STATIC_VIEW",
            "native_rendering": True,
            "gameplay_loaded": False,
            "drained": True,
            "delivered_frames": 2,
            "presented_frames": 2,
            "software_rasterizer": False,
            "gpu": gpu,
        }

        def capture(command, **kwargs):
            self.assertIsNone(kwargs["env"])
            self.assertIn("--backend=dx12", command)
            self.assertIn("--gpu-profile", command)
            self.assertTrue(command[-1].startswith("--pix-trace="))
            output = Path(command[-1].removeprefix("--pix-trace="))
            self.assertEqual(output.parent.parent, self.root.resolve())
            self.assertEqual(output.name, "frame.wpix")
            output.write_bytes(b"fixture")
            return subprocess.CompletedProcess(command, 0, json.dumps(report).encode())

        with mock.patch.object(subprocess, "run", side_effect=capture):
            args = {"frames": 2}
            result = commands.call(tool, args)["result"]
            trace = result["pix_trace"]
            self.assertEqual(trace["capture_label"], label)
            self.assertTrue((self.root / trace["path"]).is_file())
            rows = {
                "labels": result["gpu"]["capture_labels"],
                "source": "pix",
                "measurements": [{"label": label, "dramGBps": 2}],
            }
            self.assertEqual(
                commands.call("profiler_correlate", rows)["result"]["backend"], "dx12"
            )
            self.assertEqual(
                commands.call("profiler_correlate", rows | {"source": "intel_gpa"})[
                    "code"
                ],
                "invalid_argument",
            )
            gpu["samples"][0]["capture_label"] = label.replace("NX-P", "NX-I")
            self.assertEqual(commands.call(tool, args)["code"], "player_protocol")
            gpu["samples"][0]["capture_label"] = label
            gpu["metal_trace_submission"] = 2
            self.assertEqual(commands.call(tool, args)["code"], "player_protocol")

    def test_external_gpu_segments(self):
        label = "NX-M-123456789abcdef0-1"
        extra = label[:-1] + "2"
        a = {
            "startNs": 0,
            "endNs": 10,
            "residentSlotCycles": 10,
            "availableSlotCycles": 10,
            "dramReadBytes": 90,
            "dramWriteBytes": 10,
        }
        b = {
            "startNs": 10,
            "endNs": 40,
            "residentSlotCycles": 0,
            "availableSlotCycles": 90,
            "dramReadBytes": 0,
            "dramWriteBytes": 100,
        }
        row = {"label": label, "durationNs": 40, "segments": [a, b]}
        args = {"source": "xcode", "labels": [label, extra], "measurements": [row]}
        result = self.cli("profiler correlate", args, writable=False)
        sample = result["samples"][0]
        self.assertEqual(sample["shader_occupancy_percent"], 10)
        self.assertEqual(sample["memory_bandwidth_gbps"], 5)
        self.assertTrue(sample["occupancy_from_slot_cycles"])
        self.assertTrue(sample["rate_from_bytes"])
        self.assertEqual(sample["segment_count"], 2)
        self.assertEqual(
            result["counter_coverage"],
            {
                "requested_submissions": 2,
                "matched_submissions": 1,
                "shader_occupancy_percent": 1,
                "memory_bandwidth_gbps": 1,
            },
        )
        intel = label.replace("NX-M", "NX-I")
        result = self.cli(
            "profiler correlate",
            {
                "source": "intel_gpa",
                "labels": [intel],
                "measurements": [
                    {"label": intel, "residentSlotCycles": 0, "availableSlotCycles": 70}
                ],
            },
            writable=False,
        )
        self.assertEqual(result["samples"][0]["shader_occupancy_percent"], 0)
        self.assertFalse(result["samples"][0]["rate_from_bytes"])
        self.assertEqual(result["counter_coverage"]["memory_bandwidth_gbps"], 0)
        slots = {"label": label, "residentSlotCycles": 0, "availableSlotCycles": 10}
        for bad in (
            row | {"segments": [a, b | {"startNs": 9}]},
            row | {"segments": [a, b | {"startNs": 11}]},
            row | {"segments": [a, b | {"residentSlotCycles": 91}]},
            row
            | {"segments": [a, {k: v for k, v in b.items() if k != "dramReadBytes"}]},
            row | {"durationNs": 41},
            row | {"occupancyPercent": 10},
            row | {"segments": []},
            slots | {"availableSlotCycles": 0},
            slots | {"occupancyPercent": 0},
            slots | {"residentSlotCycles": True},
            {"label": label, "residentSlotCycles": 1},
        ):
            self.cli(
                "profiler correlate",
                args | {"measurements": [bad]},
                writable=False,
                error="invalid_argument",
            )

    def test_external_gpu_ranges(self):
        client = runpy.run_path(str(CLIENT))
        first = "NX-M-123456789abcdef0-1"
        last = "NX-M-123456789abcdef0-4"
        report = {
            "backend": "metal",
            "last_submission": 4,
            "samples": [
                {"submission": 1, "milliseconds": 1, "capture_label": first},
                {"submission": 4, "milliseconds": 2, "capture_label": last},
            ],
        }
        client["summarize_gpu"](report)
        labels = report["capture_labels"]
        row = {
            "label": last,
            "dramReadBytes": 400,
            "dramWriteBytes": 200,
            "durationNs": 30,
        }
        args = {"labels": labels, "source": "xcode", "measurements": [row]}
        result = self.cli("profiler correlate", args, writable=False)
        self.assertEqual(result["unmatched_submissions"], [1])
        self.assertEqual(result["samples"][0]["memory_bandwidth_gbps"], 20)
        self.assertIsNone(result["samples"][0]["shader_occupancy_percent"])
        intel = first.replace("NX-M", "NX-I")
        result = self.cli(
            "profiler correlate",
            {
                "source": "intel_gpa",
                "labels": [intel],
                "measurements": [
                    {"label": intel, "occupancyPercent": 0, "dramGBps": 0}
                ],
            },
            writable=False,
        )
        self.assertEqual(result["samples"][0]["shader_occupancy_percent"], 0)
        for patch in (
            {"source": "intel_gpa"},
            {"labels": [last, first]},
            {"labels": [first, first]},
            {"labels": [first, last.replace("1234", "5678")]},
            {"measurements": [row, row]},
            {"measurements": [row | {"durationNs": 0}]},
            {"measurements": [row | {"dramGBps": 2}]},
            {"measurements": [row | {"label": intel}]},
            {"measurements": [{"label": last}]},
            {"measurements": [{"label": last, "dramReadBytes": 0}]},
            {"measurements": [row | {"occupancyPercent": 101}]},
        ):
            self.cli(
                "profiler correlate",
                args | patch,
                writable=False,
                error="invalid_argument",
            )
        report["samples"][-1]["capture_label"] = last[:-1] + "5"
        with self.assertRaises(ValueError):
            client["summarize_gpu"](report)

    def test_device_counters(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        gpu = {
            "backend": "dx12",
            "samples": [{"submission": 3, "milliseconds": 1.0}],
            "last_submission": 3,
        }
        intel = {
            "source": "Intel_IGCL",
            "scope": "device",
            "interval_ms": 21.5,
            "observed_submission": 2,
            "read_gbps": 1.75,
            "write_gbps": 0,
        }
        nv = {
            "source": "NVIDIA_NVML_GPM",
            "scope": "device",
            "interval_ms": 101,
            "observed_submission": 3,
            "sm_occupancy_percent": 0,
            "dram_utilization_percent": None,
        }
        summarize(dict(gpu, device_counters=intel))
        self.assertEqual(intel["total_gbps"], 1.75)
        self.assertEqual(intel["submissions_since_observation"], 1)
        report = dict(gpu, device_counters=nv)
        summarize(report)
        self.assertIsNone(report.get("hardware_counters"))
        self.assertNotIn("total_gbps", nv)
        for bad in (
            intel | {"source": "unknown"},
            intel | {"interval_ms": float("nan")},
            intel | {"read_gbps": True},
            intel | {"write_gbps": -1},
            intel | {"observed_submission": 4},
            intel | {"scope": "graphics_command_buffer"},
            nv | {"sm_occupancy_percent": None},
            nv | {"interval_ms": 100},
            nv | {"dram_utilization_percent": 101},
            nv | {"write_gbps": 2},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, device_counters=bad))
        with self.assertRaises(ValueError):
            summarize(dict(report, backend="vulkan"))

    def test_submission_counter_history(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        first = {"submission": 1, "milliseconds": 2.0}
        last = {"submission": 3, "milliseconds": 1.0}
        gpu = {"backend": "dx12", "last_submission": 3, "samples": [first, last]}
        summarize(gpu)
        self.assertNotIn("counter_coverage", gpu)
        stats = {
            "scope": "frame",
            "submission": 1,
            "vertex_invocations": 2,
            "fragment_invocations": 6,
            "compute_invocations": None,
        }
        nv = {
            "source": "NVIDIA_NvPerf_DX12",
            "scope": "graphics_queue_range",
            "submission": 1,
            "shader_occupancy_percent": 0,
            "memory_bandwidth_gbps": 125.5,
        }
        first.update(hardware_counters=nv, pipeline_statistics=stats)
        gpu.update(
            hardware_counters=nv.copy(), pipeline_statistics=stats | {"submission": 3}
        )
        summarize(gpu)
        self.assertEqual(stats["shader_occupancy_percent"], 0)
        self.assertEqual(gpu["hardware_counters"]["submissions_since_measurement"], 2)
        self.assertIsNone(gpu["pipeline_statistics"]["memory_bandwidth_gbps"])
        self.assertEqual(
            gpu["counter_coverage"],
            {
                "retained_samples": 2,
                "pipeline_statistics": 1,
                "render_cycles": 0,
                "device_counters": 0,
                "hardware_counters": 1,
                "shader_occupancy_percent": 1,
                "memory_bandwidth_gbps": 1,
            },
        )
        with self.assertRaises(ValueError):
            summarize(dict(gpu, samples=[first, last | {"hardware_counters": nv}]))

        device = {
            "source": "Intel_IGCL",
            "scope": "device",
            "interval_ms": 10,
            "observed_submission": 1,
            "read_gbps": 0,
            "write_gbps": 4,
        }
        sample = {"submission": 1, "milliseconds": 2, "device_counters": device}
        report = {"backend": "dx12", "last_submission": 3, "samples": [sample, last]}
        summarize(report)
        self.assertEqual(device["total_gbps"], 4)
        self.assertEqual(report["counter_coverage"]["device_counters"], 1)
        self.assertEqual(report["counter_coverage"]["memory_bandwidth_gbps"], 0)
        with self.assertRaises(ValueError):
            summarize(
                dict(report, samples=[sample, last | {"device_counters": device}])
            )

        amd = {
            "source": "AMD_GPUPerfAPI_DX12",
            "scope": "graphics_command_buffer",
            "submission": 1,
            "local_video_memory_only": True,
            "local_video_memory_bytes": 2000000,
            "memory_bandwidth_gbps": 1,
            "shader_occupancy_percent": None,
        }
        sample.pop("device_counters")
        sample["hardware_counters"] = amd
        summarize(report)
        self.assertEqual(report["counter_coverage"]["shader_occupancy_percent"], 0)
        amd["memory_bandwidth_gbps"] = 2
        with self.assertRaises(ValueError):
            summarize(report)

        cycles = {
            "submission": 1,
            "scope": "render_pass",
            "vertex": 0,
            "fragment": 5,
            "render_target": 5,
        }
        sample.pop("hardware_counters")
        sample["render_cycles"] = cycles
        report["backend"] = "metal"
        summarize(report)
        self.assertEqual(report["counter_coverage"]["render_cycles"], 1)
        self.assertEqual(cycles["highest_cycle_stages"], ["fragment", "render_target"])

    def test_native_submission_counter_deltas(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        hardware = {
            "source": "Metal_provider",
            "scope": "graphics_command_buffer",
            "submission": 1,
            "shader_occupancy_percent": 25,
            "memory_bandwidth_gbps": 10,
            "resident_slot_cycles": 2,
            "available_slot_cycles": 8,
            "dram_read_bytes": 30,
            "dram_write_bytes": 70,
            "duration_ns": 10,
        }
        stats = {
            "submission": 1,
            "scope": "render_pass",
            "vertex_invocations": 1,
            "fragment_invocations": 2,
            "compute_invocations": None,
        }
        sample = {
            "submission": 1,
            "milliseconds": 3,
            "hardware_counters": hardware,
            "pipeline_statistics": stats,
        }
        gpu = {"backend": "metal", "last_submission": 1, "samples": [sample]}
        summarize(gpu)
        self.assertEqual(gpu["counter_coverage"]["shader_occupancy_percent"], 1)
        self.assertIsNone(stats["shader_occupancy_percent"])
        self.assertIsNone(stats["memory_bandwidth_gbps"])
        for change in (
            {"duration_ns": 0},
            {"dram_write_bytes": False},
            {"memory_bandwidth_gbps": 1},
            {"shader_occupancy_percent": 100},
            {"available_slot_cycles": 1},
            {"submission": 2},
            {"source": "Intel_DX12_provider"},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, hardware_counters=hardware | change))
        hardware.update(
            source="Intel_DX12_provider",
            resident_slot_cycles=0,
            shader_occupancy_percent=0,
            memory_bandwidth_gbps=None,
        )
        for key in ("dram_write_bytes", "dram_read_bytes", "duration_ns"):
            hardware.pop(key)
        stats["scope"] = "frame"
        gpu["backend"] = "dx12"
        summarize(gpu)
        self.assertEqual(stats["shader_occupancy_percent"], 0)
        self.assertEqual(gpu["counter_coverage"]["memory_bandwidth_gbps"], 0)
        hardware.pop("available_slot_cycles")
        with self.assertRaises(ValueError):
            summarize(gpu)

    def test_hardware_counters(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        hardware = {
            "source": "VK_KHR_performance_query",
            "scope": "graphics_command_buffer",
            "submission": 3,
            "shader_occupancy_percent": 0,
            "memory_bandwidth_gbps": 125.5,
        }
        gpu = {
            "samples": [{"submission": 3, "milliseconds": 1.0}],
            "last_submission": 3,
            "backend": "vulkan",
        }
        stats = {
            "scope": "frame",
            "submission": 3,
            "vertex_invocations": 0,
            "fragment_invocations": 0,
            "compute_invocations": None,
        }
        summarize(dict(gpu, hardware_counters=hardware, pipeline_statistics=stats))
        self.assertEqual(stats["shader_occupancy_percent"], 0)
        self.assertEqual(stats["memory_bandwidth_gbps"], 125.5)
        nv = hardware | {
            "source": "NVIDIA_NvPerf_DX12",
            "scope": "graphics_queue_range",
        }
        dx_range = dict(
            gpu, backend="dx12", hardware_counters=nv, pipeline_statistics=stats
        )
        summarize(dx_range)
        self.assertEqual(stats["memory_bandwidth_gbps"], 125.5)
        self.assertEqual(nv["submissions_since_measurement"], 0)
        earlier = nv | {"submission": 1}
        summarize(dict(dx_range, hardware_counters=earlier))
        self.assertEqual(earlier["submissions_since_measurement"], 2)
        self.assertEqual(earlier["memory_bandwidth_gbps"], 125.5)
        self.assertIsNone(stats["memory_bandwidth_gbps"])
        self.assertIsNone(stats["shader_occupancy_percent"])
        for patch in (
            {"scope": "graphics_command_buffer"},
            {"submission": 4},
            {"local_video_memory_bytes": 25},
            {"shader_occupancy_percent": float("nan")},
            {"memory_bandwidth_gbps": -1},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(dx_range, hardware_counters=nv | patch))
        with self.assertRaises(ValueError):
            summarize(dict(dx_range, backend="vulkan"))
        amd = hardware | {
            "source": "AMD_GPUPerfAPI_DX12",
            "memory_bandwidth_gbps": None,
            "local_video_memory_bytes": 2000000.0,
        }
        dx = dict(gpu, backend="dx12", hardware_counters=amd)
        summarize(dict(dx, pipeline_statistics=stats))
        self.assertEqual(stats["shader_occupancy_percent"], 0)
        self.assertIsNone(stats["memory_bandwidth_gbps"])
        local = amd | {"local_video_memory_only": True, "memory_bandwidth_gbps": 2}
        summarize(dict(dx, hardware_counters=local, pipeline_statistics=stats))
        self.assertEqual(stats["memory_bandwidth_gbps"], 2)
        for ms in (0, None, 2):
            with self.assertRaises(ValueError):
                summarize(
                    dict(
                        dx,
                        hardware_counters=local,
                        samples=[{"submission": 3, "milliseconds": ms}],
                    )
                )
        summarize(dict(dx, hardware_counters=amd | {"shader_occupancy_percent": None}))
        for patch in (
            {"source": "VK_KHR_performance_query"},
            {"submission": 1},
            {"memory_bandwidth_gbps": 2},
            {"local_video_memory_bytes": False},
            {"local_video_memory_bytes": float("nan")},
            {"local_video_memory_bytes": -1},
            {"local_video_memory_bytes": 1 << 64},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(dx, hardware_counters=amd | patch))
        with self.assertRaises(ValueError):
            summarize(dict(gpu, hardware_counters=amd))
        summarize(
            dict(gpu, hardware_counters=hardware | {"shader_occupancy_percent": None})
        )
        for patch in (
            {"source": "unknown"},
            {"submission": 2},
            {"scope": "frame"},
            {"shader_occupancy_percent": 101},
            {"shader_occupancy_percent": False},
            {"memory_bandwidth_gbps": float("inf")},
            {"shader_occupancy_percent": None, "memory_bandwidth_gbps": None},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, hardware_counters=hardware | patch))

    def test_render_cycles(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        gpu = {
            "samples": [{"submission": 3, "milliseconds": 1.0}],
            "last_submission": 3,
        }
        cycles = {
            "scope": "render_pass",
            "submission": 3,
            "vertex": 2,
            "fragment": 9,
            "render_target": 9,
        }
        summarize(dict(gpu, render_cycles=cycles))
        self.assertEqual(cycles["highest_cycle_stages"], ["fragment", "render_target"])
        for change in (
            {"vertex": True},
            {"render_target": -1},
            {"fragment": (1 << 64) - 1},
            {"submission": 2},
            {"scope": "frame"},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, render_cycles=cycles | change))
        silent = cycles | {"vertex": 0, "fragment": 0, "render_target": 0}
        summarize(dict(gpu, render_cycles=silent))
        self.assertEqual(silent["highest_cycle_stages"], [])

    def test_texture_pages(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        page = {
            "id": "12",
            "capacity": 262144,
            "native_bytes": 262144,
            "free_bytes": 131072,
            "largest_gap": 65536,
            "allocations": 2,
        }
        heap = {
            "moves": 1,
            "moved_bytes": 65536,
            "failed_moves": 0,
            "budget_skips": 1,
            "pages": [page],
        }
        gpu = {"resource_bytes": 262144, "samples": [], "texture_heap": heap}
        summarize(gpu)
        self.assertEqual(heap["fragmented_bytes"], 65536)
        self.assertEqual(heap["largest_gap"], 65536)
        summarize(dict(gpu, texture_heap=heap | {"moved_bytes": 16 << 20}))
        for invalid in (
            {"moved_bytes": (16 << 20) + 1},
            {"pages": [page, page]},
            {"pages": [page | {"largest_gap": 131073}]},
            {"moves": 0},
            {"failed_moves": -1},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, texture_heap=heap | invalid))
        with self.assertRaises(ValueError):
            summarize(dict(gpu, resource_bytes=200000))

    def test_sprite_binding_signature(self):
        session = runpy.run_path(str(CLIENT))["SessionFile"]
        legacy = "2 0 0 0 0 1 101"
        probe = {"bindings": legacy, "spriteBindings": "112"}
        current = session.bindings(probe)
        self.assertEqual(current, legacy + " 112")
        self.assertEqual(session.bindings(probe, legacy), legacy)
        self.assertEqual(session.bindings({"bindings": legacy}), legacy)
        self.assertNotEqual(session.bindings({"bindings": legacy}, current), current)
        self.assertNotEqual(
            session.bindings(probe | {"spriteBindings": "113"}, current), current
        )
        self.assertTrue(session.valid_bindings("0 0 0 0 0 0 0"))
        for invalid in (
            "1 0 0 0 0 0 0 1",
            legacy + " 2 3",
            legacy + " -1",
            legacy + " " + str(1 << 64),
        ):
            self.assertFalse(session.valid_bindings(invalid))

    def test_shared_budget_headroom(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        sample = {
            "samples": [],
            "adapter_budget_active": True,
            "adapter_usage_retained": True,
            "budget_bytes": 400,
            "reserved_bytes": 100,
            "over_budget_bytes": 0,
            "adapter_budget_bytes": 0,
            "adapter_reserved_bytes": 0,
            "reported_budget_bytes": 500,
            "unassigned_usage_bytes": 600,
            "headroom_bytes": 0,
        }
        summarize(sample)
        summarize(sample | {"adapter_budget_bytes": 500, "headroom_bytes": 300})
        summarize(
            sample
            | {
                "adapter_budget_active": False,
                "adapter_usage_retained": False,
                "budget_bytes": 0,
                "reserved_bytes": 0,
                "reported_budget_bytes": 0,
                "unassigned_usage_bytes": 0,
                "headroom_bytes": None,
            }
        )
        for invalid in (
            {"headroom_bytes": None},
            {"headroom_bytes": False},
            {"headroom_bytes": 300},
            {"unassigned_usage_bytes": -1},
            {"adapter_budget_active": False},
            {"adapter_usage_retained": 1},
        ):
            with self.assertRaises(ValueError):
                summarize(sample | invalid)

    def test_sparse_atlas_accounting(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        atlas = {
            "enabled": True,
            "supported": True,
            "atlases": 1,
            "source_bytes": 4194304,
            "backing_bytes": 262144,
            "mapped_tiles": 4,
            "capacity_tiles": 4,
            "creations": 1,
            "updates": 2,
            "extensions": 1,
            "replacements": 0,
            "uploaded_tiles": 6,
            "recycled_tiles": 2,
            "uploaded_bytes": 393216,
            "dense_fallbacks": 0,
        }
        gpu = {"samples": [], "resource_bytes": 1048576, "sparse_atlas": atlas}
        summarize(gpu)
        self.assertEqual(atlas["source_minus_backing_bytes"], 3932160)
        self.assertNotIn("graphics_queue_batches", atlas)
        summarize(dict(gpu, sparse_atlas=atlas | {"reserve_reductions": 2}))
        layered = atlas | {
            "multi_level_atlases": 1,
            "secondary_tiles": 2,
            "device_copy_bytes": 65536,
            "replacements": 1,
            "predicted_tiles": 1,
            "feedback_samples": 3,
            "feedback_hot_tiles": 2,
        }
        summarize(dict(gpu, sparse_atlas=layered))
        self.assertEqual(layered["host_staged_bytes"], 327680)
        probed = atlas | {
            "visibility_samples": 2,
            "visible_draws": 1,
            "tile_probes": 1,
            "tile_probe_hits": 1,
        }
        probed.update(
            probes_by_mip=[0, 1, 0],
            hits_by_mip=[0, 1, 0],
            probes_by_source={"base": 0, "emission": 1, "mask": 0},
        )
        for sources in (
            {"base": 0, "emission": 0, "mask": 1},
            {"base": 1},
            {"base": True, "emission": 0, "mask": 0},
            {"base": 1, "emission": 1, "mask": 0},
        ):
            with self.assertRaises(ValueError):
                summarize(
                    dict(gpu, sparse_atlas=probed | {"probes_by_source": sources})
                )
        summarize(dict(gpu, sparse_atlas=probed))
        mapped = atlas | {
            "visibility_samples": 2,
            "visible_draws": 1,
            "tile_probes": 5,
            "tile_probe_hits": 3,
            "tile_maps": 1,
            "map_tiles": 4,
        }
        summarize(dict(gpu, sparse_atlas=mapped))
        profile = mapped | {
            "feedback_frames": 2,
            "complete_feedback_frames": 1,
            "frame_maps": 3,
            "feedback_replays": 60,
            "feedback_skips": 1,
            "tile_maps": 3,
            "map_tiles": 5,
        }
        summarize(dict(gpu, sparse_atlas=profile))
        self.assertEqual(profile["incomplete_feedback_frames"], 1)
        for change in (
            {"complete_feedback_frames": 2},
            {"feedback_replays": 2},
            {"frame_maps": 4},
            {"feedback_skips": True},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, sparse_atlas=profile | change))
        for change in (
            {"tile_maps": False},
            {"tile_maps": 0},
            {"map_tiles": 6},
            {"map_tiles": 3},
            {"tile_maps": 2},
            {"map_tiles": 257},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, sparse_atlas=mapped | change))
        for hits in ([0, 1], [0, True, 0], [0, 0, 0], [1, 0, 0]):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, sparse_atlas=probed | {"hits_by_mip": hits}))
        summarize(
            dict(
                gpu, sparse_atlas=atlas | {"visibility_samples": 2, "visible_draws": 1}
            )
        )
        for invalid in (
            {"secondary_tiles": 5},
            {"multi_level_atlases": 0},
            {"device_copy_bytes": 400000},
            {"feedback_samples": 0},
            {"predicted_tiles": True},
            {"predicted_tiles": 7},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, sparse_atlas=layered | invalid))
        for batches, payload in ((0, 0), (1, 131072), (3, 393216)):
            routed = atlas | {
                "copy_queue_batches": batches,
                "copy_queue_bytes": payload,
            }
            summarize(dict(gpu, sparse_atlas=routed))
            self.assertEqual(routed["graphics_queue_batches"], 3 - batches)
            self.assertEqual(routed["graphics_queue_bytes"], 393216 - payload)
        for invalid in (
            {"backing_bytes": 2097152},
            {"enabled": False},
            {"mapped_tiles": 5},
            {"source_bytes": 262144},
            {"extensions": 3},
            {"replacements": 4},
            {"recycled_tiles": 3},
            {"visibility_samples": 1, "visible_draws": 2},
            {
                "visibility_samples": 1,
                "visible_draws": 1,
                "tile_probes": 2,
                "tile_probe_hits": 0,
            },
            {
                "visibility_samples": 1,
                "visible_draws": 1,
                "tile_probes": 1,
                "tile_probe_hits": 2,
            },
            {"tile_probes": 1},
            {"visibility_samples": True, "visible_draws": 0},
            {"visible_draws": 0},
            {"reserve_reductions": True},
            {"reserve_reductions": 3},
            {"copy_queue_batches": 1},
            {"copy_queue_bytes": 10},
            {"copy_queue_batches": 0, "copy_queue_bytes": 5},
            {"copy_queue_batches": True, "copy_queue_bytes": 5},
            {"copy_queue_batches": 3, "copy_queue_bytes": 5},
            {"copy_queue_batches": 4, "copy_queue_bytes": 393216},
            {"copy_queue_batches": 2, "copy_queue_bytes": 393216},
            {"copy_queue_batches": 2, "copy_queue_bytes": 393217},
            {"updates": False},
            {"uploaded_tiles": -1},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, sparse_atlas=atlas | invalid))

    def test_independent_copy_intervals(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        samples = [
            {"submission": 1, "milliseconds": 4},
            {
                "submission": 2,
                "milliseconds": 2,
                "copy_submitted": True,
                "copy_ms": 2,
                "copy_overlap_ms": 0,
            },
            {
                "submission": 3,
                "milliseconds": 3,
                "copy_submitted": True,
                "copy_ms": None,
                "copy_overlap_ms": 0,
            },
        ]
        window = {
            "graphics_samples": 2,
            "copy_samples": 1,
            "graphics_ms": 6,
            "copy_ms": 2,
            "overlap_ms": 1.5,
            "concurrent_copy_percent": 75,
            "window_ms": 10,
            "uncovered_ms": 3.5,
            "graphics_coverage_percent": 60,
            "copy_coverage_percent": 20,
            "parallel_percent": 15,
        }
        gpu = {"samples": samples, "last_submission": 3, "copy_overlap": window}
        summarize(gpu)
        self.assertEqual(gpu["independent_copy_submissions"], 2)
        self.assertEqual(gpu["intervals"]["copy_ms"]["mean_ms"], 2)
        self.assertEqual(gpu["intervals"]["copy_overlap_ms"]["mean_ms"], 0)
        self.assertEqual(gpu["copy_overlap"]["concurrent_copy_percent"], 75)
        self.assertEqual(window["copy_only_ms"], 0.5)
        self.assertEqual(window["graphics_only_ms"], 4.5)
        for invalid in (
            {"overlap_ms": 3},
            {"concurrent_copy_percent": 0},
            {"window_ms": 6.5},
            {"uncovered_ms": 3},
            {"parallel_percent": 75},
            {"copy_coverage_percent": None},
            {"graphics_coverage_percent": False},
            {"copy_samples": 31},
            {"copy_ms": 0},
            {"graphics_ms": float("inf")},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, copy_overlap=window | invalid))
        for invalid in (
            {"copy_submitted": 1},
            {"copy_submitted": False},
            {"copy_overlap_ms": 3},
            {"copy_ms": None, "copy_overlap_ms": 1},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, samples=[samples[1] | invalid]))

    def test_completed_gpu_frames(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        samples = [
            {"submission": 2, "milliseconds": 2, "skin_dispatched": False},
            {
                "submission": 4,
                "milliseconds": None,
                "skin_dispatched": True,
                "compute_submitted": True,
                "compute_ms": 0.5,
                "copy_submitted": True,
                "copy_ms": None,
            },
        ]
        counts = {
            "graphics": 3,
            "graphics_timed": 2,
            "compute": 2,
            "compute_timed": 1,
            "copy": 2,
            "copy_timed": 1,
            "skin": 2,
        }
        gpu = {"samples": samples, "last_submission": 5}
        summarize(gpu)  # Legacy Player reports omit lifetime counts.
        self.assertNotIn("completed_frames", gpu)
        gpu["completed_frames"] = counts.copy()
        summarize(gpu)
        self.assertEqual(gpu["completed_frames"]["outside_samples"], 1)
        self.assertEqual(gpu["independent_compute_submissions"], 1)
        self.assertEqual(gpu["independent_copy_submissions"], 1)
        for invalid in (
            {"graphics": 1},
            {"graphics": 6},
            {"graphics_timed": 3},
            {"compute_timed": 0},
            {"compute": 0},
            {"copy": 1},
            {"copy_timed": 2},
            {"skin": 0},
            {"skin": 3},
            {"compute": True},
            {"graphics_timed": None},
        ):
            with self.assertRaises(ValueError):
                summarize(dict(gpu, completed_frames=counts | invalid))
        with self.assertRaises(ValueError):
            summarize(dict(gpu, completed_frames=None))
        with self.assertRaises(ValueError):
            summarize(
                dict(gpu, samples=[samples[0] | {"skin_dispatched": 0}, samples[1]])
            )

    def test_independent_compute_intervals(self):
        summarize = runpy.run_path(str(CLIENT))["summarize_gpu"]
        samples = [
            {"submission": 1, "milliseconds": 4, "skin_ms": 1},
            {
                "submission": 2,
                "milliseconds": 5,
                "skin_ms": 1,
                "compute_submitted": True,
                "compute_ms": 2,
            },
            {
                "submission": 3,
                "milliseconds": 2,
                "compute_submitted": True,
                "compute_ms": None,
            },
        ]
        window = {
            "graphics_samples": 2,
            "compute_samples": 1,
            "graphics_ms": 9,
            "compute_ms": 2,
            "overlap_ms": 0.5,
            "concurrent_compute_percent": 25,
        }
        gpu = {"samples": samples, "last_submission": 3, "compute_overlap": window}
        summarize(gpu)
        self.assertEqual(
            gpu["intervals"]["compute_ms"], {"samples": 1, "mean_ms": 2, "p95_ms": 2}
        )
        self.assertEqual(gpu["independent_compute_submissions"], 2)
        # Old Player data has no endpoint bounds. Do not infer a shorter
        # interval and manufacture a utilization percentage.
        self.assertNotIn("parallel_percent", gpu["compute_overlap"])
        self.assertEqual(window["compute_only_ms"], 1.5)
        self.assertEqual(window["graphics_only_ms"], 8.5)
        coverage = {
            "window_ms": 20,
            "uncovered_ms": 9.5,
            "graphics_coverage_percent": 45,
            "compute_coverage_percent": 10,
            "parallel_percent": 2.5,
        }
        summarize(dict(gpu, compute_overlap=window | coverage))
        for invalid in [
            {"window_ms": 20},
            coverage | {"uncovered_ms": -1},
            coverage | {"compute_coverage_percent": 25},
            coverage | {"parallel_percent": float("nan")},
            coverage | {"window_ms": float("inf")},
            {"overlap_ms": 3},
            {"concurrent_compute_percent": 10},
            {"compute_samples": 31},
            {"compute_ms": 0},
        ]:
            with self.assertRaises(ValueError):
                summarize(dict(gpu, compute_overlap=window | invalid))
        with self.assertRaises(ValueError):
            summarize(dict(gpu, samples=[dict(samples[0], compute_ms=1)]))

    def test_preset_boundary(self):
        self.cli("project create Game")
        self.cli("scene create Game Main")
        target = self.root / "Game/.nexora/cli-Main.nxpreset"
        self.assertFalse(self.cli("preset inspect Game Main", writable=False)["exists"])
        for name, arguments in [
            ("player_stop", {}),
            ("player_preset_save", {"presetRevision": "0"}),
            (
                "audio_source",
                {
                    "source": "1",
                    "project": "Other",
                    "asset": "01234567-89ab-cdef-0123-456789abcdef",
                },
            ),
            ("render_light", {"id": "3", "intensity": 1, "unexpected": True}),
        ]:
            payload = {
                "revision": "1",
                "buildRevision": "2",
                "steps": [{"name": name, "arguments": arguments}],
            }
            target.write_bytes(
                b"NEXORA_PLAYER_PRESET 1\n" + json.dumps(payload).encode()
            )
            self.cli("preset inspect Game Main", writable=False, error="invalid_preset")

    def test_checkpoint_boundary(self):
        self.cli("project create Game")
        self.cli("scene create Game Main")
        command = "checkpoint inspect Game Main"
        self.assertFalse(self.cli(command, writable=False)["exists"])
        path = self.root / "Game/.nexora/cli-Main.nxcheckpoint"
        valid = {
            "revision": "1",
            "buildRevision": "1",
            "scriptRevision": "0",
            "tick": 12,
            "state": "12 0",
            "steps": [],
        }
        for patch in [
            {"state": "12 0\nstop"},
            {"tick": 11},
            {"steps": [{"name": "player_input", "arguments": {}}]},
            {"scriptRevision": 4},
        ]:
            path.write_bytes(
                b"NEXORA_PLAYER_CHECKPOINT 1\n"
                + json.dumps({**valid, **patch}).encode()
            )
            self.cli(command, writable=False, error="invalid_checkpoint")

    def test_prefab_and_reflection(self):
        self.cli("project create Game")
        start = self.cli("scene create Game Main")
        state = self.cli(
            "entity create Game Main",
            {"revision": start["revision"], "name": "Lens", "kind": "Camera"},
        )
        camera = state["affectedIds"][0]
        prop = {
            "revision": state["revision"],
            "id": camera,
            "type": "0",
            "path": "verticalFov",
            "value": "70",
        }
        self.cli(
            "component set Game Main", dict(prop, value="180"), error="edit_failed"
        )
        self.cli("component set Game Main", prop, writable=False, error="read_only")
        saved = self.cli("component set Game Main", prop)
        view = self.cli("component inspect Game Main", {"id": camera}, writable=False)
        self.assertIn(
            ("verticalFov", "70"), [(p["path"], p["value"]) for p in view["properties"]]
        )
        self.assertEqual(view["revision"], saved["revision"])
        prefab = self.cli("prefab create Game Main", {"revision": view["revision"]})
        other = self.cli("scene create Game Other")
        args = {k: prefab[k] for k in ("asset", "prefabRevision")}
        args["revision"] = other["revision"]
        self.assertEqual(
            self.cli("prefab instantiate Game Other --dry-run", args)["total"], 1
        )
        self.assertEqual(self.cli("scene inspect Game Other")["total"], 0)
        instance = self.cli("prefab instantiate Game Other", args)
        self.assertIn("Camera", instance["entities"][0]["components"])
        self.assertEqual(
            self.cli("scene undo Game Other", {"revision": instance["revision"]})[
                "total"
            ],
            0,
        )

    def test_import_revision(self):
        self.cli("project create Game")
        source = self.root / "Game/Imports"
        source.mkdir(exist_ok=True)
        mesh = source / "Mesh.obj"
        args = {"name": "Mesh", "format": "obj"}
        mesh.write_text("invalid")
        self.cli("asset source Game", args, error="invalid_mesh")
        mesh.write_text("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n")
        self.cli("asset source Game --dry-run", args)
        original = self.cli("asset source Game", args)
        replace = dict(args, asset=original["uuid"], hash=original["hash"])
        mesh.write_text(mesh.read_text().replace("v 1", "v 2"))
        self.cli("asset reimport Game", dict(replace, hash="stale"), error="conflict")
        current = self.cli("asset reimport Game", replace)
        self.assertEqual(original["uuid"], current["uuid"])
        self.assertNotEqual(original["hash"], current["hash"])
        self.cli("asset reimport Game", replace, error="conflict")

    def test_transaction(self):
        self.cli("project create Game", writable=False, error="read_only")
        self.cli("project create Game --dry-run")
        self.assertEqual(list(self.root.iterdir()), [])
        self.cli("project create ../Game", error="invalid_argument")
        self.cli("project create Game")
        self.cli("project create Game", error="conflict")
        self.assertEqual(self.cli("project list")["projects"], ["Game"])
        self.cli("scene create Game Main")
        self.cli("scene create Game Main", error="conflict")
        path = self.root / "Game" / "Main.scene"
        baseline = path.read_bytes()
        scene = self.cli("scene inspect Game Main", writable=False)
        args = {
            "revision": scene["revision"],
            "operations": [
                {"op": "create", "name": "Player"},
                {"op": "create", "name": "Camera", "kind": "Camera"},
            ],
        }
        self.assertEqual(self.cli("scene edit Game Main --dry-run", args)["total"], 2)
        self.assertEqual(path.read_bytes(), baseline)
        result = self.cli("scene edit Game Main", args)
        self.cli("scene edit Game Main", args, error="conflict")
        player, camera = result["affectedIds"]
        saved = path.read_bytes()
        edit = {
            "revision": result["revision"],
            "operations": [
                {"op": "position", "id": player, "value": [1, 2, 3]},
                {"op": "add", "id": player, "component": "Light"},
                {"op": "parent", "id": camera, "parent": player},
                {"op": "parent", "id": player, "parent": camera},
            ],
        }
        self.cli("scene edit Game Main", edit, error="edit_failed")
        self.assertEqual(path.read_bytes(), saved)
        edit["operations"].pop()
        changed = self.cli("scene edit Game Main", edit)
        inspected = self.cli("scene inspect Game Main")
        self.assertEqual(changed["revision"], inspected["revision"])
        self.assertEqual(inspected["entities"][0]["position"], [1, 2, 3])
        self.assertIn("Light", inspected["entities"][0]["components"])
        self.cli(
            "scene undo Game Main", {"revision": result["revision"]}, error="conflict"
        )
        self.cli("scene undo Game Main", {"revision": changed["revision"]})
        self.assertEqual(saved, path.read_bytes())
        self.assertEqual(self.cli("project validate Game")["scenes"], ["Main"])
        path.write_bytes(b"corrupt")
        self.cli("project validate Game", error="invalid_scene")

    def test_boundaries(self):
        self.cli("project create Game")
        self.cli("scene create Game Main")
        scene = self.cli("scene inspect Game Main")
        self.cli(
            "entity create Game Main",
            {"name": "bad\nname", "revision": scene["revision"]},
            error="invalid_argument",
        )
        self.cli("scene inspect Game Main", {"limit": True}, error="invalid_argument")
        self.cli("scene inspect Game Main", {"root": "/tmp"}, error="invalid_argument")
        try:
            (self.root / "Game" / "Other.scene").symlink_to(
                self.root / "Game" / "Main.scene"
            )
        except OSError:
            self.skipTest("Creating symlinks requires platform permission")
        self.cli("scene inspect Game Other", error="unsafe_path")

    def test_player_requires_launcher_configuration(self):
        names = {tool["name"] for tool in self.cli("commands")["tools"]}
        self.assertTrue(names.isdisjoint({"player_capture", "profiler_gpu"}))
        self.cli("player capture", error="player_disabled")
        self.cli("profiler gpu", {"frames": 0}, error="invalid_argument")
        self.cli("player capture", {"package": "Game"}, error="invalid_argument")
        self.cli("profiler gpu", {"backend": "shell"}, error="invalid_argument")

    def test_gameplay_source(self):
        self.cli("project create Game")
        revision = self.cli("scene create Game Main")["revision"]
        entity = self.cli(
            "entity create Game Main", {"revision": revision, "name": "Actor"}
        )
        scene = {"revision": entity["revision"]}
        rules = [{"device": 1, "control": 71, "velocity": [1, 0, 0]}]
        create = {**scene, "rules": rules}
        self.cli("project build Game Main", scene, writable=False, error="read_only")
        self.cli("gameplay create Game Main", create, writable=False, error="read_only")
        self.cli("gameplay create Game Main --dry-run", create)
        self.assertFalse(
            self.cli("gameplay inspect Game Main", writable=False)["exists"]
        )
        self.cli(
            "gameplay create Game Main",
            dict(create, rules=[dict(rules[0], device=2)]),
            error="invalid_script",
        )
        saved = self.cli("gameplay create Game Main", create)
        self.assertEqual(saved["rules"], rules)
        self.cli("gameplay create Game Main", create, error="conflict")
        bind = {
            **scene,
            "scriptRevision": saved["scriptRevision"],
            "id": entity["affectedIds"][0],
        }
        bound = self.cli("gameplay bind Game Main", bind)
        self.assertEqual(bound["id"], bind["id"])
        self.cli("gameplay bind Game Main", bind, error="conflict")
        self.assertEqual(self.cli("gameplay inspect Game Main", writable=False), bound)
        self.assertEqual(
            self.cli("scene inspect Game Main")["revision"], scene["revision"]
        )

    def test_assets_and_play(self):
        self.cli("project create Game")
        start = self.cli("scene create Game Main")
        created = self.cli(
            "entity create Game Main",
            {"revision": start["revision"], "name": "Triangle"},
        )
        entity = created["affectedIds"][0]
        mesh = {
            "name": "Triangle",
            "vertices": [[-1, -1, 0], [1, -1, 0], [0, 1, 0]],
            "triangles": [[0, 1, 2]],
        }
        material = {"name": "Red", "baseColor": [1, 0, 0]}
        self.cli(
            "mesh create Game", dict(mesh, triangles=[[0, 1, 3]]), error="invalid_mesh"
        )
        self.cli("mesh create Game", mesh)
        self.cli("material create Game --dry-run", material)
        self.assertFalse((self.root / "Game/Content/Red.nmaterial").exists())
        self.cli("material create Game", material)
        self.cli("material create Game", material, error="conflict")
        scan = self.cli("asset scan Game", writable=False)
        self.assertEqual(scan["total"], 2)
        self.assertFalse(scan["persistent"])
        self.cli("asset import Game", writable=False, error="read_only")
        self.cli("asset import Game --dry-run")
        self.assertFalse(list((self.root / "Game/Content").glob("*.meta")))
        index = self.cli("asset import Game")
        self.assertTrue(index["persistent"])
        assets = {item["path"]: item["uuid"] for item in index["assets"]}
        self.assertEqual(self.cli("asset list Game", {"query": "Red"})["total"], 1)
        edits = [
            {"op": "mesh", "id": entity, "asset": assets["Triangle.obj"]},
            {"op": "material", "id": entity, "asset": assets["Red.nmaterial"]},
        ]
        original = (self.root / "Game/Main.scene").read_bytes()
        self.cli(
            "scene edit Game Main",
            {"revision": created["revision"], "operations": list(reversed(edits))},
            error="invalid_material",
        )
        self.assertEqual((self.root / "Game/Main.scene").read_bytes(), original)
        linked = self.cli(
            "scene edit Game Main",
            {"revision": created["revision"], "operations": edits},
        )
        saved = (self.root / "Game/Main.scene").read_bytes()
        deps = self.cli("scene dependencies Game Main", writable=False)
        self.assertEqual(
            deps["dependencies"],
            [
                {
                    "id": entity,
                    "mesh": assets["Triangle.obj"],
                    "material": assets["Red.nmaterial"],
                }
            ],
        )
        profile = self.cli("profiler memory Game Main", writable=False)
        self.assertGreater(profile["meshBytes"], 0)
        self.assertIn("hostResidentBytes", profile)
        image = self.cli("capture screenshot Game Main", writable=False)
        self.assertTrue(
            base64.b64decode(image["pngBase64"]).startswith(
                bytes.fromhex("89504e470d0a1a0a")
            )
        )
        # PNG has a single unfiltered RGB data chunk. Prove the material hit the center.
        raw = base64.b64decode(image["pngBase64"])
        self.assertEqual(raw[37:41], b"IDAT")
        rgb = zlib.decompress(raw[41 : 41 + int.from_bytes(raw[33:37], "big")])
        center = 128 * (256 * 3 + 1) + 1 + 128 * 3
        self.assertEqual(rgb[center : center + 3], bytes([255, 0, 0]))
        self.assertEqual((self.root / "Game/Main.scene").read_bytes(), saved)
        self.cli("runtime step Game Main", {"frames": 601}, error="invalid_argument")
        self.cli("scene undo Game Main", {"revision": linked["revision"]})
        self.assertEqual(self.cli("scene dependencies Game Main")["dependencies"], [])
        self.assertEqual(self.cli("asset list Game")["assets"], index["assets"])

    def test_physics(self):
        self.cli("project create Game")
        start = self.cli("scene create Game Main")
        created = self.cli(
            "entity create Game Main",
            {"revision": start["revision"], "name": "Falling"},
        )
        entity = created["affectedIds"][0]
        body = {"revision": created["revision"], "id": entity, "halfExtent": [0.5, 0.5]}
        if not PHYSICS:
            self.cli("physics box Game Main", body, error="unsupported")
            return
        result = self.cli("physics box Game Main", body)
        self.assertIn("Body2D", result["entities"][0]["components"])
        self.assertEqual(result["entities"][0]["body2D"]["halfExtent"], [0.5, 0.5])
        ray = self.cli(
            "physics raycast Game Main",
            {"origin": [-2, 0], "end": [2, 0]},
            writable=False,
        )
        self.assertEqual(ray["hits"][0]["id"], entity)
        stepped = self.cli("runtime step Game Main", {"frames": 30}, writable=False)
        self.assertLess(stepped["poses"][0]["position"][1], -0.5)
        requests = [
            ("runtime_start", {"project": "Game", "scene": "Main"}),
            ("runtime_advance", {"frames": 10}),
            ("runtime_status", {}),
            ("runtime_advance", {"frames": 20}),
            ("runtime_profile", {}),
            ("runtime_stop", {}),
            ("runtime_status", {}),
        ]
        payload = "".join(
            json.dumps({"name": name, "arguments": args}) + "\n"
            for name, args in requests
        )
        stream = subprocess.run(
            self.base + ["session"],
            input=payload.encode(),
            capture_output=True,
            check=True,
            timeout=30,
        )
        replies = [json.loads(line) for line in stream.stdout.splitlines()]
        self.assertEqual(
            [reply["result"]["tick"] for reply in replies[:5]], [0, 10, 10, 30, 30]
        )
        self.assertEqual(replies[1]["result"]["poses"], replies[2]["result"]["poses"])
        self.assertAlmostEqual(
            replies[3]["result"]["poses"][0]["position"][1],
            stepped["poses"][0]["position"][1],
            places=4,
        )
        self.assertEqual(replies[4]["result"]["simulationFrames"], 20)
        self.assertTrue(replies[5]["result"]["stopped"])
        self.assertEqual(replies[6]["code"], "not_running")
        self.assertEqual(
            self.cli("scene inspect Game Main")["entities"][0]["position"], [0, 0, 0]
        )
        self.cli(
            "physics remove Game Main", {"id": entity, "revision": result["revision"]}
        )
        self.assertEqual(self.cli("runtime step Game Main", {"frames": 1})["bodies"], 0)

    def test_workspace_resources(self):
        self.cli("project create Game")
        self.cli("scene create Game Main")
        base = "nexora://workspace/"
        projects = base + "projects"
        scene = projects + "/Game/scenes/Main"
        path = self.root / "Game" / "Main.scene"
        before = path.read_bytes()

        def read(uri):
            return self.cli("resource read", {"uri": uri}, writable=False)

        listing = self.cli("resource list", writable=False)
        self.assertEqual(
            {entry["uri"] for entry in listing["resources"]},
            {projects, base + "commands"},
        )
        self.assertEqual(
            read(base + "commands")["tools"],
            self.cli("commands", writable=False)["tools"],
        )
        self.assertEqual(read(projects), {"projects": ["Game"]})
        self.assertEqual(
            read(projects + "/Game"), self.cli("project inspect Game", writable=False)
        )
        self.assertEqual(
            read(scene + "?limit=1&offset=0"),
            self.cli(
                "scene inspect Game Main", {"limit": 1, "offset": 0}, writable=False
            ),
        )
        self.assertEqual(
            read(scene + "/dependencies"),
            self.cli("scene dependencies Game Main", writable=False),
        )
        self.assertEqual(
            read(projects + "/Game/assets?offset=0"),
            self.cli("asset list Game", {"offset": 0}, writable=False),
        )
        for uri in (
            "file:///etc/passwd",
            projects + "/../Game",
            projects + "/%2e%2e",
            scene + "#x",
            scene + "?offset=-1",
            scene + "?limit=1&limit=2",
            scene + "?offset=4294967296",
            scene + "?limit=129",
            scene + "?dryRun=false",
            scene + "/dependencies?offset=0",
            projects + "/Game/build",
        ):
            self.cli("resource read", {"uri": uri}, error="invalid_argument")
        self.assertEqual(path.read_bytes(), before)

    def test_mcp_resources(self):
        self.cli("project create Game")
        self.cli("scene create Game Main")
        base = "nexora://workspace/projects"
        uri = base + "/Game/scenes/Main"
        template = base + "/{project}/scenes/{scene}{?offset,limit}"
        client = runpy.run_path(str(CLIENT))
        commands = client["Commands"](self.root, HOST)
        self.addCleanup(commands.close)
        session = client["Session"](commands)

        def request(method, **params):
            return session.request(
                {"jsonrpc": "2.0", "id": 1, "method": method, "params": params}
            )

        self.assertEqual(request("resources/list")["error"]["code"], -32002)
        init = request(
            "initialize",
            protocolVersion="2025-11-25",
            capabilities={},
            clientInfo={"name": "test", "version": "1"},
        )
        for feature in ("resources", "completions"):
            self.assertIn(feature, init["result"]["capabilities"])
        session.request({"jsonrpc": "2.0", "method": "notifications/initialized"})
        self.assertEqual(
            request("resources/list")["result"],
            self.cli("resource list", writable=False),
        )
        templates = request("resources/templates/list")["result"]
        self.assertEqual(templates, self.cli("resource templates", writable=False))
        self.assertIn(
            template, [item["uriTemplate"] for item in templates["resourceTemplates"]]
        )
        block = request("resources/read", uri=uri)["result"]["contents"][0]
        self.assertEqual((block["uri"], block["mimeType"]), (uri, "application/json"))
        self.assertEqual(
            json.loads(block["text"]),
            self.cli("scene inspect Game Main", writable=False),
        )
        self.assertEqual(
            request("resources/read", uri=base + "/Missing")["error"]["code"], -32002
        )
        self.assertEqual(
            request("resources/read", uri=uri + "?limit=0")["error"]["code"], -32602
        )
        self.assertEqual(
            request("resources/list", cursor="unknown")["error"]["code"], -32602
        )
        ref = {"type": "ref/resource", "uri": template}

        def complete(field, prefix, **context):
            return request(
                "completion/complete",
                ref=ref,
                argument={"name": field, "value": prefix},
                context={"arguments": context},
            )["result"]["completion"]

        self.assertEqual(complete("project", "Ga")["values"], ["Game"])
        self.assertEqual(complete("scene", "M")["values"], [])
        result = complete("scene", "M", project="Game")
        self.assertEqual(result, {"values": ["Main"], "total": 1, "hasMore": False})
        self.assertEqual(
            result,
            self.cli(
                "resource complete",
                {
                    "uriTemplate": template,
                    "argument": "scene",
                    "value": "M",
                    "project": "Game",
                },
                writable=False,
            ),
        )
        self.assertEqual(
            request(
                "completion/complete", ref=ref, argument={"name": "query", "value": ""}
            )["error"]["code"],
            -32602,
        )

    def test_completion_limit(self):
        client = runpy.run_path(str(CLIENT))
        commands = client["Commands"](self.root, HOST)
        self.addCleanup(commands.close)
        names = [f"Game{i:03}" for i in range(105)]
        report = {"ok": True, "result": {"projects": names + ["Other"]}}
        complete = commands.call
        with mock.patch.object(commands, "call", return_value=report) as lookup:
            result = complete(
                "resource_complete",
                {
                    "uriTemplate": "nexora://workspace/projects/{project}",
                    "argument": "project",
                    "value": "Game",
                },
            )
            lookup.assert_called_once_with("project_list", {})
        self.assertEqual(
            result["result"], {"values": names[:100], "total": 105, "hasMore": True}
        )

    def test_review_prompts(self):
        client = runpy.run_path(str(CLIENT))
        commands = client["Commands"](self.root, HOST)
        self.addCleanup(commands.close)
        session = client["Session"](commands)

        def request(method, **params):
            return session.request(
                {"jsonrpc": "2.0", "id": 1, "method": method, "params": params}
            )

        init = request(
            "initialize",
            protocolVersion="2025-06-18",
            capabilities={},
            clientInfo={"name": "test", "version": "1"},
        )
        self.assertIn("prompts", init["result"]["capabilities"])
        session.request({"jsonrpc": "2.0", "method": "notifications/initialized"})
        self.assertEqual(
            request("prompts/list")["result"], self.cli("prompt list", writable=False)
        )
        args = {"project": "Game", "scene": "Main"}
        with mock.patch.object(
            subprocess, "run", side_effect=AssertionError("Prompt invoked a host")
        ):
            prompt = request("prompts/get", name="scene_review", arguments=args)[
                "result"
            ]
        self.assertEqual(
            prompt,
            self.cli("prompt get", {"name": "scene_review", **args}, writable=False),
        )
        self.assertIn("scene_dependencies", prompt["messages"][0]["content"]["text"])
        for bad in (
            {"project": "Game"},
            args | {"name": "project_review"},
            args | {"scene": "../Main"},
        ):
            self.assertEqual(
                request("prompts/get", name="scene_review", arguments=bad)["error"][
                    "code"
                ],
                -32602,
            )
        self.cli("project create Game")
        ref = {"type": "ref/prompt", "name": "project_review"}
        result = request(
            "completion/complete", ref=ref, argument={"name": "project", "value": "G"}
        )
        self.assertEqual(result["result"]["completion"]["values"], ["Game"])
        self.assertEqual(
            request(
                "completion/complete", ref=ref, argument={"name": "scene", "value": ""}
            )["error"]["code"],
            -32602,
        )

    def test_mcp(self):
        def request(method, number, **params):
            return {"jsonrpc": "2.0", "method": method, "id": number, "params": params}

        messages = [
            request("tools/list", 0),
            request(
                "initialize",
                1,
                capabilities={},
                protocolVersion="2025-06-18",
                clientInfo={"name": "test", "version": "1"},
            ),
            {"jsonrpc": "2.0", "method": "notifications/initialized"},
            request("tools/list", 2),
            request(
                "tools/call", 3, name="project_create", arguments={"project": "Game"}
            ),
            request("tools/call", 4, name="project_list"),
            request(
                "tools/call",
                5,
                name="project_inspect",
                arguments={"project": "../Game"},
            ),
            request("ping", 6),
            request(
                "tools/call",
                7,
                name="scene_create",
                arguments={"project": "Game", "scene": "Main"},
            ),
            request(
                "tools/call",
                8,
                name="runtime_start",
                arguments={"project": "Game", "scene": "Main"},
            ),
            request("tools/call", 9, name="runtime_capture", arguments={}),
            request("tools/call", 10, name="runtime_stop", arguments={}),
        ]
        for writable in (False, True):
            options = self.base + (["--write"] if writable else [])
            payload = "".join(json.dumps(msg) + "\n" for msg in messages)
            run = subprocess.run(
                options + ["mcp"],
                input=payload.encode(),
                capture_output=True,
                check=True,
                timeout=30,
            )
            rows = [json.loads(line) for line in run.stdout.splitlines()]
            self.assertEqual([row["id"] for row in rows], list(range(11)))
            self.assertEqual(rows[0]["error"]["code"], -32002)
            self.assertIn("tools", rows[1]["result"]["capabilities"])
            self.assertEqual(
                rows[2]["result"]["tools"],
                self.cli("commands", writable=writable)["tools"],
            )
            listing = {tool["name"] for tool in rows[2]["result"]["tools"]}
            self.assertIn("component_inspect", listing)
            self.assertIn("preset_inspect", listing)
            self.assertIn("checkpoint_inspect", listing)
            self.assertNotIn("player_checkpoint_save", listing)
            self.assertNotIn("player_preset_save", listing)
            self.assertNotIn("ui_label", listing)
            self.assertNotIn("audio_play", listing)
            for operation in (
                "game_build",
                "asset_source",
                "asset_reimport",
                "prefab_create",
                "prefab_instantiate",
                "component_set",
            ):
                self.assertEqual(operation in listing, writable)
            if writable:
                self.assertFalse(rows[3]["result"]["isError"])
                self.assertFalse(rows[7]["result"]["isError"])
                self.assertFalse(rows[8]["result"]["isError"])
                self.assertEqual(
                    rows[9]["result"]["content"][1]["mimeType"], "image/png"
                )
                self.assertNotIn(
                    "pngBase64", rows[9]["result"]["structuredContent"]["result"]
                )
                self.assertFalse(rows[10]["result"]["isError"])
            else:
                self.assertIn("error", rows[3])
            projects = rows[4]["result"]["structuredContent"]["result"]["projects"]
            self.assertEqual(projects, ["Game"] if writable else [])
            self.assertTrue(rows[5]["result"]["isError"])
            self.assertEqual(rows[6]["result"], {})


if __name__ == "__main__":
    unittest.main()
