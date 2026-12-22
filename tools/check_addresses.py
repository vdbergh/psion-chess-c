#!/usr/bin/env python3
"""Checks that the functions named in docs/porting/addresses.md exist in
the file they are listed under. Run by "make check"."""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

name, missing, count, code = None, [], 0, ""
with open(os.path.join(ROOT, "docs/porting/addresses.md")) as f:
    for line in f:
        m = re.match(r"### `(\w+\.c)`", line)
        if m:
            name = m.group(1)
            with open(os.path.join(ROOT, "psion_engine", name)) as c:
                code = c.read()
        elif line.startswith("## "):
            name = None
        elif name:
            m = re.match(r"\| `(\w+)` \|", line)
            if m:
                count += 1
                if not re.search(r"(?m)^[a-z][^;()]*\b%s\([^;)]*\)\s*(\{|$)" % m.group(1), code):
                    missing.append("%s: %s" % (name, m.group(1)))
for m in missing:
    print("addresses.md:", m, "does not exist")
print("addresses.md: %d functions, %d missing" % (count, len(missing)))
sys.exit(1 if missing or not count else 0)
