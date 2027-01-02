#!/usr/bin/env python3
"""Writes the committed inputs for metadata_fuzz, ipc_fuzz and settings_fuzz (tests/fuzz). Every byte is synthetic; see README.md.

    python tests/fuzz/corpus/generate.py           # write seeds/, regressions/, ipc/ and settings/
    python tests/fuzz/corpus/generate.py --check   # fail if the committed files differ from this script
"""
import json
import re
import struct
import sys
from pathlib import Path

ASCII, SHORT, LONG, RATIONAL, SRATIONAL = 2, 3, 4, 5, 10
MAKE, MODEL, EXIF_IFD, GPS_IFD = 0x010F, 0x0110, 0x8769, 0x8825
EXPOSURE_TIME, FNUMBER = 0x829A, 0x829D
UINT32_MAX = 0xFFFFFFFF
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


class Tiff:
    """Lays out IFDs one after another, with each IFD's out-of-line values right behind it."""

    def __init__(self, order="<"):
        self.order = order

    def pack(self, fmt, *values):
        return struct.pack(self.order + fmt, *values)

    def header(self, first_ifd=8):
        return (b"II" if self.order == "<" else b"MM") + self.pack("HI", 42, first_ifd)

    def entry(self, tag, kind, count, value):
        """One entry; value is the four inline bytes, or an int written as a 32-bit offset or value."""
        raw = value.ljust(4, b"\0") if isinstance(value, bytes) else self.pack("I", value)
        return self.pack("HHI", tag, kind, count) + raw

    def ifd(self, offset, fields, next_ifd=0):
        """fields: (tag, type, count, data bytes, or an int for a 32-bit value)."""
        values_at = offset + 2 + 12 * len(fields) + 4
        entries, values = b"", b""
        for tag, kind, count, data in fields:
            if isinstance(data, bytes) and len(data) > 4:
                entries += self.entry(tag, kind, count, values_at + len(values))
                values += data + b"\0" * (len(data) % 2)
            else:
                entries += self.entry(tag, kind, count, data)
        return self.pack("H", len(fields)) + entries + self.pack("I", next_ifd) + values


def valid_tiff(order):
    """IFD0 with an Exif and a GPS sub-IFD, reaching each value type the parser formats."""
    t = Tiff(order)

    def text(tag, value):
        data = value.encode() + b"\0"
        return (tag, ASCII, len(data), data)

    exif_fields = [
        (EXPOSURE_TIME, RATIONAL, 1, t.pack("II", 1, 250)), (FNUMBER, RATIONAL, 1, t.pack("II", 28, 10)),
        (0x8822, SHORT, 1, t.pack("H", 3)), (0x8827, SHORT, 1, t.pack("H", 100)),
        text(0x9003, "2000:01:01 00:00:00"), (0x9204, SRATIONAL, 1, t.pack("ii", -1, 3)),
        (0x9207, SHORT, 1, t.pack("H", 5)), (0x9209, SHORT, 1, t.pack("H", 1)),
        (0x920A, RATIONAL, 1, t.pack("II", 50, 1)), (0xA001, SHORT, 1, t.pack("H", 1)),
        (0xA405, SHORT, 1, t.pack("H", 75)), text(0xA434, "Example Lens"),
    ]
    gps_fields = [
        text(1, "N"), (2, RATIONAL, 3, t.pack("6I", 1, 1, 2, 1, 3, 1)),
        text(3, "W"), (4, RATIONAL, 3, t.pack("6I", 4, 1, 5, 1, 6, 1)), (6, RATIONAL, 1, t.pack("II", 7, 1)),
    ]

    def ifd0(exif_at, gps_at):
        return t.ifd(8, [
            text(MAKE, "Example"), text(MODEL, "Synthetic"), (0x0112, SHORT, 1, t.pack("H", 6)),
            text(0x0131, "generate.py"), text(0x013B, "Nobody"), text(0x8298, "None"),
            (EXIF_IFD, LONG, 1, exif_at), (GPS_IFD, LONG, 1, gps_at)])

    exif_at = 8 + len(ifd0(0, 0))
    exif = t.ifd(exif_at, exif_fields)
    gps_at = exif_at + len(exif)
    return t.header() + ifd0(exif_at, gps_at) + exif + t.ifd(gps_at, gps_fields)


