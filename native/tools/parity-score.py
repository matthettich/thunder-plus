#!/usr/bin/env python3
"""Percent complete for the native port, computed the same way every time.

Reads docs/port/PARITY-AUDIT.md, sections 1 to 12 (the feature tables), and scores the
Android and Desktop columns. Rules (owner, 10 Dec 2026: "we keep regressing in percentage
complete numbers"):
  DONE, DONE-CI, PAGE           1    (built; the web page doing it inside the app counts)
  PARTIAL                       0.5
  UNKNOWN                       0.5  (not checked yet; the low / high range shows it as 0 / 1)
  FALLS BACK, MISSING, IN REVIEW 0
  N/A and rows with no status word are left out.
"Proven" counts only DONE (checked on the owner's hardware); DONE-CI is built and passed CI only.
A gap is a row, so one gap is counted once (a row whose "missing" cell only points to another section is skipped). Update the audit rows, then run this; do not estimate by hand.

Usage: python3 native/tools/parity-score.py [path/to/PARITY-AUDIT.md]
"""
import re
import sys

KEYS = ['N/A', 'DONE-CI', 'DONE', 'PAGE', 'PARTIAL', 'FALLS BACK', 'MISSING', 'UNKNOWN', 'IN REVIEW']
SCORE = {'DONE': 1, 'DONE-CI': 1, 'PAGE': 1, 'PARTIAL': .5, 'UNKNOWN': .5,
         'FALLS BACK': 0, 'MISSING': 0, 'IN REVIEW': 0}


def status(cell):
    s = cell.replace('*', '').strip().upper()
    for k in KEYS:
        if s.startswith(k):
            return k
    for k in KEYS:
        if k in s:
            return k
    return None


def rows(path):
    sec = None
    for line in open(path, encoding='utf-8'):
        m = re.match(r'## (\d+)\.', line)
        if m:
            sec = int(m.group(1))
            continue
        if line.startswith('## '):
            sec = None
        if sec is None or not (1 <= sec <= 12) or not line.startswith('|') or line.startswith('|---'):
            continue
        c = [x.strip() for x in line.strip().strip('|').split('|')]
        if len(c) >= 4 and c[0] not in ('Feature', 'Item'):
            if len(c) > 4 and re.fullmatch(r'(see )?sections? \d+\.?', c[4], re.I):
                continue  # the same gap as a row in that section: count it once, there
            yield sec, c


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else 'docs/port/PARITY-AUDIT.md'
    R = list(rows(path))
    for col, name in ((2, 'Android'), (3, 'Desktop (Mac / Windows)')):
        counts = {}
        for _, c in R:
            st = status(c[col]) if len(c) > col else None
            if st and st != 'N/A':
                counts[st] = counts.get(st, 0) + 1
        n = sum(counts.values())
        if not n:
            continue
        mid = sum(SCORE[k] * v for k, v in counts.items())
        unk = counts.get('UNKNOWN', 0)
        proven = counts.get('DONE', 0) + counts.get('PAGE', 0) + .5 * counts.get('PARTIAL', 0)
        print(f"{name}: {100 * mid / n:.0f}% (range {100 * (mid - .5 * unk) / n:.0f}-{100 * (mid + .5 * unk) / n:.0f}%, "
              f"proven on hardware {100 * proven / n:.0f}%) over {n} rows: "
              + ', '.join(f"{k} {v}" for k, v in sorted(counts.items())))


if __name__ == '__main__':
    main()
