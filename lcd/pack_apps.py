"""Package both RP2040 apps as one UF2 for the BOOTSEL drive."""
from pathlib import Path
from struct import unpack_from, pack_into

build = Path(__file__).resolve().parent / "build"
regions = (
    ("digit_recognition", 0x10000000, 0x10140000),
    ("letter_recognition", 0x10140000, 0x10200000),
)
blocks = []
addresses = set()
for name, start, end in regions:
    source = (build / f"{name}.uf2").read_bytes()
    if not source or len(source) % 512:
        raise ValueError(f"{name} contains incomplete UF2 blocks")
    for position in range(0, len(source), 512):
        block = bytearray(source[position:position + 512])
        first, second, flags, address, length, _, _, family = unpack_from("<8I", block)
        if ((first, second, flags, family) != (0x0A324655, 0x9E5D5157, 0x2000, 0xE48BFF56)
                or unpack_from("<I", block, 508)[0] != 0x0AB16F30):
            raise ValueError(f"{name} contains an invalid RP2040 UF2 block")
        if length != 256 or address % 256 or not start <= address <= end - length:
            raise ValueError(f"{name} contains an out-of-range block at {address:#010x}")
        if address in addresses:
            raise ValueError(f"Repeated flash block at {address:#010x}")
        addresses.add(address)
        blocks.append(block)
    if start not in addresses:
        raise ValueError(f"{name} has no block at its expected flash base")
for index, block in enumerate(blocks):
    pack_into("<2I", block, 20, index, len(blocks))
output = build / "assignment3_both_apps.uf2"
output.write_bytes(b"".join(blocks))
print(f"Packed {len(blocks)} blocks into {output}")
