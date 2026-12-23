#!/usr/bin/env python3
"""Checks PIF-3DS-Converter.exe: built with the protections it should have, and
loading only three of Windows' own DLLs at start-up. Prints its SHA-256.
    check_exe.py FILE.exe"""
import hashlib
import struct
import sys

ALLOWED = {"kernel32.dll", "advapi32.dll", "msvcrt.dll"}
WANTED = {0x0020: "high-entropy ASLR", 0x0040: "ASLR", 0x0100: "no executable data"}


def main(path):
    data = open(path, "rb").read()
    bad = []
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        sys.exit("not a Windows program")
    machine, count, stamp = struct.unpack_from("<HHI", data, pe + 4)
    opt = pe + 24
    if machine != 0x8664 or struct.unpack_from("<H", data, opt)[0] != 0x20B:
        bad.append("not 64-bit")
    if stamp:
        bad.append("has a timestamp, so the same source gives different files")
    flags = struct.unpack_from("<H", data, opt + 70)[0]
    bad += [f"missing: {name}" for bit, name in WANTED.items() if not flags & bit]
    dirs = [struct.unpack_from("<II", data, opt + 112 + 8 * i) for i in range(16)]
    if not dirs[5][0]:
        bad.append("no relocations, so ASLR can't move it")
    if dirs[0][0]:
        bad.append("exports functions")

    first = opt + struct.unpack_from("<H", data, pe + 20)[0]
    sections = [struct.unpack_from("<8sIIIIIIHHI", data, first + 40 * i) for i in range(count)]
    for s in sections:
        if s[9] & 0x20000000 and s[9] & 0x80000000:
            bad.append(f"section {s[0]!r} is both writable and executable")

    def at(rva):
        for s in sections:
            if s[2] <= rva < s[2] + max(s[1], s[3]):
                return rva - s[2] + s[4]
        sys.exit("broken import table")

    dlls, p = [], at(dirs[1][0])
    while True:
        name = struct.unpack_from("<I", data, p + 12)[0]
        if not name:
            break
        o = at(name)
        dlls.append(data[o:data.index(b"\0", o)].decode())
        p += 20
    bad += [f"loads {d} at start-up" for d in dlls if d.lower() not in ALLOWED]

    print(f"{path}: {len(data)} bytes, loads {', '.join(dlls)}")
    print(f"SHA-256 {hashlib.sha256(data).hexdigest()}")
    if bad:
        sys.exit("FAIL: " + "; ".join(bad))
    print("ok")


main(sys.argv[1])
