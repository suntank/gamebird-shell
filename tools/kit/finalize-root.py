#!/usr/bin/env python3
"""Seal the OFFLINE temporary root volume before exporting allocated blocks."""
import argparse
import os
from pathlib import Path
import re
import subprocess


def run(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True,
                          env=dict(os.environ, LC_ALL="C")).stdout


def check(ok, error):
    if not ok:
        raise RuntimeError(error)


def seal(work):
    root = work / "root.ext4"
    check(root.is_file() and not root.is_symlink() and root.stat().st_size == 10 * 1024**3,
          "Use only a private 10 GiB staged root file")
    check("PROVISION-COMPLETE" in (work / "provision.log").read_text(errors="replace"),
          "ARM guest did not finish installing or unmounting the target")
    check(run("blkid", "-p", "-s", "UUID", "-o", "value", root).strip()
          == "a76206bf-fc14-4209-834e-7fc7275f6735", "Unexpected root UUID")
    run("e2fsck", "-fn", root)
    receipt = "etc/gamebird/kit-build.sha256"
    check(run("debugfs", "-R", "cat /" + receipt, root) ==
          (work / "staging/protected/root" / receipt).read_text(), "Expected Game Bird kit receipt")
    # Older reference volumes may predate the swap-file exclusion. Drop only
    # this regular file on the staged root and omit freed sectors on export.
    info = run("debugfs", "-R", "stat /var/swap", root)
    if info:
        check("Type: regular" in info and re.search(r"Links:\s+1\s+", info),
              "Unexpected swap file type or link count")
        run("debugfs", "-w", "-R", "rm /var/swap", root)
        check(not run("debugfs", "-R", "stat /var/swap", root), "Swap still present")
    # Regenerate the journal so package transaction metadata cannot travel
    # to another card. Only the new journal's blocks will be exported.
    run("tune2fs", "-O", "^has_journal", root)
    run("tune2fs", "-j", root)
    check("has_journal" in run("tune2fs", "-l", root), "Missing journal")
    print(run("e2fsck", "-fn", root).strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("work", type=Path)
    seal(parser.parse_args().work.resolve(strict=True))
