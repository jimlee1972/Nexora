#!/usr/bin/env python3
"""Slice bounded RGBA8 PNGs and compile canonical Nexora 2D assets without third-party packages."""
import argparse
import json
import math
import os
import shutil
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

MAX = 64 * 1024 * 1024

def bounded(path):
    if path.stat().st_size > MAX:
        raise ValueError('input exceeds 64 MiB')
    return path.read_bytes()

def png(data, color_space="linear"):
    if color_space not in ("linear", "sRGB"):
        raise ValueError("color_space must be linear or sRGB")
    profiles = set()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('invalid PNG signature')
    cursor, compressed, dimensions, ended = 8, bytearray(), None, False
    while cursor + 12 <= len(data):
        size = struct.unpack_from('>I', data, cursor)[0]
        kind = data[cursor+4:cursor+8]
        if size > len(data) - cursor - 12:
            raise ValueError('truncated PNG chunk')
        payload = data[cursor+8:cursor+8+size]
        if zlib.crc32(kind + payload) != struct.unpack_from('>I', data, cursor+8+size)[0]:
            raise ValueError('PNG CRC mismatch')
        if dimensions is None and kind != b'IHDR':
            raise ValueError('IHDR must be first')
        if kind == b'IHDR':
            if dimensions is not None or size != 13:
                raise ValueError('invalid IHDR')
            dimensions = struct.unpack('>IIBBBBB', payload)
            w, h = dimensions[:2]
            if not (1 <= w <= 4096 and 1 <= h <= 4096 and w*h <= 4*1024*1024) or dimensions[2:] != (8, 6, 0, 0, 0):
                raise ValueError('requires bounded noninterlaced RGBA8 PNG')
        elif kind in (b'sRGB', b'gAMA', b'iCCP', b'cHRM'):
            if color_space == 'sRGB':
                if kind in profiles:
                    raise ValueError('duplicate PNG color metadata')
                profiles.add(kind)
                if kind == b'iCCP':
                    raise ValueError('ICC profiles require external normalization to sRGB')
                if kind == b'sRGB' and (size != 1 or payload[0] > 3):
                    raise ValueError('invalid sRGB intent')
                if kind == b'gAMA' and payload != struct.pack('>I', 45455):
                    raise ValueError('PNG gamma conflicts with sRGB')
                if kind == b'cHRM' and payload != struct.pack('>8I', 31270,32900,64000,33000,30000,60000,15000,6000):
                    raise ValueError('PNG chromaticity conflicts with sRGB')
        elif kind == b'IDAT':
            compressed.extend(payload)
        elif kind == b'IEND':
            if size:
                raise ValueError('invalid IEND')
            ended = True
            cursor += 12
            break
        elif kind[:1].isupper():
            raise ValueError('unsupported critical PNG chunk')
        cursor += size + 12
    if not ended or cursor != len(data) or dimensions is None:
        raise ValueError('missing end or trailing PNG bytes')
    stride, expected = w*4, h*(w*4+1)
    decoder = zlib.decompressobj()
    raw = decoder.decompress(compressed, expected+1)
    if len(raw) != expected or not decoder.eof or decoder.unused_data or decoder.unconsumed_tail:
        raise ValueError('invalid bounded PNG payload')
    pixels, previous = bytearray(), bytearray(stride)
    for y in range(h):
        mode = raw[y*(stride+1)]
        row = bytearray(raw[y*(stride+1)+1:(y+1)*(stride+1)])
        if mode > 4:
            raise ValueError('invalid PNG filter')
        for i in range(stride):
            left, up, corner = (row[i-4] if i >= 4 else 0), previous[i], (previous[i-4] if i >= 4 else 0)
            if mode == 1: predictor = left
            elif mode == 2: predictor = up
            elif mode == 3: predictor = (left+up)//2
            elif mode == 4:
                p = left+up-corner
                predictor = min((left, up, corner), key=lambda n: abs(p-n))
            else: predictor = 0
            row[i] = (row[i]+predictor) & 255
        pixels.extend(row)
        previous = row
    if color_space == 'sRGB':
        pixels = srgb_to_linear_rgba8(pixels)
    return w, h, pixels

def srgb_to_linear_rgba8(pixels):
    """IEC 61966-2-1 RGB decode, round to nearest linear UNORM8; never transform alpha."""
    if len(pixels) % 4:
        raise ValueError('RGBA length must be divisible by four')
    table = bytes(int(255 * (c/255/12.92 if c/255 <= 0.04045 else ((c/255+0.055)/1.055)**2.4) + 0.5)
                  for c in range(256))
    out = bytearray(pixels)
    for offset in range(0, len(out), 4):
        for channel in range(3):
            out[offset+channel] = table[out[offset+channel]]
    return out

def integer(v, minimum, maximum):
    if type(v) is not int or not minimum <= v <= maximum:
        raise ValueError('integer outside manifest budget')
    return v

