"""Create deterministic synthetic images.

  python scripts/generate-fixture.py                    build/fixtures/mountain-view.png, for viewer smoke tests
  python scripts/generate-fixture.py --formats FOLDER   one file for each format and variant in
                                                        tests/format-fixtures.json, and manifest.json

Every file is written byte by byte here, with the standard library only, so no image library has a say in what is right.
The pixels to expect (.rgba files: 8-bit RGBA rows, top first) come from the picture that went in. In the manifest:
  tolerance  the largest difference in a channel
  tile       0, or the side of the picture's tiles: the pixels at a tile's edge aren't compared, because the file
             holds colour at half the resolution
  frames     the pictures in the file, with the delay in ms (0 for pages)
  now        for a known gap: the picture that is shown instead, or the errors of the photo and the thumbnail
tests/format_fixture_tests.cpp decodes the files.
"""
import json
import math
import struct
import sys
import zlib
from pathlib import Path


# ---------------------------------------------------------------- pictures: a list of rows of (r, g, b, a)
WIDTH, HEIGHT, TILE = 80, 48, 16


def scene(width=WIDTH, height=HEIGHT, seed=0, alpha=False):
    """Tiles of different colours, each with a grey slope, so that a turned, flipped or shifted picture never fits."""
    rows = []
    for y in range(height):
        row = []
        for x in range(width):
            tile = x // TILE + y // TILE * math.ceil(width / TILE) + seed
            slope = x % TILE + y % TILE
            r, g, b = (30 + (tile * step + start) % 160 + slope for step, start in ((47, 0), (101, 60), (29, 120)))
            row.append((r, g, b, (0, 255, 128, 200, 60)[tile % 5] if alpha else 255))
        rows.append(row)
    return rows


