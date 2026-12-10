#!/usr/bin/env python3
"""Decrypts the game's encrypted assets (PNG pictures, config/*.xml, config/string/*.xml).

  decrypt.py OUTDIR FILE...    writes the decrypted copy of each FILE into OUTDIR under the same name

DroidHang's scheme (docs/research/apk-analysis.md, "Шифрование ресурсов"): bytes 0-7 are XORed with HEAD,
every byte from offset 8 on with KEY[offset % 11]. A file counts as encrypted when its first 8 bytes
decrypt to a PNG signature or to the start of an XML file (with or without a UTF-8 BOM); other files are
copied unchanged.
"""
import os
import sys

HEAD = bytes.fromhex('1ca34b127784aa3b')
KEY = bytes.fromhex('7ceeeff2a03b2bcc2bb223')
STARTS = (bytes.fromhex('89504e470d0a1a0a'), b'<?xml', b'\xef\xbb\xbf<?xml')


def is_encrypted(data):
    head = bytes(a ^ b for a, b in zip(data[:8], HEAD))
    return len(data) >= 8 and head.startswith(STARTS)


def decrypt(data):
    if not is_encrypted(data):
        return data
    out = bytearray(data)
    for i in range(8):
        out[i] ^= HEAD[i]
    for i in range(8, len(out)):
        out[i] ^= KEY[i % 11]
    return bytes(out)


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for f in sys.argv[2:]:
        with open(os.path.join(out, os.path.basename(f)), 'wb') as w:
            w.write(decrypt(open(f, 'rb').read()))
