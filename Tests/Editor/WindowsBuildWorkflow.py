"""Real Windows Editor controls, script builds, direct GUI game launch and rollback."""
import argparse
import ctypes as C
from ctypes import wintypes as W
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
from WindowsBuildEvidence import capture as capture_build_evidence

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "EditorImGui"))
from PackagedPlayProject import write_fixture
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "Tools/Editor"))
from PackageWindowsEditor import require_gui_subsystem


def require(value, message):
    if not value:
        raise RuntimeError(message)


def hashes(directory, exclude_editor=False):
    return {str(p.relative_to(directory)): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in directory.rglob("*") if p.is_file() and
            (not exclude_editor or ".nexora" not in p.relative_to(directory).parts)}


class Native:
    def __init__(self):
        self.events = []
        self.user = C.WinDLL("user32", use_last_error=True)
        self.kernel = C.WinDLL("kernel32", use_last_error=True)
        self.user.SetThreadDpiAwarenessContext.argtypes = [W.HANDLE]
        self.user.SetThreadDpiAwarenessContext(C.c_void_p(-4))
        self.user.GetWindowThreadProcessId.argtypes = [W.HWND, C.POINTER(W.DWORD)]
        self.user.GetWindowThreadProcessId.restype = W.DWORD
        self.user.GetWindowTextW.argtypes = [W.HWND, W.LPWSTR, C.c_int]
        self.user.GetClassNameW.argtypes = [W.HWND, W.LPWSTR, C.c_int]
        self.user.IsWindowVisible.argtypes = [W.HWND]
        self.callback = C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
        self.user.EnumWindows.argtypes = [self.callback, W.LPARAM]
        self.user.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
        self.user.SendMessageTimeoutW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM,
                                                W.UINT, W.UINT, C.POINTER(C.c_size_t)]
        self.user.SendMessageTimeoutW.restype = C.c_ssize_t
        self.user.GetClientRect.argtypes = [W.HWND, C.POINTER(W.RECT)]
        self.user.ClientToScreen.argtypes = [W.HWND, C.POINTER(W.POINT)]
        self.user.SetCursorPos.argtypes = [C.c_int, C.c_int]
        self.user.GetCursorPos.argtypes = [C.POINTER(W.POINT)]
        self.user.SetForegroundWindow.argtypes = [W.HWND]
        self.user.AttachThreadInput.argtypes = [W.DWORD, W.DWORD, W.BOOL]
        self.user.AttachThreadInput.restype = W.BOOL
        self.user.PeekMessageW.argtypes = [C.POINTER(W.MSG), W.HWND, W.UINT, W.UINT, W.UINT]
        self.user.GetForegroundWindow.restype = W.HWND
        self.user.GetDpiForWindow.argtypes = [W.HWND]
        self.user.GetDpiForWindow.restype = W.UINT
        self.user.SetFocus.argtypes = [W.HWND]
        self.user.GetThreadDesktop.argtypes = [W.DWORD]
        self.user.GetThreadDesktop.restype = W.HANDLE
        self.user.OpenInputDesktop.argtypes = [W.DWORD, W.BOOL, W.DWORD]
        self.user.OpenInputDesktop.restype = W.HANDLE
        self.user.GetUserObjectInformationW.argtypes = [W.HANDLE, C.c_int, W.LPVOID, W.DWORD,
                                                       C.POINTER(W.DWORD)]
        self.user.CloseDesktop.argtypes = [W.HANDLE]
        self.kernel.GetCurrentThreadId.restype = W.DWORD
        class GuiInfo(C.Structure):
            _fields_ = [("size", W.DWORD), ("flags", W.DWORD), ("active", W.HWND),
                        ("focus", W.HWND), ("capture", W.HWND), ("menu", W.HWND),
                        ("move", W.HWND), ("caret", W.HWND), ("caret_rect", W.RECT)]
        self.GuiInfo = GuiInfo
        self.user.GetGUIThreadInfo.argtypes = [W.DWORD, C.POINTER(GuiInfo)]
        self.kernel.CreateToolhelp32Snapshot.argtypes = [W.DWORD, W.DWORD]
        self.kernel.CreateToolhelp32Snapshot.restype = W.HANDLE
        self.kernel.CloseHandle.argtypes = [W.HANDLE]

        class Entry(C.Structure):
            _fields_ = [("size", W.DWORD), ("usage", W.DWORD), ("pid", W.DWORD),
                        ("heap", C.c_size_t), ("module", W.DWORD), ("threads", W.DWORD),
                        ("parent", W.DWORD), ("priority", W.LONG), ("flags", W.DWORD),
                        ("executable", W.WCHAR * 260)]
        self.Entry = Entry
        for name in ("Process32FirstW", "Process32NextW"):
            getattr(self.kernel, name).argtypes = [W.HANDLE, C.POINTER(Entry)]

    def require_interactive_desktop(self):
        def name(handle):
            value, size = C.create_unicode_buffer(256), W.DWORD()
            require(handle and self.user.GetUserObjectInformationW(
                handle, 2, value, C.sizeof(value), C.byref(size)), "Cannot inspect native GUI desktop")
            return value.value
        active = self.user.OpenInputDesktop(0, False, 1)
        require(active, "Native GUI gate requires an accessible interactive input desktop")
        try:
            thread_name = name(self.user.GetThreadDesktop(self.kernel.GetCurrentThreadId()))
            input_name = name(active)
            require(thread_name == input_name,
                    "Native DX12 gate cannot present on an isolated desktop: " + thread_name +
                    "; input desktop is " + input_name)
            return {"thread": thread_name, "input": input_name}
        finally:
            self.user.CloseDesktop(active)

    def windows(self, pid):
        found = []
        @self.callback
        def visit(hwnd, _):
            owner = W.DWORD()
            self.user.GetWindowThreadProcessId(hwnd, C.byref(owner))
            if owner.value == pid and self.user.IsWindowVisible(hwnd):
                title, cls = C.create_unicode_buffer(256), C.create_unicode_buffer(256)
                self.user.GetWindowTextW(hwnd, title, 256)
                self.user.GetClassNameW(hwnd, cls, 256)
                found.append({"hwnd": int(hwnd), "title": title.value, "class": cls.value})
            return True
        require(self.user.EnumWindows(visit, 0), "EnumWindows failed")
        return found

    def processes(self):
        snapshot = self.kernel.CreateToolhelp32Snapshot(2, 0)
        require(snapshot != C.c_void_p(-1).value, "Process snapshot failed")
        try:
            entry = self.Entry()
            entry.size = C.sizeof(entry)
            result = []
            available = self.kernel.Process32FirstW(snapshot, C.byref(entry))
            require(available, "Process snapshot was not readable")
            while available:
                result.append({"pid": entry.pid, "parent": entry.parent, "name": entry.executable})
                available = self.kernel.Process32NextW(snapshot, C.byref(entry))
            require(C.get_last_error() == 18, "Process enumeration was incomplete")
            return result
        finally:
            self.kernel.CloseHandle(snapshot)

    def descendants(self, pid):
        processes, owners, result = self.processes(), {pid}, []
        while True:
            added = [p for p in processes if p["parent"] in owners and p["pid"] not in owners]
            if not added:
                return result
            result += added
            owners.update(p["pid"] for p in added)

    def responsive(self, hwnd):
        result = C.c_size_t()
        return bool(self.user.SendMessageTimeoutW(hwnd, 0, 0, 0, 2, 500, C.byref(result)))

    def record(self, kind, **values):
        self.events.append({"sequence": len(self.events), "time": time.monotonic(),
                            "kind": kind, **values})

    def observe(self, hwnd):
        foreground = self.user.GetForegroundWindow()
        owner = W.DWORD()
        if foreground:
            self.user.GetWindowThreadProcessId(foreground, C.byref(owner))
        result = {"hwnd": int(hwnd or 0), "foreground": int(foreground or 0),
                  "foreground_pid": owner.value}
        if hwnd:
            rect, origin = W.RECT(), W.POINT(0, 0)
            if self.user.GetClientRect(hwnd, C.byref(rect)):
                result["client_rect"] = [rect.left, rect.top, rect.right, rect.bottom]
            if self.user.ClientToScreen(hwnd, C.byref(origin)):
                result["screen_origin"] = [origin.x, origin.y]
            result["dpi"] = int(self.user.GetDpiForWindow(hwnd))
            cursor = W.POINT()
            if self.user.GetCursorPos(C.byref(cursor)):
                result["cursor_screen"] = [cursor.x, cursor.y]
            thread = self.user.GetWindowThreadProcessId(hwnd, C.byref(owner))
            gui = self.GuiInfo()
            gui.size = C.sizeof(gui)
            if thread and self.user.GetGUIThreadInfo(thread, C.byref(gui)):
                result["gui_thread"] = {key: int(getattr(gui, key) or 0)
                                        for key in ("flags", "active", "focus", "capture", "menu", "caret")}
        return result

    def post(self, hwnd, message, wparam=0, lparam=0):
        posted = bool(self.user.PostMessageW(hwnd, message, wparam, lparam))
        error = C.get_last_error() if not posted else 0
        self.record("post", hwnd=int(hwnd or 0), message=message, wparam=wparam, lparam=lparam,
                    posted=posted, error=error)
        require(posted, "Native input post failed")

    def click(self, hwnd, x, y, acknowledge=None, deadline=None):
        deadline = time.monotonic() + 10 if deadline is None else deadline
        def observed(predicate, message):
            if acknowledge is None:
                return
            while time.monotonic() < deadline:
                if predicate(acknowledge()):
                    return
                time.sleep(.01)
            raise RuntimeError(message)
        rect = W.RECT()
        self.user.GetClientRect(hwnd, C.byref(rect))
        require(0 <= x < rect.right and 0 <= y < rect.bottom, "Control outside Editor client")
        self.record("click_begin", x=x, y=y, window=self.observe(hwnd))
        foreground_window = self.user.GetForegroundWindow()
        if foreground_window != hwnd:
            # The launched game can own Windows' foreground lock. Attach native input
            # queues only for the activation request; never forge a focus observation.
            message = W.MSG()
            self.user.PeekMessageW(C.byref(message), None, 0, 0, 0)
            current = self.kernel.GetCurrentThreadId()
            target = self.user.GetWindowThreadProcessId(hwnd, None)
            active = self.user.GetWindowThreadProcessId(foreground_window, None)
            attached = []
            try:
                for thread in dict.fromkeys((active, target)):
                    if thread and thread != current:
                        accepted = bool(self.user.AttachThreadInput(current, thread, True))
                        self.record("attach_input", source=current, target=thread, accepted=accepted)
                        require(accepted, "Cannot attach the native activation input queue")
                        attached.append(thread)
                accepted = bool(self.user.SetForegroundWindow(hwnd))
                self.user.SetFocus(hwnd)
                self.record("attached_foreground", hwnd=int(hwnd), accepted=accepted)
            finally:
                for thread in reversed(attached):
                    detached = bool(self.user.AttachThreadInput(current, thread, False))
                    self.record("detach_input", source=current, target=thread, accepted=detached)
                    require(detached, "Cannot detach the native activation input queue")
        else:
            accepted = bool(self.user.SetForegroundWindow(hwnd))
            self.record("set_foreground", hwnd=int(hwnd), accepted=accepted)
        # A successful activation request can precede the Editor's focus event/frame.
        # Observe delivery before the single click, then acknowledge each mouse phase.
        observed(lambda state: self.user.GetForegroundWindow() == hwnd and
                 state.get("focused") == "1" and state.get("down") == "0",
                 "Editor did not observe native focus before click")
        # Native backends also poll the OS cursor after activation. Keep that position
        # consistent with the owned HWND message instead of racing a stale screen point.
        screen = W.POINT(x, y)
        require(self.user.ClientToScreen(hwnd, C.byref(screen)), "Cannot locate native pointer target")
        moved = bool(self.user.SetCursorPos(screen.x, screen.y))
        self.record("set_cursor", hwnd=int(hwnd), client=[x, y], screen=[screen.x, screen.y],
                    accepted=moved, window=self.observe(hwnd))
        require(moved, "Cannot move the native OS cursor")
        self.post(hwnd, 0x200, 0, (y << 16) | x)
        observed(lambda state: len(state.get("pointer", "").split(",")) == 2 and
                 all(abs(float(value) - expected) < 1 for value, expected in
                     zip(state["pointer"].split(","), (x, y))),
                 "Editor did not observe the native pointer position")
        self.post(hwnd, 0x201, 1, (y << 16) | x)
        try:
            if acknowledge is None:
                time.sleep(.08)
            else:
                observed(lambda state: state.get("down") == "1",
                         "Editor did not observe the single native mouse press")
        finally:
            self.post(hwnd, 0x202, 0, (y << 16) | x)
        observed(lambda state: state.get("down") == "0",
                 "Editor did not observe native mouse release")
        self.last_click = (hwnd, x, y)
        self.record("click_end", x=x, y=y, window=self.observe(hwnd))

    def replace_text(self, hwnd, text, acknowledge):
        # Triple-click selects the single InputText line through the real widget. Send all
        # characters to that owned HWND; do not inject global keyboard input into another app.
        require(self.last_click[0] == hwnd, "No native field click to replace")
        self.record("replace_text_begin", text=text, window=self.observe(hwnd))
        # Keep one bounded gesture; each phase must reach the owning Editor frame
        # before typing. A posted message alone does not prove widget delivery.
        deadline = time.monotonic() + 10
        time.sleep(.35)
        for _ in range(3):
            self.click(*self.last_click, acknowledge=acknowledge, deadline=deadline)
            time.sleep(.04)
        time.sleep(.1)
        encoded = text.encode("utf-16-le")
        for index in range(0, len(encoded), 2):
            self.post(hwnd, 0x102, int.from_bytes(encoded[index:index + 2], "little"))
        time.sleep(.2)
        self.record("replace_text_end", text=text, window=self.observe(hwnd))


