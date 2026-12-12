#!/usr/bin/env python3
"""Extract the engine's code and data segments from Psion's Chess2.ovl.

Chess2.ovl is an MZ image. Under psion-uci its code segment is 0259
and its data segment 0B2E. In the load image (the file after its header)
the code starts at 0910. The data segment is not where the segment
numbers would put it (9660): the overlay loader moves it, and in memory
it is the image from 9B80 on (checked against a dump of DS at 0259:0368,
where only the 103 bytes start-up writes differ). The 520 bytes between
are another segment.

Writes extracted/code.bin, extracted/data.bin and extracted/relocs.txt
(the relocations, as image offset, segment:offset under psion-uci, and
the word they patch). Psion's files are looked up in $PSION_DIR, or in
psion-uci's data directory next to this repository.
"""

import hashlib
import os
import struct
import sys

SHA256 = "37b735722a51b54ac2201a4e2d7f18addc1ca7591399fe82d7298b60e5e27950"
LOAD_SEG = 0x01C8  # image segment 0 under psion-uci: 0259 - 0910/16
CODE_SEG = 0x0259
DATA_SEG = 0x0B2E
DATA_IMAGE_OFFSET = 0x9B80
CODE_END = (DATA_SEG - LOAD_SEG) * 16   # 9660

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.dirname(here)


def find_ovl():
    dirs = []
    if os.environ.get("PSION_DIR"):
        dirs.append(os.environ["PSION_DIR"])
    dirs.append(os.path.join(root, "..", "PSION", "psion-uci", "data"))
    for d in dirs:
        if not os.path.isdir(d):
            continue
        for name in os.listdir(d):
            if name.lower() == "chess2.ovl":
                return os.path.join(d, name)
    sys.exit("Chess2.ovl not found (set PSION_DIR)")


def main():
    path = find_ovl()
    raw = open(path, "rb").read()
    if hashlib.sha256(raw).hexdigest() != SHA256:
        sys.exit(f"{path}: wrong SHA-256")
    (sig, last, pages, nrel, hdr_par, _, _, _, _, _, _, _,
     rel_off, _) = struct.unpack("<14H", raw[:28])
    assert sig == 0x5A4D
    img = raw[hdr_par * 16:]
    code_off = (CODE_SEG - LOAD_SEG) * 16
    data_off = DATA_IMAGE_OFFSET
    out = os.path.join(root, "extracted")
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, "code.bin"), "wb").write(img[code_off:CODE_END])
    open(os.path.join(out, "data.bin"), "wb").write(img[data_off:])
    with open(os.path.join(out, "relocs.txt"), "w") as f:
        for i in range(nrel):
            off, seg = struct.unpack_from("<HH", raw, rel_off + 4 * i)
            lin = seg * 16 + off
            word = struct.unpack_from("<H", img, lin)[0]
            # Express the location relative to the code or data segment.
            if code_off <= lin < CODE_END:
                where = f"{CODE_SEG:04X}:{lin - code_off:04X}"
            elif lin >= data_off:
                where = f"{DATA_SEG:04X}:{lin - data_off:04X}"
            else:
                where = f"{LOAD_SEG:04X}:{lin:04X}"
            f.write(f"{lin:05X} {where} {word:04X}\n")
    print(f"code {CODE_END - code_off:#x} bytes, data "
          f"{len(img) - data_off:#x} bytes, {nrel} relocations -> {out}")


if __name__ == "__main__":
    main()