def manifest_array(value, count, name):
    if not isinstance(value, list) or len(value) != count:
        raise ValueError(f'{name} requires exactly {count} values')
    return value

def uuid(value):
    if not isinstance(value, list) or len(value) != 2:
        raise ValueError('UUID requires [high, low]')
    high, low = (integer(v, 0, 2**64-1) for v in value)
    if not (high or low): raise ValueError('zero UUID')
    return struct.pack('<QQ', high, low)

def source_path(root, value):
    if not isinstance(value, str): raise ValueError('image path must be text')
    path = (root/value).resolve()
    if not path.is_relative_to(root): raise ValueError('image path leaves manifest directory')
    return path

def images(manifest, root):
    output = []
    color_space = manifest.get('color_space', 'linear')
    if color_space not in ('linear', 'sRGB'):
        raise ValueError('color_space must be linear or sRGB')
    if manifest.get('alpha_mode', 'straight') != 'straight':
        raise ValueError('only straight alpha is supported')
    if not isinstance(manifest['images'], list) or not 1 <= len(manifest['images']) <= 1024:
        raise ValueError('image count budget')
    for source in manifest['images']:
        width, height, rgba = png(bounded(source_path(root, source['path'])), color_space)
        regions = source.get('regions')
        if 'grid' in source:
            if regions is not None: raise ValueError('choose rectangles or grid')
            cellw, cellh = (integer(v, 1, 4096) for v in source['grid'])
            left, top, right, bottom = (integer(v, 0, 4096) for v in source.get('margin', [0,0,0,0]))
            spacingx, spacingy = (integer(v, 0, 4096) for v in source.get('spacing', [0,0]))
            usablew, usableh = width-left-right, height-top-bottom
            cols, rows = (usablew+spacingx)//(cellw+spacingx), (usableh+spacingy)//(cellh+spacingy)
            if (cols < 1 or rows < 1 or cols*cellw+(cols-1)*spacingx != usablew
                    or rows*cellh+(rows-1)*spacingy != usableh):
                raise ValueError('grid must divide usable image without remainder')
            count = cols*rows
            if count > 1024: raise ValueError('grid region budget')
            first = integer(source.get('first_id', 1), 1, 2**32-1)
            cells = source.get('cells', list(range(count)))
            if not isinstance(cells, list) or not 1 <= len(cells) <= count:
                raise ValueError('cells must be a nonempty grid index list')
            cells = [integer(i, 0, count-1) for i in cells]
            if len(set(cells)) != len(cells): raise ValueError('duplicate grid cell')
            # Region identity follows the original cell, never its position in the selection.
            regions = [{'id':integer(first+i, 1, 2**32-1),
                        'rect':[left+(i%cols)*(cellw+spacingx), top+(i//cols)*(cellh+spacingy), cellw, cellh]}
                       for i in cells]
        elif any(key in source for key in ('cells', 'margin', 'spacing', 'first_id')):
            raise ValueError('grid options require grid')
        if not regions or len(regions) > 1024: raise ValueError('region budget')
        for region in regions:
            rid = integer(region['id'], 1, 2**32-1)
            x, y, w, h = (integer(v, 0, 4096) for v in region['rect'])
            if not w or not h or x+w > width or y+h > height: raise ValueError('region outside image')
            pixels = b''.join(rgba[((y+row)*width+x)*4:((y+row)*width+x+w)*4] for row in range(h))
            output.append(struct.pack('<IIII', rid, w, h, len(pixels))+pixels)
            if len(output) > 1024 or sum(map(len, output)) > MAX-64: raise ValueError('source budget')
    return output

def plan_pages(regions):
    """Match PackAtlas shelf order and extrusion, keeping original region IDs."""
    if not 1 <= len(regions) <= 1024:
        raise ValueError("region budget")
    sizes = {}
    for region in regions:
        rid = integer(region['id'], 1, 2**32-1)
        x, y, w, h = (integer(v, 0, 4096) for v in region['rect'])
        if rid in sizes or not w or not h or x+w > 4096 or y+h > 4096:
            raise ValueError("invalid or duplicate region " + str(rid))
        sizes[rid] = w+2, h+2

    def pack(ids):
        cells = [sizes[i] for i in ids]
        best = None
        if sum(w*h for w, h in cells) <= 4194304:
            for width in range(max(w for w, h in cells), 4097):
                x = y = row = 0
                for w, h in cells:
                    if x+w > width:
                        y += row
                        x = row = 0
                    row = max(row, h)
                    x += w
                height = y+row
                candidate = (width*height, abs(width-height), width, height)
                if height <= 4096 and candidate[0] <= 4194304 and (best is None or candidate < best):
                    best = candidate
        if best:
            return [dict(ids=ids, width=best[2], height=best[3], rgba_bytes=4*best[0])]
        if len(ids) == 1:
            raise ValueError(f"region {ids[0]} exceeds page budget with extrusion")
        mid = len(ids)//2
        return pack(ids[:mid]) + pack(ids[mid:])
    return pack(sorted(sizes))


def compile_manifest(manifest, root, compiler, output):
    root = root.resolve(strict=True)
    kind = manifest['type']
    if kind == 'atlas':
        parts = images(manifest, root)
        nearest = manifest.get('nearest', False)
        if type(nearest) is not bool: raise ValueError('nearest must be bool')
        data = struct.pack('<II', 0x4932444e, 1)+uuid(manifest['id'])+struct.pack('<IIII', integer(manifest.get('width', 1024), 3, 4096), integer(manifest.get('maximum_height', 4096), 3, 4096), int(nearest), len(parts))+b''.join(parts)
        command = 'pack'
    elif kind == 'sprite':
        size = [integer(v, 1, 4096) for v in manifest_array(manifest['source_size'],2,'source_size')]
        trim = [integer(v, 0, 4096) for v in manifest_array(manifest.get('trim_rect', [0,0,*size]),4,'trim_rect')]
        pivot = manifest.get('pivot_pixels', [size[0]/2, size[1]/2])
        if not isinstance(pivot, list) or len(pivot) != 2:
            raise ValueError('pivot_pixels requires x/y')
        values = [*pivot, manifest.get('pixels_per_unit', 100)]
        if any(type(v) not in (int,float) or not math.isfinite(v) or abs(v) > 3.402823466e38 for v in values):
            raise ValueError('Sprite geometry requires finite float32 values')
        border = [integer(v, 0, 4096) for v in manifest_array(manifest.get('border', [0,0,0,0]),4,'border')]
        data = (struct.pack('<II', 0x5032444e, 1)+uuid(manifest['id'])+uuid(manifest['atlas'])
                +struct.pack('<7I3f4I', integer(manifest['region'],1,2**32-1), *size, *trim, *values, *border))
        command = 'sprite'
    elif kind == 'clip':
        frames = manifest['frames']
        if not 1 <= len(frames) <= 4096: raise ValueError('frame budget')
        loop = manifest.get('loop', True)
        if type(loop) is not bool: raise ValueError('loop must be bool')
        sources = 'source' in frames[0]
        if any(('source' in f) != sources for f in frames):
            raise ValueError('Clip frames must use one binding mode')
        if sources and ('atlas' in manifest or any('region' in f for f in frames)):
            raise ValueError('Source Clip cannot specify Atlas or region bindings')
        data = (struct.pack('<II', 0x4332444e, 2 if sources else 1)+uuid(manifest['id'])
                +(bytes(16) if sources else uuid(manifest['atlas']))
                +struct.pack('<II', int(loop), len(frames)))
        for f in frames:
            event = f.get('event', '').encode('ascii')
            if len(event) > 256: raise ValueError('event budget')
            data += struct.pack('<IdI', 0 if sources else integer(f['region'], 1, 2**32-1), float(f['seconds']), len(event))+event
            if sources: data += uuid(f['source'])
        command = 'clip'
    else: raise ValueError('unknown manifest type')
    with tempfile.TemporaryDirectory(prefix='nexora-2d-') as temp:
        packet = Path(temp)/'source.bin'
        packet.write_bytes(data)
        # The legacy native compiler accepts narrow argv on Windows. Keep its IO
        # arguments ASCII-relative; Python preserves Unicode project/output paths.
        compiled = Path(temp)/'compiled.asset'
        subprocess.run([str(compiler.resolve()), command, packet.name, compiled.name],
                       cwd=temp, check=True)
        # Publish on the output filesystem; compiler/copy/replace failures retain
        # the previous output and temporary files never become the published asset.
        with tempfile.TemporaryDirectory(prefix='.nx2-publish-', dir=output.parent) as publication:
            staged = Path(publication)/'asset'
            shutil.copyfile(compiled, staged)
            os.replace(staged, output)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('manifest', type=Path)
    p.add_argument('--compiler', type=Path)
    p.add_argument('--output', type=Path)
    p.add_argument('--plan', action='store_true')
    args = p.parse_args()
    manifest = json.loads(bounded(args.manifest))
    if args.plan:
        if manifest['type'] != 'atlas':
            p.error('--plan requires an atlas')
        regions = []
        for part in images(manifest, args.manifest.resolve().parent):
            rid, w, h = struct.unpack_from('<III', part)
            regions.append(dict(id=rid, rect=[0, 0, w, h]))
        print(json.dumps(plan_pages(regions)))
        return
    if not args.compiler or not args.output:
        p.error('compilation requires --compiler and --output')
    compile_manifest(manifest, args.manifest.resolve().parent, args.compiler.resolve(), args.output.resolve())

if __name__ == '__main__':
    main()
