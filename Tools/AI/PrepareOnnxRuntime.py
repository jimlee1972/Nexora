"""Verify the pinned official CPU SDK archive and extract only the Linux x64 closure."""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile

VERSION = '1.23.2'
URL = f'https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/{VERSION}/microsoft.ml.onnxruntime.{VERSION}.nupkg'
SHA256 = '25fe172f7fcdf34f2b5b02c8b997f6b88abc282956849d4af4335af23d0c4e4a'
HEADERS = ['onnxruntime_cxx_api.h', 'onnxruntime_cxx_inline.h', 'onnxruntime_c_api.h',
           'onnxruntime_ep_c_api.h', 'onnxruntime_ep_device_ep_metadata_keys.h',
           'onnxruntime_float16.h', 'cpu_provider_factory.h']


def prepare(archive, output):
    if not archive.is_file() or archive.stat().st_size > 256 * 1024 * 1024:
        raise ValueError('missing or oversized SDK archive')
    hasher = hashlib.sha256()
    with archive.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            hasher.update(chunk)
    digest = hasher.hexdigest()
    if digest != SHA256:
        raise ValueError('SDK archive SHA256 mismatch')
    files = {f'build/native/include/{n}':f'include/{n}' for n in HEADERS}
    files.update({'runtimes/linux-x64/native/libonnxruntime.so':'lib/libonnxruntime.so.1',
                  'runtimes/linux-x64/native/libonnxruntime_providers_shared.so':'lib/libonnxruntime_providers_shared.so',
                  'LICENSE':'LICENSE'})
    digests = {}
    with zipfile.ZipFile(archive) as z:
        for source, destination in files.items():
            info = z.getinfo(source)
            if info.file_size > 128 * 1024 * 1024:
                raise ValueError('unexpected SDK member size')
            data = z.read(info)
            target = output / destination
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
            digests[destination] = hashlib.sha256(data).hexdigest()
    alias = output / 'lib/libonnxruntime.so'
    if alias.is_symlink():
        alias.unlink()
    elif alias.exists():
        raise ValueError('SDK linker alias already exists as a regular file')
    alias.symlink_to('libonnxruntime.so.1')
    receipt = dict(version=VERSION, source=URL, archive_sha256=digest, runtime='linux-x64-cpu',
                   files=digests, native_execution=False)
    (output / 'sdk-provenance.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print(f'Verified ONNX Runtime {VERSION} Linux x64 CPU SDK; no binaries executed')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    prepare(args.archive, args.output)


if __name__ == '__main__':
    main()
