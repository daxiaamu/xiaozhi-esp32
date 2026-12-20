"""Convert hanzi-writer-data 2.0.1 npm archive to compact stroke medians.

Source: https://github.com/chanind/hanzi-writer-data
Stroke data: Make Me a Hanzi, Arphic Public License.
Use: python build_hanzi_strokes.py hanzi-writer-data-2.0.1.tgz
"""

import json
import struct
import sys
import tarfile
from pathlib import Path, PurePosixPath


def build(source: Path, destination: Path) -> None:
    records = {}
    destination.mkdir(parents=True, exist_ok=True)
    with tarfile.open(source, "r:gz") as archive:
        for member in archive:
            name = PurePosixPath(member.name)
            if name.suffix != ".json" or len(name.stem) != 1:
                continue
            medians = json.load(archive.extractfile(member))["medians"]
            record = bytearray([len(medians)])
            for stroke in medians:
                record.append(len(stroke))
                for x, y in stroke:
                    record.extend((max(0, min(255, round(x * 255 / 1024))),
                                   max(0, min(255, round((900 - y) * 255 / 1024)))))
            records[ord(name.stem)] = record
        license_data = archive.extractfile("package/ARPHICPL.TXT").read()
    table = bytearray()
    payload = bytearray()
    for character, record in sorted(records.items()):
        table.extend(struct.pack("<II", character, len(payload)))
        payload.extend(record)
    (destination / "hanzi_strokes.bin").write_bytes(
        b"HZST" + struct.pack("<I", len(records)) + table + payload
    )
    (destination / "ARPHICPL.TXT").write_bytes(license_data)
    print(f"Packed {len(records)} characters ({len(table) + len(payload) + 8} bytes)")


if __name__ == "__main__":
    build(Path(sys.argv[1]), Path(__file__).resolve().parents[1] / "assets")
