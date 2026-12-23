#!/usr/bin/env python3
"""Assert that a built CIA requests the New 3DS settings we rely on.

Reads the (unencrypted) NCCH exheader of the first content and checks the
ARM11 local system capabilities in both the ACI and the AccessDesc:
  flag1 bit0 = EnableL2Cache, bit1 = 804 MHz;  flag2 bits0-3 = New3DS mode (1 = 124 MB).
Layout per 3dbrew "NCCH/Extended Header". Usage: check_cia.py <file.cia>
"""
import struct
import sys


def align64(x):
    return (x + 63) // 64 * 64


def main(path):
    d = open(path, "rb").read()
    hdr, _type, _ver, cert, tik, tmd, _meta, _content = struct.unpack_from("<IHHIIIIQ", d, 0)
    ncch = align64(hdr) + align64(cert) + align64(tik) + align64(tmd)
    if d[ncch + 0x100:ncch + 0x104] != b"NCCH":
        print("no NCCH at expected offset")
        return 1
    exheader = ncch + 0x200
    ok = True
    for name, caps in (("ACI", exheader + 0x200), ("AccessDesc", exheader + 0x600)):
        flag1, flag2 = d[caps + 0xC], d[caps + 0xD]
        l2, fast, mode = flag1 & 1, (flag1 >> 1) & 1, flag2 & 0xF
        print(f"{name}: L2={l2} 804MHz={fast} new3ds_mode={mode}")
        ok &= l2 == 1 and fast == 1 and mode == 1
    print("OK" if ok else "MISMATCH")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
