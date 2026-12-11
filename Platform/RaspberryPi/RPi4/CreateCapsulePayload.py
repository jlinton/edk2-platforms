#!/usr/bin/env python3
"""Prepare the RPi4 system firmware payload for EDK II GenerateCapsule."""

# SPDX-License-Identifier: BSD-2-Clause-Patent

import argparse
from pathlib import Path
import struct

FD_SIZE = 0x3D0000
EEPROM_SIZE = 0x80000
RECORD_END = 0x4F000
BOOT_RECORD = 0x55AAF00F
RECORD_MASK = 0xFFFFF00F
PAD_RECORD = 0x55AAFEEF
NAMED_RECORDS = {0x55AAF11F, 0x55AAF33F, 0x55AAF44F}
VL805_RECORDS = {b"vl805hub.bin", b"vl805mcu.bin"}


def extract_boot_records(eeprom):
    """Return authenticated boot code records with no board data or VL805."""
    if (len(eeprom) != EEPROM_SIZE or
            eeprom[RECORD_END:RECORD_END + 4096] != b"\xff" * 4096):
        raise ValueError("expected a packed 512 KiB resident EEPROM image")

    offset = 0
    records = []
    names = set()
    while offset + 8 <= RECORD_END:
        magic, length = struct.unpack_from(">II", eeprom, offset)
        end = (offset + 8 + length + 7) & ~7
        if ((magic & RECORD_MASK) != BOOT_RECORD or
                (offset == 0) != (magic == BOOT_RECORD) or
                length == 0 or end > RECORD_END):
            raise ValueError(f"invalid EEPROM record at 0x{offset:x}")

        if magic in NAMED_RECORDS:
            if length < 16:
                raise ValueError(f"short EEPROM record at 0x{offset:x}")
            name = eeprom[offset + 8:offset + 20].split(b"\0", 1)[0]
            if name in names:
                raise ValueError(f"duplicate EEPROM record: {name!r}")
            names.add(name)
            if name not in VL805_RECORDS:
                records.append(eeprom[offset:end])
        elif magic != PAD_RECORD:
            records.append(eeprom[offset:end])

        offset = end

    if offset != RECORD_END or not {b"bootmain", *VL805_RECORDS} <= names:
        raise ValueError("incomplete resident EEPROM record chain")

    return b"".join(records)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fd", type=Path, required=True, help="RPi4 RPI_EFI.fd")
    parser.add_argument("--eeprom", type=Path, required=True,
                        help="packed resident pieeprom.bin")
    parser.add_argument("--serial", type=lambda value: int(value, 16), default=0,
                        help="accept only the board with this serial number "
                             "(hexadecimal); default: any board running this firmware")
    parser.add_argument("--migrate", action="store_true",
                        help="produce a first-install payload for stock EEPROM")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    try:
        fd = args.fd.read_bytes()
        if len(fd) != FD_SIZE or fd[0x20028:0x2002C] != b"_FVH":
            raise ValueError("expected a complete RPi4 RPI_EFI.fd")
        if not 0 <= args.serial < 1 << 64:
            raise ValueError("board serial must fit in 64 bits")
        boot_records = extract_boot_records(args.eeprom.read_bytes())
        version = 2 if args.migrate else 1
        header = struct.pack("<4sIQ", b"RPU1", version, args.serial)
        args.output.write_bytes(header + fd + boot_records)
    except (OSError, ValueError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
