"""Move MP4 audio chunks far from the video without changing packet bytes.

Usage: source target [lead_mib gap_mib]. lead_mib also pushes the video away
from the start of the file, as when playback is near the end of a long film."""

import pathlib
import struct
import sys

source, target = map(pathlib.Path, sys.argv[1:3])
lead_mib, gap_mib = map(int, sys.argv[3:5] or (0, 1396))
data = bytearray(source.read_bytes())


def boxes(start, end):
    while start + 8 <= end:
        size, kind = struct.unpack_from(">I4s", data, start)
        assert 8 <= size <= end - start
        yield kind, start + 8, start + size
        start += size


def child(parent, kind):
    return next((lo, hi) for tag, lo, hi in boxes(*parent) if tag == kind)


def move_chunks(moov, wanted, delta):
    moved = 0
    for tag, lo, hi in boxes(*moov):
        if tag != b"trak":
            continue
        media = child((lo, hi), b"mdia")
        handler, _ = child(media, b"hdlr")
        if data[handler + 8:handler + 12] != wanted:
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


lead, gap = lead_mib * 1024 * 1024, gap_mib * 1024 * 1024
payload, payload_end = child((0, len(data)), b"mdat")
mdat_start = payload - 8
# Layout: header, free(lead), original file from mdat on (video), free(gap), mdat copy (audio).
video_end = len(data) + lead
moov = child((0, len(data)), b"moov")
assert moov[1] <= mdat_start, "the fixture needs +faststart"
if lead:
    assert move_chunks(moov, b"vide", lead) > 0
assert move_chunks(moov, b"soun", video_end + gap - mdat_start) > 1
with target.open("wb") as out:
    out.write(data[:mdat_start])
    if lead:
        out.write(struct.pack(">I4s", lead, b"free"))
        out.seek(mdat_start + lead)
    out.write(data[mdat_start:])
    out.write(struct.pack(">I4s", gap, b"free"))
    out.seek(video_end + gap)
    out.write(data[mdat_start:payload_end])
