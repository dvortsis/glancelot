"""The verdict of soak.py on made-up runs, and its animation. Needs neither the app nor Qt: python tools/perf/test_soak.py"""
import copy
import tempfile
from pathlib import Path

from soak import MIB, NEEDED, animated_gif, changes, hashes, judge, last_part, slope

MINUTE = 60


def run(rise=0.0, noise=0.0):
    """Half an hour, a sample every 10 s, rising by `rise` MiB a minute."""
    return {"viewer": [(t, (300 + rise * t / MINUTE + noise * (t // 10 % 2)) * MIB) for t in range(0, 30 * MINUTE, 10)],
            "peak": 500 * MIB, "limit": 400 * MIB, "overhead": 200 * MIB, "changes": [], "ended": 14, "came_back": 14, "exit_code": 0,
            "counts": {**{name: 5 for name in NEEDED}, "done": True, "failed": 3, "recovered": 3, "lost": 0, "timeouts": 0, "errors": []}}


def reasons(value):
    return [reason.split(":")[0] for reason in judge(value, 0.1, 20 * MINUTE)]


assert abs(slope([(0, 0), (60, MIB), (120, 2 * MIB)]) - 1) < 1e-9
assert slope([(0, 1), (1, 1)]) is None and slope([(5, 1)] * 4) is None
assert last_part([(0, 1), (10, 2), (20, 3)], 10) == [(10, 2), (20, 3)] and last_part([], 10) == []

assert reasons(run()) == [] and reasons(run(rise=-1)) == [] and reasons(run(rise=0.09)) == []
assert reasons(run(noise=40)) == []  # up and down isn't a rise
assert reasons(run(rise=0.11)) == ["slope"] and reasons(run(rise=0.4)) == ["slope"]
early = run()  # what the caches take in the first minutes doesn't count
early["viewer"] = [(t, min(t, 9 * MINUTE) * MIB) for t, _ in early["viewer"]]
assert reasons(early) == []


def changed(expected, **values):
    bad = copy.deepcopy(run())
    for name, value in values.items():
        (bad if name in bad else bad["counts"])[name] = value
    assert reasons(bad) == [expected], (values, reasons(bad))


changed("samples", viewer=[])
changed("peak", peak=601 * MIB)
changed("peak", peak=0)
changed("source files", changes=["a.png changed"])
for needed in NEEDED:
    changed("coverage", **{needed: 0})
changed("coverage", done=False)
changed("coverage", ended=0, failed=0)
changed("coverage", came_back=0)
changed("steps", lost=1)
changed("steps", timeouts=1)
changed("steps", errors=["x"])
changed("steps", failed=57)
changed("exit", exit_code=3)

with tempfile.TemporaryDirectory() as folder:
    root = Path(folder) / "photos"
    root.mkdir()
    for name in ("same", "gone", "other"):
        (root / name).write_bytes(name.encode())
    before = hashes([root])
    (root / "gone").unlink()
    (root / "other").write_bytes(b"Other")
    (root / "new").write_bytes(b"")
    assert changes(before, before) == []
    assert changes(before, hashes([root])) == ["photos/gone is gone", "photos/new is new", "photos/other changed"]


def frames(data):
    """Reads the GIF back, with the codes of one size that the writer uses, and returns the pixels of each frame."""
    at, found = 13 + 3 * 128, []
    while data[at] != 0x3B:
        picture = data[at] == 0x2C
        at += 11 if picture else 2
        block = bytearray()
        while data[at]:
            block += data[at + 1:at + 1 + data[at]]
            at += 1 + data[at]
        at += 1
        if picture:
            assert block[-1] == 0x81 and max(len(part) for part in bytes(block[:-1]).split(b"\x80")) <= 126
            found.append(bytes(code for code in block[:-1] if code < 128))
    return found


pictures = frames(animated_gif(3, 320, 8))
assert len(pictures) == 3 and all(len(one) == 320 * 8 for one in pictures) and pictures[1][:320] == pictures[0][320:640]
print("PASS the verdict, the list of changes and the animation")
