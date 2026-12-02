#!/usr/bin/env python3
"""Fixed, versioned production executors: raw import, CPU merged meshes and Slang SPIR-V."""

from __future__ import annotations

import hashlib
import json
import math
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import tempfile
import threading
import time

from NexoraTool import canonical_bytes


MAX_RESULT = 1024 * 1024
MAX_SOURCE = 1024 * 1024


def decode_json(data):
    def unique(pairs):
        result = {}
        for name, value in pairs:
            if name in result:
                raise ValueError("duplicate JSON field")
            result[name] = value
        return result
    def invalid(_):
        raise ValueError("non-finite JSON constant")
    return json.loads(data, object_pairs_hook=unique, parse_constant=invalid)


def bounded_process(command, *, data=None, cwd=None, timeout=2, output_limit=MAX_RESULT, combine_stderr=False):
    """Drain both pipes with fixed caps; kill/reap the owned child on overflow or deadline."""
    if sys.platform == "linux":
        command = [sys.executable, str(Path(__file__).resolve()), "_guarded", str(os.getpid()), *command]
    process = subprocess.Popen(command, cwd=cwd, stdin=subprocess.PIPE if data is not None else subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    overflow = threading.Event()
    outputs = [bytearray(), bytearray()]
    def read(pipe, target, limit):
        try:
            while block := pipe.read(4096):
                if len(target) + len(block) > limit:
                    overflow.set()
                    return
                target.extend(block)
        except OSError:
            overflow.set()
    def write():
        try:
            remaining = memoryview(data)
            while remaining:
                written = process.stdin.write(remaining)
                if not written:
                    raise OSError("short input write")
                remaining = remaining[written:]
        except OSError:
            pass
        finally:
            process.stdin.close()
    threads = [threading.Thread(target=read, args=(process.stdout, outputs[0], output_limit), daemon=True),
               threading.Thread(target=read, args=(process.stderr, outputs[1], 16384), daemon=True)]
    if data is not None:
        threads.append(threading.Thread(target=write, daemon=True))
    for thread in threads:
        thread.start()
    deadline = time.monotonic() + timeout
    failed = False
    try:
        while process.poll() is None:
            if overflow.is_set() or time.monotonic() >= deadline:
                failed = True
                process.kill()
                break
            try:
                process.wait(timeout=0.01)
            except subprocess.TimeoutExpired:
                pass
    finally:
        process.wait()
        for thread in threads:
            thread.join(timeout=1)
        process.stdout.close()
        process.stderr.close()
    if failed or overflow.is_set() or process.returncode or any(t.is_alive() for t in threads):
        raise RuntimeError("executor failed, exceeded its output bound or timed out")
    return bytes(outputs[0]) + (bytes(outputs[1]) if combine_stderr else b"")


def _vector(value, size, limit=1e9):
    if (not isinstance(value, list) or len(value) != size or
            any(type(v) not in (int, float) or abs(v) > limit or not math.isfinite(v) for v in value)):
        raise ValueError("invalid finite vector")
    return [float(v) for v in value]


def build_hlod(source, settings):
    """Merge finite position/normal triangle meshes, preserving materials and mirrored winding."""
    if not isinstance(settings, dict) or set(settings) - {"max_vertices", "max_indices"}:
        raise ValueError("unsupported mesh settings")
    max_vertices, max_indices = settings.get("max_vertices", 4096), settings.get("max_indices", 24576)
    if type(max_vertices) is not int or not 1 <= max_vertices <= 4096 or type(max_indices) is not int or not 3 <= max_indices <= 24576:
        raise ValueError("invalid mesh budget")
    if (not isinstance(source, dict) or set(source) != {"schema_version", "meshes"} or
            type(source["schema_version"]) is not int or source["schema_version"] != 1 or
            not isinstance(source["meshes"], list) or not 1 <= len(source["meshes"]) <= 128):
        raise ValueError("invalid mesh source")
    meshes, identities = [], set()
    for mesh in source["meshes"]:
        fields = {"id", "material", "positions", "normals", "indices"}
        if (not isinstance(mesh, dict) or not fields <= set(mesh) or set(mesh) - fields - {"transform"} or
                any(not isinstance(mesh[name], str) or not re.fullmatch(r"[A-Za-z0-9_.:-]{1,64}", mesh[name])
                    for name in ("id", "material")) or mesh["id"] in identities):
            raise ValueError("invalid mesh identity or attributes")
        identities.add(mesh["id"])
        if (not isinstance(mesh["positions"], list) or not mesh["positions"] or
                not isinstance(mesh["normals"], list) or len(mesh["normals"]) != len(mesh["positions"]) or
                not isinstance(mesh["indices"], list) or not mesh["indices"] or len(mesh["indices"]) % 3):
            raise ValueError("invalid mesh topology")
        meshes.append(mesh)
    if sum(len(m["positions"]) for m in meshes) > max_vertices or sum(len(m["indices"]) for m in meshes) > max_indices:
        raise ValueError("mesh budget exceeded")
    result = {"schema_version": 1, "representation": "merged-mesh", "positions": [], "normals": [],
              "indices": [], "submeshes": [], "sources": sorted(identities)}
    for mesh in sorted(meshes, key=lambda m: (m["material"], m["id"])):
        matrix = _vector(mesh.get("transform", [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]), 16, 1e6)
        if matrix[12:] != [0, 0, 0, 1]:
            raise ValueError("transform must be affine")
        a, b, c, d, e, f, g, h, i = (matrix[n] for n in (0, 1, 2, 4, 5, 6, 8, 9, 10))
        cofactors = [e*i-f*h, f*g-d*i, d*h-e*g, c*h-b*i, a*i-c*g, b*g-a*h,
                     b*f-c*e, c*d-a*f, a*e-b*d]
        determinant = a*cofactors[0] + b*cofactors[1] + c*cofactors[2]
        if abs(determinant) < 1e-12:
            raise ValueError("singular mesh transform")
        base = len(result["positions"])
        for position, normal in zip(mesh["positions"], mesh["normals"]):
            point, normal = _vector(position, 3), _vector(normal, 3)
            result["positions"].append([sum(matrix[row*4+k] * point[k] for k in range(3)) + matrix[row*4+3]
                                         for row in range(3)])
            transformed = [sum(cofactors[row*3+k] * normal[k] for k in range(3)) / determinant for row in range(3)]
            length = math.sqrt(sum(v*v for v in transformed))
            if not math.isfinite(length) or length < 1e-30:
                raise ValueError("invalid normal")
            result["normals"].append([v / length for v in transformed])
        if not result["submeshes"] or result["submeshes"][-1]["material"] != mesh["material"]:
            result["submeshes"].append({"material": mesh["material"], "first_index": len(result["indices"]), "index_count": 0})
        for start in range(0, len(mesh["indices"]), 3):
            triangle = mesh["indices"][start:start+3]
            if any(type(index) is not int or not 0 <= index < len(mesh["positions"]) for index in triangle) or len(set(triangle)) != 3:
                raise ValueError("invalid triangle index")
            if determinant < 0:
                triangle = [triangle[0], triangle[2], triangle[1]]
            points = [result["positions"][base+index] for index in triangle]
            u, v = ([points[n][k]-points[0][k] for k in range(3)] for n in (1, 2))
            cross = [u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2], u[0]*v[1]-u[1]*v[0]]
            if sum(component*component for component in cross) <= 1e-24:
                raise ValueError("degenerate triangle")
            result["indices"].extend(base+index for index in triangle)
            result["submeshes"][-1]["index_count"] += 3
    result["bounds"] = {"min": [min(v[k] for v in result["positions"]) for k in range(3)],
                        "max": [max(v[k] for v in result["positions"]) for k in range(3)]}
    return result


