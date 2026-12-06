#!/usr/bin/env python3
"""python3 tools/fr_json.py - regenerate kit/runtime/locales/fr.json from fr.tsv (the file to edit)."""
import json
from pathlib import Path
loc = Path(__file__).resolve().parent.parent / 'kit/runtime/locales'
rows = {}
for line in (loc / 'fr.tsv').read_text(encoding='utf-8').splitlines():
    if line.startswith('#') or '\t' not in line:
        continue
    en, fr = line.split('\t', 1)
    if en in rows:
        raise SystemExit('twice in fr.tsv: ' + en)
    rows[en] = fr
(loc / 'fr.json').write_text(json.dumps(rows, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
print('fr.json: %d texts' % len(rows))
