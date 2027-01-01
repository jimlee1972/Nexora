"""Static checks only. These tests never run the Windows toolchain."""
from pathlib import Path
import runpy
import re
import unittest

ROOT = Path(__file__).resolve().parents[3]
CHECK = runpy.run_path(str(ROOT / 'Tools/SDK/CheckMSVC.py'))
LITERAL = runpy.run_path(str(ROOT / 'Engine/Presentation/shaders/ShaderLiteral.py'))['shader_literal']


class MsvcTests(unittest.TestCase):
    def test_previous_failures(self):
        for sample in ('bool hit = false; a.heat[i] |= hit;',
                       'void draw(bool visible) { a.heat[i] |= visible; }',
                       'out.Put(v.loop | (v.paused << 1));',
                       'R"TAG(' + 'a'*16381 + ')TAG"'):
            self.assertTrue(list(CHECK['findings'](sample)))
        self.assertFalse(list(CHECK['findings']('bool hit = false; a.heat[i] |= unsigned(hit);')))

    def test_multibyte_long_lines(self):
        for source in ('a'*12000, '中'*16000, 'abc\n'*10000):
            chunks = re.findall(r'R"TEST\((.*?)\)TEST"', LITERAL(source, 'TEST'), re.S)
            self.assertEqual(''.join(chunks), source)
            self.assertTrue(all(len(chunk.encode()) <= 12000 for chunk in chunks))
        with self.assertRaises(ValueError):
            LITERAL(')TEST"', 'TEST')

    def test_source_tree(self):
        count, issues = CHECK['scan']()
        self.assertGreater(count, 0)
        self.assertFalse(issues, '\n'.join(issues))

    def test_failed_command_reports_each_diagnostic_once_and_stays_failed(self):
        import contextlib
        import io
        import subprocess
        import sys
        from unittest.mock import patch

        with patch.object(sys, 'path', [str(ROOT / 'Tools/SDK'), *sys.path]):
            runner = runpy.run_path(str(ROOT / 'Tools/SDK/BuildLocal.py'))['run']
        lines = ['a.cpp(3): warning C4805: mixed operands', 'b.h(4): error C2026: too long']
        log = io.StringIO()
        with patch.object(subprocess, 'Popen') as popen, contextlib.redirect_stdout(io.StringIO()):
            child = popen.return_value.__enter__.return_value
            child.stdout = [(line+'\n').encode() for line in lines + lines]
            child.wait.return_value = child.returncode = 2
            with self.assertRaises(subprocess.CalledProcessError) as failure:
                runner(['mock-command'], {}, log)
        self.assertEqual(failure.exception.returncode, 2)
        self.assertEqual(log.getvalue().split('MSVC diagnostics (unique):\n')[1].splitlines(), lines)
