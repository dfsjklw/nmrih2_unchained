"""finds the addresses in sdk/game.h again after torn banner breaks everything. python 3.10+ and numpy.

  find.py save <exe>             learn signatures from the exe sdk/game.h belongs to
  find.py <exe>                  look them up in a new exe, writes build/game.h
  find.py <exe> --write <build>  also update sdk/game.h, launcher/Game.cs and the signatures, if all are certain
"""
import json
import re
import struct
import sys
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
HEADER, SIGNATURES = HERE / "game.h", HERE / "signatures.json"
LAUNCHER = HERE.parent / "launcher" / "Game.cs"
PIECE = 72  # felt right
KEEP = 6
SLOTS = 24
GROWTH = 0x100


class Image:

    def __init__(self, raw):
        pe = struct.unpack_from("<I", raw, 0x3C)[0]
        count, self.stamp = struct.unpack_from("<HI", raw, pe + 6)
        self.base = struct.unpack_from("<Q", raw, pe + 24 + 24)[0]
        self.size = struct.unpack_from("<I", raw, pe + 24 + 56)[0]
        table = pe + 24 + struct.unpack_from("<H", raw, pe + 20)[0]
        mem = bytearray(self.size)
        self.sections = {}
        for i in range(count):
            name, vsize, rva, size, at = struct.unpack_from("<8sIIII", raw, table + 40 * i)
            size = min(size, vsize)
            mem[rva : rva + size] = raw[at : at + size]
            self.sections[name.rstrip(b"\0").decode()] = (rva, rva + vsize)
        self.index(bytes(mem))

    def index(self, mem):
        self.mem = mem
        self.text, self.rdata = self.sections[".text"], self.sections[".rdata"]
        lo, hi = self.sections[".pdata"]
        entries = np.frombuffer(self.mem, "<u4", (hi - lo) // 12 * 3, lo).reshape(-1, 3)
        entries = entries[entries[:, 0] != 0]
        mem8 = np.frombuffer(self.mem, np.uint8)
        more = (mem8[entries[:, 2] & ~np.uint32(1)] >> 3 & 4 != 0) | (entries[:, 2] & 1 != 0)
        # one function, many entries, because microsoft hates me personally
        joined = np.append(False, more[1:] & (entries[1:, 0] == entries[:-1, 1]))
        first = np.flatnonzero(~joined)
        self.starts = entries[first, 0].astype(np.int64)
        self.ends = entries[np.append(first[1:], len(entries)) - 1, 1].astype(np.int64)
        lo, hi = self.rdata
        self.pointers = np.frombuffer(self.mem, "<u8", (hi - lo) // 8, lo).astype(np.int64) - self.base

    def in_text(self, a):
        return self.text[0] <= a < self.text[1]

    def function(self, a):
        i = int(np.searchsorted(self.starts, a, "right")) - 1
        if i >= 0 and a < self.ends[i]:
            return int(self.starts[i]), int(self.ends[i])

    def extent(self, a):
        if f := self.function(a):
            return f[1]
        i = int(np.searchsorted(self.starts, a, "right"))
        end = int(self.starts[i]) if i < len(self.starts) else self.text[1]
        pad = self.mem.find(b"\xcc\xcc", a, end)
        return end if pad < 0 else pad

    def around(self, a):
        if f := self.function(a):
            return f
        lo = self.mem.rfind(b"\xcc", a - 48, a) + 1
        return (lo, self.extent(a)) if lo and lo % 16 == 0 else None

    def pointer(self, a):
        return struct.unpack_from("<Q", self.mem, a)[0] - self.base if 0 <= a < self.size - 8 else -1

    def string(self, a):
        if not self.rdata[0] <= a < self.rdata[1]:
            return None
        s = self.mem[a : a + 160]
        if m := re.match(rb"(?:[\x20-\x7e]\0){4,}(?=\0\0)", s):
            return m[0].decode("utf-16le")
        if m := re.match(rb"[\x20-\x7e]{4,}(?=\0)", s):
            return m[0].decode()


# not a disassembler. squint at the bytes and hope
def operands(img, a, b):
    m, i = img.mem, a + 1
    while i <= b - 4:
        op = m[i - 1]
        near = op in (0xE8, 0xE9) or (i - 2 >= a and m[i - 2] == 0x0F and 0x80 <= op <= 0x8F)
        if near or (i - 2 >= a and op & 0xC7 == 5):
            to = i + 4 + struct.unpack_from("<i", m, i)[0]
            if (img.in_text(to) if near else img.text[0] <= to < img.size):
                yield i, to
                i += 5
                continue
        i += 1


def piece(img, a, b, ref=None):
    code, strings = [f"{x:02x}" for x in img.mem[a:b]], {}
    f = img.function(a)
    found = [o for o in operands(img, max(f[0], a - 64) if f else a, b + 4) if ref is None or abs(o[0] - ref) >= 4]
    if ref is not None:
        found.append((ref, follow(img, ref)))
    for i, to in found:
        for k in range(max(i, a), min(i + 4, b)):
            code[k - a] = "??"
        if a <= i <= b - 4 and (s := img.string(to)):
            strings[str(i - a)] = s
    return {"code": "".join(code), "strings": strings}


def grams(img, shift):
    lo, hi = img.text
    return np.frombuffer(img.mem, "<u4", (hi - lo - shift) // 4 - 1, lo + shift)


def hashed(x):
    return (x * np.uint32(2654435761)) >> np.uint32(10)


def set_seeds(img, pieces):
    if not hasattr(img, "freq"):
        img.freq = sum(np.bincount(hashed(grams(img, s)), minlength=1 << 22) for s in range(4))
    freq = img.freq
    good = []
    for p in pieces:
        c = p["code"]
        at = [i for i in range(0, len(c) - 7, 2) if "?" not in c[i : i + 8]]
        if not at or len(c.replace("?", "")) < 16:
            continue
        values = np.array([int.from_bytes(bytes.fromhex(c[i : i + 8]), "little") for i in at], np.uint32)
        p["seed"] = at[int(np.argmin(freq[hashed(values)]))] // 2
        good.append(p)
    return good


def search(img, pieces):
    by_seed = defaultdict(list)
    for n, p in enumerate(pieces):
        s = p["seed"]
        by_seed[int.from_bytes(bytes.fromhex(p["code"][2 * s : 2 * s + 8]), "little")].append(n)
    seeds = np.array(sorted(by_seed), np.uint32)
    table = np.zeros(1 << 22, bool)
    table[hashed(seeds)] = True
    tests = [compiled(p) for p in pieces]
    hits = [[] for _ in pieces]
    for shift in range(4):
        g = grams(img, shift)
        where = np.flatnonzero(table[hashed(g)])
        where = where[np.isin(g[where], seeds)]
        for i in where.tolist():
            at = img.text[0] + shift + 4 * i
            for n in by_seed[int(g[i])]:
                a = at - pieces[n]["seed"]
                if fits(img, pieces[n], a, tests[n]):
                    hits[n].append(a)
    return hits


def compiled(p):
    c = p["code"]
    parts = [b"." if c[i] == "?" else re.escape(bytes.fromhex(c[i : i + 2])) for i in range(0, len(c), 2)]
    return re.compile(b"".join(parts), re.S)


def fits(img, p, a, test=None):
    if a < 0 or not (test or compiled(p)).match(img.mem, a):
        return False
    return all(img.string(follow(img, a + int(i))) == s for i, s in p["strings"].items())


def follow(img, i):
    return i + 4 + struct.unpack_from("<i", img.mem, i)[0]


def references(img, targets):
    targets = np.array(sorted(targets), np.int64)
    found = defaultdict(list)
    lo, hi = img.text
    for shift in range(4):
        g = np.frombuffer(img.mem, "<i4", (hi - lo - shift) // 4 - 1, lo + shift)
        for part in range(0, len(g), 1 << 22):
            to = g[part : part + (1 << 22)].astype(np.int64)
            at = lo + shift + 4 * (part + np.arange(len(to), dtype=np.int64))
            to += at + 4
            i = np.minimum(np.searchsorted(targets, to), len(targets) - 1)
            for k in np.flatnonzero(targets[i] == to).tolist():
                a = int(at[k])
                op = img.mem[a - 1]
                if op in (0xE8, 0xE9) or op & 0xC7 == 5:
                    found[int(to[k])].append(a)
    return found


def parse(text):
    code = re.sub(r"//[^\n]*|/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m[0]), text, flags=re.S)
    size = int(re.search(r"SizeOfImage = (0x\w+)", code)[1], 16)
    names = {m[1]: (m.start(2), int(m[2], 16)) for m in re.finditer(r"(\w+) = (0x[0-9a-f]+)", code)}
    out = {}
    for m in re.finditer(r"\b(\w+)\{\s*(\w+),\s*(\w+),\s*(0x[0-9a-f]+)\s*\}", code):
        read = lambda g: names[m[g]] if m[g] in names else (m.start(g), int(m[g], 0))
        table, offset = read(2), read(3)
        out[table[0]] = ("table", table[1], None)
        out[m.start(4)] = ("code", int(m[4], 16), (table[0], offset))
    for m in re.finditer(r"0x[0-9a-f]+", code):
        v = int(m[0], 16)
        if m.start() not in out and 0x10000 <= v < size:
            out[m.start()] = ("other", v, None)
    out.pop(names["SizeOfImage"][0], None)
    return code, out


def label(code, at):
    name = re.findall(r"(\w+)(?:\[\])?\s*[={]", code[:at])
    line = code.count("\n", 0, at) + 1
    return f"{name[-1] if name else '?'} (line {line})"


def learn(img, text):
    code, items = parse(text)
    if img.stamp != int(re.search(r"PeTimestamp = (0x\w+)", code)[1], 16):
        sys.exit("This exe is not the one sdk/game.h belongs to.")
    kinds = {}
    for kind, v, _ in items.values():
        if img.in_text(v):
            kinds[v] = "code"
        elif all(img.in_text(img.pointer(v + 8 * k)) for k in range(4)):
            kinds[v] = "table"
        else:
            kinds[v] = "data"

    near = {v: [v + d for d in range(-0x40, 0x41, 4) if d] for v, k in kinds.items() if k == "data"}
    slots = {v: [v + 8 * k for k in range(1, 600)] for v, k in kinds.items() if k == "table"}
    refs = references(img, set(kinds).union(*near.values(), *slots.values()))
    ordered = np.sort(img.pointers)
    uses = lambda f: int(np.searchsorted(ordered, f, "right") - np.searchsorted(ordered, f))

    tries = []

    def own(address, f, kind, extra):
        end, whole = img.extent(f), img.function(f)
        for a in range(f, min(end, f + 12 * PIECE), PIECE):
            b = min(a + PIECE, end)
            if a > f and (b - a < 24 or not whole):
                break
            tries.append((address, kind, piece(img, a, b) | {"from": a - f, "whole": bool(whole)} | extra))

    for v, kind in kinds.items():
        if kind == "code":
            own(v, v, "own", {})
        if kind == "table":
            for k, slot in enumerate([v] + slots[v]):
                f = img.pointer(slot)
                if (k and refs.get(slot)) or not img.in_text(f):
                    break
                if uses(f) == 1 and img.extent(f) - f >= 24:
                    own(v, f, "slot", {"slot": 8 * k})
        from_ = [(a, 0) for a in refs.get(v, [])]
        if not from_:
            from_ = [(a, v - n) for n in near.get(v, []) for a in refs.get(n, [])]
        step = max(1, len(from_) // 48)
        for a, delta in from_[::step][:60]:
            f = img.function(a)
            if not f:
                continue
            lo = max(f[0], a - PIECE // 2)
            p = piece(img, lo, min(f[1], lo + PIECE), a)
            if p["code"][2 * (a - lo) :].startswith("?" * 8):
                tries.append((v, "ref", p | {"at": a - lo, "delta": delta}))

    set_seeds(img, [p for _, _, p in tries])
    tries = [t for t in tries if "seed" in t[2]]
    hits = search(img, [p for _, _, p in tries])
    out = {f"{v:#x}": {"kind": k, "looks": piece(img, v, min(img.extent(v), v + PIECE)) if k == "code" else None,
                       "pieces": []} for v, k in kinds.items()}
    count = Counter()
    usable = defaultdict(set)
    for (v, kind, p), h in zip(tries, hits):
        if kind == "slot" and len(h) == 1:
            usable[v].add(p["slot"])
    for v, s in usable.items():
        s = sorted(s)
        usable[v] = {s[i * (len(s) - 1) // max(1, min(SLOTS, len(s)) - 1)] for i in range(min(SLOTS, len(s)))}
    for (v, kind, p), h in zip(tries, hits):
        entry = out[f"{v:#x}"]
        if len(h) != 1 or (kind != "slot" and count[v, kind] >= KEEP):
            continue
        if kind == "slot" and (p["slot"] not in usable[v] or count[v, "slot", p["slot"]]):
            continue
        if vote(img, p, h[0], kind) != v:
            continue
        count[v, kind] += 1
        if kind == "slot":
            count[v, "slot", p["slot"]] += 1
        entry["pieces"].append({"kind": kind} | p)
    chains(img, out)
    neighbours(img, out)
    return {"stamp": img.stamp, "addresses": out}


# class name -> constructor -> table. like stalking someone through mutual friends
def chains(img, out):
    ends = [(int(v, 16), int(v, 16), []) for v, e in out.items() if len(e["pieces"]) < 3]
    for _ in range(4):
        refs, tries = references(img, {to for _, to, _ in ends}), []
        for v, to, steps in ends:
            for a in refs.get(to, [])[:8]:
                f = img.around(a)
                if not f or f[0] == to:
                    continue
                lo = max(f[0], a - PIECE // 2)
                p = piece(img, lo, min(f[1], lo + PIECE), a)
                if p["code"][2 * (a - lo) :].startswith("?" * 8):
                    tries.append((v, f[0], p | {"at": a - lo, "delta": 0, "steps": steps}, lo - f[0]))
        set_seeds(img, [t[2] for t in tries])
        tries = [t for t in tries if "seed" in t[2]]
        if not tries:
            return
        ends, open_ = [], Counter()
        for (v, start, p, skip), h in zip(tries, search(img, [t[2] for t in tries])):
            pieces = out[f"{v:#x}"]["pieces"]
            if len(h) == 1:
                if len(pieces) < KEEP and vote(img, p, h[0], "ref") == v and \
                        not any(q.get("code") == p["code"] and q["strings"] == p["strings"] for q in pieces):
                    pieces.append({"kind": "ref"} | p)
            elif open_[v] < 12:
                open_[v] += 1
                step = {k: p[k] for k in ("code", "strings", "at")} | {"skip": skip}
                ends.append((v, start, [step] + p["steps"]))
        ends = [e for e in ends if len(out[f"{e[0]:#x}"]["pieces"]) < 3]


def neighbours(img, out):
    weak = [int(v, 16) for v, e in out.items() if len(e["pieces"]) < 2]
    refs, owner = references(img, weak), {}
    for v, e in out.items():
        if e["kind"] == "table" and e["pieces"]:
            for k in range(0, 0x1000, 8):
                f = img.pointer(int(v, 16) + k)
                if not img.in_text(f):
                    break
                owner.setdefault(f, (v, k))
    for v in weak:
        for a in refs.get(v, []):
            f = img.function(a)
            if f and f[0] in owner:
                lo = max(f[0], a - PIECE // 2)
                p = piece(img, lo, min(f[1], lo + PIECE), a)
                if p["code"][2 * (a - lo) :].startswith("?" * 8):
                    table, slot = owner[f[0]]
                    out[f"{v:#x}"]["by"] = p | {"table": table, "slot": slot, "skip": lo - f[0], "at": a - lo}
                    break


def vote(img, p, hit, kind):
    if kind == "ref":
        to = follow(img, hit + p["at"])
        for s in p.get("steps", ()):
            if not img.in_text(to) or not fits(img, s, to + s["skip"]):
                return None
            to = follow(img, to + s["skip"] + s["at"])
        return to + p["delta"]
    f = hit - p["from"]
    if p["whole"]:
        f = (img.function(hit) or (None,))[0]
    if kind == "own" or f is None:
        return f
    at = np.flatnonzero(img.pointers == f)
    return img.rdata[0] + 8 * int(at[0]) - p["slot"] if len(at) == 1 else None


def find(img, text, saved):
    code, items = parse(text)
    known = saved["addresses"]
    flat = [(v, p) for v, e in known.items() for p in e["pieces"]]
    votes, tables = defaultdict(Counter), defaultdict(list)
    for (v, p), hits in zip(flat, search(img, [p for _, p in flat])):
        if len(hits) == 1 and (to := vote(img, p, hits[0], p["kind"])) is not None:
            votes[int(v, 16)][to, p["kind"]] += 1
            if p["kind"] == "slot":
                tables[int(v, 16)].append((p["slot"], to))
    # nobody points at the middle of a table, so if they do it grew
    starts = references(img, {to for v in tables for to, _ in votes[v]} or {0})
    shifts = {}

    def decide(v):
        entry, total, kinds = known[f"{v:#x}"], Counter(), defaultdict(set)
        for (to, kind), n in votes[v].items():
            total[to] += n
            kinds[to].add(kind)
        if v in tables:
            for to in [t for t in total if t not in starts]:
                near = [t for t in total if t in starts and abs(t - to) <= GROWTH]
                if near and kinds[to] == {"slot"}:
                    total[max(near, key=lambda t: total[t])] += total.pop(to)
        if not total:
            return None, False, "nothing matches"
        (to, n), all_ = total.most_common(1)[0], total.total()
        had = len(entry["pieces"])
        note = f"{n} of {had} signatures" + (f", {all_ - n} against" if all_ > n else "")
        sure = n >= min(2, had) and n * 5 >= all_ * 4
        if entry["kind"] == "table":
            sure = sure and (to in starts or "ref" in kinds[to])
            shifts[v] = sorted((slot, t - to) for slot, t in tables[v] if abs(t - to) <= GROWTH)
        if entry["kind"] == "code" and "own" not in kinds[to] and not fits(img, entry["looks"], to):
            sure, note = False, note + ", but its code is different"
        return to, sure, note

    def shifted(v, offset):
        below = [d for slot, d in shifts.get(v, []) if slot <= offset][-1:]
        above = [d for slot, d in shifts.get(v, []) if slot >= offset][:1]
        return below[0] if below and below == above else None

    def beside(v):
        to, sure, note = decide(v)
        if not sure and (p := known[f"{v:#x}"].get("by")):
            table, table_sure, _ = decide(int(p["table"], 16))
            f = img.pointer(table + p["slot"]) if table_sure else -1
            if img.in_text(f) and fits(img, p, f + p["skip"]):
                there = follow(img, f + p["skip"] + p["at"])
                if to in (None, there):
                    return there, True, note + ", found through a neighbour"
        return to, sure, note

    values, moved = {}, {}
    for at, (kind, v, slot) in items.items():
        if slot is None:
            values[at] = beside(v)
    for at, (kind, v, slot) in items.items():
        if slot is None:
            continue
        table_at, (offset_at, offset) = slot
        table, table_sure, _ = values[table_at]
        to, sure, note = beside(v)
        shift, looks = shifted(items[table_at][1], offset), known[f"{v:#x}"]["looks"]
        there = img.pointer(table + offset + (shift or 0)) if table else -1
        if not table_sure or not img.in_text(there):
            sure = False
        elif to == there or (to is None or not sure) and fits(img, looks, there):
            if to != there:
                note += ", same code in its slot"
            # tiny functions all look the same. trust the neighbours
            plain = len(looks["code"].replace("?", "")) < 32
            sure, to = shift is not None or (not plain and (sure or to in (None, there))), there
            sure = sure and fits(img, looks, there) or sure and "own" in {k for t, k in votes[v] if t == there}
            if shift:
                moved[at] = (offset_at, offset, offset + shift)
        elif to:
            slots = [o for o in range(0, 0x2000, 8) if img.pointer(table + o) == to]
            near = min(slots, key=lambda o: abs(o - offset), default=None)
            if near is None or abs(near - offset) > GROWTH:
                sure, note = False, note + ", but it is not in its table"
            else:
                moved[at] = (offset_at, offset, near)
        else:
            to, note = there, "only its slot in the table"
        if at in moved:
            note += f", slot moved from {offset:#x} to {moved[at][2]:#x}"
        values[at] = (to, sure and table_sure, note)
    return code, items, values, moved


def rewrite(text, img, items, values, moved, build):
    edits, bad = {}, sum(not sure for _, sure, _ in values.values())
    for at, (to, sure, _) in values.items():
        old = f"{items[at][1]:#x}"
        edits[at] = (old, f"{to:#x}" if to else "0")
    for offset_at, offset, near in moved.values():
        edits[offset_at] = (f"{offset:#x}" if text.startswith("0x", offset_at) else str(offset), f"{near:#x}")
    for name, v in (("PeTimestamp", img.stamp), ("SizeOfImage", img.size)):
        m = re.search(name + r" = (0x\w+)", text)
        edits[m.start(1)] = (m[1], f"{v:#x}")
    for at in sorted(edits, reverse=True):
        old, new = edits[at]
        assert text.startswith(old, at), (old, text[at : at + 20])
        text = text[:at] + new + text[at + len(old) :]
    if build:
        text = re.sub(r"Steam build \d+ \(file version [^)]*\)", f"Steam build {build}", text, count=1)
    if bad:
        text = text.replace("#pragma once", f"#pragma once\n#error {bad} addresses are not certain, see sdk/find.py", 1)
    return text


def save(img, text):
    data = learn(img, text)
    SIGNATURES.write_text(json.dumps(data, indent=1) + "\n", encoding="utf-8", newline="\n")
    weak = [v for v, e in data["addresses"].items() if len(e["pieces"]) < 2]
    print(f"{len(data['addresses'])} addresses, {len(weak)} with fewer than two signatures")
    return data


def main(args):
    if len(args) == 2 and args[0] == "save":
        save(Image(Path(args[1]).read_bytes()), HEADER.read_text(encoding="utf-8"))
        return 0
    if len(args) not in (1, 3) or (len(args) == 3 and (args[1] != "--write" or not args[2].isdigit())):
        print(__doc__)
        return 2
    build = args[2] if len(args) == 3 else None
    img = Image(Path(args[0]).read_bytes())
    with open(HEADER, encoding="utf-8", newline="") as f:
        text = f.read()
    code, items, values, moved = find(img, text, json.loads(SIGNATURES.read_text(encoding="utf-8")))
    bad = 0
    for at in sorted(values):
        to, sure, note = values[at]
        if not sure:
            bad += 1
            print(f"{'LIKELY ' if to else 'MISSING'} {label(code, at)}: {items[at][1]:#x} -> "
                  f"{f'{to:#x}' if to else '?'}, {note}")
        elif at in moved:
            print(f"MOVED   {label(code, at)}: {note}")
    print(f"{len(values) - bad} of {len(values)} certain")
    if moved:
        print("Slots moved: check the Vt... constants of the same classes by hand.")
    print("Not checked: member offsets and the Vt... constants (constexpr int).")

    new = rewrite(text, img, items, values, moved, build)
    out = HERE.parent / "build" / "game.h"
    out.parent.mkdir(exist_ok=True)
    out.write_text(new, encoding="utf-8", newline="")
    print(f"Wrote {out}")
    if not build:
        return int(bad > 0)
    if bad:
        print("Left sdk/game.h alone.")
        return 1
    with open(LAUNCHER, encoding="utf-8", newline="") as f:
        cs = f.read()
    cs, n = re.subn(r"PeTimestamp = 0x\w+;  // build \d+", f"PeTimestamp = {img.stamp:#x};  // build {build}", cs)
    if n != 1:
        sys.exit("PeTimestamp not found in launcher/Game.cs, nothing changed.")
    HEADER.write_text(new, encoding="utf-8", newline="")
    LAUNCHER.write_text(cs, encoding="utf-8", newline="")
    save(img, new)
    print("Updated sdk/game.h, launcher/Game.cs and sdk/signatures.json")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