def xmp():
    return (b'<x:xmpmeta xmlns:x="adobe:ns:meta/" xmlns:dc="http://purl.org/dc/elements/1.1/">'
            b"<dc:title>Title</dc:title><dc:creator>Nobody</dc:creator>"
            b"<dc:description>Text</dc:description><dc:rights>None</dc:rights></x:xmpmeta>")


def jpeg(*segments):
    body = b"".join(b"\xff" + bytes([marker]) + struct.pack(">H", len(data) + 2) + data for marker, data in segments)
    return b"\xff\xd8" + body + b"\xff\xd9"


def png_chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + b"\0" * 4  # the parser skips the CRC


def webp_chunk(kind, data):
    return kind + struct.pack("<I", len(data)) + data + b"\0" * (len(data) % 2)


def webp(body):
    return b"RIFF" + struct.pack("<I", len(body) + 4) + b"WEBP" + body


def icc_profile():
    name = b"Example RGB\0"
    desc = b"desc\0\0\0\0" + struct.pack(">I", len(name)) + name + b"\0" * 79
    return b"\0" * 128 + struct.pack(">I", 1) + b"desc" + struct.pack(">II", 144, len(desc)) + desc


def rdf():
    return (b'<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">'
            b'<rdf:Description xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:photoshop="http://ns.adobe.com/photoshop/1.0/" photoshop:City="Nowhere">'
            b"<dc:subject><rdf:Bag><rdf:li>one</rdf:li><rdf:li>two</rdf:li></rdf:Bag></dc:subject></rdf:Description></rdf:RDF></x:xmpmeta>")


def tiff_with_blocks(iptc):
    """Each block a TIFF file can hold, the types that only the list of raw tags reads, and a second directory."""
    t = Tiff()

    def ifd0(next_ifd):
        return t.ifd(8, [
            (0x0102, SHORT, 3, t.pack("3H", 8, 8, 8)), (0x010E, ASCII, 5, b"Text\0"), (0x02BC, 1, len(rdf()), rdf()),
            (0x83BB, 7, len(iptc), iptc), (0x8773, 7, len(icc_profile()), icc_profile()), (0x9000, 7, 4, b"0232"),
            (0x9286, 7, 12, b"UNICODE\0H\0i\0"), (0x927C, 7, 20, b"\x01" * 20), (0x9C9B, 1, 6, b"H\0i\0\0\0"),
            (0xC000, 11, 1, t.pack("f", 0.5)), (0xC001, 12, 1, t.pack("d", 0.25)), (0xC002, 6, 2, b"\xff\x01")], next_ifd)
    return t.header() + ifd0(8 + len(ifd0(0))) + t.ifd(8 + len(ifd0(0)), [(0x0103, SHORT, 1, t.pack("H", 6))])


def box(kind, data):
    return struct.pack(">I", len(data) + 8) + kind + data


def raw_headers(little, big, packet=b""):
    """The start of a CR3, a RAF, an ORF and an RW2 file, as src/app/metadata_raw_date.hpp reads them. CR3 and RW2 can have XMP."""
    t = Tiff()
    picture = jpeg((0xE1, b"Exif\0\0" + little))
    dates = [(0x9003, ASCII, 20, b"2000:01:01 00:00:00\0"), (0x9011, ASCII, 7, b"+01:00\0"), (0x9291, ASCII, 3, b"25\0")]
    canon = bytes.fromhex("85c0b687820f11e08111f4ce462b6a48")
    main_at = 0x18
    exif_at = main_at + 2 + (3 if packet else 2) * 12 + 4
    exif = t.ifd(exif_at, dates)
    main = [(0x2E, 7, len(picture), exif_at + len(exif)), (EXIF_IFD, LONG, 1, exif_at)]
    beside = b""
    if packet:
        main.append((0x02BC, 1, len(packet), exif_at + len(exif) + len(picture)))
        beside = box(b"uuid", bytes.fromhex("be7acfcb97a942e89c71999491e3afac") + packet)
    return {
        "raw-cr3.bin": box(b"ftyp", b"crx \0\0\0\x01crx isom")
        + box(b"moov", box(b"uuid", canon + box(b"CNCV", b"Example") + box(b"CMT2", t.header() + t.ifd(8, dates)))) + beside,
        "raw-raf.bin": b"FUJIFILMCCD-RAW 0201".ljust(84, b"\0") + struct.pack(">II", 92, len(picture)) + picture,
        "raw-orf.bin": b"MMOR" + big[4:],
        "raw-rw2.bin": (b"IIU\0" + t.pack("I", main_at)).ljust(main_at, b"\0") + t.ifd(main_at, main) + exif + picture + packet,
    }


