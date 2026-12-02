"""Offline revalidation; never executes binaries or upgrades a smoke trace into 24h evidence."""
import argparse
import hashlib
import json
from pathlib import Path
from SoakEvidence import MAX_LINE_BYTES, MAX_TRACE_BYTES, Validator, strict_json, require


def validate(directory, source):
    metadata = strict_json((directory / 'metadata.json').read_text())
    require(metadata['source_sha'] == source, 'wrong immutable source')
    trace = directory / 'trace.jsonl'
    require(trace.stat().st_size <= MAX_TRACE_BYTES, 'oversized trace artifact')
    validator = Validator(source, metadata['seconds'], metadata['profile'])
    digest = hashlib.sha256()
    with trace.open('rb') as stream:
        for line in stream:
            require(len(line) <= MAX_LINE_BYTES and line.endswith(b'\n'), 'bad checkpoint framing')
            digest.update(line)
            validator.accept(strict_json(line.decode('utf-8')))
    result = validator.finish()
    report = strict_json((directory / 'summary.json').read_text())
    require(report['trace_sha256'] == digest.hexdigest() and report['executable_sha256'] == metadata['executable_sha256'],
            'artifact digest changed')
    require(all(report.get(key) == value for key, value in result.items()), 'summary does not match measured evidence')
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('directory', type=Path)
    parser.add_argument('--source-sha', required=True)
    args = parser.parse_args()
    print(json.dumps(validate(args.directory, args.source_sha), sort_keys=True, allow_nan=False))


if __name__ == '__main__':
    main()
