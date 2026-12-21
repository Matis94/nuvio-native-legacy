"""Verify the filesystem content of a Gitiles archive, independent of tar metadata."""

import hashlib
import json
from pathlib import PurePosixPath
import stat
import sys
import tarfile


def tree_digest(archive):
    records = {}
    seen = set()
    with tarfile.open(archive, "r:gz") as source:
        for member in source:
            path = PurePosixPath(member.name)
            if path.is_absolute() or ".." in path.parts or path in seen:
                raise ValueError(f"Unexpected archive path: {member.name}")
            if stat.S_IMODE(member.mode) & ~0o777:
                raise ValueError(f"Unexpected archive permissions: {member.name}")
            seen.add(path)
            if member.isdir():
                records[str(path)] = ["dir"]
                continue
            if member.isfile():
                with source.extractfile(member) as file:
                    digest = hashlib.file_digest(file, "sha256").hexdigest()
                records[str(path)] = ["file", bool(member.mode & 0o111), digest]
            elif member.issym():
                records[str(path)] = ["symlink", member.linkname]
            else:
                raise ValueError(f"Unexpected archive entry type: {member.name}")
    payload = json.dumps(records, sort_keys=True, separators=(",", ":"), ensure_ascii=True)
    return hashlib.sha256(payload.encode("ascii")).hexdigest()


if __name__ == "__main__":
    archive, *expected = sys.argv[1:]
    actual = tree_digest(archive)
    if expected and actual != expected[0]:
        sys.exit(f"{archive}: source tree SHA-256 {actual}, expected {expected[0]}")
    print(actual)