class Editor:
    def __init__(self, native, executable, project, evidence, label, environment):
        self.native, self.project, self.evidence = native, project, evidence
        self.log_path = evidence / (label + ".stderr.log")
        self.stdout = (evidence / (label + ".stdout.log")).open("wb")
        self.stderr = self.log_path.open("wb")
        self.process = subprocess.Popen([str(executable), "--project=" + str(project), "--graphical",
            "--recent-projects=" + str(project / ".nexora/recent.json")], cwd=project,
            env=environment, stdout=self.stdout, stderr=self.stderr, creationflags=0)
        self.hwnd = None
        self.inputs = []
        try:
            self.wait(lambda: self.main_window(), 45, "Editor main window missing")
        except BaseException:
            try:
                self.abort()
            except Exception as error:
                print("Startup diagnostic/drain error:", error, file=sys.stderr)
            raise

    def log(self):
        return self.log_path.read_text(encoding="utf-8", errors="replace")

    def main_window(self):
        found = [w for w in self.native.windows(self.process.pid)
                 if w["class"] == "Nexora.Window" and w["title"] == "Nexora Editor"]
        if len(found) == 1 and self.native.responsive(found[0]["hwnd"]):
            self.hwnd = found[0]["hwnd"]
            return True
        return False

    def state(self):
        records = re.findall(r"^game build ui (.*)$", self.log(), re.M)
        return dict(field.split("=", 1) for field in records[-1].split()) if records else {}

    def wait(self, predicate, seconds, message):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if predicate():
                return
            require(self.process.poll() is None, self.log())
            if self.hwnd and self.state().get("busy") == "1" and self.state().get("phase") == "4":
                require(self.native.responsive(self.hwnd), "Editor stopped responding during background compilation")
            time.sleep(.05)
        raise RuntimeError(message + "\n" + self.log()[-6000:])

    def click(self, control):
        deadline = time.monotonic() + 10
        key = "p" + str(control)
        self.wait(lambda: key in self.state(), max(0, deadline - time.monotonic()),
                  "Build control missing: " + key)
        point = self.state()[key]
        time.sleep(.15)
        require(self.state().get(key) == point, "Build control geometry was not stable")
        x, y = [round(float(v)) for v in point.split(",")]
        self.inputs.append({"control": control, "point": [x, y], "time": time.monotonic(),
                            "ui": self.state(), "window": self.native.observe(self.hwnd)})
        self.native.click(self.hwnd, x, y, acknowledge=self.state, deadline=deadline)
        time.sleep(.2)

    def open_settings(self):
        self.click(0)
        self.click(1)

    def build(self, run=False):
        before = len(re.findall(r"^game build result:", self.log(), re.M))
        self.click(15 if run else 13)
        return before

    def result(self, before, expected, seconds=150):
        def completed():
            results = re.findall(r"^game build result: (.*)$", self.log(), re.M)
            return len(results) > before and self.state().get("busy") == "0"
        self.wait(completed, seconds, "Build did not finish")
        result = re.findall(r"^game build result: (.*)$", self.log(), re.M)[-1]
        require((result == "published") == expected, "Unexpected Build result: " + result)
        require(self.native.responsive(self.hwnd), "Editor became unresponsive")
        return result

    def close(self):
        self.capture("before-close")
        if self.process.poll() is None:
            self.native.post(self.hwnd, 0x10)
            require(self.process.wait(timeout=15) == 0, "Editor close failed")
        self.stdout.close()
        self.stderr.close()

    def capture(self, phase):
        try:
            window = self.native.observe(self.hwnd)
        except Exception as error:
            window = {"observation_error": type(error).__name__, "detail": str(error)}
        result = capture_build_evidence(self.evidence, self.log_path.stem, self.project,
                                        self.log_path, self.inputs, self.native.events, window,
                                        phase, self.process.pid)
        self._captured = True
        return result

    def abort(self):
        try:
            if self.process.poll() is None or not getattr(self, "_captured", False):
                self.capture("before-abort")
        except Exception as error:
            print("Failure diagnostic capture error:", error, file=sys.stderr)
        finally:
            try:
                if self.process.poll() is None:
                    self.process.terminate()
                    self.process.wait(timeout=15)
            finally:
                self.stdout.close()
                self.stderr.close()


