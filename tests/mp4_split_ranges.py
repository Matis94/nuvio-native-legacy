"""Move MP4 audio chunks about 1396 MiB away without changing packet bytes."""

import pathlib
import struct
import sys

source, target = map(pathlib.Path, sys.argv[1:])
data = bytearray(source.read_bytes())


def boxes(start, end):
    while start + 8 <= end:
        size, kind = struct.unpack_from(">I4s", data, start)
        assert 8 <= size <= end - start
        yield kind, start + 8, start + size
        start += size


def child(parent, kind):
    return next((lo, hi) for tag, lo, hi in boxes(*parent) if tag == kind)


def move_audio_chunks(moov, delta):
    moved = 0
    for tag, lo, hi in boxes(*moov):
        if tag != b"trak":
            continue
        media = child((lo, hi), b"mdia")
        handler, _ = child(media, b"hdlr")
        if data[handler + 8:handler + 12] != b"soun":
            continue
        table = child(child(media, b"minf"), b"stbl")
        offsets, _ = child(table, b"stco")
        count = struct.unpack_from(">I", data, offsets + 4)[0]
        for i in range(count):
            field = offsets + 8 + 4 * i
            original = struct.unpack_from(">I", data, field)[0]
            struct.pack_into(">I", data, field, original + delta)
        moved += count
    return moved


gap = 1396 * 1024 * 1024
payload, payload_end = child((0, len(data)), b"mdat")
mdat_start = payload - 8
assert move_audio_chunks(child((0, len(data)), b"moov"), len(data) + gap - mdat_start) > 1
with target.open("wb") as out:
    out.write(data)
    out.write(struct.pack(">I4s", gap, b"free"))
    out.seek(len(data) + gap)
    out.write(data[mdat_start:payload_end])
