"""Bounded, credential-redacted test postmortems; no worker execution or service mutation."""
from contextlib import closing
import json
import os
from pathlib import Path
import re
import sqlite3
import sys
import threading
import time

MAX_STREAM = 64 * 1024
MAX_REPORT = 256 * 1024
MAX_ROWS = 32
LEASE = re.compile(r'\b[0-9a-fA-F]{32}\b')


class FailureEvidence:
    def __init__(self, fixture, *, output=None, controlled=False):
        self.fixture_root = Path(fixture).resolve()
        base = output or os.environ.get('NEXORA_TEST_DISTRIBUTED_FAILURE_ROOT')
        base = Path(base) if base else Path.cwd() / 'artifacts/distributed-cook-worker-failure'
        self.directory = base / f'case-{time.time_ns()}-{os.getpid()}'
        self.controlled = controlled
        self._last_completed_worker = None
        self._last_stopped_service = None

    def _token(self):
        path = self.fixture_root / 'token'
        try:
            if path.is_symlink() or path.stat().st_size > 256:
                return None
            value = path.read_text(encoding='ascii').strip()
            return value if re.fullmatch(r'[0-9a-fA-F]{64}', value) else None
        except (OSError, UnicodeError):
            return None

    @staticmethod
    def _redact(text, token):
        return LEASE.sub('<redacted-lease>', text.replace(token, '<redacted-token>'))

    def _text(self, value, token, limit, *, extra_tokens=()):
        if token is None:
            return dict(available=False, reason='fixture token unavailable; stream omitted')
        if value is None:
            value = ''
        if not isinstance(value, (str, bytes)):
            return dict(available=False, reason='unexpected stream type')
        # Extra lookahead redacts a credential spanning the output truncation boundary.
        prefix = value[:limit + 512]
        if isinstance(prefix, bytes):
            prefix = prefix.decode('utf-8', errors='replace')
        if len(value) > limit + 512:
            # Never emit a partial hex credential at the observation-prefix boundary,
            # even if earlier redactions shortened the eventual output considerably.
            prefix = re.sub(r'[0-9a-fA-F]+$', '<truncated-hex>', prefix)
        prefix = self._redact(prefix, token)
        for secret in extra_tokens:
            prefix = prefix.replace(secret, '<redacted-token>')
        text = prefix.encode('utf-8', errors='replace')
        bounded = text[:limit].decode('utf-8', errors='ignore')
        # Control-character escaping must not overflow the whole JSON report either.
        escaped = False
        while len(json.dumps(bounded, ensure_ascii=False).encode('utf-8')) > limit + 2:
            bounded = bounded[:len(bounded) // 2]
            escaped = True
        return dict(available=True, text=bounded,
                    truncated=escaped or len(value) > limit or len(text) > limit)

    def _stream(self, value, token):
        return self._text(value, token, MAX_STREAM)

    def _queues(self, token):
        if token is None:
            return [dict(available=False, reason='fixture token unavailable; state omitted')]
        result = []
        for name in ('service', 'unit', 'quota', 'large', 'collision'):
            path = self.fixture_root / name / 'artifacts.sqlite3'
            if not path.exists():
                continue
            entry = dict(fixture=name)
            try:
                if path.is_symlink() or not path.resolve().is_relative_to(self.fixture_root):
                    raise ValueError('foreign fixture database')
                with closing(sqlite3.connect(path.resolve().as_uri() + '?mode=ro',
                                             uri=True, timeout=0.05)) as db:
                    db.execute('PRAGMA query_only=ON')
                    # Never retain request/payload/lease columns or raw database bytes.
                    rows = db.execute('SELECT id,state,attempt,worker,deadline,address,error '
                                      'FROM jobs ORDER BY id LIMIT ?', (MAX_ROWS + 1,)).fetchall()
                keys = ('id', 'state', 'attempt', 'worker', 'deadline', 'address', 'error')
                entry.update(rows=[dict(zip(keys, [self._text(v, token, 256)['text']
                                                  if isinstance(v, str) else v
                                                  if type(v) in (int, float, type(None))
                                                  else '<non-scalar>' for v in row]))
                                   for row in rows[:MAX_ROWS]], truncated=len(rows) > MAX_ROWS)
            except (OSError, ValueError, sqlite3.Error) as error:
                entry['snapshot_error_type'] = type(error).__name__
            result.append(entry)
        return result

    def _save(self, stage, error, **fields):
        temporary = None
        try:
            token = self._token()
            source = os.environ.get('GITHUB_SHA', '')
            report = dict(schema=1, scope='distributed cook acceptance failure postmortem',
                          stage=stage, exception_type=type(error).__name__,
                          controlled_negative=self.controlled, original_acceptance_replaced=False,
                          source_sha=source if re.fullmatch(r'[0-9a-f]{40}', source) else None,
                          run_id=os.environ.get('GITHUB_RUN_ID'),
                          run_attempt=os.environ.get('GITHUB_RUN_ATTEMPT'),
                          python=list(sys.version_info[:3]), platform=sys.platform,
                          controller_pid=os.getpid(), monotonic_ns=time.monotonic_ns(), **fields)
            text = json.dumps(report, sort_keys=True, allow_nan=False, ensure_ascii=False)
            if token is not None:
                text = self._redact(text, token)
            if len(text.encode('utf-8')) + 1 > MAX_REPORT:
                report.pop('queue_snapshots', None)
                report['queue_snapshots_omitted_for_bound'] = True
                text = json.dumps(report, sort_keys=True, allow_nan=False, ensure_ascii=False)
                if token is not None:
                    text = self._redact(text, token)
            if len(text.encode('utf-8')) + 1 > MAX_REPORT:
                raise ValueError('postmortem exceeds report bound')
            self.directory.mkdir(parents=True, exist_ok=True)
            path = self.directory / f'{stage}-{threading.get_native_id()}-{time.time_ns()}.json'
            temporary = path.with_suffix('.tmp')
            with temporary.open('x', encoding='utf-8', newline='\n') as stream:
                stream.write(text + '\n')
            temporary.replace(path)
            return path
        except Exception:
            # A failed observation must never replace the original acceptance failure.
            if temporary is not None:
                try:
                    temporary.unlink(missing_ok=True)
                except OSError:
                    pass
            return None

    def worker(self, identity, expected_exit, process, error):
        token = self._token()
        return self._save('worker', error,
                          worker_id=self._text(identity, token, 64).get('text', '<omitted>'),
                          expected_exit=expected_exit,
                          actual_exit=process.returncode if process is not None else None,
                          subprocess_timeout_seconds=15,
                          stdout=self._stream(process.stdout if process is not None else
                                              getattr(error, 'stdout', None), token),
                          stderr=self._stream(process.stderr if process is not None else
                                              getattr(error, 'stderr', None), token))

    def completed_worker(self, identity, expected_exit, process):
        """Keep one bounded redacted observation; successful acceptance writes no report."""
        token = self._token()
        self._last_completed_worker = dict(
            worker_id=self._text(identity, token, 64).get('text', '<omitted>'),
            expected_exit=expected_exit, actual_exit=process.returncode,
            subprocess_timeout_seconds=15, stdout=self._stream(process.stdout, token),
            stderr=self._stream(process.stderr, token))

    def stopped_service(self, program, token_file, process):
        """Observe only the original stopped child; never drain a live pipe or write on success."""
        self._last_stopped_service = dict(available=False, reason='stopped service observation unavailable')
        try:
            if program != 'DistributedBuild.py' or process.returncode is None:
                return
            token = self._token()
            path = Path(token_file)
            if (token is None or path.is_symlink() or not path.resolve().is_relative_to(self.fixture_root)
                    or path.stat().st_size > 256):
                return
            service_token = path.read_text(encoding='ascii').strip()
            if not re.fullmatch(r'[0-9a-fA-F]{64}', service_token):
                return
            if (type(process.pid) is not int or not 0 < process.pid < 2**32
                    or type(process.returncode) is not int or not -2**31 <= process.returncode < 2**32):
                return
            descriptor = process.stderr.fileno()
            os.set_blocking(descriptor, False)
            data = bytearray()
            # Preserve the existing redactor's lookahead, including its cut-hex protection.
            limit = MAX_STREAM + 513
            state = 'bounded'
            while len(data) < limit:
                try:
                    chunk = os.read(descriptor, min(8192, limit - len(data)))
                except BlockingIOError:
                    state = 'would-block'
                    break
                if not chunk:
                    state = 'eof'
                    break
                data.extend(chunk)
            stream = (dict(available=False, reason='stopped service pipe would block; stream omitted')
                      if state == 'would-block' else self._text(
                          bytes(data), service_token, MAX_STREAM, extra_tokens=(token,)))
            if state == 'bounded' and stream['available']:
                stream['truncated'] = True
            self._last_stopped_service = dict(
                program=program, pid=process.pid, actual_exit=process.returncode,
                snapshot_phase='after original service stop', monotonic_ns=time.monotonic_ns(),
                read_state=state, stderr=stream)
        except Exception as error:
            self._last_stopped_service = dict(available=False, reason=type(error).__name__)

    def fixture(self, error):
        # Called after ordinary service teardown, while TemporaryDirectory still exists.
        token = self._token()
        fields = dict(snapshot_phase='after normal service teardown', queue_snapshots=self._queues(token))
        if self._last_completed_worker is not None:
            fields['last_completed_worker'] = self._last_completed_worker if token is not None else dict(
                available=False, reason='fixture token unavailable; completed worker omitted')
        if self._last_stopped_service is not None:
            fields['last_stopped_service'] = self._last_stopped_service if token is not None else dict(
                available=False, reason='fixture token unavailable; stopped service omitted')
        return self._save('fixture', error, **fields)
