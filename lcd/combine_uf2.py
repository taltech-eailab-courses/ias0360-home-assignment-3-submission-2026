"""Combine images into full flash sectors for RP2040 BOOTSEL.

The RP2040 ROM tracks sector erasure by block_no // 16, not by the
physical target address. Every group of 16 output blocks must therefore
belong to one physical 4 KiB flash sector, including padding pages.
"""
from pathlib import Path
import struct
import sys
build = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).parent / "build"
pages = {}
template = None
for name in ("application1", "application2"):
    data = (build / (name + ".uf2")).read_bytes()
    if len(data) % 512:
        raise ValueError("Invalid UF2 length")
    for offset in range(0, len(data), 512):
        block = bytearray(data[offset:offset + 512])
        if struct.unpack_from("<II", block) != (0x0A324655, 0x9E5D5157):
            raise ValueError("Invalid UF2 magic")
        address, size = struct.unpack_from("<II", block, 12)
        if size != 256 or address % 256:
            raise ValueError("Expected aligned 256-byte flash pages")
        if address in pages:
            raise ValueError("Overlapping images")
        pages[address] = block
        template = block
sectors = sorted({address & ~0xFFF for address in pages})
blocks = []
for sector in sectors:
    for address in range(sector, sector + 4096, 256):
        block = pages.get(address)
        if block is None:
            block = bytearray(template)
            struct.pack_into("<I", block, 12, address)
            block[32:288] = bytes([255]) * 256
        blocks.append(block)
for index, block in enumerate(blocks):
    struct.pack_into("<II", block, 20, index, len(blocks))
    address = struct.unpack_from("<I", block, 12)[0]
    assert (index % 16) == ((address % 4096) // 256)
output = build / "switching.uf2"
output.write_bytes(b"".join(blocks))
print(output, len(blocks), "sector-aligned blocks")
