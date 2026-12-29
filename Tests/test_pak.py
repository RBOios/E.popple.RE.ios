"""Use a generated fixture, never redistribute game resources on CI."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

tool = Path(__file__).resolve().parents[1] / 'Tools' / 'pack-hd.py'
with tempfile.TemporaryDirectory() as temp:
    root = Path(temp) / 'source'
    sample = {
        'assets/assets/raw/da5/FLOOR0.DAT': b'floor' * 1000,
        'assets/assets/raw/da3/CPULV1X.MFM': b'frame',
        'images/ImageResources/images/stage-maps/MAP000.png': bytes(range(128))
    }
    for name, data in sample.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    pak = Path(temp) / 'fixture.pak'
    subprocess.run([sys.executable, tool, root, pak], check=True)
    original = pak.read_bytes()

    def check(content, expected):
        pak.write_bytes(content)
        subprocess.run([sys.argv[1], '--check-pak', pak, str(int(expected))], check=True)

    check(original, True)
    for broken in (b'', b'PK' + original[2:], original[:-1], original + b'!',
                   original[:-1] + bytes([original[-1] ^ 1]),
                   original[:30] + bytes([original[30] ^ 1]) + original[31:]):
        check(broken, False)
    length = struct.unpack_from('<I', original, 12)[0]
    broken = bytearray(original)
    broken[20+length] ^= 1
    check(broken, False)
    for offset, data in ((20, b'\xff\xff'), (26, b'\xff'*4), (34, b'../')):
        broken = bytearray(original)
        broken[offset:offset+len(data)] = data
        struct.pack_into('<I', broken, 16, zlib.crc32(broken[20:20+length]))
        check(broken, False)
    check(original, True)
    print('PAK round trip, invalid paths, lengths, bad CRC, truncated and compressed records OK')
