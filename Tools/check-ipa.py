#!/usr/bin/env python3
"""Fail the job if the device app, resource, or unsigned payload is missing."""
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
    assert not any("/_CodeSignature/" in x or x.endswith(".mobileprovision") for x in ipa.namelist())
    for name in ["epfiles.tsv", "pcfiles.tsv", "films.tsv"]:
        assert ipa.read(prefix+name) == (Path(__file__).resolve().parents[1]/"Resources"/name).read_bytes()
    assert ipa.getinfo(prefix+"Assets.car").file_size > 0
    plistlib.loads(ipa.read(prefix+"PrivacyInfo.xcprivacy"))
    print("Unsigned device package checked",info["CFBundleShortVersionString"],info["CFBundleVersion"])
