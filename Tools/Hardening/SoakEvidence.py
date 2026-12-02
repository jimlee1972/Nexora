"""Streaming validator for one uninterrupted native headless process, not an M12 certification."""
from collections import deque
import json
import math
import re

MAX_TRACE_BYTES = 32 * 1024 * 1024
MAX_LINE_BYTES = 16384
NS = 1_000_000_000
COUNTERS = ('cycles', 'echoes', 'nav_completed', 'nav_cancelled', 'nav_stale', 'reconnects', 'cpu_ns')
METRICS = {'seq', 'monotonic_ns', 'elapsed_ns', *COUNTERS, 'rss_bytes', 'fds', 'threads',
           'live_mappings', 'traces_retained'}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def strict_json(text):
    def pairs(values):
        result = {}
        for key, value in values:
            require(key not in result, 'duplicate JSON key')
            result[key] = value
        return result
    def constant(_):
        raise ValueError('nonfinite JSON number')
    return json.loads(text, object_pairs_hook=pairs, parse_constant=constant)


class Validator:
    def __init__(self, source_sha, seconds, profile='smoke'):
        require(bool(re.fullmatch('[0-9a-f]{40}', source_sha)), 'invalid immutable source')
        require(type(seconds) is int and 3 <= seconds <= 86400, 'invalid requested duration')
        require(profile in ('smoke', 'soak24h'), 'unknown profile')
        require((profile == 'soak24h' and seconds == 86400) or
                (profile == 'smoke' and seconds <= 300), 'duration cannot impersonate 24h')
        self.source, self.seconds, self.profile = source_sha, seconds, profile
        self.start = self.previous = None
        self.end = None
        self.count = 0
        self.baseline = None
        self.rss_peak = 0
        self.fd_peak = self.thread_peak = 0
        self.window = deque(maxlen=2048)
        self.maximum_slope = 0.0

    def accept(self, envelope):
        require(set(envelope) == {'observer_ns', 'native'}, 'unknown envelope')
        observed, record = envelope['observer_ns'], envelope['native']
        require(type(observed) is int and observed > 0 and isinstance(record, dict), 'invalid observer record')
        require(self.end is None, 'records after terminal evidence')
        kind = record.get('type')
        if self.start is None:
            require(kind == 'start' and set(record) == {'type', 'schema', 'pid', 'start_ticks',
                    'boot_id', 'build_id', 'monotonic_ns'}, 'one native start required')
            require(record['schema'] == 1 and type(record['schema']) is int, 'unknown wire schema')
            for key in ('pid', 'start_ticks', 'monotonic_ns'):
                require(type(record[key]) is int and record[key] > 0, 'invalid native identity')
            require(isinstance(record['boot_id'], str) and
                    bool(re.fullmatch('[0-9a-f-]{36}', record['boot_id'])), 'invalid boot identity')
            require(isinstance(record['build_id'], str) and
                    12 <= len(record['build_id']) <= 40 and self.source.startswith(record['build_id']),
                    'native build does not match requested source')
            self.start = envelope
        else:
            require(kind in ('sample', 'end') and set(record) == {'type', *METRICS}, 'unknown native checkpoint')
            for key in METRICS:
                require(type(record[key]) is int and record[key] >= 0, 'invalid checkpoint integer')
            require(record['seq'] == self.count + 1, 'missing/reordered sample sequence')
            require(record['monotonic_ns'] == self.start['native']['monotonic_ns'] + record['elapsed_ns'],
                    'fabricated elapsed time or changed monotonic epoch')
            require(record['cycles'] > 0 and record['echoes'] == record['cycles'], 'native work did not progress')
            cycles = record['cycles']
            require(record['nav_cancelled'] == cycles * 2 and record['nav_stale'] == (cycles // 16) * 6 and
                    record['nav_completed'] == (cycles - cycles // 16) * 6, 'navigation invariants changed')
            require(record['reconnects'] == (cycles - 1) // 32 and record['live_mappings'] == 0 and
                    1 <= record['traces_retained'] <= 16, 'unbounded or stale lifetime state')
            require(record['rss_bytes'] > 0 and record['fds'] > 0 and record['threads'] > 0, 'missing process measurements')
            self.count += 1
            if self.previous['native']['type'] != 'start':
                old = self.previous['native']
                for key in COUNTERS:
                    require(record[key] >= old[key], 'native counter regressed')
                if kind == 'sample':
                    require(record['cycles'] > old['cycles'], 'checkpoint without work progress')
                require(record['elapsed_ns'] > old['elapsed_ns'], 'repeated native timestamp')
            if record['elapsed_ns'] >= min(300 * NS, self.seconds * NS // 4):
                self._growth(record)
            if kind == 'end':
                require(record['elapsed_ns'] >= self.seconds * NS, 'short run is not requested duration')
                require(record['reconnects'] > 0 and record['nav_stale'] > 0, 'missing integration transitions')
                self.end = envelope
        require(0 <= observed - record['monotonic_ns'] <= 2 * NS, 'native/observer clocks diverged or output stalled')
        if self.previous:
            require(0 <= observed - self.previous['observer_ns'] <= 30 * NS, 'observer gap breaks continuous evidence')
            require(0 < record['monotonic_ns'] - self.previous['native']['monotonic_ns'] <= 30 * NS,
                    'native gap/restart breaks continuous evidence')
        self.previous = envelope

    def _growth(self, record):
        if self.baseline is None:
            self.baseline = record.copy()
        self.rss_peak = max(self.rss_peak, record['rss_bytes'])
        self.fd_peak = max(self.fd_peak, record['fds'])
        self.thread_peak = max(self.thread_peak, record['threads'])
        require(self.rss_peak <= self.baseline['rss_bytes'] + 64 * 1024 * 1024, 'RSS exceeds growth envelope')
        require(self.fd_peak <= self.baseline['fds'] + 8, 'FD count exceeds growth envelope')
        require(self.thread_peak <= self.baseline['threads'] + 4, 'thread count exceeds growth envelope')
        self.window.append((record['elapsed_ns'] / NS, record['rss_bytes']))
        if self.window[-1][0] - self.window[0][0] >= 600:
            origin = self.window[0][0]
            xs = [x - origin for x, _ in self.window]
            mean_x = sum(xs) / len(xs)
            mean_y = sum(y for _, y in self.window) / len(xs)
            denominator = sum((x - mean_x) ** 2 for x in xs)
            slope = sum((x - mean_x) * (y - mean_y) for x, (_, y) in zip(xs, self.window)) / denominator
            require(math.isfinite(slope), 'invalid memory trend')
            self.maximum_slope = max(self.maximum_slope, slope)
            require(slope <= 1024 * 1024 / 3600, 'RSS trend exceeds one MiB per hour')

    def finish(self):
        require(self.end is not None and self.baseline is not None and self.count >= 2, 'missing terminal/baseline evidence')
        observed = self.end['observer_ns'] - self.start['observer_ns']
        require(observed >= self.seconds * NS, 'observer did not witness requested duration')
        result = self.end['native']
        return {'schema': 1, 'status': 'passed_24h_headless_profile' if self.profile == 'soak24h' else 'passed_smoke',
                'source_sha': self.source, 'profile': self.profile, 'requested_seconds': self.seconds,
                'native_elapsed_ns': result['elapsed_ns'], 'observer_elapsed_ns': observed,
                'continuous_24h': self.profile == 'soak24h', 'checkpoints': self.count,
                'cycles': result['cycles'], 'rss_baseline': self.baseline['rss_bytes'], 'rss_peak': self.rss_peak,
                'fd_peak': self.fd_peak, 'thread_peak': self.thread_peak,
                'maximum_window_rss_bytes_per_second': self.maximum_slope,
                'identity': self.start['native'], 'full_m12_accepted': False}
