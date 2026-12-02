"""Synthetic parser-contract inputs only. No fixture below is native or 24h acceptance evidence."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'Tools' / 'Hardening'))
from SoakEvidence import Validator, strict_json, NS

SHA = 'a' * 40


def fixture():
    start = 1000 * NS
    records = [{'observer_ns': start + 1000, 'native': {
        'type': 'start', 'schema': 1, 'pid': 123, 'start_ticks': 456,
        'boot_id': '00000000-0000-0000-0000-000000000000', 'build_id': SHA[:12], 'monotonic_ns': start}}]
    for sequence in range(1, 4):
        cycles = sequence * 20
        elapsed = sequence * NS
        records.append({'observer_ns': start + elapsed + 1000, 'native': {
            'type': 'end' if sequence == 3 else 'sample', 'seq': sequence,
            'monotonic_ns': start + elapsed, 'elapsed_ns': elapsed, 'cycles': cycles,
            'echoes': cycles, 'nav_completed': (cycles - cycles // 16) * 6,
            'nav_cancelled': cycles * 2, 'nav_stale': cycles // 16 * 6,
            'reconnects': (cycles - 1) // 32, 'rss_bytes': 32 * 1024 * 1024,
            'cpu_ns': elapsed // 10, 'fds': 8, 'threads': 5, 'live_mappings': 0,
            'traces_retained': (cycles - 1) % 16 + 1}})
    return records


def check(records):
    validator = Validator(SHA, 3)
    for record in records:
        validator.accept(record)
    return validator.finish()


class EvidenceContract(unittest.TestCase):
    def test_smoke_never_claims_full_acceptance(self):
        report = check(fixture())
        self.assertEqual(report['status'], 'passed_smoke')
        self.assertFalse(report['continuous_24h'])
        self.assertFalse(report['full_m12_accepted'])

    def test_rejects_short_duration_promotion(self):
        with self.assertRaises(ValueError):
            Validator(SHA, 3, 'soak24h')
        validator = Validator(SHA, 86400, 'soak24h')
        with self.assertRaises(ValueError):
            for record in fixture():
                validator.accept(record)
            validator.finish()

    def test_rejects_native_and_observer_tampering(self):
        changes = [
            lambda r: r[0]['native'].update(build_id='b' * 12),
            lambda r: r[1]['native'].update(seq=2),
            lambda r: r[1]['native'].update(cycles=True),
            lambda r: r[1]['native'].update(echoes=0),
            lambda r: r[1]['native'].update(nav_stale=0),
            lambda r: r[1]['native'].update(live_mappings=1),
            lambda r: r[1]['native'].update(traces_retained=17),
            lambda r: r[1]['native'].update(monotonic_ns=1001 * NS + 100),
            lambda r: r[1].update(observer_ns=1000 * NS),
            lambda r: r[1].update(observer_ns=1032 * NS),
            lambda r: r[2]['native'].update(cpu_ns=0),
            lambda r: r[2]['native'].update(rss_bytes=100 * 1024 * 1024),
            lambda r: r[2]['native'].update(fds=100),
            lambda r: r[2]['native'].update(threads=100),
            lambda r: r[3]['native'].update(elapsed_ns=2 * NS),
            lambda r: r.insert(2, deepcopy(r[0])),
            lambda r: r.append(deepcopy(r[-1])),
            lambda r: r.pop(),
        ]
        for change in changes:
            records = fixture()
            change(records)
            with self.subTest(change=change), self.assertRaises(ValueError):
                check(records)

    def test_rejects_nonfinite_and_duplicate_json(self):
        for text in ('{"x":1,"x":2}', '{"x":NaN}', '{"x":Infinity}'):
            with self.assertRaises(ValueError):
                strict_json(text)

    def test_rising_memory_trend_rejected(self):
        records = fixture()
        validator = Validator(SHA, 86400, 'soak24h')
        validator.accept(records[0])
        for sequence in range(1, 301):
            elapsed = sequence * 5 * NS
            cycles = sequence * 100
            native = deepcopy(records[1]['native'])
            native.update(seq=sequence, elapsed_ns=elapsed, monotonic_ns=1000 * NS + elapsed,
                          cycles=cycles, echoes=cycles, nav_completed=(cycles - cycles // 16) * 6,
                          nav_stale=cycles // 16 * 6, nav_cancelled=cycles * 2,
                          reconnects=(cycles - 1) // 32, cpu_ns=elapsed // 10,
                          rss_bytes=32 * 1024 * 1024 + sequence * 8192)
            envelope = {'native': native, 'observer_ns': native['monotonic_ns'] + 1000}
            try:
                validator.accept(envelope)
            except ValueError as error:
                self.assertIn('RSS trend', str(error))
                break
        else:
            self.fail('two MiB/hour growth should be rejected')


if __name__ == '__main__':
    unittest.main()
