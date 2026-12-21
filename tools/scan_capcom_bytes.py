"""Development gate: no Capcom data in this repository or in the image.

usage: python3 -I scan_capcom_bytes.py --ref <ff2.sfc> --ref <megaman.zip> [--ref ...] [--image] <path>...

Every 32-byte window of each reference (a file, or every member of a zip: game ROMs and PLDs) is indexed by a 64-bit
polynomial hash; every window of every file under each <path> is looked up, and each hit is confirmed byte for byte.
Windows with fewer than MIN_DISTINCT distinct byte values (padding, fills, blank tiles) are not indexed. Hits closer
than 32 bytes to the previous hit in the same file are merged into one run. A run is "generic" (listed, not failed)
when its bytes are a table any program may hold: one byte value fills at least half of it; its byte differences at a
stride of 1, 2 or 4 take at most 3 values; or, read as 16- or 32-bit integers (either byte order, any alignment), their
differences take at most 3 values or every value is a low-bit mask 2^k - 1 (counting sequences 00 01 02 ..., word /
long ramps, identity tables, zero runs with a counter, mask tables).
Also flagged: files whose names look capture-derived (EXT_CAPTURE), and binary files (a NUL in the first 8 KB) that
are not ours. With --image (the paths are an image's root): only files under /opt, and files no Debian package lists
(dpkg-query -L) outside the package manager's own state (DPKG_STATE) and other than byte-compiled .pyc of a packaged
.py, are checked for these flags.
Nothing of the references is stored or printed beyond offsets and lengths. Exit 0: no non-generic hit and no flag;
1 otherwise.
"""
import argparse
import os
import subprocess
import sys
import zipfile

import numpy as np

W = 32
MIN_DISTINCT = 6
CHUNK = 1 << 19
EXT_CAPTURE = (".wav", ".png", ".bmp", ".vram", ".cgram", ".oam", ".wram", ".mss", ".spc", ".npy", ".pickle",
               ".avi", ".mp4", ".sfc", ".smc", ".bin", ".rom", ".zip")
POW = np.array([pow(1099511628211, W - 1 - i, 1 << 64) for i in range(W)], dtype=np.uint64)
SKIP_DIRS = ("/proc", "/sys", "/dev", "/run", "/tmp", "/in", "/out")
DPKG_STATE = ("/var/lib/dpkg/", "/var/lib/apt/", "/var/cache/", "/var/log/", "/etc/")


def generic(d):
    """A table any program may hold (see the module docstring)."""
    a = np.frombuffer(d, dtype=np.uint8)
    if np.bincount(a, minlength=256).max() * 2 >= len(a):
        return True
    for st in (1, 2, 4):
        if len(a) > st and len(np.unique((a[st:].astype(np.int16) - a[:-st]) & 0xFF)) <= 3:
            return True
    for size in (2, 4):                         # 16- and 32-bit tables, either byte order, any alignment
        for start in range(size):
            n = (len(a) - start) // size
            if n < 4:
                continue
            for order in ("<", ">"):
                v = np.frombuffer(a[start:start + n * size].tobytes(), dtype=f"{order}u{size}").astype(np.int64)
                if len(np.unique(np.diff(v))) <= 3 or np.all(v & (v + 1) == 0):
                    return True
    return False


def ours_to_check(fp, owned):
    """--image: whether a file is ours or unaccounted for (not a package's, not package-manager state)."""
    if fp.startswith("/opt/"):
        return True
    if os.path.realpath(fp) in owned or fp.startswith(DPKG_STATE):
        return False
    if fp.endswith(".pyc") and "/__pycache__/" in fp:
        src = os.path.join(os.path.dirname(os.path.dirname(fp)), os.path.basename(fp).split(".")[0] + ".py")
        return os.path.realpath(src) not in owned
    return True


def windows(data):
    """(hashes, offsets) of the windows of data with enough distinct bytes."""
    a = np.frombuffer(data, dtype=np.uint8)
    hs, offs = [], []
    for s in range(0, max(len(a) - W + 1, 0), CHUNK):
        seg = a[s:min(s + CHUNK + W - 1, len(a))]
        v = np.lib.stride_tricks.sliding_window_view(seg, W)
        srt = np.sort(v, axis=1)
        ok = (np.diff(srt, axis=1) != 0).sum(axis=1) + 1 >= MIN_DISTINCT
        idx = np.nonzero(ok)[0]
        if len(idx):
            with np.errstate(over="ignore"):
                h = v[idx].astype(np.uint64) @ POW
            hs.append(h)
            offs.append(idx + s)
    if not hs:
        return np.zeros(0, np.uint64), np.zeros(0, np.int64)
    return np.concatenate(hs), np.concatenate(offs)


