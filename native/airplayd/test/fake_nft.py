#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A stand-in for nft (APD_NFT) for unit_test: the ip filter input chain kept in
$FAKE_NFT_STATE (one rule a line, "handle<TAB>text"). Takes what airplayd runs:
-a list chain ip filter input; insert rule ip filter input ...; delete rule ip
filter input handle N. An iifname with a set of names ("{ ...") is refused, as
an old nft does."""
import os, sys
st = os.environ['FAKE_NFT_STATE']
rules = []
if os.path.exists(st):
    rules = [l.rstrip('\n').split('\t', 1) for l in open(st) if l.strip()]
a = sys.argv[1:]
if a[:2] == ['-a', 'list']:
    print('table ip filter {\n\tchain input { # handle 1')
    for h, t in rules:
        print('\t\t%s # handle %s' % (t, h))
    print('\t}\n}')
    sys.exit(0)
if a[:2] == ['insert', 'rule']:
    if a[5] == 'iifname' and a[6].startswith('{'):
        print('Error: syntax error, unexpected {', file=sys.stderr)
        sys.exit(1)
    h = str(max([int(x[0]) for x in rules] + [100]) + 1)
    rules.insert(0, [h, ' '.join(a[5:])])
elif a[:2] == ['delete', 'rule']:
    rules = [r for r in rules if r[0] != a[-1]]
else:
    sys.exit(2)
with open(st, 'w') as f:
    for h, t in rules:
        f.write(h + '\t' + t + '\n')