def verify_startup_stop(native, editor_path, project, evidence, environment, source, original,
                        wait_api):
    signature = b'pub fn start(self: *Self, context: *const nx.game.Context) !void {'
    require(original.count(signature) == 1, "Startup fixture callback is ambiguous")
    # Only the temporary published game blocks. SDK unit tests retain their ordinary path.
    # The entry marker comes from the real child output; no helper sets product run state.
    # Hold beyond both observation budgets so natural return cannot count as cancellation.
    held = (signature + b'\n            if (!@import("builtin").is_test) {\n'
            b'                const library = GetModuleHandleA("user32.dll") orelse return error.NoWindowLibrary;\n'
            b'                const address = GetProcAddress(library, "SetForegroundWindow") orelse return error.NoForegroundFunction;\n'
            b'                const foreground: *const fn (?*anyopaque) callconv(.winapi) i32 = @ptrCast(address);\n'
            b'                if (foreground(@ptrFromInt(startup_editor_window)) == 0) return error.ForegroundRejected;\n'
            b'                @import("std").debug.print("nexora startup-stop callback entered\\n", .{});\n'
            b'                Sleep(120000);\n'
            b'                @import("std").debug.print("nexora startup-stop callback returned\\n", .{});\n'
            b'            }\n')
    editor = None
    try:
        editor = Editor(native, editor_path, project, evidence, "startup-stop", environment)
        # Hand actual OS focus back before blocking the child UI thread. This case tests
        # process cancellation during startup; ready-state Stop separately covers the
        # foreground-game input-queue path, which must not attach to a sleeping UI thread.
        window_api = (f'\nconst startup_editor_window: usize = {editor.hwnd};\n'.encode() +
                      b'extern "kernel32" fn GetModuleHandleA([*:0]const u8) callconv(.winapi) ?*anyopaque;\n'
                      b'extern "kernel32" fn GetProcAddress(?*anyopaque, [*:0]const u8) callconv(.winapi) ?*const anyopaque;\n')
        source.write_bytes(original.replace(signature, held, 1) + wait_api + window_api)
        editor.open_settings()
        before = editor.build(run=True)
        editor.result(before, True)
        editor.wait(lambda: editor.state().get("running") == "1" and
                    editor.state().get("startup_callback_entered") == "1" and
                    editor.state().get("player_ready") == "0" and
                    editor.state().get("focused") == "1" and
                    native.user.GetForegroundWindow() == editor.hwnd,
                    45, "Published game did not enter its actual startup callback")
        observed = editor.state()
        children = native.descendants(editor.process.pid)
        require(len(children) == 1 and children[0]["name"] == "Game.exe",
                "Startup fixture did not launch the direct native Player")
        published = hashes(project / "Build/預覽 Game")
        started = time.monotonic()
        editor.click(14)
        editor.wait(lambda: editor.state().get("running") == "0" and
                    re.search(r"^game run result: exit=none phase=6\r?$", editor.log(), re.M),
                    max(0, 15 - (time.monotonic() - started)),
                    "Startup Stop did not cancel and drain within the original bound")
        seconds = time.monotonic() - started
        diagnostics = editor.log()
        require(seconds < 15 and not native.descendants(editor.process.pid),
                "Startup Stop retained its native process tree or exceeded its deadline")
        require("nexora startup-stop callback entered" in diagnostics and
                "nexora startup-stop callback returned" not in diagnostics and
                "player native ready:" not in diagnostics,
                "Startup Stop was not observed before callback return and two-frame readiness")
        require(hashes(project / "Build/預覽 Game") == published,
                "Stopping startup changed the published package")
        editor.close()
        editor = None
        return {"ui_before_stop": observed, "children_before_stop": children,
                "stop_seconds": seconds, "terminal_phase": "Cancelled",
                "published_hashes": published, "diagnostics": "startup-stop.stderr.diagnostics.json"}
    finally:
        source.write_bytes(original)
        if editor is not None:
            editor.abort()


