#!/usr/bin/env python3
"""Regression checks on synthetic sizes and archive structures, without a game."""
from pathlib import Path
import runpy
import tempfile
import zipfile

shape = runpy.run_path(str(Path(__file__).with_name("run-core")))["snes_shape"]
with tempfile.TemporaryDirectory() as temp:
    folder = Path(temp)
    path = folder / "Name {Rev}.ZIP"
    for size, header, mismatch in ((32768, False, False), (33280, True, True),
                                   (1049088, True, False), (1311232, True, True)):
        for method in (zipfile.ZIP_DEFLATED, zipfile.ZIP_STORED):
            with zipfile.ZipFile(path, "w", compression=method) as archive:
                archive.writestr("nested/Program (U) [!].SMC", bytes(size))
            data = shape(path)
            assert data == dict(bytes=size, possible_copier_header=header, rc6_header_mismatch=mismatch)
    with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_BZIP2) as archive:
        archive.writestr("Test.sfc", bytes(32768))
    assert shape(path) == {"archive": "unsupported-compression", "method": 12}
    with zipfile.ZipFile(path, "w") as archive:
        archive.writestr("Readme.txt", b"")
    assert shape(path) == {"zip_candidates": 0}
    with zipfile.ZipFile(path, "a") as archive:
        archive.writestr("a.smc", b"x")
        archive.writestr("b.sfc", b"x")
    assert shape(path) == {"zip_candidates": 2}
    with zipfile.ZipFile(path, "w") as archive:
        archive.writestr("a.sfc", b"test-data")
    path.write_bytes(path.read_bytes().replace(b"test-data", b"test-Xata"))
    assert shape(path)["archive"] == "unreadable-or-unsupported"
    path.write_bytes(b"broken")
    assert shape(path)["archive"] == "unreadable-or-unsupported"
    assert list(folder.iterdir()) == [path]
print("PASS SNES archive preflight, header sizes, stored, deflated, bzip2, multi-member, CRC, malformed")
