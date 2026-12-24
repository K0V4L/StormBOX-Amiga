#!/usr/bin/env python3
"""make_lha.py archive.lha file=name-in-archive...  Stores files uncompressed (-lh0-), so that no
LHA packer is needed on the build computer."""
import os
import struct
import sys
import time


def crc16(data):
    table = []
    for i in range(256):
        for _ in range(8):
            i = i >> 1 ^ (0xA001 if i & 1 else 0)
        table.append(i)
    crc = 0
    for b in data:
        crc = crc >> 8 ^ table[(crc ^ b) & 255]
    return crc


with open(sys.argv[1], "wb") as out:
    for arg in sys.argv[2:]:
        path, name = arg.split("=")
        data = open(path, "rb").read()
        t = time.localtime(int(os.environ.get("SOURCE_DATE_EPOCH", time.time())))
        dos = (t.tm_year - 1980) << 25 | t.tm_mon << 21 | t.tm_mday << 16 | t.tm_hour << 11 | t.tm_min << 5 | t.tm_sec // 2
        body = b"-lh0-" + struct.pack("<IIIBB", len(data), len(data), dos, 0x20, 0)
        body += bytes([len(name)]) + name.encode() + struct.pack("<H", crc16(data))
        out.write(bytes([len(body), sum(body) & 255]) + body + data)
    out.write(b"\0")
