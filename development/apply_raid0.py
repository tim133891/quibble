#!/usr/bin/env python3
"""Apply the experimental read-path overlay to the exact pinned submodule."""
from pathlib import Path
import subprocess
root = Path(__file__).resolve().parent.parent
sub = root / "btrfs"
expected = "75d1593da5efd4beb89d56d19ccb2382720d7306"
if subprocess.check_output(["git", "-C", str(sub), "rev-parse", "HEAD"], text=True).strip() != expected:
    raise SystemExit("Wrong btrfs-efi revision")
path = sub / "src/btrfs.c"
if subprocess.check_output(["git", "-C", str(sub), "status", "--porcelain", "--", "src/btrfs.c"], text=True).strip():
    raise SystemExit("btrfs.c already modified; refusing to overwrite")
source = path.read_text()
start = source.index("static EFI_STATUS read_data(volume* vol,")
end = source.index("static int keycmp(", start)
if "FIXME - support RAID0." not in source[start:end]:
    raise SystemExit("Unexpected original read path")
path.write_text(source[:start] + (root / "development/raid0_read.inc").read_text() + "\n" + source[end:])
