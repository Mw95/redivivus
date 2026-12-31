#!/usr/bin/env python3
# Redivivus' own code, not recovered from any Blizzard binary.
"""Adds the rows of an AnimData text file to an AnimData.D2.

    python3 Redivivus/tools/merge_animdata.py AnimData.D2 WK.txt out/AnimData.D2

The text file is the tab-separated form that AnimData editors write: CofName, FramesPerDirection,
AnimationSpeed and FrameData000 to FrameData143. A row whose name the table already has replaces it.
The game reads the result from data/global/AnimData.D2. See docs/adding-classes.md.
"""
import struct
import sys

BLOCKS = 256
FRAMES = 144
RECORD = struct.Struct("<8sII%ds" % FRAMES)


def block_of(name):
    return sum(name.upper()) % BLOCKS


def read_d2(data):
    blocks, pos = [], 0
    for _ in range(BLOCKS):
        (count,) = struct.unpack_from("<I", data, pos)
        pos += 4
        blocks.append([RECORD.unpack_from(data, pos + i * RECORD.size) for i in range(count)])
        pos += count * RECORD.size
    if pos != len(data):
        raise ValueError("not an AnimData.D2: %d bytes left over" % (len(data) - pos))
    return blocks


def read_text(text):
    rows = [line.split("\t") for line in text.splitlines() if line.strip()]
    head = [name.strip().lower() for name in rows[0]]
    try:
        cof, frames, speed = (head.index(n) for n in ("cofname", "framesperdirection", "animationspeed"))
        flags = [head.index("framedata%03d" % i) for i in range(FRAMES)]
    except ValueError as error:
        raise ValueError("the text file lacks a column: %s" % error)
    for line, row in enumerate(rows[1:], 2):
        name = row[cof].strip().upper().encode("ascii")
        if not name:
            continue
        if len(name) != 7:
            raise ValueError("line %d: a COF name has 7 characters, not %r" % (line, name.decode()))
        yield name.ljust(8, b"\0"), int(row[frames]), int(row[speed]), bytes(int(row[i] or 0) for i in flags)


def main(source, text, out):
    with open(source, "rb") as file:
        blocks = read_d2(file.read())
    with open(text, encoding="latin-1") as file:
        added = list(read_text(file.read()))
    replaced = 0
    for record in added:
        name = record[0].rstrip(b"\0")
        block = blocks[block_of(name)]
        same = [i for i, old in enumerate(block) if old[0].split(b"\0")[0].upper() == name]
        replaced += len(same)
        for i in reversed(same):
            del block[i]
        block.append(record)
    with open(out, "wb") as file:
        for block in blocks:
            file.write(struct.pack("<I", len(block)))
            for record in block:
                file.write(RECORD.pack(*record))
    print("%s: %d rows added, %d replaced" % (out, len(added) - replaced, replaced))


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