def builtin_version():
    digest = hashlib.sha256()
    for path in (Path(__file__), Path(__file__).with_name("NexoraTool.py")):
        digest.update(path.read_bytes())
    digest.update(f"{platform.system()}:{platform.machine()}:{sys.implementation.cache_tag}".encode())
    return "1-" + digest.hexdigest()


class SlangCompiler:
    def __init__(self, executable):
        self.executable = Path(executable).resolve(strict=True)
        version = bounded_process([str(self.executable), "-v"], output_limit=4096, combine_stderr=True).decode().strip()
        if not re.fullmatch(r"[0-9]{4}\.[0-9]+(?:\.[0-9]+)?", version):
            raise ValueError("unsupported compiler version response")
        root = self.executable.parent.parent
        files = {self.executable}
        for directory in (self.executable.parent, root / "lib"):
            for pattern in ("*slang*", "*Slang*"):
                for path in directory.glob(pattern):
                    if path.is_file():
                        files.add(path)
                    elif path.is_dir():
                        files.update(p for p in path.rglob("*") if p.is_file())
        self.files = sorted(files, key=lambda p: str(p.relative_to(root)))
        if not any(any(extension in p.name.lower() for extension in (".so", ".dll", ".dylib")) for p in self.files):
            raise ValueError("compiler requires the supported Slang SDK runtime layout")
        digest = hashlib.sha256(f"{version}:{platform.system()}:{platform.machine()}".encode())
        for path in self.files:
            digest.update(str(path.relative_to(root)).replace("\\", "/").encode())
            with path.open("rb") as stream:
                while block := stream.read(65536):
                    digest.update(block)
        digest.update(Path(__file__).read_bytes())
        self.version = version + "-" + digest.hexdigest()
        self.snapshot = [(p.stat().st_size, p.stat().st_mtime_ns) for p in self.files]

    def compile(self, source, settings):
        if [(p.stat().st_size, p.stat().st_mtime_ns) for p in self.files] != self.snapshot:
            raise RuntimeError("compiler SDK changed during worker lifetime")
        text = source.decode("utf-8")
        if re.search(r"#|\b(?:import|include|__include|__FILE__|__DATE__|__TIME__|__TIMESTAMP__)\b", text):
            raise ValueError("shader profile requires self-contained source")
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "shader.slang"
            path.write_bytes(source)
            artifact = bounded_process([str(self.executable), "shader.slang", "-entry", settings["entry"],
                "-stage", "compute", "-target", "spirv", "-profile", "sm_6_0", "-emit-spirv-directly", "-g0", "-o", "-"],
                cwd=directory, timeout=10)
        if len(artifact) < 20 or len(artifact) % 4 or artifact[:4] != bytes.fromhex("03022307"):
            raise RuntimeError("compiler did not produce SPIR-V")
        return artifact


