#!/usr/bin/env python3
"""Make the sw_xnes flash data image from a directory of local iNES files."""

import argparse
import os
from pathlib import Path
import struct
import tempfile
import unicodedata


# Keep the directory layout in sync with app_xnes/src/cartridge_library.h.
HEADER = struct.Struct("<4sI")
ENTRY = struct.Struct("<II48s")
MAX_GAMES = 128
DATA_BYTES = 7 * 1024 * 1024  # 8 MiB flash minus the 1 MiB boot partition.
ROM_BYTES = 384 * 1024
MAPPERS = {0, 1, 2, 3, 4, 7}
GLYPHS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -."


def read_rom(path):
    with path.open("rb") as source:
        header = source.read(16)
        if len(header) != 16 or header[:4] != b"NES\x1a":
            raise ValueError("not an iNES file")
        if (header[7] & 0x0C) == 8:
            raise ValueError("NES 2.0 is not supported")

        mapper = header[6] >> 4
        if not any(header[12:16]):
            mapper |= header[7] & 0xF0
        if mapper not in MAPPERS:
            raise ValueError(f"mapper {mapper} is not supported")

        prg = header[4] * 16384
        chr_rom = header[5] * 8192
        if not prg or (mapper == 3 and not chr_rom) or (mapper == 7 and prg % 32768):
            raise ValueError("invalid cartridge size for this mapper")
        if prg + chr_rom > ROM_BYTES:
            raise ValueError(f"{(prg + chr_rom) // 1024} KiB exceeds the 384 KiB cartridge limit")

        trainer = 512 if header[6] & 4 else 0
        payload = source.read(trainer + prg + chr_rom)
        if len(payload) != trainer + prg + chr_rom:
            raise ValueError("truncated iNES file")
        return header + payload


def display_title(path):
    name = unicodedata.normalize("NFKD", path.stem).encode("ascii", "ignore").decode("ascii")
    title = "".join(letter if letter in GLYPHS else " " for letter in name.upper())
    return (" ".join(title.split()) or "UNTITLED").encode("ascii")[:47]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom_directory", type=Path)
    parser.add_argument("output", type=Path, help="output data partition image (.xneslib)")
    args = parser.parse_args()
    if not args.rom_directory.is_dir():
        parser.error(f"not a ROM directory: {args.rom_directory}")
    if args.output.suffix.lower() != ".xneslib":
        parser.error("use a .xneslib output path (ignored by Git)")

    paths = sorted(args.rom_directory.iterdir(), key=lambda path: (path.name.casefold(), path.name))
    titles_and_roms = []
    total_bytes = HEADER.size
    for path in paths:
        if path.suffix.lower() != ".nes" or not path.is_file():
            continue
        try:
            rom = read_rom(path)
        except (ValueError, OSError) as exc:
            print(f"Skipped {path.name}: {exc}")
            continue
        total_bytes += ENTRY.size + len(rom)
        if len(titles_and_roms) == MAX_GAMES or total_bytes > DATA_BYTES:
            parser.error("library is full; select fewer ROMs")
        titles_and_roms.append((display_title(path), rom))

    if not titles_and_roms:
        parser.error("no supported ROMs found")

    # A failed write must not replace an existing good library.
    temp_path = None
    try:
        with tempfile.NamedTemporaryFile(dir=args.output.parent, suffix=".xneslib", delete=False) as output:
            temp_path = Path(output.name)
            count = len(titles_and_roms)
            output.write(HEADER.pack(b"XNS1", count))
            offset = HEADER.size + count * ENTRY.size
            for title, rom in titles_and_roms:
                output.write(ENTRY.pack(offset, len(rom), title))
                offset += len(rom)
            for _, rom in titles_and_roms:
                output.write(rom)
        os.replace(temp_path, args.output)
    except OSError as exc:
        parser.error(str(exc))
    finally:
        if temp_path is not None:
            temp_path.unlink(missing_ok=True)

    print(f"Packed {count} games ({total_bytes:,} bytes) into {args.output}")


if __name__ == "__main__":
    main()