def one_block_often(tag, block, step):
    """Many entries that name the same block, or from `step` bytes further on each time."""
    t = Tiff()

    def head(at):
        return t.header() + t.ifd(8, [(tag, 1, len(block) - i * step, at + i * step) for i in range(40)])
    return head(len(head(0))) + block


def seeds():
    little, big = valid_tiff("<"), valid_tiff(">")
    iptc = b"".join(b"\x1c\x02" + bytes([dataset]) + struct.pack(">H", len(value)) + value for dataset, value in
                    [(5, b"Title"), (25, b"keyword"), (80, b"Nobody"), (116, b"None"), (120, b"Caption")])
    return {
        "tiff-little-endian.bin": little,
        "tiff-big-endian.bin": big,
        "jpeg.bin": jpeg((0xE1, b"Exif\0\0" + little), (0xE1, b"http://ns.adobe.com/xap/1.0/\0" + xmp()),
                         (0xED, b"Photoshop 3.0\0" + iptc), (0xE2, b"ICC_PROFILE\0\x01\x01")),
        "png.bin": PNG_SIGNATURE + png_chunk(b"tEXt", b"Title\0Hello") + png_chunk(b"iTXt", b"Author\0Nobody")
        + png_chunk(b"eXIf", big) + png_chunk(b"IEND", b""),
        "tiff-blocks.bin": tiff_with_blocks(iptc),
        "tiff-late-directory.bin": Tiff().header(600) + b"\0" * 592 + Tiff().ifd(600, [(MODEL, ASCII, 10, b"Synthetic\0")]),
        "jpeg-resources.bin": jpeg((0xED, b"Photoshop 3.0\0" + b"8BIM\x04\x04\0\0" + struct.pack(">I", len(iptc)) + iptc
                                    + b"\0" * (len(iptc) % 2) + b"8BIM\x03\xed\x04Name\0" + struct.pack(">I", 2) + b"ab"),
                                   (0xE2, b"ICC_PROFILE\0\x01\x01" + icc_profile()), (0xE1, b"http://ns.adobe.com/xap/1.0/\0" + rdf())),
        "png-blocks.bin": PNG_SIGNATURE + png_chunk(b"iCCP", b"Example RGB\0\0packed")
        + png_chunk(b"iTXt", b"XML:com.adobe.xmp\0\0\0\0\0" + rdf()) + png_chunk(b"iTXt", b"Title\0\0\0en\0Titel\0Hello")
        + png_chunk(b"IEND", b""),
        "webp-late.bin": webp(webp_chunk(b"VP8X", b"\x2c" + b"\0" * 9) + webp_chunk(b"ICCP", icc_profile()) + webp_chunk(b"VP8 ", b"\0" * 400)
                              + webp_chunk(b"EXIF", little) + webp_chunk(b"XMP ", rdf())),
        "tiff-xmp-often.bin": one_block_often(0x02BC, b" " * 40 + rdf(), 1),
        "tiff-iptc-often.bin": one_block_often(0x83BB, iptc * 10, 0),
        "jpeg-iptc-long-value.bin": jpeg((0xED, b"Photoshop 3.0\0" + b"8BIM\x04\x04\0\0" + struct.pack(">I", 20) + b"\x1c\x01\x5a\0\x03\x1b%G"
                                          + b"\x1c\x02\x78\x80\x04" + struct.pack(">I", 3)), (0xED, b"Photoshop 3.0\0" + b"abc"
                                          + b"8BIM\x04\x25\0\0" + struct.pack(">I", 16) + b"\x01" * 16)),
        "webp.bin": webp(webp_chunk(b"EXIF", b"Exif\0\0" + little) + webp_chunk(b"XMP ", xmp())),
    } | raw_headers(little, big) | {name.replace(".", "-xmp."): data for name, data in raw_headers(little, big, rdf()).items()
                                    if name in ("raw-cr3.bin", "raw-rw2.bin")}