def run(args):
    editor_path, evidence = Path(args.editor).resolve(), Path(args.evidence_dir).resolve()
    require_gui_subsystem(editor_path)
    evidence.mkdir(parents=True, exist_ok=True)
    project = Path(tempfile.mkdtemp(prefix="Nexora build UI ")).resolve()
    project = project / "開發 project"
    project.mkdir()
    owner = project.parent
    native, editor, passed = Native(), None, False
    desktop = native.require_interactive_desktop()
    environment = dict(os.environ, LOCALAPPDATA=str(owner / "User Data"),
                       NEXORA_PROJECT_GAME_BUILD_EVIDENCE="1", NEXORA_PLAYER_STARTUP_EVIDENCE="1")
    try:
        write_fixture(project)
        (project / "Scripts").mkdir()
        source = project / "Scripts/game.zig"
        original = Path(args.script_source).read_bytes()
        source.write_bytes(original)
        manifest = "Scripts/預覽 project.json"
        (project / manifest).write_text(json.dumps({"schema": 1, "module_name": "WorkflowGame",
                                                  "script": "game.zig"}), encoding="utf-8")
        editor = Editor(native, editor_path, project, evidence, "save-settings", environment)
        editor.open_settings()
        editor.click(11)
        editor.click(12)
        native.replace_text(editor.hwnd, manifest, acknowledge=editor.state)
        editor.click(10)
        native.replace_text(editor.hwnd, "Build/預覽 Game", acknowledge=editor.state)
        editor.click(5)
        def saved():
            # Poll while the owning UI save is in progress, including Windows sharing locks.
            try:
                value = json.loads((project / "project.build.json").read_text(encoding="utf-8"))
            except (FileNotFoundError, PermissionError, json.JSONDecodeError):
                return False
            return value.get("build") == {"mode": "script-project", "script_manifest": manifest,
                                          "output": "Build/預覽 Game"}
        editor.wait(saved, 10, "GUI did not persist script mode and Unicode paths")
        editor.close()
        saved_settings = (project / "project.build.json").read_bytes()
        saved_diagnostics = json.loads((evidence / "save-settings.stderr.diagnostics.json").read_text(encoding="utf-8"))
        expected_draft = {"mode": 1, "script_manifest": manifest, "output": "Build/預覽 Game"}
        observed = saved_diagnostics["observations"]
        require(any(row["value"]["draft"] == expected_draft and row["value"]["fields"] == expected_draft
                    for row in observed["drafts"]) and
                any(row.get("save") and row["settings"] == expected_draft for row in observed["requests"]) and
                any(row.get("save") and row.get("applied") and row["settings"] == expected_draft
                    for row in observed["results"]), "Owning draft/save observations missing")
        saved_snapshot = saved_diagnostics["saved_settings"]
        require(saved_snapshot["status"] == "copied" and not saved_snapshot["truncated"] and
                (evidence / saved_snapshot["evidence"]).read_bytes() == saved_settings and
                saved_diagnostics["native_events"] and saved_diagnostics["inputs"],
                "Saved configuration or native input diagnostics missing")
        editor = None
        baseline = hashes(project, exclude_editor=True)
        # Use the actual Windows wait API; std.Thread.sleep was removed in Zig 0.17.
        wait_api = b'\nextern "kernel32" fn Sleep(milliseconds: u32) callconv(.winapi) void;\n'
        startup_stop = verify_startup_stop(native, editor_path, project, evidence, environment,
                                          source, original, wait_api)
        editor = Editor(native, editor_path, project, evidence, "build-workflow", environment)
        editor.open_settings()
        before = editor.build(run=True)
        editor.result(before, True)
        output = project / "Build/預覽 Game"
        require((output / "Game.dll").is_file(), "GUI did not build the saved script project")
        receipt_line = re.search(r"^game build receipt: (.*)$", editor.log(), re.M)
        require(receipt_line, "GUI build did not expose an independent receipt")
        records = Path(json.loads(receipt_line.group(1)))
        require(records.is_dir() and not records.is_relative_to(project) and
                (records / "Publication.receipt").is_file(), "Build receipt overlaps authored project")
        require(not any((output / name).exists() for name in
                        ("Game.inventory", "Build.commands", "Build.sources", "Build.tools")),
                "Development records leaked into game output")
        require_gui_subsystem(output / "Game.exe")
        require(hashlib.sha256((output / "Game.exe").read_bytes()).digest() ==
                hashlib.sha256(Path(args.player).read_bytes()).digest(), "Game.exe is not the native Player")
        editor.wait(lambda: editor.state().get("running") == "1", 10, "Build & Run did not start")
        children = native.descendants(editor.process.pid)
        require(len(children) == 1 and children[0]["name"] == "Game.exe",
                "Game was not launched directly: " + str(children))
        game_pid = children[0]["pid"]
        game_window = None
        deadline = time.monotonic() + 45
        while time.monotonic() < deadline:
            own = native.windows(game_pid)
            require(len(own) <= 1 and all(w["class"] != "ConsoleWindowClass" for w in own),
                    "Game created extra windows or console: " + str(own))
            if (len(own) == 1 and native.responsive(own[0]["hwnd"]) and
                    editor.state().get("player_ready") == "1"):
                game_window = own[0]
                break
            time.sleep(.05)
        require(game_window, "Published game did not produce a responsive window with two presented frames")
        time.sleep(.7)
        require(not native.descendants(game_pid), "Published game created child processes")
        native.post(game_window["hwnd"], 0x10)
        editor.wait(lambda: editor.state().get("running") == "0", 15, "Game close did not drain")
        require("player GUI startup: console_attached=0" in editor.log() and
                "player native ready: presented_frames=2" in editor.log() and
                "game run result: exit=0" in editor.log(), "Direct GUI game did not complete native frames/close")
        require(not native.descendants(editor.process.pid), "Game close retained child processes")
        before = editor.build(run=True)
        editor.result(before, True)
        editor.wait(lambda: editor.state().get("running") == "1" and
                    editor.state().get("player_ready") == "1" and
                    any(p["name"] == "Game.exe" for p in native.descendants(editor.process.pid)),
                    15, "Repeated Build & Run did not present its launched game")
        stopped_game = native.descendants(editor.process.pid)
        editor.click(14)
        editor.wait(lambda: editor.state().get("running") == "0", 15, "Stop Game did not drain")
        require(not native.descendants(editor.process.pid), "Stop Game retained child processes")
        stable = hashes(output)
        source.write_bytes(original + b"\nthis_is_a_compile_error\n")
        before = editor.build()
        compiler_error = editor.result(before, False)
        require(int(editor.state().get("diagnostics", "0")) > 0 and hashes(output) == stable,
                "Compiler failure lost diagnostics or replaced the previous game")
        source.write_bytes(original + wait_api + b'test "stale build" { Sleep(1000); }\n')
        before = editor.build()
        editor.wait(lambda: editor.state().get("phase") == "4" and
                    any(p["name"].lower() in ("zig.exe", "ninja.exe")
                        for p in native.descendants(editor.process.pid)), 60, "No in-flight build for source change")
        source.write_bytes(original + b"\n// Newer source must not publish the older candidate.\n")
        stale = editor.result(before, False)
        require(("changed" in stale.lower() or "stale" in stale.lower()) and hashes(output) == stable,
                "Obsolete source snapshot replaced the successful game")
        source.write_bytes(original + wait_api + b'test "cancel build" { Sleep(30000); }\n')
        before = editor.build()
        editor.wait(lambda: editor.state().get("phase") == "4" and
                    any(p["name"].lower() in ("zig.exe", "ninja.exe")
                        for p in native.descendants(editor.process.pid)), 60, "No running compilation to cancel")
        cancelling = native.descendants(editor.process.pid)
        editor.click(14)
        cancelled = editor.result(before, False, 30)
        require(not native.descendants(editor.process.pid) and hashes(output) == stable,
                "Cancel retained processes or replaced the previous game")
        source.write_bytes(original)
        require((project / "project.build.json").read_bytes() == saved_settings,
                "Build rewrote the saved configuration")
        authored_after = {name: digest for name, digest in hashes(project, exclude_editor=True).items()
                          if Path(name).parts[0] != "Build"}
        require(authored_after == baseline, "Build changed the authored source tree")
        editor.close()
        editor = None
        # Exercise the actual failure cleanup path on an idle, fixture-owned Editor.
        # Capture must precede termination and deletion of its private project.
        editor = Editor(native, editor_path, project, evidence, "abort-evidence", environment)
        editor.open_settings()
        editor.abort()
        aborted_diagnostics = json.loads((evidence / "abort-evidence.stderr.diagnostics.json").read_text(encoding="utf-8"))
        require(aborted_diagnostics["phase"] == "before-abort" and
                aborted_diagnostics["observations"]["drafts"] and
                aborted_diagnostics["inputs"] and aborted_diagnostics["native_events"] and
                aborted_diagnostics["saved_settings"]["status"] == "copied" and
                (evidence / aborted_diagnostics["saved_settings"]["evidence"]).read_bytes() == saved_settings,
                "Native abort did not retain pre-termination fixture diagnostics")
        require(not native.descendants(editor.process.pid), "Diagnostic abort retained child processes")
        require({name: digest for name, digest in hashes(project, exclude_editor=True).items()
                 if Path(name).parts[0] != "Build"} == baseline,
                "Diagnostic abort changed the authored source tree")
        editor = None
        receipt = {"status": "PASS", "scope": "Windows native GUI, current host; not clean-host acceptance",
                   "desktop": desktop,
                   "saved_configuration": json.loads(saved_settings), "direct_game": game_window,
                   "game_pid": game_pid, "game_console_attached": False, "game_normal_exit": 0,
                   "compile_failure": compiler_error, "stale_source": stale, "cancelled": cancelled,
                   "startup_stop": startup_stop,
                   "stopped_game": stopped_game, "runtime_only": True,
                   "build_receipt": str(records / "Publication.receipt"),
                   "children_at_cancel": cancelling, "rollback_hashes": stable,
                   "authored_sources_unchanged": baseline, "editor_sha256": hashlib.sha256(editor_path.read_bytes()).hexdigest()}
        receipt["diagnostics"] = {"normal": "save-settings.stderr.diagnostics.json",
                                  "abort": "abort-evidence.stderr.diagnostics.json",
                                  "saved_sha256": saved_snapshot["captured_sha256"],
                                  "abort_before_termination": True,
                                  "input_records": saved_diagnostics["input_count"],
                                  "native_event_records": saved_diagnostics["native_event_count"]}
        (evidence / "receipt.json").write_text(json.dumps(receipt, ensure_ascii=False, indent=2), encoding="utf-8")
        print(json.dumps(receipt, ensure_ascii=True))
        passed = True
    finally:
        if editor is not None:
            editor.abort()
        if passed:
            require(owner.parent == Path(tempfile.gettempdir()).resolve() and
                    owner.name.startswith("Nexora build UI "), "Refusing unrelated cleanup")
            shutil.rmtree(owner)
        else:
            (evidence / "failed-project.txt").write_text(str(project), encoding="utf-8")
            print("Failed GUI project retained:", project, file=sys.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for name in ("editor", "player", "script-source", "evidence-dir"):
        parser.add_argument("--" + name, required=True)
    run(parser.parse_args())