def steep_scene():
    """Like the scene, with steps in the slope that are larger than the tolerance of a lossy file."""
    return [[tuple(20 + (tile * step + start) % 100 + 5 * (x % TILE) + 4 * (y % TILE) for step, start in ((47, 0), (101, 60), (29, 120))) + (255,)
             for x in range(WIDTH) for tile in [x // TILE + y // TILE * 5]] for y in range(HEIGHT)]


def convert(picture, function):
    return [[function(*pixel) for pixel in row] for row in picture]


def grey_scene(levels):
    """The scene in grey with the given number of levels: rows of level numbers, and the picture."""
    numbers = [[(r + g + b) * levels // 768 for r, g, b, _ in row] for row in scene()]
    return numbers, [[(n * 255 // (levels - 1),) * 3 + (255,) for n in row] for row in numbers]


def indexed_scene(colours):
    """Tiles and diagonal lines in a palette: rows of palette numbers, the palette, and the picture."""
    palette = [((i * 83 + 40) % 256, (i * 151 + 200) % 256, (i * 59 + 90) % 256) for i in range(colours)]
    numbers = [[(x // 8 + y // 8 * 3 + (x + 2 * y) % 5) % colours for x in range(WIDTH)] for y in range(HEIGHT)]
    return numbers, palette, [[palette[n] + (255,) for n in row] for row in numbers]


def pack(rows, depth, align=1):
    """Rows of numbers of 1, 2, 4 or 8 bits, first pixel in the high bits."""
    out = []
    for row in rows:
        line = bytearray((len(row) * depth + 7) // 8)
        for x, n in enumerate(row):
            line[x * depth // 8] |= n << (8 - depth - x * depth % 8)
        line += bytes(-len(line) % align)
        out.append(bytes(line))
    return out


def deep(value):
    """A 16-bit number that is this 8-bit one when rounded, and another one when its bytes are swapped."""
    return value << 8 | 100


def bytes_of(picture, channels=3):
    return [bytes(sample for pixel in row for sample in pixel[:channels]) for row in picture]


# ---------------------------------------------------------------- PNG and APNG
def png_chunk(name, data):
    return struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data) & 0xffffffff)


def png_filtered(lines, step):
    """The five filters in turn. `step` is the number of bytes for a whole pixel."""
    out, above = bytearray(), bytes(len(lines[0]) if lines else 0)
    for number, line in enumerate(lines):
        kind = number % 5
        out.append(kind)
        for i, value in enumerate(line):
            a = line[i - step] if i >= step else 0
            b = above[i]
            c = above[i - step] if i >= step else 0
            p = a + b - c
            paeth = min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2]
            out.append(value - (0, a, b, (a + b) // 2, paeth)[kind] & 255)
        above = line
    return bytes(out)


ADAM7 = ((0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2))


def png(rows, depth, kind, chunks=b'', interlaced=False, after=b''):
    """`rows` holds a tuple of samples for each pixel."""
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[kind]

    def lines(part):
        flat = [[sample for pixel in row for sample in pixel] for row in part]
        return [struct.pack('>%dH' % len(row), *row) for row in flat] if depth == 16 else pack(flat, depth)
    step = max(1, channels * depth // 8)
    if interlaced:
        data = b''.join(png_filtered(lines([row[x0::dx] for row in rows[y0::dy]]), step) for x0, y0, dx, dy in ADAM7)
    else:
        data = png_filtered(lines(rows), step)
    header = struct.pack('>IIBBBBB', len(rows[0]), len(rows), depth, kind, 0, 0, int(interlaced))
    return (b'\x89PNG\r\n\x1a\n' + png_chunk(b'IHDR', header) + chunks + png_chunk(b'IDAT', zlib.compress(data)) + after
            + png_chunk(b'IEND', b''))


def apng(frames, delays):
    """Whole frames, each in place of the one before."""
    def control(number, delay):
        return png_chunk(b'fcTL', struct.pack('>IIIIIHHBB', number, WIDTH, HEIGHT, 0, 0, delay, 1000, 0, 0))
    chunks = png_chunk(b'acTL', struct.pack('>II', len(frames), 0)) + control(0, delays[0])
    after, number = b'', 1
    for frame, delay in zip(frames[1:], delays[1:]):
        after += control(number, delay)
        after += png_chunk(b'fdAT', struct.pack('>I', number + 1) + zlib.compress(png_filtered(bytes_of(frame, 4), 4)))
        number += 2
    return png(frames[0], 8, 6, chunks, after=after)


# ---------------------------------------------------------------- colour profile and EXIF
WHITE = (0.9642, 1.0, 0.8249)  # of the colour space that profiles meet in


def fixed(*values):
    return b''.join(struct.pack('>i', round(v * 65536)) for v in values)


def xyz(*values):
    return b'XYZ \0\0\0\0' + fixed(*values)


def icc_profile(name, kind, tags):
    """`kind`: the profile's class, the colours that go in, and those that it gives."""
    text = name + b'\0'
    tags = [(b'desc', b'desc\0\0\0\0' + struct.pack('>I', len(text)) + text + bytes(78)), (b'cprt', b'text\0\0\0\0None\0'),
            (b'wtpt', xyz(*WHITE))] + tags
    table, data = struct.pack('>I', len(tags)), b''
    for name, value in tags:
        table += name + struct.pack('>II', 128 + 4 + 12 * len(tags) + len(data), len(value))
        data += value + bytes(-len(value) % 4)
    header = (struct.pack('>I', 128 + len(table) + len(data)) + bytes(4) + b'\x02\x10\0\0' + kind
              + struct.pack('>6H', 2026, 1, 1, 0, 0, 0) + b'acsp' + bytes(28) + fixed(*WHITE))
    return header.ljust(128, b'\0') + table + data


def linear_profile():
    """An ICC profile with the primaries of sRGB, whose numbers are in proportion to the light."""
    curve = b'curv\0\0\0\0\0\0\0\0'
    return icc_profile(b'Linear light', b'mntrRGB XYZ ', [
        (b'rXYZ', xyz(0.4361, 0.2225, 0.0139)), (b'gXYZ', xyz(0.3851, 0.7169, 0.0971)), (b'bXYZ', xyz(0.1431, 0.0606, 0.7141)),
        (b'rTRC', curve), (b'gTRC', curve), (b'bTRC', curve)])


# The Lab colour of white paper, and what each full ink adds to it, as a profile stores them: L from 0 to 255, a and b
# with 128 for 0. They only add up, so every way to read between the points of the profile's table gives one result.
PAPER, INKS = (240, 130, 134), ((-70, -30, -34), (-60, 44, -6), (-14, -4, 46), (-80, 2, -6))


def ink_profile():
    points = [bytes(PAPER[n] + sum(INKS[i][n] for i in range(4) if corner >> (3 - i) & 1) for n in range(3)) for corner in range(16)]
    table = (b'mft1\0\0\0\0\x04\x03\x02\0' + fixed(1, 0, 0, 0, 1, 0, 0, 0, 1) + bytes(range(256)) * 4 + b''.join(points)
             + bytes(range(256)) * 3)
    return icc_profile(b'Four inks', b'prtrCMYKLab ', [(b'A2B0', table)])


def from_ink_profile(*ink):
    stored = [PAPER[n] + sum(INKS[i][n] * ink[i] / 255 for i in range(4)) for n in range(3)]
    middle = (stored[0] / 2.55 + 16) / 116
    parts = (middle + (stored[1] - 128) / 500, middle, middle - (stored[2] - 128) / 200)
    x, y, z = (white * (f ** 3 if f > 6 / 29 else (f - 4 / 29) * 108 / 841) for white, f in zip(WHITE, parts))
    light = (3.1338561 * x - 1.6168667 * y - 0.4906146 * z, -0.9787684 * x + 1.9161415 * y + 0.0334540 * z,
             0.0719453 * x - 0.2289914 * y + 1.4052427 * z)  # to the primaries of sRGB
    return from_linear(*(min(max(n, 0), 1) * 255 for n in light), 255)


def from_linear(r, g, b, a):
    def encode(value):
        v = value / 255
        return round(255 * (12.92 * v if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055))
    return encode(r), encode(g), encode(b), a


def exif_orientation(value):
    return b'MM\0*\0\0\0\x08' + struct.pack('>HHHIHHI', 1, 0x112, 3, 1, value, 0, 0)


def quarter_turn(picture):
    """What orientation 6 asks for: the picture turned clockwise."""
    return [list(row) for row in zip(*picture[::-1])]


# ---------------------------------------------------------------- JPEG
ZIGZAG = sorted(range(64), key=lambda n: (n // 8 + n % 8, n // 8 if (n // 8 + n % 8) % 2 else n % 8))
COSINE = [[math.cos((2 * x + 1) * u * math.pi / 16) * (math.sqrt(1 / 8) if u == 0 else 0.5) for x in range(8)] for u in range(8)]
# The codes of a table all have one length, and every quantizer is 1.
JPEG_DC = {size: (size, 4) for size in range(12)}
JPEG_AC = {symbol: (n, 8) for n, symbol in enumerate([0x00, 0xF0] + [run << 4 | size for run in range(16) for size in range(1, 11)])}


def jpeg_blocks(plane):
    """Rows of 8 by 8 blocks of coefficients, in zigzag order."""
    out = []
    for top in range(0, len(plane), 8):
        line = []
        for left in range(0, len(plane[0]), 8):
            half = [[sum((plane[top + y][left + x] - 128) * COSINE[u][x] for x in range(8)) for u in range(8)] for y in range(8)]
            block = [round(sum(half[y][u] * COSINE[v][y] for y in range(8))) for v in range(8) for u in range(8)]
            line.append([block[n] for n in ZIGZAG])
        out.append(line)
    return out


class JpegScan:
    def __init__(self):
        self.bits, self.count, self.data = 0, 0, bytearray()

    def put(self, value, size):
        self.bits, self.count = self.bits << size | value, self.count + size
        while self.count >= 8:
            self.count -= 8
            byte = self.bits >> self.count & 255
            self.data += b'\xff\0' if byte == 255 else bytes([byte])
        self.bits &= (1 << self.count) - 1

    def number(self, table, run, value):
        size = abs(value).bit_length()
        self.put(*table[run << 4 | size])
        self.put(value if value >= 0 else value + (1 << size) - 1, size)

    def low(self, block, before):
        self.number(JPEG_DC, 0, block[0] - before)
        return block[0]

    def high(self, block):
        run = 0
        for value in block[1:]:
            if value == 0:
                run += 1
                continue
            while run > 15:
                self.put(*JPEG_AC[0xF0])
                run -= 16
            self.number(JPEG_AC, run, value)
            run = 0
        if run:
            self.put(*JPEG_AC[0])

    def bytes(self):
        fill = -self.count % 8
        self.put((1 << fill) - 1, fill)
        return bytes(self.data)


def jpeg(planes, segments=b'', progressive=False, at_least=0):
    """The planes as they are stored. All have one size, or the first has twice the width and height of the others."""
    def segment(marker, data):
        return bytes([255, marker]) + struct.pack('>H', len(data) + 2) + data
    height, width = len(planes[0]), len(planes[0][0])
    step = height // len(planes[-1])
    factors = [height // len(planes[-1]) if len(plane) == height else 1 for plane in planes]
    out = b'\xff\xd8' + segments + segment(0xDB, b'\0' + b'\x01' * 64)
    out += segment(0xC2 if progressive else 0xC0, struct.pack('>BHHB', 8, height, width, len(planes))
                   + b''.join(bytes([n + 1, f << 4 | f, 0]) for n, f in enumerate(factors)))
    for kind, table, size in ((0x00, JPEG_DC, 4), (0x10, JPEG_AC, 8)):
        out += segment(0xC4, bytes([kind]) + bytes(len(table) if n == size else 0 for n in range(1, 17)) + bytes(table))
    blocks = [jpeg_blocks(plane) for plane in planes]

    def scan(components, first, last):
        coder, before = JpegScan(), [0] * len(planes)
        for top in range(height // (8 * step)):
            for left in range(width // (8 * step)):
                for c in components:
                    f = factors[c]
                    for y in range(f):
                        for x in range(f):
                            block = blocks[c][top * f + y][left * f + x]
                            if first == 0:
                                before[c] = coder.low(block, before[c])
                            if last:
                                coder.high(block)
        head = bytes([len(components)]) + b''.join(bytes([c + 1, 0]) for c in components) + bytes([first, last, 0])
        return segment(0xDA, head) + coder.bytes()
    every = range(len(planes))
    data = scan(every, 0, 0) + b''.join(scan([c], 1, 63) for c in every) if progressive else scan(every, 0, 63)
    missing = at_least - len(out) - len(data) - 2
    comment = segment(0xFE, b'padding '.ljust(missing, b'.')) if missing > 0 else b''
    return out + comment + data + b'\xff\xd9'


def to_ycc(picture, halved=False):
    planes = [[[round(cr * r + cg * g + cb * b + base) for r, g, b, _ in row] for row in picture]
              for cr, cg, cb, base in ((0.299, 0.587, 0.114, 0), (-0.168736, -0.331264, 0.5, 128), (0.5, -0.418688, -0.081312, 128))]
    if halved:
        planes[1:] = [[row[::2] for row in plane[::2]] for plane in planes[1:]]  # the colour is the same all over a tile
    return planes


def photo(picture, orientation=0):
    exif = b'Exif\0\0' + exif_orientation(orientation)
    return jpeg(to_ycc(picture), b'\xff\xe1' + struct.pack('>H', len(exif) + 2) + exif if orientation else b'', at_least=1200)


def ink_scene():
    """Cyan, magenta, yellow and black from 0 to 255, and the picture that they make on white paper."""
    ink = [[(r, g, b, (x // TILE * 25 + y // TILE * 20) % 120) for x, (r, g, b, _) in enumerate(row)] for y, row in enumerate(scene(seed=4))]
    return ink, convert(ink, lambda c, m, y, k: tuple(round((255 - n) * (255 - k) / 255) for n in (c, m, y)) + (255,))


def ink_jpeg(ycck=False, plain=False, segments=b''):
    """Ink as Adobe programs store it: upside down, as it is or with the three colours turned into YCbCr. Or the plain ink,
    without the marker of those programs."""
    ink = ink_scene()[0]
    if plain:
        return jpeg([[[pixel[n] for pixel in row] for row in ink] for n in range(4)], segments)
    black = [[255 - pixel[3] for pixel in row] for row in ink]
    if ycck:  # by the standard, the three colours are turned from 255 less what is stored, which is the ink itself
        planes = to_ycc(ink) + [black]
    else:
        planes = [[[255 - pixel[n] for pixel in row] for row in ink] for n in range(3)] + [black]
    return jpeg(planes, b'\xff\xee\0\x0eAdobe\0\x64\0\0\0\0' + bytes([2 if ycck else 0]) + segments)


def jpeg_profile(profile):
    return b'\xff\xe2' + struct.pack('>H', len(profile) + 16) + b'ICC_PROFILE\0\x01\x01' + profile


# ---------------------------------------------------------------- BMP
def bmp(lines, depth, palette=(), compression=0, masks=(), top_down=False, header=40):
    """`lines` holds the rows in the picture's order, or all the data of a run-length file."""
    data = lines if isinstance(lines, bytes) else b''.join(lines if top_down else lines[::-1])
    colours = b''.join(bytes([b, g, r, 0]) for r, g, b in palette)
    info = struct.pack('<IiiHHIIiiII', header, WIDTH, -HEIGHT if top_down else HEIGHT, 1, depth, compression, len(data), 2835, 2835,
                       len(palette), 0)
    info = (info + b''.join(struct.pack('<I', mask) for mask in masks)).ljust(header, b'\0')
    offset = 14 + len(info) + len(colours)
    return b'BM' + struct.pack('<IHHI', offset + len(data), 0, 0, offset) + info + colours + data


def bmp_runs(rows):
    out = bytearray()
    for row in rows[::-1]:
        x = 0
        while x < len(row):
            run = 1
            while x + run < len(row) and row[x + run] == row[x]:
                run += 1
            if run == 1 and x + 4 <= len(row):  # four numbers as they are
                out += bytes([0, 4, *row[x:x + 4]])
                x += 4
            else:
                out += bytes([run, row[x]])
                x += run
        out += b'\0\0'
    return bytes(out + b'\0\x01')


# ---------------------------------------------------------------- GIF
def gif_codes(numbers, bits):
    clear, out, value, count = 1 << bits, bytearray(), 0, 0
    table, size, prefix = {}, bits + 1, ()

    def put(code):
        nonlocal value, count
        value |= code << count
        count += size
        while count >= 8:
            out.append(value & 255)
            value >>= 8
            count -= 8

    def code_of(sequence):
        return sequence[0] if len(sequence) == 1 else table[sequence]
    put(clear)
    for number in numbers:
        longer = prefix + (number,)
        if len(longer) == 1 or longer in table:
            prefix = longer
            continue
        put(code_of(prefix))
        table[longer] = clear + 2 + len(table)
        if table[longer] == 1 << size:
            size += 1
        if table[longer] >= 4000:
            put(clear)
            table, size = {}, bits + 1
        prefix = (number,)
    put(code_of(prefix))
    put(clear + 1)
    if count:
        out.append(value & 255)
    return bytes([bits]) + b''.join(bytes([len(part)]) + part for part in (out[i:i + 255] for i in range(0, len(out), 255))) + b'\0'


def gif(palette, frames, version=b'GIF89a', interlaced=False):
    """Each frame is (rows of palette numbers, left, top, delay in ms or None, disposal, transparent number or None)."""
    bits = max(2, (len(palette) - 1).bit_length())
    out = version + struct.pack('<HHBBB', WIDTH, HEIGHT, 0x80 | (bits - 1) << 4 | bits - 1, 0, 0)
    out += b''.join(bytes(colour) for colour in palette).ljust(3 << bits, b'\0')
    if len(frames) > 1:
        out += b'!\xff\x0bNETSCAPE2.0\x03\x01\0\0\0'
    for rows, left, top, delay, disposal, transparent in frames:
        if delay is not None or transparent is not None:
            out += b'!\xf9\x04' + struct.pack('<BHBB', disposal << 2 | (transparent is not None), (delay or 0) // 10, transparent or 0, 0)
        if interlaced:
            rows = [rows[y] for start, step in ((0, 8), (4, 8), (2, 4), (1, 2)) for y in range(start, len(rows), step)]
        out += b',' + struct.pack('<HHHHB', left, top, len(rows[0]), len(rows), 0x40 if interlaced else 0)
        out += gif_codes([number for row in rows for number in row], bits)
    return out + b';'


def drawn_over(picture, rows, left, top):
    """The picture with another on top, where that isn't transparent."""
    out = [list(row) for row in picture]
    for y, row in enumerate(rows):
        for x, pixel in enumerate(row):
            if pixel[3]:
                out[top + y][left + x] = pixel
    return out


def cleared(picture, left, top, width, height):
    out = [list(row) for row in picture]
    for y in range(top, top + height):
        out[y][left:left + width] = [(0, 0, 0, 0)] * width
    return out


# ---------------------------------------------------------------- WebP
class LowBits:
    def __init__(self):
        self.value, self.count = 0, 0

    def put(self, value, size):
        self.value |= value << self.count
        self.count += size

    def bytes(self):
        return self.value.to_bytes((self.count + 7) // 8, 'little')


def webp_lossless(picture):
    """No transform, and codes of 8 bits for all values."""
    out = LowBits()
    out.put(0x2F, 8)
    out.put(len(picture[0]) - 1, 14)
    out.put(len(picture) - 1, 14)
    out.put(int(any(pixel[3] < 255 for row in picture for pixel in row)), 1)
    out.put(0, 3 + 1 + 1 + 1)  # version, no transform, no colour cache, one group of codes
    for unused in (24, 0, 0, 0):  # green has 24 more symbols, for copies
        out.put(0, 1)
        out.put(8, 4)  # the lengths of 12 code lengths follow: 1 for "0" and for "8"
        for length in (17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8):
            out.put(int(length in (0, 8)), 3)
        out.put(0, 1)
        out.put((1 << 256) - 1, 256 + unused)
    out.put(1, 4)  # copies: a single symbol, 0
    reverse = [int(f'{n:08b}'[::-1], 2) for n in range(256)]
    for row in picture:
        for r, g, b, a in row:
            for value in (g, r, b, a):
                out.put(reverse[value], 8)
    return out.bytes()


# From RFC 6386, section 13.5: the default probabilities of coefficient tokens, for the two kinds of block used here (2 is
# colour, 3 is brightness with its average). A row for each context of the first coefficient, then of the end after it.
VP8_FIRST = {2: ((253, 9, 248, 251, 207, 208, 255, 192, 128, 128, 128), (175, 13, 224, 243, 193, 185, 249, 198, 255, 255, 128),
                 (73, 17, 171, 221, 161, 179, 236, 167, 255, 234, 128)),
             3: ((202, 24, 213, 235, 186, 191, 220, 160, 240, 175, 255), (126, 38, 182, 232, 169, 184, 228, 174, 255, 187, 128),
                 (61, 46, 138, 219, 151, 178, 240, 170, 255, 216, 128))}
VP8_END = {2: (1, 239, 155), 3: (1, 166, 39)}
VP8_EXTRA = ((159,), (165, 145), (173, 148, 140), (176, 155, 140, 135), (180, 157, 141, 134, 130),
             (254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129))


class Vp8Coder:
    """The boolean coder of RFC 6386, section 7, with one big number for the output."""
    def __init__(self):
        self.low, self.range, self.shift = 0, 255, 0

    def put(self, bit, probability):
        split = 1 + ((self.range - 1) * probability >> 8)
        if bit:
            self.low += split
            self.range -= split
        else:
            self.range = split
        while self.range < 128:
            self.range <<= 1
            self.low <<= 1
            self.shift += 1

    def coefficient(self, kind, context, value):
        """A block with this first coefficient and no other."""
        p = VP8_FIRST[kind][context]
        self.put(value != 0, p[0])
        if not value:
            return
        size = abs(value)
        self.put(1, p[1])
        self.put(size > 1, p[2])
        if size > 1:
            self.put(size > 4, p[3])
            if size <= 4:
                self.put(size > 2, p[4])
                if size > 2:
                    self.put(size > 3, p[5])
            else:
                starts = (5, 7, 11, 19, 35, 67)
                category = max(n for n, start in enumerate(starts) if size >= start)
                self.put(category > 1, p[6])
                if category < 2:
                    self.put(category, p[7])
                else:
                    self.put(category > 3, p[8])
                    self.put(category % 2, p[9 + (category > 3)])
                rest, extra = size - starts[category], VP8_EXTRA[category]
                for n, probability in enumerate(extra):
                    self.put(rest >> len(extra) - 1 - n & 1, probability)
        self.put(value < 0, 128)
        self.put(0, VP8_END[kind][min(size, 2)])

    def bytes(self):
        bits = self.shift + 8
        return (self.low << -bits % 8).to_bytes((bits + 7) // 8, 'big') + bytes(2)


def webp_lossy(picture):
    """A key frame of flat blocks, and the picture it holds. The file's first part, with the settings and the way each
    block is predicted, is all zeros: the finest quantizer, no filter, and the average of the neighbours."""
    height, width = len(picture), len(picture[0])
    wanted = [[[round(cr * r + cg * g + cb * b + base) for r, g, b, _ in row[size // 2::size]] for row in picture[size // 2::size]]
              for cr, cg, cb, base, size in ((0.257, 0.504, 0.098, 16, 4), (-0.148, -0.291, 0.439, 128, 8), (0.439, -0.368, -0.071, 128, 8))]
    coder = Vp8Coder()
    seen = [[[0] * len(plane[0]) for _ in plane] for plane in wanted]  # blocks with a coefficient

    def block(plane, x, y, guess):
        change = 2 * (wanted[plane][y][x] - guess)  # the quantizer is 4, and the transform divides by 8
        context = (seen[plane][y - 1][x] if y else 0) + (seen[plane][y][x - 1] if x else 0)
        coder.coefficient(2 if plane else 3, context, change)
        seen[plane][y][x] = int(change != 0)
    for top in range(height // 16):
        for left in range(width // 16):
            for y in range(top * 4, top * 4 + 4):
                for x in range(left * 4, left * 4 + 4):
                    above = wanted[0][y - 1][x] if y else 127
                    beside = wanted[0][y][x - 1] if x else 129
                    block(0, x, y, (above * 4 + beside * 4 + 4) >> 3)
            for plane in (1, 2):
                x0, y0, values = left * 2, top * 2, wanted[plane]
                near = ([values[y0 - 1][x] for x in (x0, x0 + 1)] if top else []) + ([values[y][x0 - 1] for y in (y0, y0 + 1)] if left else [])
                guess = (sum(near) * 4 + len(near) * 2) // (len(near) * 4) if near else 128
                for y in (y0, y0 + 1):
                    for x in (x0, x0 + 1):
                        block(plane, x, y, guess)
    first = bytes(1024)
    data = (len(first) << 5 | 0x10).to_bytes(3, 'little') + b'\x9d\x01\x2a' + struct.pack('<HH', width, height) + first + coder.bytes()

    def colour(x, y):
        light, blue, red = 1.164 * (wanted[0][y // 4][x // 4] - 16), wanted[1][y // 8][x // 8] - 128, wanted[2][y // 8][x // 8] - 128
        parts = (light + 1.596 * red, light - 0.813 * red - 0.391 * blue, light + 2.018 * blue)
        return tuple(max(0, min(255, round(v))) for v in parts) + (picture[y][x][3],)
    return data, [[colour(x, y) for x in range(width)] for y in range(height)]


def riff(*chunks):
    data = b'WEBP' + b''.join(name + struct.pack('<I', len(value)) + value + bytes(len(value) % 2) for name, value in chunks)
    return b'RIFF' + struct.pack('<I', len(data)) + data


def u24(*values):
    return b''.join(value.to_bytes(3, 'little') for value in values)


def webp_header(flags):
    return b'VP8X', bytes([flags, 0, 0, 0]) + u24(WIDTH - 1, HEIGHT - 1)


def webp_animation(frames):
    """Each frame is (picture, left, top, delay in ms, flags): flag 1 clears the frame's place after it, flag 2 replaces what is there."""
    chunks = [webp_header(0x12), (b'ANIM', bytes(6))]
    for picture, left, top, delay, flags in frames:
        data = webp_lossless(picture)
        chunks.append((b'ANMF', u24(left // 2, top // 2, len(picture[0]) - 1, len(picture) - 1, delay) + bytes([flags]) + b'VP8L'
                       + struct.pack('<I', len(data)) + data + bytes(len(data) % 2)))
    return riff(*chunks)


# ---------------------------------------------------------------- TIFF
def tiff_file(directories, order='<', magic=42, start=b''):
    """Directories in a chain, each a dictionary of tags. A value is a number or a list (16 or 32 bits, as it needs),
    bytes, ('data', bytes or list) for the place of some data, ('long', number), ('ratio', number), or ('directories', list)."""
    out = bytearray((b'II' if order == '<' else b'MM') + struct.pack(order + 'HI', magic, 8 + len(start)) + start)

    def add(data):
        out.extend(bytes(len(out) % 2))
        out.extend(data)
        return len(out) - len(data)

    def write(tags, last):
        at = add(bytes(2 + 12 * len(tags) + 4))
        entries = struct.pack(order + 'H', len(tags))
        for tag, value in sorted(tags.items()):
            kind = 0
            if isinstance(value, tuple):
                name, value = value
                if name == 'data':
                    value = [add(part) for part in (value if isinstance(value, list) else [value])]
                elif name == 'directories':
                    value = [write(inner, True) for inner in value]
                kind = 5 if name == 'ratio' else 4
            if isinstance(value, bytes):
                kind, count, data = 7, len(value), value
            elif kind == 5:
                count, data = 1, struct.pack(order + 'II', value, 1)
            else:
                value = value if isinstance(value, list) else [value]
                kind = kind or (3 if max(value) < 65536 else 4)
                count, data = len(value), struct.pack(order + str(len(value)) + ('H' if kind == 3 else 'I'), *value)
            place = data.ljust(4, b'\0') if len(data) <= 4 else struct.pack(order + 'I', add(data))
            entries += struct.pack(order + 'HHI', tag, kind, count) + place
        after = 0 if last else len(out) + len(out) % 2
        out[at:at + 2 + 12 * len(tags) + 4] = entries + struct.pack(order + 'I', after)
        return at
    for n, tags in enumerate(directories):
        write(tags, n + 1 == len(directories))
    return bytes(out)


def tiff_lzw(data):
    """Codes of 9 bits: the table is emptied before it needs more."""
    codes = []
    for at in range(0, len(data), 200):
        codes += [256, *data[at:at + 200]]
    value, count = 0, 9 * (len(codes) + 1)
    for code in codes + [257]:
        value = value << 9 | code
    return (value << -count % 8).to_bytes((count + 7) // 8, 'big')


def pack_bits(data):
    out = bytearray()
    at = 0
    while at < len(data):
        run = 1
        while run < 128 and at + run < len(data) and data[at + run] == data[at]:
            run += 1
        if run > 1:
            out += bytes([257 - run, data[at]])
        else:
            while at + run < len(data) and run < 128 and data[at + run] != data[at + run - 1]:
                run += 1
            out += bytes([run - 1]) + data[at:at + run]
        at += run
    return bytes(out)


TIFF_RESOLUTION = {282: ('ratio', 72), 283: ('ratio', 72), 296: 2}  # 72 pixels to the inch; every baseline file has these


def tiff_page(lines, bits, photometric, samples=1, compression=1, width=WIDTH, more=None):
    """Two strips."""
    middle = (len(lines) + 1) // 2
    code = {1: bytes, 5: tiff_lzw, 8: zlib.compress, 32773: pack_bits}[compression]
    strips = [code(b''.join(lines[:middle])), code(b''.join(lines[middle:]))]
    return {256: width, 257: len(lines), 258: [bits] * samples, 259: compression, 262: photometric, 273: ('data', strips), 277: samples,
            278: middle, 279: [len(strip) for strip in strips], 284: 1} | TIFF_RESOLUTION | (more or {})


def tiff_planes(picture, bits, photometric, samples):
    """Each colour in a strip of its own."""
    rows = [[deep(n) if bits == 16 else n for pixel in row for n in pixel[:samples]] for row in picture]
    planes = [b''.join(struct.pack('<%d%s' % (WIDTH, 'H' if bits == 16 else 'B'), *row[n::samples]) for row in rows) for n in range(samples)]
    return tiff_page([b''], bits, photometric, samples, more={
        257: HEIGHT, 273: ('data', planes), 278: HEIGHT, 279: [len(plane) for plane in planes], 284: 2})


def tiff_tiles(picture, side):
    """Tiles that reach past the picture are filled with black."""
    def cut(top, left):
        rows = [row[left:left + side] + [(0, 0, 0, 0)] * (left + side - WIDTH) for row in picture[top:top + side]]
        return b''.join(bytes_of(rows)).ljust(side * side * 3, b'\0')
    parts = [cut(y, x) for y in range(0, HEIGHT, side) for x in range(0, WIDTH, side)]
    return {256: WIDTH, 257: HEIGHT, 258: [8] * 3, 259: 1, 262: 2, 277: 3, 284: 1, 322: side, 323: side, 324: ('data', parts), 325: [len(p) for p in parts]} | TIFF_RESOLUTION


# ---------------------------------------------------------------- RAW: containers laid out like the cameras' own, with no sensor data
def raw_files():
    """Name, bytes and picture. Nearly every file holds a small preview of another picture as well."""
    large_picture, small_picture = scene(96, 64, seed=7), scene(64, 64, seed=2)
    large, small = photo(large_picture), photo(small_picture)
    sensor = bytes(n * 7 % 251 for n in range(600))

    def linked(data):
        return {0x103: 6, 0x201: ('data', data), 0x202: ('long', len(data))}

    def strip(data):
        return {0x103: 7, 0x111: ('data', data), 0x117: ('long', len(data))}
    raw = {0x100: 40, 0x101: 10, 0x103: 1, 0x111: ('data', sensor), 0x117: ('long', len(sensor))}

    def box(kind, data):
        return struct.pack('>I', len(data) + 8) + kind + data
    name = bytes(range(16))
    canon = (box(b'ftyp', b'crx \0\0\0\x01crx isom')
             + box(b'moov', box(b'uuid', name + box(b'THMB', bytes(4) + struct.pack('>HHIHH', 64, 64, len(small), 1, 0) + small)))
             + box(b'uuid', name[::-1] + bytes(8) + box(b'PRVW', bytes(4) + struct.pack('>HHHHI', 1, 96, 64, 1, len(large)) + large))
             + box(b'mdat', sensor))
    fuji = b'FUJIFILMCCD-RAW 0201FF000000'.ljust(84, b'\0') + struct.pack('>II', 148, len(large))
    fuji = fuji.ljust(148, b'\0') + large + sensor
    files = {
        'dng': tiff_file([strip(small) | {0x14A: ('directories', [raw, strip(large)])}]),
        'cr2': tiff_file([strip(large), linked(small), raw], start=b'CR\x02\0' + bytes(4)),
        'cr3': canon,
        'nef': tiff_file([linked(small) | {0x14A: ('directories', [linked(large), raw])}], '>'),
        'nrw': tiff_file([linked(small) | {0x14A: ('directories', [linked(large), raw])}]),
        'arw': tiff_file([linked(large) | {0x14A: ('directories', [raw])}, linked(small)]),
        'sr2': tiff_file([linked(large), linked(small)]),
        'raf': fuji,
        'orf': tiff_file([{0x103: 1, 0x8769: ('directories', [{0x927C: small}])}, {0x927C: large}], magic=0x4F52),
        'rw2': tiff_file([{0x2E: large, 0x118: ('data', sensor)}], magic=0x55),
        'pef': tiff_file([raw, linked(small), linked(large)], '>'),
        'iiq': tiff_file([strip(large), raw], start=b'IIII' + bytes(4)),
    }
    for extension, data in files.items():
        yield f'raw-preview.{extension}', data, large_picture
    yield 'raw-preview-turned.arw', tiff_file([linked(photo(large_picture, orientation=6)), linked(small)]), quarter_turn(large_picture)
    yield 'raw-one-linked-directory.nef', tiff_file([linked(small) | {0x14A: ('directories', [linked(large)])}], '>'), large_picture
    odd = fuji[:148] + small + bytes((148 + len(small)) % 2 + 1)
    assert len(odd) % 2 == 1
    yield 'raw-odd-position.raf', odd + large + sensor, large_picture


# ---------------------------------------------------------------- the files
def format_files():
    """(file name, bytes, frames, options). A frame is a picture, or (picture, delay)."""
    colour, clear = scene(), scene(alpha=True)
    other, third = scene(seed=3), scene(seed=9)
    rgb = convert(colour, lambda r, g, b, a: (r, g, b))
    exact, close = {}, {'tolerance': 1}

    # JPEG
    grey = [[(r + g + b) // 3 for r, g, b, _ in row] for row in colour]
    grey_picture = [[(n, n, n, 255) for n in row] for row in grey]
    lossy = {'tolerance': 3}
    yield 'jpeg-grey.jpg', jpeg([grey]), [grey_picture], lossy
    yield 'jpeg-colour.jpg', jpeg(to_ycc(colour)), [colour], lossy
    yield 'jpeg-colour-420.jpeg', jpeg(to_ycc(steep_scene(), halved=True)), [steep_scene()], lossy | {'tile': TILE}
    yield 'jpeg-progressive.jpg', jpeg(to_ycc(colour), progressive=True), [colour], lossy
    ink, ink_picture = ink_scene()
    ink_by_profile = convert(ink, from_ink_profile)
    yield 'jpeg-cmyk.jpg', ink_jpeg(), [ink_picture], lossy
    yield 'jpeg-cmyk-plain.jpg', ink_jpeg(plain=True), [ink_picture], lossy
    yield 'jpeg-ycck.jpg', ink_jpeg(ycck=True), [ink_picture], lossy
    yield 'jpeg-cmyk-icc.jpg', ink_jpeg(segments=jpeg_profile(ink_profile())), [ink_by_profile], lossy
    yield 'jpeg-icc.jpg', jpeg(to_ycc(colour), jpeg_profile(linear_profile())), [convert(colour, from_linear)], {'tolerance': 6}

    # PNG
    for depth in (1, 2, 4, 8):
        numbers, picture = grey_scene(1 << depth)
        yield f'png-grey-{depth}.png', png([[(n,) for n in row] for row in numbers], depth, 0), [picture], exact
    yield 'png-grey-16.png', png([[(deep(n),) for n in row] for row in grey], 16, 0), [grey_picture], close
    yield 'png-colour-8.png', png(rgb, 8, 2), [colour], exact
    yield 'png-colour-16.png', png([[tuple(map(deep, pixel)) for pixel in row] for row in rgb], 16, 2), [colour], close
    for depth in (1, 2, 4, 8):
        numbers, palette, picture = indexed_scene(min(200, 1 << depth))
        chunk = png_chunk(b'PLTE', b''.join(map(bytes, palette)))
        yield f'png-palette-{depth}.png', png([[(n,) for n in row] for row in numbers], depth, 3, chunk), [picture], exact
    yield 'png-alpha-8.png', png(clear, 8, 6), [clear], exact
    yield 'png-alpha-16.png', png([[tuple(map(deep, p[:3])) + (p[3] * 257,) for p in row] for row in clear], 16, 6), [clear], close
    grey_clear = [[(n, n, n, pixel[3]) for n, pixel in zip(*rows)] for rows in zip(grey, clear)]
    yield 'png-grey-alpha-8.png', png(convert(grey_clear, lambda r, g, b, a: (r, a)), 8, 4), [grey_clear], exact
    yield 'png-grey-alpha-16.png', png(convert(grey_clear, lambda r, g, b, a: (deep(r), a * 257)), 16, 4), [grey_clear], close
    numbers, palette, picture = indexed_scene(16)
    chunks = png_chunk(b'PLTE', b''.join(map(bytes, palette))) + png_chunk(b'tRNS', bytes(n * 17 for n in range(16)))
    yield ('png-transparent-palette.png', png([[(n,) for n in row] for row in numbers], 4, 3, chunks),
           [[[palette[n] + (n * 17,) for n in row] for row in numbers]], exact)
    one_grey, one_colour = grey[5][5], rgb[5][5]
    yield ('png-transparent-grey.png', png([[(n,) for n in row] for row in grey], 8, 0, png_chunk(b'tRNS', struct.pack('>H', one_grey))),
           [[[(n, n, n, 0 if n == one_grey else 255) for n in row] for row in grey]], exact)
    yield ('png-transparent-colour.png', png(rgb, 8, 2, png_chunk(b'tRNS', struct.pack('>3H', *one_colour))),
           [[[pixel + (0 if pixel == one_colour else 255,) for pixel in row] for row in rgb]], exact)
    yield 'png-interlaced.png', png(clear, 8, 6, interlaced=True), [clear], exact
    yield ('png-icc.png', png(rgb, 8, 2, png_chunk(b'iCCP', b'linear\0\0' + zlib.compress(linear_profile()))),
           [convert(colour, from_linear)], close)
    yield 'png-turned.png', png(rgb, 8, 2, png_chunk(b'eXIf', exif_orientation(6))), [quarter_turn(colour)], exact
    yield 'png-turned-at-end.png', png(rgb, 8, 2, after=png_chunk(b'eXIf', exif_orientation(6))), [quarter_turn(colour)], exact

    # BMP
    for depth in (1, 4, 8):
        numbers, palette, picture = indexed_scene(min(200, 1 << depth))
        yield f'bmp-palette-{depth}.bmp', bmp(pack(numbers, depth, 4), depth, palette), [picture], exact
    yield 'bmp-run-length.bmp', bmp(bmp_runs(numbers), 8, palette, compression=1), [picture], exact

    def low(value, most):
        return value * most // 255

    def full(value, most):
        return round(low(value, most) * 255 / most)
    fives = [b''.join(struct.pack('<H', low(r, 31) << 10 | low(g, 31) << 5 | low(b, 31)) for r, g, b in row) for row in rgb]
    yield 'bmp-colour-16.bmp', bmp(fives, 16), [convert(colour, lambda r, g, b, a: (full(r, 31), full(g, 31), full(b, 31), a))], close
    sixes = [b''.join(struct.pack('<H', low(r, 31) << 11 | low(g, 63) << 5 | low(b, 31)) for r, g, b in row) for row in rgb]
    yield ('bmp-colour-565.bmp', bmp(sixes, 16, compression=3, masks=(0xF800, 0x7E0, 0x1F)),
           [convert(colour, lambda r, g, b, a: (full(r, 31), full(g, 63), full(b, 31), a))], close)
    backwards = [b''.join(bytes(pixel[::-1]) for pixel in row) for row in rgb]
    yield 'bmp-colour-24.bmp', bmp(backwards, 24), [colour], exact
    yield 'bmp-colour-32.bmp', bmp([b''.join(bytes([b, g, r, 0]) for r, g, b in row) for row in rgb], 32), [colour], exact
    yield 'bmp-top-down.bmp', bmp(backwards, 24, top_down=True), [colour], exact
    yield ('bmp-alpha.bmp', bmp([b''.join(bytes([b, g, r, a]) for r, g, b, a in row) for row in clear], 32, compression=3,
                                masks=(0xFF0000, 0xFF00, 0xFF, 0xFF000000), header=108), [clear], exact)

    # GIF
    numbers, palette, picture = indexed_scene(32)
    yield 'gif-still.gif', gif(palette, [(numbers, 0, 0, None, 0, None)], b'GIF87a'), [picture], exact
    yield 'gif-interlaced.gif', gif(palette, [(numbers, 0, 0, None, 0, None)], interlaced=True), [picture], exact
    holes = [[pixel if n != 7 else (0, 0, 0, 0) for n, pixel in zip(*rows)] for rows in zip(numbers, picture)]
    yield 'gif-transparent.gif', gif(palette, [(numbers, 0, 0, None, 0, 7)]), [holes], exact
    part = [[(n + 5) % 32 for n in row[:30]] for row in numbers[:20]]
    part_picture = [[palette[n] + (255 if n != 7 else 0,) for n in row] for row in part]
    second = drawn_over(picture, part_picture, 10, 8)
    yield ('gif-animated.gif',
           gif(palette, [(numbers, 0, 0, 100, 1, None), (part, 10, 8, 250, 1, 7), (part, 44, 20, 70, 3, 7), (part, 0, 28, 400, 1, 7)]),
           [(picture, 100), (second, 250), (drawn_over(second, part_picture, 44, 20), 70), (drawn_over(second, part_picture, 0, 28), 400)], exact)

    # WebP
    yield 'webp-lossless.webp', riff((b'VP8L', webp_lossless(colour))), [colour], exact
    yield 'webp-lossless-alpha.webp', riff((b'VP8L', webp_lossless(clear))), [clear], exact
    data, picture = webp_lossy(colour)
    yield 'webp-lossy.webp', riff((b'VP8 ', data)), [picture], {'tolerance': 2, 'tile': TILE}
    data, picture = webp_lossy(clear)
    yield ('webp-lossy-alpha.webp', riff(webp_header(0x10), (b'ALPH', b'\0' + bytes(pixel[3] for row in clear for pixel in row)), (b'VP8 ', data)),
           [picture], {'tolerance': 2, 'tile': TILE})
    part = [[pixel[:3] + (255 if (x + y) % 3 else 0,) for x, pixel in enumerate(row[:32])] for y, row in enumerate(other[:20])]
    second = drawn_over(colour, part, 10, 8)
    patch = [row[:24] for row in third[:16]]
    replaced = drawn_over(cleared(second, 10, 8, 32, 20), patch, 40, 24)
    small = [[pixel if x > 7 else (0, 0, 0, 0) for x, pixel in enumerate(row[:24])] for row in other[:16]]
    last = [list(row) for row in replaced]
    for y, row in enumerate(small):
        last[y + 2][2:26] = row
    yield ('webp-animated.webp', webp_animation([(colour, 0, 0, 100, 0), (part, 10, 8, 250, 1), (patch, 40, 24, 70, 0), (small, 2, 2, 400, 2)]),
           [(colour, 100), (second, 250), (replaced, 70), (last, 400)], exact)

    # APNG: the same file, as the picture it starts with and as all of its pictures
    animation = apng([clear, other, third], [100, 250, 70])
    yield 'apng-first-picture.apng', animation, [clear], exact
    yield 'apng-animated.apng', animation, [(clear, 100), (other, 250), (third, 70)], {'now': clear}

    # TIFF
    lines = bytes_of(colour)
    for name, compression in (('uncompressed', 1), ('lzw', 5), ('zip', 8), ('packbits', 32773)):
        yield f'tiff-{name}.tif', tiff_file([tiff_page(lines, 8, 2, 3, compression)]), [colour], exact
    steps = [bytes([*line[:3], *(line[i] - line[i - 3] & 255 for i in range(3, len(line)))]) for line in lines]
    yield 'tiff-lzw-predictor.tif', tiff_file([tiff_page(steps, 8, 2, 3, 5, more={317: 2})]), [colour], exact
    yield 'tiff-tiles.tif', tiff_file([tiff_tiles(colour, 32)]), [colour], exact
    message = 'Image decode failed: Unable to read image data'
    yield 'tiff-tiles-of-768-bytes.tif', tiff_file([tiff_tiles(colour, 16)]), [colour], {'now': {'photo': message, 'thumbnail': message}}
    yield 'tiff-grey-8.tif', tiff_file([tiff_page([bytes(row) for row in grey], 8, 1)]), [grey_picture], exact
    for name, order in (('little', '<'), ('big', '>')):
        rows = [struct.pack(f'{order}{WIDTH}H', *map(deep, row)) for row in grey]
        yield f'tiff-grey-16-{name}-endian.tif', tiff_file([tiff_page(rows, 16, 1)], order), [grey_picture], close
        rows = [struct.pack(f'{order}{WIDTH * 3}H', *map(deep, line)) for line in lines]
        yield f'tiff-colour-16-{name}-endian.tif', tiff_file([tiff_page(rows, 16, 2, 3)], order), [colour], close
    numbers, palette, picture = indexed_scene(200)
    table = [entry[n] * 257 for n in range(3) for entry in palette + [(0, 0, 0)] * 56]
    yield 'tiff-palette.tif', tiff_file([tiff_page([bytes(row) for row in numbers], 8, 3, more={320: table})]), [picture], exact
    numbers, picture = grey_scene(2)
    yield 'tiff-black-is-zero.tif', tiff_file([tiff_page(pack(numbers, 1), 1, 1)]), [picture], exact
    yield 'tiff-white-is-zero.tif', tiff_file([tiff_page(pack([[1 - n for n in row] for row in numbers], 1), 1, 0)]), [picture], exact
    yield 'tiff-cmyk.tif', tiff_file([tiff_page(bytes_of(ink, 4), 8, 5, 4)]), [ink_picture], close
    yield 'tiff-cmyk-icc.tif', tiff_file([tiff_page(bytes_of(ink, 4), 8, 5, 4, more={34675: ink_profile()})]), [ink_by_profile], {'tolerance': 2}
    yield ('tiff-cmyk-pages.tif', tiff_file([tiff_page(lines, 8, 2, 3), tiff_page(bytes_of(ink, 4), 8, 5, 4)]), [colour, ink_picture], close)
    refused = {'now': {'photo': 'Image decode failed: Unknown error', 'thumbnail': 'Image decode failed: Unknown error'}}
    yield 'tiff-planes-16.tif', tiff_file([tiff_planes(colour, 16, 2, 3)]), [colour], refused
    yield 'tiff-planes-cmyk.tif', tiff_file([tiff_planes(ink, 8, 5, 4)]), [ink_picture], refused
    yield 'tiff-planes-8.tif', tiff_file([tiff_planes(colour, 8, 2, 3)]), [colour], exact
    yield 'tiff-alpha.tif', tiff_file([tiff_page(bytes_of(clear, 4), 8, 2, 4, more={338: 2})]), [clear], {'tolerance': 4}
    yield 'tiff-turned.tif', tiff_file([tiff_page(lines, 8, 2, 3, more={274: 6})]), [quarter_turn(colour)], exact
    small = [row[:48] for row in third[:32]]
    yield ('tiff-pages.tiff', tiff_file([tiff_page(lines, 8, 2, 3), tiff_page(bytes_of(other), 8, 2, 3, 5), tiff_page(bytes_of(small), 8, 2, 3, width=48)]),
           [colour, other, small], exact)

    # RAW
    for name, data, picture in raw_files():
        yield name, data, [picture], lossy


def write_formats(folder):
    folder.mkdir(parents=True, exist_ok=True)
    manifest = []

    def save(pixels, picture):
        (folder / pixels).write_bytes(b''.join(bytes_of(picture, 4)))
        return {'pixels': pixels, 'width': len(picture[0]), 'height': len(picture)}
    for name, data, frames, options in format_files():
        (folder / name).write_bytes(data)
        entry = {'file': name, 'tolerance': 0, 'tile': 0, 'frames': []} | options
        for n, frame in enumerate(frames):
            picture, delay = frame if isinstance(frame, tuple) else (frame, 0)
            entry['frames'].append(save(f'{name}.{n}.rgba', picture) | {'delay': delay})
        if isinstance(entry.get('now'), list):
            entry['now'] = save(f'{name}.now.rgba', entry['now'])
        manifest.append(entry)
    (folder / 'manifest.json').write_text(json.dumps(manifest, indent=1) + '\n', encoding='utf-8')
    print(f'{len(manifest)} files')


def write_mountain_view():
    width, height = 960, 640
    rows = []
    for y in range(height):
        row = bytearray([0])
        for x in range(width):
            if (x - 740) ** 2 + (y - 150) ** 2 < 60 ** 2:
                pixel = (247, 238, 210, 255)
            elif y > height - abs(x - 430) * .60 - 50:
                pixel = (65, 96, 113, 255)
            elif y > height - abs(x - 230) * .70 - 150:
                pixel = (151, 184, 205, 255)
            else:
                pixel = (110, 160 + int(y / 20), 196, 255)
            row.extend(pixel)
        rows.append(row)
    data = (b'\x89PNG\r\n\x1a\n' + png_chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0))
            + png_chunk(b'IDAT', zlib.compress(b''.join(rows))) + png_chunk(b'IEND', b''))
    target = Path('build/fixtures/mountain-view.png')
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    print(target)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == '--formats':
        write_formats(Path(sys.argv[2]))
    elif len(sys.argv) == 1:
        write_mountain_view()
    else:
        sys.exit(__doc__)
