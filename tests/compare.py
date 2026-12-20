#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
# Compare out/NN.ppm with golden/NN-*.png pixel for pixel (14 and 15: rows 188-215
# are exempt). Prints one line per screen; with -v, the differing pixels.
import glob, os, sys
from PIL import Image

verbose = '-v' in sys.argv
bad = 0
for n in range(1, 16):
    gold = glob.glob('golden/%02d-*.png' % n)[0]
    g = Image.open(gold).convert('RGB')
    o = Image.open('out/%02d.ppm' % n).convert('RGB')
    Image.Image.save(o, 'out/%02d.png' % n)
    rows = 188 if n in (14, 15) else 216
    diff = [(x, y, o.getpixel((x, y)), g.getpixel((x, y)))
            for y in range(rows) for x in range(384)
            if o.getpixel((x, y)) != g.getpixel((x, y))]
    name = os.path.basename(gold)
    if diff:
        bad += 1
        xs = [d[0] for d in diff]; ys = [d[1] for d in diff]
        print('  %s: %d pixels differ, box x %d-%d y %d-%d' %
              (name, len(diff), min(xs), max(xs), min(ys), max(ys)))
        if verbose:
            for d in diff[:40]:
                print('    (%d,%d) ours %s golden %s' % d)
    else:
        print('  %s: identical' % name)
print('screens: %d/15 identical' % (15 - bad))
sys.exit(1 if bad else 0)
