#!/usr/bin/env python3
"""FILES.txt of a release: the SHA-256 of each file of a folder, as `sha256sum -b` writes them.

    tools/file_list.py dist/fastchess-gui [OUTPUT]

The program reads it to replace its own files, and those alone, by a new version's (gui/src/self_update.hpp): an
archive without it can be started, but not updated from the program.
"""

import hashlib
import sys
from pathlib import Path


def main() -> int:
    if len(sys.argv) not in (2, 3):
        print(__doc__, file=sys.stderr)
        return 2
    folder = Path(sys.argv[1])
    output = Path(sys.argv[2]) if len(sys.argv) == 3 else folder / "FILES.txt"
    lines = []
    for file in sorted(folder.rglob("*")):
        if file.is_file() and file.resolve() != output.resolve():
            lines.append(f"{hashlib.sha256(file.read_bytes()).hexdigest()} *{file.relative_to(folder).as_posix()}\n")
    if not lines:
        print(f"{folder}: no file", file=sys.stderr)
        return 1
    # Bytes, so that Windows writes the same.
    output.write_bytes("".join(lines).encode())
    return 0


if __name__ == "__main__":
    sys.exit(main())
