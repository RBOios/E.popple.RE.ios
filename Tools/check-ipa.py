#!/usr/bin/env python3
"""Fail the job if the device app, resource, or expected signing state is missing."""
import sys, plistlib, struct, zipfile
from pathlib import Path

with zipfile.ZipFile(sys.argv[1]) as ipa:
    assert ipa.testzip() is None
    prefix = "Payload/EPPort.app/"
    assert all(item == "Payload/" or item.startswith(prefix) for item in ipa.namelist())
    info = plistlib.loads(ipa.read(prefix+"Info.plist"))
    assert info["CFBundleExecutable"] == "EPPort" and info["CFBundlePackageType"] == "APPL"
    assert info["CFBundleSupportedPlatforms"] == ["iPhoneOS"]
    assert info["CFBundleIdentifier"] == "local.ephd01.ios"
    assert info["UIFileSharingEnabled"] and info["LSSupportsOpeningDocumentsInPlace"]
    assert not any(name.endswith(".log") for name in ipa.namelist())
    binary = ipa.read(prefix+"EPPort")
    magic,cpu,_,kind = struct.unpack_from("<IIII", binary)
    assert (magic,cpu,kind) == (0xfeedfacf,0x0100000c,2), "Expected arm64 device Mach-O"
    assert (ipa.getinfo(prefix+"EPPort").external_attr >> 16) & 0o111
    adhoc = sys.argv[2:] == ["--adhoc"]
    assert len(set(ipa.namelist())) == len(ipa.namelist())
    assert not any(x.endswith(".mobileprovision") for x in ipa.namelist())
    assert (prefix+"_CodeSignature/CodeResources" in ipa.namelist()) == adhoc
    ncmds, sizeofcmds = struct.unpack_from("<II", binary, 16)
    pos, signatures = 32, 0
    for i in range(ncmds):
        cmd, size = struct.unpack_from("<II", binary, pos)
        assert size >= 8 and pos + size <= 32 + sizeofcmds <= len(binary)
        if cmd == 0x1d:  # LC_CODE_SIGNATURE
            signatures += 1
            offset, length = struct.unpack_from("<II", binary, pos + 8)
            assert length > 0 and offset + length <= len(binary)
        pos += size
    assert pos == 32 + sizeofcmds and signatures == int(adhoc)
    if adhoc:
        plistlib.loads(ipa.read(prefix+"_CodeSignature/CodeResources"))
    else:
        assert not any("/_CodeSignature/" in x for x in ipa.namelist())
    for name in ["epfiles.tsv", "pcfiles.tsv", "pc11.tsv", "films.tsv"]:
        assert ipa.read(prefix+name) == (Path(__file__).resolve().parents[1]/"Resources"/name).read_bytes()
    assert ipa.getinfo(prefix+"Assets.car").file_size > 0
    plistlib.loads(ipa.read(prefix+"PrivacyInfo.xcprivacy"))
    print("Re-sign package checked" if adhoc else "Unsigned device package checked",info["CFBundleShortVersionString"],info["CFBundleVersion"])
