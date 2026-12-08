#!/usr/bin/env python3
"""licence_scan.py - check the licence notice of every file that goes into the RTS-CE image.

Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.

Files checked:
  * every source in cmake/sources.list;
  * every header those sources actually include, taken from the compiler dependency files (*.d)
    of the last build in --build-dir (default build/rts1/), so the scan follows the real build.

Each file is classified by its notice. The scan fails on:
  * SLA0044 / "Ultimate Liberty" material (ST licence, incompatible with GPLv3);
  * GPL-2.0-only style notices ("GPL Version 2" without "or later");
  * files with no recognised notice that are not on the reviewed allow-list below;
  * a link map that contains ST USB Device Library symbols.
Exit status 0 means clean. Usage: scripts/licence_scan.py [--build-dir DIR] [-v]
"""
import argparse, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

FORBIDDEN = [
    ("SLA0044", re.compile(r"SLA0044|Ultimate Liberty", re.I)),
    ("GPL-2.0-only?", re.compile(r"License:\s*GPL Version 2|GPL-2\.0-only", re.I)),
]
CLASSES = [
    ("GPL-3.0-or-later", re.compile(r"either version 3 of the License|GPL-3\.0-or-later", re.I)),
    ("BSD-3-Clause", re.compile(r"BSD-3-Clause|BSD 3-Clause|Neither the name of", re.I)),
    ("Apache-2.0", re.compile(r"Apache License|Apache-2\.0", re.I)),
    ("MIT", re.compile(r"\bMIT\b|Permission is hereby granted, free of charge", re.I)),
    # ST HAL/CMSIS-device files point at the component LICENSE.txt; accepted only in those trees.
    ("ST component LICENSE", re.compile(r"terms that can be found in the LICENSE file", re.I)),
    ("RTS-CE (GPLv3+, see COPYING)", re.compile(r"Part of RTS-CE.*GPLv3-or-later|GPLv3-or-later; see COPYING", re.I | re.S)),
]
ST_LICENSE_TREES = ("driver/Drivers/STM32F4xx_HAL_Driver/", "driver/Drivers/CMSIS/Device/ST/")

# Reviewed files without a recognised notice. Each entry needs a reason.
NO_NOTICE_ALLOWED = {
    "grbl/regex.c": "Kernighan/Pike matcher, no licence stated; reviewed, see THIRD_PARTY_NOTICES.md",
    "grbl/regex.h": "as regex.c",
}

ST_USB_MAP = re.compile(r"\bUSBD_[A-Za-z_]+|STM32_USB_Device_Library|usbd_core|usbd_cdc\b")


def rel(p):
    return os.path.relpath(os.path.abspath(p), ROOT).replace("\\", "/")


def read_list(name):
    with open(os.path.join(ROOT, "cmake", name), encoding="utf-8") as f:
        return [l.strip() for l in f if l.strip() and not l.strip().startswith("#")]


def headers_from_depfiles(build_dir):
    found = set()
    objdir = os.path.join(build_dir, "obj")
    if not os.path.isdir(objdir):
        return None
    for fn in os.listdir(objdir):
        if not fn.endswith(".d"):
            continue
        text = open(os.path.join(objdir, fn), encoding="utf-8", errors="replace").read()
        text = text.replace("\\n", " ")
        for tok in text.split():
            if tok.endswith(":") or not tok.endswith((".h", ".inc")):
                continue
            path = tok
            if re.match(r"^/[a-zA-Z]/", path):           # /d/foo -> d:/foo (Git Bash paths)
                path = path[1] + ":" + path[2:]
            r = rel(path)
            if not r.startswith(".."):                      # skip toolchain/system headers
                found.add(r)
    return found


def classify(path):
    head = open(os.path.join(ROOT, path), encoding="utf-8", errors="replace").read(8000)
    bad = [n for n, r in FORBIDDEN if r.search(head)]
    cls = [n for n, r in CLASSES if r.search(head)]
    if "ST component LICENSE" in cls and not path.startswith(ST_LICENSE_TREES):
        bad.append("ST component LICENSE outside HAL/CMSIS tree")
    return bad, cls


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", default=os.path.join(ROOT, "build", "rts1"),
                    help="build output to scan (run once per board: build/rts1, build/rts2)")
    ap.add_argument("-v", action="store_true")
    a = ap.parse_args()

    files = set(read_list("sources.list"))
    hdrs = headers_from_depfiles(a.build_dir)
    if hdrs is None:
        print("note: no dependency files in %s - scanning sources only (build first to include headers)" % rel(a.build_dir))
    else:
        files |= hdrs

    errors, counts = [], {}
    for f in sorted(files):
        bad, cls = classify(f)
        if bad:
            errors.append("%s: %s" % (f, ", ".join(bad)))
            continue
        if not cls:
            if f in NO_NOTICE_ALLOWED:
                cls = ["no notice (allow-listed: %s)" % NO_NOTICE_ALLOWED[f]]
            else:
                errors.append("%s: no recognised licence notice" % f)
                continue
        key = cls[0]
        counts[key] = counts.get(key, 0) + 1
        if a.v:
            print("%-60s %s" % (f, " + ".join(cls)))

    maps = [os.path.join(a.build_dir, m) for m in os.listdir(a.build_dir) if m.endswith(".map")] if os.path.isdir(a.build_dir) else []
    for mapfile in maps:
        hits = sorted(set(ST_USB_MAP.findall(open(mapfile, encoding="utf-8", errors="replace").read())))
        if hits:
            errors.append("link map contains ST USB Device Library symbols: %s" % ", ".join(hits[:10]))

    print("Scanned %d files:" % len(files))
    for k in sorted(counts):
        print("  %4d  %s" % (counts[k], k))
    if errors:
        print("\nFAIL (%d):" % len(errors))
        for e in errors:
            print("  " + e)
        return 1
    print("OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
