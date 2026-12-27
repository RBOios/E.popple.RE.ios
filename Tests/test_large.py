"""Optional stress test. Requires 6 GB of free disk. No game files needed."""
import hashlib, os, platform, subprocess, tempfile, zipfile
from pathlib import Path
root=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(dir=root) as tmp:
    os.chdir(tmp)
    flags = ["c++", "-std=c++17", "-O2", str(root/"Core/EPImport.cpp"),
             str(root/"Tests/cli.cpp"), "-lz", "-o", "strict"]
    if platform.system() != "Darwin": flags.append("-lcrypto")
    subprocess.run(flags,check=True)
    block=b'\0'*1048576
    with open("synthetic.tsv","w",encoding="utf8") as dest, zipfile.ZipFile("synthetic.zip","w",compression=8,compresslevel=1) as z:
        for line in (root/"Resources/epfiles.tsv").read_text(encoding="utf8").splitlines():
            size,_,name=line.split("\t")
            h=hashlib.sha256()
            left=int(size)
            with z.open("EPv1.0.2612211015/"+name,"w",force_zip64=True) as target:
                while left:
                    part=block[:min(left,len(block))]
                    h.update(part)
                    target.write(part)
                    left-=len(part)
            print(size,h.hexdigest(),name,sep="\t",file=dest)
    print("Synthetic ZIP ready",flush=True)
    for path in ["synthetic.zip","-"]:
        subprocess.run(["./strict","synthetic.tsv",path,"install"],check=True)
    assert Path("install/Play/Remaster/packs/images.pak").stat().st_size == 3246460010
    Path("install/Play/Remaster/game-settings.ini").write_text("changed")
    for flag in ["--sizes","--play"]:
        subprocess.run(["./strict","synthetic.tsv",flag,"install/Play"],check=True)
    assert Path("install/Play/Remaster/game-settings.ini").read_text()=="changed"
