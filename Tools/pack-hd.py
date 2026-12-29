"""Build an EP Port HD PAK from the folder containing assets and images."""
import argparse
from pathlib import Path
import re
import struct
import tempfile
import zlib

LIMIT = 32 << 20
MAGIC = b'EPPAK01\0'


def pack(root, output):
    if not all((root / name).is_dir() for name in ('assets/assets', 'images/ImageResources')):
        raise ValueError('Select the HD folder containing assets and images')
    if output.exists() or output.suffix.lower() != '.pak':
        raise ValueError('Use a new .pak output path')
    index = bytearray()
    count = total = 0
    with tempfile.TemporaryFile() as payload:
        for path in sorted(root.rglob('*')):
            if path.is_symlink():
                raise ValueError(f'No links supported: {path}')
            if not path.is_file() or path.name.startswith('.'):
                continue
            name = path.relative_to(root).as_posix().encode('ascii')
            if not re.fullmatch(rb'(assets|images)/[A-Za-z0-9._/-]+', name) or len(name) > 240:
                raise ValueError(f'Unexpected HD path: {path}')
            size = path.stat().st_size
            total += size
            count += 1
            if not 0 < size <= LIMIT or total > 512 << 20 or count > 8192:
                raise ValueError(f'HD pack exceeds player limits: {path}')
            raw = path.read_bytes()
            if len(raw) != size:
                raise ValueError(f'Changed file: {path}')
            # Keep large PNGs intact when compression would barely save space.
            block = zlib.compress(raw, 9)
            if len(block) * 100 >= size * 98:
                block = raw
            index.extend(struct.pack('<HIII', len(name), len(block), size, zlib.crc32(raw)))
            index.extend(name)
            payload.write(block)
        if not count or len(index) > 2 << 20:
            raise ValueError('Invalid directory size')
        with output.open('xb') as out:
            out.write(struct.pack('<8sIII', MAGIC, count, len(index), zlib.crc32(index)))
            out.write(index)
            payload.seek(0)
            while block := payload.read(1024 * 1024):
                out.write(block)
    print(f'{count} files, {total} bytes -> {output.name} ({output.stat().st_size} bytes)')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    pack(args.folder, args.output)