def regressions():
    """The payloads of tests/metadata_safety_tests.cpp, one per defect fixed by SAFETY-01."""
    t = Tiff()

    def hostile_entry(tag, kind, count, value):
        return (t.header() + t.pack("H", 2) + t.entry(MODEL, ASCII, 4, b"Cam\0") + t.entry(tag, kind, count, value)
                + t.pack("I", 0) + b"x" * 64)

    gps_ifd = (t.pack("H", 2) + t.entry(1, ASCII, 2, b"N\0") + t.entry(2, RATIONAL, 3, 56) + t.pack("I", 0)
               + t.pack("6I", UINT32_MAX, 1, UINT32_MAX, 1, 0, 1))
    return {
        "first-ifd-offset-int-max.bin": t.header(0x7FFFFFFF) + b"x" * 32,
        "sub-ifd-pointer-int-max.bin": hostile_entry(EXIF_IFD, LONG, 1, 0x7FFFFFFF),
        "ascii-value-offset-near-int-max.bin": hostile_entry(MAKE, ASCII, 0x200, 0x7FFFFF00),
        "count-times-size-wrap.bin": t.header() + t.pack("H", 2) + t.entry(MODEL, ASCII, 4, b"Cam\0")
        + t.entry(FNUMBER, RATIONAL, 0x20000001, 38) + t.pack("III", 0, 28, 10) + b"\0" * 32,
        "png-chunk-length-wrap.bin": PNG_SIGNATURE + png_chunk(b"tEXt", b"Title\0Hello")
        + struct.pack(">I", 0xFFFFFFF4) + b"zzZz" + b"\0" * 16,
        "webp-xmp-length-wrap.bin": webp(b"XMP " + struct.pack("<I", 0xFFFFFFF8) + b"\0" * 16),
        "webp-chunk-length-wrap.bin": webp(b"JUNK" + struct.pack("<I", 0xFFFFFFF8) + b"\0" * 16),
        "exposure-time-beyond-int.bin": t.header() + t.pack("H", 1) + t.entry(EXPOSURE_TIME, RATIONAL, 1, 26)
        + t.pack("I", 0) + t.pack("II", 1, UINT32_MAX),
        "gps-degrees-beyond-int.bin": t.header() + t.pack("H", 1) + t.entry(GPS_IFD, LONG, 1, 26) + t.pack("I", 0)
        + gps_ifd,
    }


def protocol(header, constant):
    """The version that the viewer expects, from its source: answers of another one are refused at once and would test nothing."""
    text = (Path(__file__).resolve().parents[3] / "src/worker" / header).read_text(encoding="utf-8")
    return int(re.search(constant + r" = (\d+);", text)[1])


def line(**message):
    return json.dumps(message, separators=(",", ":")).encode() + b"\n"


def ipc():
    """What tests/fuzz/ipc_fuzz.cpp reads: the reader with its request, the bytes that arrive at a time, and the answers."""
    photo, sidecar = protocol("decode_protocol.hpp", "kDecodeProtocolVersion"), protocol("sidecar_protocol.hpp", "kVersion")

    def start(reader, choice=0, step=0):
        return bytes([reader + 4 * choice, step])

    def decode(tier, width, height, final, whole=False):
        """Both answers for one photo; with `whole`, the viewer asked for all of it after the first."""
        size = dict(sourceWidth=40, sourceHeight=30, sourceToken="r1:" + "0" * 64)
        probe = line(protocol=photo, phase="probe", width=width, height=height, bytes=width * height * 4, held=0, scales=True, pictures=1, tier=tier, **size)
        if whole:
            tier, width, height = "full", 40, 30
        return probe + line(protocol=photo, phase="decoded", width=width, height=height, stride=width * 4, final=final, color="sRGB", tier=tier, **size)

    def thumb(**more):
        return line(id=1, **more)

    def animation(request, **more):
        return line(protocol=photo, id=request, **more)

    picture = dict(phase="picture", delay=50, width=4, height=2)
    marks = dict(stars=3, flag=1, starsBefore=0, label=0, labelText="Green")
    return {
        "photo-full.bin": start(0) + decode("full", 40, 30, True),
        "photo-full-in-pieces.bin": start(0, step=7) + decode("full", 40, 30, True),
        "photo-fit.bin": start(0, 1) + decode("fit", 20, 15, False),
        "photo-fit-raised.bin": start(0, 2) + decode("fit", 20, 15, True, whole=True),
        "photo-revision.bin": start(0, 3) + line(protocol=photo, phase="revision", sourceToken="r1:" + "a" * 64),
        "photo-error.bin": start(0) + line(protocol=photo, phase="error", error="Cannot decode."),
        "thumbnail.bin": start(1, 0, 5) + thumb(phase="takes", bytes=4800) + thumb(
            phase="thumb", width=4, height=2, bytes=32, seen=dict(volume="1", file="2", born="3", changed="4", modified="5", bytes="6", link=False)) + b"\x80" * 32,
        "thumbnail-large.bin": start(1, 1) + thumb(phase="large", held=1000000),
        "thumbnail-alone.bin": start(1, 2) + thumb(phase="thumb", width=1, height=1, bytes=4) + b"\xff" * 4,
        "thumbnail-error.bin": start(1) + thumb(phase="error", error="Thumbnail failed."),
        "animation.bin": start(2, 1, 9) + animation(1, phase="count", count=2, done=True) + animation(2, phase="room", bytes=32)
        + animation(3, number=0, held=1000, **picture) + animation(4, phase="room", bytes=32) + animation(5, number=1, **picture)
        + animation(6, phase="end", count=2),
        "animation-pages.bin": start(2, 2) + animation(1, number=0, **picture) + animation(2, number=1, damaged=True, **picture)
        + animation(3, phase="wait", count=1) + animation(4, phase="wait", count=2) + animation(5, number=2, **picture),
        "animation-failed.bin": start(2) + animation(1, phase="failed"),
        "sidecar-read.bin": start(3) + line(protocol=sidecar, id=1, refusal=0, marks=marks, hasStars=True, starsUnknown=False, hasFlag=True, hasLabel=True,
                                            ratingInDoubt=False, labelInDoubt=False, bytes=0),
        "sidecar-edit.bin": start(3) + line(protocol=sidecar, id=2, stars=5, flag=2, label="Red", bytes=100),
    }


