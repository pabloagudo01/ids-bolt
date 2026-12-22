#!/usr/bin/env python3
"""Remove build-host toolchain paths from WASM binaries (in place).

The prebuilt wasi-sdk sysroot embeds a libcxxabi assertion filename that contains the
machine path where wasi-sdk itself was built (an absolute home-directory path).
It is only an assertion message string; shortening it in place to a relative path keeps
behavior identical and keeps published binaries free of absolute user paths.
"""
import re
import sys
from pathlib import Path

HOME_PREFIX = b"/" + b"Users/"
PATTERN = re.compile(HOME_PREFIX + rb"/[^\x00]*?/libcxxabi/src/private_typeinfo\.cpp")
REPLACEMENT = b"libcxxabi/src/private_typeinfo.cpp"


def main() -> int:
    for arg in sys.argv[1:]:
        p = Path(arg)
        data = p.read_bytes()

        def repl(m: re.Match) -> bytes:
            src = m.group(0)
            return REPLACEMENT + b"\x00" * (len(src) - len(REPLACEMENT))

        new, count = PATTERN.subn(repl, data)
        if count:
            p.write_bytes(new)
        print(f"{p.name}: toolchain path strings sanitized: {count}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
