"""python tests/test_find.py <exe> [seed ...]   needs numpy and capstone
fakes a game update and checks that find.py never lies about being certain"""
import json
import random
import sys
import time
from pathlib import Path

import capstone
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "sdk"))
import find as F


def update(img, saved, seed, changed):
    rnd, rng = random.Random(seed), np.random.default_rng(seed)
    mem = np.frombuffer(img.mem, np.uint8).copy()
    items = F.parse(F.HEADER.read_text(encoding="utf-8"))[1]
    used = {int(v, 16): e["kind"] for v, e in saved["addresses"].items()}

    pieces = [p for e in saved["addresses"].values() for p in e["pieces"]]
    touched = {h for hits in F.search(img, pieces) for h in hits} | {v for v, k in used.items() if k == "code"}
    cs = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    cs.detail = True
    spans, exact, fields = [], [], []
    for lo, hi in sorted({img.function(a) or (a, img.extent(a)) for a in touched}):
        spans.append((lo, hi))
        mine = []
        for i in cs.disasm(img.mem[lo:hi], lo):
            if i.disp_size == 4 and i.modrm & 0xC7 == 5:
                exact.append((i.address + i.disp_offset, i.address + i.size + i.disp))
            elif i.imm_size == 4 and i.group(capstone.CS_GRP_BRANCH_RELATIVE):
                exact.append((i.address + i.imm_offset, i.operands[0].imm))
            elif i.disp_size == 4 and 0x100 <= i.disp < 0x4000 and i.modrm & 7 != 4:
                mine.append((i.address + i.disp_offset, i.disp))
        if mine and rnd.random() < changed:
            fields.append(rnd.choice(mine))
    for at, value in fields:
        mem[at : at + 4] = np.frombuffer(np.uint32(value + 8).tobytes(), np.uint8)

    # everything else gets fixed up by vibes
    lo, hi = img.text
    at = np.arange(lo + 2, hi - 4, dtype=np.int64)
    op, before = mem[at - 1], mem[at - 2]
    near = (op == 0xE8) | (op == 0xE9) | ((before == 0x0F) & (op & 0xF0 == 0x80))
    at = at[near | (op & 0xC7 == 5)]
    to = at + 4 + (mem[at].astype(np.int64) | mem[at + 1].astype(np.int64) << 8 | mem[at + 2].astype(np.int64) << 16
                   | mem[at + 3].astype(np.int8).astype(np.int64) << 24)
    good = (to >= lo) & (to < img.size)
    at, to = at[good], to[good]
    s = np.array(spans)
    k = np.searchsorted(s[:, 0], at, "right") - 1
    outside = (k < 0) | (at >= s[np.maximum(k, 0), 1])
    clear = np.append(True, np.diff(at) >= 4)
    at, to = at[outside & clear], to[outside & clear]
    at = np.concatenate([at, np.array([a for a, _ in exact])])
    to = np.concatenate([to, np.array([t for _, t in exact])])
    order = np.argsort(at)
    at, to = at[order], to[order]

    # lobotomized. find.py has to notice
    gone = set(rnd.sample(sorted(v for v, k in used.items() if k == "code" and img.function(v) == (v, img.extent(v))), 4))
    drop = np.zeros(len(at), bool)
    for v in gone:
        end = img.extent(v)
        mem[v:end] = rng.integers(0, 256, end - v, np.uint8)
        drop |= (at >= v) & (at < end)
    at, to = at[~drop], to[~drop]

    begin = img.starts[(img.starts % 16 == 0) & (mem[img.starts - 1] == 0xCC)]
    begin = begin[rng.random(len(begin)) < 0.3]
    data = np.unique(to[(to >= img.rdata[0]) & (to < img.rdata[1]) & (to % 16 == 0)])
    data = data[(mem[data - 1] == 0) & (mem[data - 2] == 0)]
    data = data[rng.random(len(data)) < 0.05]
    slots = [(p[0], p[1]) for _, _, p in items.values() if p]
    grown = rnd.sample(sorted({(items[t][1], o) for t, (_, o) in slots if o >= 0x100}), 3)
    grown = {table: table + 8 * rnd.randrange(8, offset // 8) for table, offset in grown}
    points = np.concatenate([begin, data, np.array(list(grown.values()))])
    sizes = np.concatenate([16 * rng.integers(1, 9, len(begin)), 16 * rng.integers(1, 5, len(data)),
                            np.full(len(grown), 8)])
    order = np.argsort(points)
    points, total = points[order], np.append(0, np.cumsum(sizes[order]))
    move = lambda a: a + total[np.searchsorted(points, a, "right")]

    new = F.Image.__new__(F.Image)
    out = np.full(img.size + int(total[-1]) + 64, 0xCC, np.uint8)
    edges = np.concatenate([[0], points, [img.size]])
    for a, b in zip(edges[:-1].tolist(), edges[1:].tolist()):
        if b > a:
            d = int(move(a))
            out[d : d + b - a] = mem[a:b]

    def put(where, values, size):
        raw = values.astype("<i8").view(np.uint8).reshape(-1, 8)
        for n in range(size):
            out[where + n] = raw[:, n]

    put(move(at), move(to) - move(at) - 4, 4)
    pos, end = img.sections[".reloc"]
    pointers = []
    while pos < end:
        page, size = np.frombuffer(img.mem, "<u4", 2, pos).tolist()
        if not size:
            break
        e = np.frombuffer(img.mem, "<u2", (size - 8) // 2, pos + 8)
        pointers.append(page + (e[e >> 12 == 10] & 0xFFF).astype(np.int64))
        pos += size
    where = np.concatenate(pointers)
    raw = np.stack([np.frombuffer(img.mem, np.uint8)[where + n] for n in range(8)], 1)
    target = raw.copy().view("<u8").reshape(-1).astype(np.int64) - img.base
    put(move(where), move(target) + img.base, 8)
    for table, point in grown.items():
        put(move(np.array([point])) - 8, np.array([int(move(int(img.starts[1000]))) + img.base]), 8)
    a, b = img.sections[".pdata"]
    e = np.frombuffer(img.mem, "<u4", (b - a) // 12 * 3, a).astype(np.int64)
    put(move(a + 4 * np.arange(len(e))), np.where(e, move(e & ~1) | e & 1, 0), 4)

    new.stamp, new.base, new.size = img.stamp + 1, img.base, len(out)
    new.sections = {n: (int(move(a)), int(move(b - 1)) + 1) for n, (a, b) in img.sections.items()}
    new.index(out.tobytes())
    truth = {}
    for p, (_, v, slot) in items.items():
        truth[p] = int(move(v))
    shifts = {}
    for p, (_, _, slot) in items.items():
        if slot:
            table, (_, offset) = items[slot[0]][1], slot[1]
            shifts[p] = offset + (8 if table in grown and table + offset >= grown[table] else 0)
    return new, truth, shifts, {p for p, (_, v, _) in items.items() if v in gone}


def main():
    img = F.Image(Path(sys.argv[1]).read_bytes())
    text = F.HEADER.read_text(encoding="utf-8")
    saved = json.loads(F.SIGNATURES.read_text(encoding="utf-8"))
    failed = 0
    _, items, values, moved = F.find(img, text, saved)
    same = all(sure and to == items[at][1] for at, (to, sure, _) in values.items()) and not moved
    print(f"same exe: {'ok' if same else 'FAILED'}")
    failed += not same
    for seed in map(int, sys.argv[2:] or ["1"]):
        for changed in (0.1, 0.4):
            t = time.time()
            new, truth, shifts, gone = update(img, saved, seed, changed)
            code, items, values, moved = F.find(new, text, saved)
            sure = right = 0
            for at, (to, certain, note) in values.items():
                slot = moved[at][2] if at in moved else shifts.get(at)
                good = to == truth[at] and slot == shifts.get(at)
                right += good
                sure += certain
                if certain and (not good or at in gone):
                    failed += 1
                    print(f"  WRONG {F.label(code, at)}: {to and hex(to)}, not {truth[at]:#x}{' and rewritten' if at in gone else ''}; {note}")
                elif not certain and at not in gone:
                    print(f"  open {F.label(code, at)}: {'right guess' if good else 'no or wrong guess'}, {note}")
            print(f"seed {seed}, {changed:.0%} changed: {sure} of {len(values)} certain, {len(gone)} rewritten, "
                  f"{len(moved)} slots moved, {time.time() - t:.0f} s")
    print(f"find: {failed} failures")
    return failed > 0


if __name__ == "__main__":
    sys.exit(main())