def settings():
    """What tests/fuzz/settings_fuzz.cpp reads: settings.json, a zero byte, and the file that is imported or restored."""
    pane = dict(region="left", order=0, extent=280, visible=True, frozen=False)
    layout = dict(version=1, locked=False, center=dict(orientation="horizontal", ratio=0.5, mode="preview"), panes=dict(tree=pane))
    everything = dict(
        schema=1, appearance=dict(family="slate-ice", mode="dark"), textScale=1.25, reducedMotion=True, highContrast=False, largeTargets=False,
        boundary="loop", wheel="zoom", wheelModifiers=dict(ctrl="zoom", shift="pan-horizontal"), nearest=True, backdrop="theme", filmstrip=True,
        tree=True, treePinned=False, hiddenItems=False, cullingAdvance=True, openInNewWindow=False, sort=dict(key="name", descending=False, seed=1),
        storageProfile="auto", bindings={"view-grid": "G"}, layouts={"1": layout}, layoutPresets=dict(Mine=layout),
        windows={"1": dict(folder="", image="", saved=1)}, favorites=[], unknown=dict(kept=[1, 2.5, None, "text"]),
        monitorCustomization=dict(version=1, slots={"1": dict(panes=dict(tree=dict(detached=False)), presets={})}))

    def text(value):
        return json.dumps(value, separators=(",", ":"), ensure_ascii=False).encode()

    newer = dict(everything, layouts={"1": dict(layout, version=2), "2": layout}, layoutPresets=[1])
    return {
        "everything.bin": text(everything),
        "small-and-everything.bin": text(dict(schema=1)) + b"\0" + text(everything),
        "newer-layouts.bin": text(newer) + b"\0" + text(everything),
        "import-newer-layouts.bin": text(everything) + b"\0" + text(newer),
        "newer-schema.bin": text(dict(schema=2)) + b"\0" + text(dict(schema=2)),
        "damaged.bin": text(everything)[:200] + b"\0" + text(everything),
        "wrong-types.bin": text(everything) + b"\0" + text({name: [value] for name, value in everything.items() if name != "schema"}),
    }


def main():
    root = Path(__file__).resolve().parent
    check = "--check" in sys.argv[1:]
    errors = []
    for folder, files in (("seeds", seeds()), ("regressions", regressions()), ("ipc", ipc()), ("settings", settings())):
        directory = root / folder
        if not check:
            directory.mkdir(exist_ok=True)
            for name, data in files.items():
                (directory / name).write_bytes(data)
        errors += [f"{folder}/{name} differs from generate.py" for name, data in files.items()
                   if not (directory / name).is_file() or (directory / name).read_bytes() != data]
        errors += [f"{folder}/{path.name} is not made by generate.py" for path in sorted(directory.iterdir())
                   if path.name not in files]
    for error in errors:
        print(error, file=sys.stderr)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
