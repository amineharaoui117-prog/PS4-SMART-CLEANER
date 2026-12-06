#!/usr/bin/env python3
"""Read-only audit prototype. Scans a host directory only; never deletes files."""
from __future__ import annotations
import argparse
from pathlib import Path

GIB = 1024 ** 3
MIB = 1024 ** 2

def scan_directory(root: Path):
    if not root.exists():
        raise FileNotFoundError(f"Path does not exist: {root}")
    if not root.is_dir():
        raise NotADirectoryError(f"Not a directory: {root}")
    count, total, largest = 0, 0, []
    for item in root.rglob("*"):
        try:
            if item.is_file() and not item.is_symlink():
                size = item.stat().st_size
                count += 1
                total += size
                largest.append((size, str(item)))
        except (PermissionError, OSError):
            continue
    largest.sort(key=lambda pair: pair[0], reverse=True)
    return count, total, largest[:10]

def main():
    parser = argparse.ArgumentParser(description="Read-only scan; no files are deleted.")
    parser.add_argument("--path", type=Path,
        default=Path(__file__).resolve().parent.parent / "sample")
    args = parser.parse_args()
    try:
        count, total, largest = scan_directory(args.path)
    except (FileNotFoundError, NotADirectoryError) as exc:
        parser.error(str(exc))
    print("=== PS4 SMART CLEANER | READ-ONLY AUDIT ===")
    print(f"Scanned path: {args.path.resolve()}")
    print(f"Files: {count}")
    print(f"Total size: {total / GIB:.3f} GB")
    print("\nLargest files:")
    for size, name in largest:
        print(f"{size / MIB:10.2f} MB | {name}")
    print("\nAudit complete. No files were deleted or modified.")
    print("This scans the host path only; it does not access a PS4 HDD.")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