def load_refs(paths):
    refs = []
    for p in paths:
        if zipfile.is_zipfile(p):
            with zipfile.ZipFile(p) as z:
                refs += [(f"{os.path.basename(p)}:{i.filename}", z.read(i)) for i in z.infolist() if not i.is_dir()]
        else:
            refs.append((os.path.basename(p), open(p, "rb").read()))
    hs, who = [], []
    for k, (name, data) in enumerate(refs):
        h, o = windows(data)
        hs.append(h)
        who.append(np.stack([np.full(len(o), k, np.int64), o], axis=1))
    h = np.concatenate(hs)
    who = np.concatenate(who)
    order = np.argsort(h, kind="stable")
    print(f"references: {len(refs)} files, {sum(len(d) for _, d in refs)} bytes, {len(h)} windows indexed")
    return refs, h[order], who[order]


def is_binary(path):
    try:
        with open(path, "rb") as f:
            return b"\0" in f.read(8192)
    except OSError:
        return False


def dpkg_files():
    out = subprocess.run(["dpkg-query", "-W", "-f=${Package}\n"], capture_output=True, text=True).stdout.split()
    owned = set()
    for i in range(0, len(out), 200):
        r = subprocess.run(["dpkg-query", "-L"] + out[i:i + 200], capture_output=True, text=True).stdout
        owned.update(os.path.realpath(l) for l in r.splitlines() if l.startswith("/"))
    return owned


def walk(paths):
    for p in paths:
        if os.path.isfile(p):
            yield p
            continue
        for d, subs, files in os.walk(p):
            subs[:] = [s for s in subs if s != ".git" and os.path.join(d, s) not in SKIP_DIRS]
            for f in files:
                fp = os.path.join(d, f)
                if os.path.isfile(fp) and not os.path.islink(fp):
                    yield fp


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ref", action="append", required=True)
    ap.add_argument("--image", action="store_true", help="the paths are an image's root: flag binaries no package owns")
    ap.add_argument("paths", nargs="+")
    a = ap.parse_args()
    refs, rh, rwho = load_refs(a.ref)
    owned = dpkg_files() if a.image else set()
    nfiles = nbytes = 0
    hits, flags = [], []
    for fp in walk(a.paths):
        nfiles += 1
        check = ours_to_check(fp, owned) if a.image else True
        if check and fp.lower().endswith(EXT_CAPTURE):
            flags.append(f"capture-like name: {fp}")
        if check and is_binary(fp):
            flags.append(f"binary file{' not owned by a package' if a.image else ''}: {fp}")
        try:
            data = open(fp, "rb").read()
        except OSError as e:
            flags.append(f"unreadable: {fp} ({e.strerror})")
            continue
        nbytes += len(data)
        h, o = windows(data)
        if not len(h):
            continue
        pos = np.searchsorted(rh, h)
        pos[pos >= len(rh)] = 0
        cand = np.nonzero(rh[pos] == h)[0]
        last = -W
        for c in cand:
            off = int(o[c])
            j = pos[c]
            while j < len(rh) and rh[j] == h[c]:
                k, roff = rwho[j]
                if refs[k][1][roff:roff + W] == data[off:off + W]:
                    if off - last >= W:
                        hits.append([fp, off, W, refs[k][0], int(roff)])
                    else:
                        hits[-1][2] = off + W - hits[-1][1]
                    last = off
                    break
                j += 1
    print(f"scanned: {nfiles} files, {nbytes} bytes")
    bad = 0
    for fp, off, n, ref, roff in hits:
        g = generic(open(fp, "rb").read()[off:off + n])
        bad += not g
        print(f"{'generic' if g else 'HIT'} {fp} offset {off:#x} length {n} = {ref} offset {roff:#x}")
    for f in flags:
        print(f"FLAG {f}")
    ok = not bad and not flags
    print(f"RESULT: {bad} hits, {len(hits) - bad} generic tables, {len(flags)} flags: {'PASS' if ok else 'FAIL'}")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
