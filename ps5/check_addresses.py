"""Checks that the bytes OrbiSkate expects at each address are in a skate. PS4 eboot.bin (a fake SELF or a plain ELF).

    python tools/check_addresses.py ps4-pkg/extracted/Image0/eboot.bin [orbiskate/src/build/ps4-1.29/addr.h]
"""
import re
import struct
import sys
from pathlib import Path

PT_LOAD, PT_SCE_RELRO = 1, 0x61000010


def segments(data):
    """(vaddr, bytes) of every loaded segment."""
    entries = []
    elf = 0
    if data[:4] == b"\x4f\x15\x3d\x1d":
        count = struct.unpack_from("<H", data, 0x18)[0]
        entries = [struct.unpack_from("<4Q", data, 0x20 + 32 * i) for i in range(count)]
        elf = 0x20 + 32 * count
    if data[elf:elf + 4] != b"\x7fELF":
        sys.exit("Not an ELF or a fake SELF.")
    phoff = struct.unpack_from("<Q", data, elf + 0x20)[0]
    phentsize, phnum = struct.unpack_from("<HH", data, elf + 0x36)
    found = []
    for index in range(phnum):
        kind, _, offset, vaddr, _, filesz = struct.unpack_from("<IIQQQQ", data, elf + phoff + index * phentsize)
        if kind not in (PT_LOAD, PT_SCE_RELRO) or not filesz:
            continue
        if entries:
            match = [e for e in entries if e[0] & 0x800 and (e[0] >> 20) & 0xFFF == index]
            if not match:
                sys.exit(f"The SELF has no data for segment {index}.")
            flags, offset, size, _ = match[0]
            if flags & 0xA:  # encrypted or compressed
                sys.exit(f"Segment {index} is encrypted or compressed: this eboot is not decrypted.")
        found.append((vaddr, data[offset:offset + filesz]))
    return sorted(found)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    root = Path(__file__).resolve().parent.parent
    header = Path(sys.argv[2]) if len(sys.argv) > 2 else root / "src/build/ps4-1.29/addr.h"
    loaded = segments(Path(sys.argv[1]).read_bytes())
    base = loaded[0][0]  # g_base is the address of the module's first segment (src/core/memory.c)
    site = re.compile(r'\{"(\w+)",\s*0x([0-9a-fA-F]+)ull,\s*(\d+),\s*\{([^}]*)\}\}')
    matched, wrong = 0, []
    for name, offset, length, values in site.findall(header.read_text(encoding="utf-8")):
        address = base + int(offset, 16)
        expected = bytes(int(v, 16) for v in values.split(",")[:int(length)])
        actual = b""
        for vaddr, content in loaded:
            if vaddr <= address < vaddr + len(content):
                actual = content[address - vaddr:address - vaddr + len(expected)]
        if actual == expected:
            matched += 1
        else:
            wrong.append(f"  {name} at {offset}: expected {expected[:8].hex()} got {actual[:8].hex() or 'nothing'}")
    print(f"{header.parent.name}: {matched} of {matched + len(wrong)} sites match")
    print("\n".join(wrong[:40]))
    sys.exit(1 if wrong or not matched else 0)


if __name__ == "__main__":
    main()