class ExecutorRegistry:
    def __init__(self, slangc=None):
        self.slang = SlangCompiler(slangc) if slangc is not None else None
        self.identities = [("cook", "raw", "1"), ("hlod", "mesh-merge", builtin_version())]
        if self.slang is not None:
            self.identities.append(("shader", "slang", self.slang.version))

    def capabilities(self):
        return [dict(zip(("kind", "tool", "tool_version"), identity)) for identity in self.identities]

    def accepts(self, job):
        return (job["kind"], job["tool"], job["tool_version"]) in self.identities

    def validate_settings(self, job):
        settings = job["settings"]
        if job["kind"] == "shader":
            if (set(settings) != {"entry", "target", "stage", "profile"} or
                    not isinstance(settings["entry"], str) or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]{0,63}", settings["entry"]) or
                    (settings["target"], settings["stage"], settings["profile"]) != ("spirv", "compute", "sm_6_0")):
                raise ValueError("unsupported shader settings")
        elif job["kind"] == "hlod":
            if set(settings) - {"max_vertices", "max_indices"}:
                raise ValueError("unsupported mesh settings")
            for name, maximum in (("max_vertices", 4096), ("max_indices", 24576)):
                value = settings.get(name, maximum)
                if type(value) is not int or not (3 if name == "max_indices" else 1) <= value <= maximum:
                    raise ValueError("invalid mesh budget")

    def execute(self, job, source):
        if not self.accepts(job) or len(source) > MAX_SOURCE:
            raise ValueError("unsupported executor or source")
        self.validate_settings(job)
        if job["kind"] == "shader":
            return self.slang.compile(source, job["settings"])
        command = ([sys.executable, str(Path(__file__).with_name("NexoraTool.py")), "_worker"]
                   if job["kind"] == "cook" else [sys.executable, str(Path(__file__)), "hlod"])
        output = bounded_process(command, data=canonical_bytes({"source_hex": source.hex(), "settings": job["settings"]}),
                                 output_limit=MAX_RESULT*2 + 1024)
        artifact = bytes.fromhex(decode_json(output)["artifact_hex"])
        if len(artifact) > MAX_RESULT:
            raise ValueError("artifact budget exceeded")
        return artifact


if __name__ == "__main__":
    try:
        if sys.platform == "linux" and len(sys.argv) > 3 and sys.argv[1] == "_guarded":
            import ctypes
            import signal
            parent = int(sys.argv[2])
            libc = ctypes.CDLL(None, use_errno=True)
            libc.prctl.argtypes = [ctypes.c_int, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_ulong]
            if os.getppid() != parent or libc.prctl(1, signal.SIGKILL, 0, 0, 0) != 0 or os.getppid() != parent:
                raise SystemExit(2)
            os.execv(sys.argv[3], sys.argv[3:])
        if sys.argv[1:] != ["hlod"]:
            raise ValueError("unsupported builtin executor")
        request = decode_json(sys.stdin.buffer.read(MAX_SOURCE*2 + 32768))
        source = bytes.fromhex(request["source_hex"])
        if len(source) > MAX_SOURCE:
            raise ValueError("source budget exceeded")
        print(json.dumps({"artifact_hex": canonical_bytes(build_hlod(decode_json(source), request["settings"])).hex()}))
    except (ValueError, TypeError, KeyError, RecursionError):
        print("invalid HLOD build input", file=sys.stderr)
        raise SystemExit(2)
