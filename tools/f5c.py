"""Prepare or independently check the disposable QEMU F5c image."""

import os
from pathlib import Path
import stat
import sys


IMAGE = Path("build/storage/f5c/opus-data.img")
SECTOR = 512
SIZE = 64 * 1024 * 1024
SCRATCH = 16
ASCENDING = bytes(range(256))


def expected_blocks(written):
    scratch = b"OPUS-F5C-UNUSED-" * 32
    if written:
        scratch = bytes(i ^ 0xA5 for i in range(256)) * 2
    return {
        8: ASCENDING + ASCENDING[::-1],
        15: b"OPUS-F5C-LEFT---" * 32,
        SCRATCH: scratch,
        17: b"OPUS-F5C-RIGHT--" * 32,
    }


def create():
    IMAGE.parent.mkdir(parents=True, exist_ok=True)
    # Never truncate an existing run, including a failed or partial write.
    with IMAGE.open("xb") as disk:
        disk.truncate(SIZE)
        for lba, block in expected_blocks(False).items():
            disk.seek(lba * SECTOR)
            disk.write(block)
        disk.flush()
        os.fsync(disk.fileno())


def check(written):
    info = IMAGE.lstat()
    regular = stat.S_ISREG(info.st_mode) and info.st_nlink == 1
    if not regular or info.st_size != SIZE:
        raise SystemExit(f"Refusing unexpected file or geometry at {IMAGE}")
    blocks = expected_blocks(written)
    empty = bytes(SECTOR)
    with IMAGE.open("rb") as disk:
        for lba in range(SIZE // SECTOR):
            if disk.read(SECTOR) != blocks.get(lba, empty):
                raise SystemExit(f"{IMAGE} differs at LBA {lba}. File kept.")


if __name__ == "__main__":
    if sys.argv[1:] == ["prepare"]:
        if not IMAGE.exists():
            create()
        check(False)
        print(f"Prepared {IMAGE}. OPUS may write only LBA 16.")
    elif sys.argv[1:] == ["verify"]:
        check(True)
        print("Host verified LBA 16 and all other blocks including 15 and 17.")
    else:
        raise SystemExit("Usage: python3 tools/f5c.py prepare|verify")
