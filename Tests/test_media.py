"""Small in-memory FLI and nine-part ZIP fixtures. No game data required."""
import hashlib, io, os, platform, struct, subprocess, tempfile, zipfile
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
RES = ROOT/"Resources"
def run(args, code=0):
    p = subprocess.run(args, capture_output=True)
    assert p.returncode == code, (args, p.returncode, p.stderr.decode(errors="replace"))
    return p.stdout

def check_lists():
    def manifest(name, expected):
        b = (RES/name).read_bytes()
        assert hashlib.sha256(b).hexdigest()==expected
        return {n:(int(size),h) for size,h,n in (x.split("\t") for x in b.decode().splitlines())}
    pc=manifest("pcfiles.tsv","ba7793824efe69d2581204bf2b4203409d1810b746915019a9b7f754fd98e519")
    pc11=manifest("pc11.tsv","eed0a271e0aadce8eae1e44f59ee57cff206da0181a8bac81b93b2a536b841bb")
    assert pc.keys()==pc11.keys() and sum(size for size,_ in pc11.values())==4432831677
    assert {n for n in pc if pc[n]!=pc11[n]}=={
        "Play/Remaster/packs/cache.pak","Play/Remaster/packs/images.pak",
        "Play/Remaster/tools/StagePreview.exe","PoppleHD-Game.exe","읽어주세요.txt"}
    apk=manifest("epfiles.tsv","b0444b9dc553158a2f12cdeaaaec090e41a347933608324b064a023bc768d4c4")
    films=manifest("films.tsv","837baddd9a98374daceea7b491a749484fb647b0e6c8870f0096c464cb0d22bd")
    assert len(pc)==259 and sum(v[0] for v in pc.values())==4437520696
    assert len(films)==5 and sum(v[0] for v in films.values())==101893086
    assert {n for n,v in pc.items() if v!=apk[n]}=={"Play/Remaster/packs/images.pak","Play/Remaster/packs/assets.pak"}
    assert apk.keys()-pc.keys()=={"Play/Remaster/game-settings.ini"}
    assert all(pc[n]==v for n,v in films.items())
    print("Both PC releases and the film subset match their recorded manifests.")

def synth_film():
    def chunk(tag,data,adjust=0):
        return struct.pack("<IH",6+len(data)+adjust,tag)+data
    def frame(*pieces):
        b=b"".join(pieces)
        return struct.pack("<IHH8x",16+len(b),0xf1fa,len(pieces))+b
    def movie(*frames):
        body=b"".join(frames)
        return struct.pack("<I7H110x",128+len(body),0xaf11,len(frames),320,200,8,0,5)+body
    red=bytes((255,0,0,255));black=bytes((0,0,0,255))
    pal=chunk(11,bytes([1,0,0,2,0,0,0,63,0,0]))
    lines=chunk(15,bytes([3,127,0,127,0,66,0])*200)
    first=frame(pal,lines)
    second=frame(chunk(12,bytes([0,0,1,0,2,0,1,1,1,253,1])))
    third=frame(chunk(16,b'\1'*64000,-2))
    f=Path("test.fli")
    f.write_bytes(movie(first,second,third))
    actual=run(["./film",str(f)])
    assert actual == black*64000 + red+black+red*3+black*63995 + red*64000
    f.write_bytes(f.read_bytes()[:-1])
    run(["./film",str(f)],3)
    f.write_bytes(movie(first,frame(chunk(12,bytes([199,0,2,0,0,0])))))
    run(["./film",str(f)],3)
    f.write_bytes(movie(frame(chunk(16,b'\1'*63998))))
    run(["./film",str(f)],3)
    f.write_bytes(b"unknown")
    run(["./film",str(f)],2)
    print("FLI palette, BRUN, LC, short COPY length, bad lines and truncation OK.")

def synth_split():
    # Match the observed layout: split marker, disk-relative offsets, central
    # directory and ZIP64 end records on disk 8 even when all offsets fit in 32 bits.
    sources={"Play/Scene.pop":os.urandom(170000), "Play/Byte.pop":os.urandom(30000)}
    Path("files.tsv").write_text("".join(f"{len(b)}\t{hashlib.sha256(b).hexdigest()}\t{name}\n" for name,b in sources.items()))
    buf=io.BytesIO()
    with zipfile.ZipFile(buf,"w",compression=8) as z:
        for name,b in sources.items():
            z.writestr("PoppleHD-V1.0/"+name,b)
    full=bytearray(b'PK\x07\x08'+buf.getvalue())
    end=len(full)-22
    start=struct.unpack_from("<I",full,end+16)[0]+4
    cursor=start
    part=23000
    assert 8*part<start<9*part
    for name in sources:
        assert full[cursor:cursor+4]==b'PK\x01\x02'
        at=struct.unpack_from('<I',full,cursor+42)[0]+4
        struct.pack_into('<H',full,cursor+34,at//part)
        struct.pack_into('<I',full,cursor+42,at%part)
        cursor+=46+sum(struct.unpack_from('<3H',full,cursor+28))
    assert cursor==end
    eocd=struct.pack('<I4H2IH',0x06054b50,8,8,2,2,end-start,start%part,0)
    ext=struct.pack('<IQHHIIQQQQ',0x06064b50,44,45,45,8,8,2,2,end-start,start%part)
    loc=struct.pack('<IIQI',0x07064b50,8,end-8*part,9)
    full[end:]=ext+loc+eocd
    for i in range(9):
        path=Path("PoppleHD-V1.0."+("zip" if i==8 else f"z{i+1:02}"))
        path.write_bytes(full[i*part:(i+1)*part])
    args=["./importer","files.tsv","PoppleHD-V1.0.zip","extracted"]
    run(args)
    for name,b in sources.items():assert (Path("extracted")/name).read_bytes()==b
    Path("PoppleHD-V1.0.z04").unlink()
    args[-1]="incomplete"
    run(args,1)
    assert not Path("incomplete").exists()
    print("9-piece ZIP64 read across volumes and missing volume rejection OK.")

if __name__=="__main__":
    check_lists()
    with tempfile.TemporaryDirectory() as tmp:
        os.chdir(tmp)
        flags=["c++","-std=c++17","-O2","-Wall","-Wextra"]
        if os.environ.get("EP_SANITIZE"): flags+=["-fsanitize=address,undefined","-fno-omit-frame-pointer"]
        run(flags+[str(ROOT/"Tests/film_cli.cpp"),str(ROOT/"Core/EPFilm.cpp"),"-o","film"])
        synth_film()
        run(flags+["-DEP_TEST_FIXTURES",str(ROOT/"Tests/cli.cpp"),str(ROOT/"Core/EPImport.cpp"),
                   "-o","importer","-lz"]+([] if platform.system()=="Darwin" else ["-lcrypto"]))
        synth_split()
