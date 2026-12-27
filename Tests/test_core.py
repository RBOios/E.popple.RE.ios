#!/usr/bin/env python3
"""Build the exact importer locally, and test with synthetic, disposable data."""
import hashlib, io, os, platform, subprocess, tempfile, zipfile
from pathlib import Path
from unittest import mock

root = Path(__file__).resolve().parents[1]
source = root / "Resources/epfiles.tsv"
records = [line.split("\t") for line in source.read_text(encoding="utf-8").splitlines()]
assert len(records) == len(set(x[2] for x in records)) == 260
assert sum(int(x[0]) for x in records) == 4440402993
assert hashlib.sha256(source.read_bytes()).hexdigest() == "b0444b9dc553158a2f12cdeaaaec090e41a347933608324b064a023bc768d4c4"
for size, digest, name in records:
    assert len(bytes.fromhex(digest)) == 32 and int(size) > 0 and not name.startswith("/")
print("APK manifest OK, 260 files, 4,440,402,993 bytes",flush=True)
with tempfile.TemporaryDirectory() as tmp:
    os.chdir(tmp)
    flags = ["c++", "-std=c++17", "-O2", "-Wall", "-Wextra", str(root/"Core/EPImport.cpp"),
             str(root/"Tests/cli.cpp"), "-lz"]
    if platform.system() != "Darwin": flags.append("-lcrypto")
    if os.environ.get("EP_SANITIZE"): flags += ["-fsanitize=address,undefined","-fno-omit-frame-pointer"]
    subprocess.run(flags+["-DEP_TEST_FIXTURES","-o","cli"],check=True)
    subprocess.run(flags+["-o","strict"],check=True)
    def run(mode="input.zip", status=0, reason="", strict=False, cancel=False):
        p = subprocess.run(["./strict" if strict else "./cli", str(source) if strict else "files.tsv",mode,"out"],
                           env=dict(os.environ,**({"EP_CANCEL":"1"} if cancel else {})),capture_output=True)
        assert p.returncode == status and reason in p.stderr.decode(), (p.returncode,p.stdout,p.stderr)
        if mode!="-" and status: assert not Path("out").exists()
        if not status: assert p.stdout.decode().strip()=="OK "+str(sum(map(len,data.values())))
    data = {"Play/Remaster/packs/images.pak":bytes(range(256))*4096,
            "PoppleHD-Game.exe":b"fixture", "읽어주세요.txt":"테스트".encode(),
            "Play/Remaster/assets/audio/music/Track02_Opening.wav":os.urandom(560000)}
    def listing():
        Path("files.tsv").write_bytes("".join(
            f"{len(v)}\t{hashlib.sha256(v).hexdigest()}\t{k}\r\n" for k,v in data.items()).encode())
    listing()
    def make(entries, prefix="", method=8, z64=False, stream=False):
        class NonSeeking(io.BytesIO):
            def seek(self,*args): raise io.UnsupportedOperation
        buffer = NonSeeking() if stream else io.BytesIO()
        with mock.patch.object(zipfile,"ZIP64_LIMIT",128 if z64 else zipfile.ZIP64_LIMIT):
            with zipfile.ZipFile(buffer,'w',compression=method,allowZip64=True) as z:
                z.comment=b"test"
                z.writestr(prefix+"Play/",b"")
                for k,v in entries.items(): z.writestr(prefix+k,v)
        Path("input.zip").write_bytes(buffer.getvalue())
    import shutil
    for method,z64,prefix,stream in [(0,False,"",False),(8,True,"EPv1.0.2612211015/",True),
                                     (8,False,"",False),(0,True,"",False)]:
        make(dict(data,ignored=b"skip"),prefix,method,z64,stream)
        run()
        assert all((Path("out")/k).read_bytes()==v for k,v in data.items())
        assert not Path("out/ignored").exists()
        run("-")
        Path("out/PoppleHD-Game.exe").write_bytes(b"changed")
        run("-",1,"SHA-256")
        shutil.rmtree("out")
    print("Stored / Deflate / ZIP64 / descriptors / recheck OK",flush=True)
    run(status=1,reason="크기",strict=True)
    run(status=2,reason="취소",cancel=True)
    make(dict(data,**{"../escaped":b"x"}))
    run(status=1,reason="경로")
    assert not Path("escaped").exists()
    make(dict(data,**{"EPv1.0.2612211015/PoppleHD-Game.exe":b"fixture"}))
    run(status=1,reason="중복")
    make({k:v for k,v in data.items() if k!="읽어주세요.txt"})
    run(status=1,reason="누락")
    make(dict(data,**{"PoppleHD-Game.exe":b"short"}))
    run(status=1,reason="크기")
    make(dict(data,**{"PoppleHD-Game.exe":b"changed"}))
    run(status=1,reason="SHA-256")
    make(data,method=0)
    original=Path("input.zip").read_bytes()
    Path("input.zip").write_bytes(original.replace(b"fixture",b"changed"))
    run(status=1,reason="CRC")
    Path("input.zip").write_bytes(original[:-50])
    run(status=1,reason="ZIP")
    make(data)
    Path("out").mkdir()
    Path("out/previous").write_bytes(b"keep")
    p=subprocess.run(["./cli","files.tsv","input.zip","out"],capture_output=True)
    assert p.returncode==1 and Path("out/previous").read_bytes()==b"keep"
    print("Cancellation, missing/duplicate/unsafe paths, corruption and prior data preservation OK",flush=True)

    play=Path("직접 선택한 폴더/Play")
    expected={k[5:]:v for k,v in data.items() if k.startswith("Play/")}
    for name,content in expected.items():
        (play/name).parent.mkdir(parents=True,exist_ok=True)
        (play/name).write_bytes(content)
    data["Play/Remaster/game-settings.ini"]=b"original"
    listing()
    (play/"Remaster/game-settings.ini").write_bytes(b"user changes")
    (play/"keep.save").write_bytes(b"user save")
    def snapshot():
        return {p.relative_to(play):(p.read_bytes(),p.stat().st_mtime_ns) for p in play.rglob("*") if p.is_file()}
    def direct(code=0,reason="",sizes=False,cancel=False):
        before=snapshot()
        p=subprocess.run(["./cli","files.tsv","--sizes" if sizes else "--play",str(play)],
                         env=dict(os.environ,**({"EP_CANCEL":"1"} if cancel else {})),capture_output=True)
        assert p.returncode==code and reason in p.stderr.decode(),(p.returncode,p.stderr)
        if code==0:
            total=0 if sizes else sum(map(len,expected.values()))
            assert p.stdout.decode().strip()=="OK "+str(total)
        assert snapshot()==before and Path("out/previous").read_bytes()==b"keep"
    direct()
    direct(sizes=True)
    direct(2,"취소",cancel=True)
    large=play/"Remaster/packs/images.pak"
    large.write_bytes(b"!"*large.stat().st_size)
    direct(1,"SHA-256")
    large.write_bytes(b"short")
    direct(1,"크기",sizes=True)
    large.unlink()
    direct(1,"누락")
    saved=Path("outside").resolve()
    saved.write_bytes(expected["Remaster/packs/images.pak"])
    large.symlink_to(saved)
    direct(1,"링크")
    large.unlink()
    large.parent.rename("unlinked")
    large.parent.symlink_to(Path("unlinked").resolve(),target_is_directory=True)
    direct(1,"링크",sizes=True)
    print("Read-only Play folder, settings, saves, cancellation, symlinks, sizes and hashes OK")
