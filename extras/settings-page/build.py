#!/usr/bin/env python3
"""Builds src/JogDeckSettingsPage.h from the design's page.

  design.min.html  the page as designed (light and dark, every field type)
  boot.js          JogDeck's own start-up code, used in place of the design's

The patches below are the few changes the page needs on a real JogDeck. Each
must match exactly once, so a new design.min.html that moved things fails here
instead of breaking quietly. Run:  python3 extras/settings-page/build.py [page.html]
"""
import gzip, os, re, sys

here = os.path.dirname(os.path.abspath(__file__))
page = open(os.path.join(here, 'design.min.html'), encoding='utf-8').read()
boot = open(os.path.join(here, 'boot.js'), encoding='utf-8').read()

PATCHES = [
    # a secret already saved is not "Not set yet" (its value never comes back)
    ('d.hidden=!!o,', 'd.hidden=!!o||!!e.set,'),
    ('d.hidden=!!t.target.value}', 'd.hidden=!!t.target.value||!!e.set}'),
    # uploads and deletes say which field they belong to
    ('(f.onUpload||D)(t,function(t){n.p=t,T(e.key)})', '(f.onUpload||D)(t,function(t){n.p=t,T(e.key)},e.key)'),
    ('f.onDelete&&f.onDelete(l.name)', 'f.onDelete&&f.onDelete(l.name,e.key)'),
    # a file sent again replaces its old entry; a failed upload says why
    ('var a=j.v[e.key].concat([{name:t.name,size:t.size}]);',
     'var a=j.v[e.key].filter(function(x){return x.name!==t.name}).concat([{name:t.name,size:t.size}]);'),
    ('j.v[e.key]=a,j.o[e.key]=o(a),T(e.key)})}',
     'j.v[e.key]=a,j.o[e.key]=o(a),T(e.key)},function(m){j.up[e.key].splice(j.up[e.key].indexOf(n),1),T(e.key),alert(t.name+": "+(m||"upload failed"))})}'),
    # a link at the end of a sentence leaves the full stop out
    ('split(/(https?:\\/\\/[^\\s)]+)/)', 'split(/(https?:\\/\\/[^\\s)]*[^\\s).,;:!?])/)'),
    ('accept:e.accept||"image/jpeg"', 'accept:e.accept||""'),
    # a hidden row only fades; as a list row (_r) it was laid out side by side
    ('"_rc"+(!1===i.on?" _r off":"")', '"_rc"+(!1===i.on?" off":"")'),
    ('._r.off ._rf{opacity:.5}', '._r.off ._rf,._rc.off ._rf{opacity:.5}'),
    # a long column of a row (a web address) takes a line of its own
    ('._rf{display:flex;gap:6px}', '._rf{display:flex;flex-wrap:wrap;gap:6px}'),
]
for old, new in PATCHES:
    n = page.count(old)
    if n != 1:
        raise SystemExit('patch found %d times, expected once: %s' % (n, old))
    page = page.replace(old, new)

# the design's own start-up code is the second function in the script
start = page.index('}(),function(){') + len('}(),')
end = page.index('</script>', start)
js = re.sub(r'^\s*//.*\n', '', boot, flags=re.M)          # drop comment lines
js = re.sub(r'\n\s*', '', js).strip()
if js.startswith('!'):
    js = js[1:]
page = page[:start] + js + page[end:]

data = gzip.compress(page.encode('utf-8'), 9, mtime=0)
rows = [', '.join('0x%02x' % b for b in data[i:i + 20]) for i in range(0, len(data), 20)]
out = os.path.join(here, '..', '..', 'src', 'JogDeckSettingsPage.h')
with open(out, 'w') as f:
    f.write('// The settings page, gzipped. Made by extras/settings-page/build.py: edit\n'
            '// design.min.html or boot.js there and run it again, not this file.\n'
            '// %d bytes of page, %d gzipped.\n' % (len(page.encode('utf-8')), len(data)))
    f.write('#pragma once\n#include <Arduino.h>\n\n')
    f.write('static const uint8_t JOGDECK_SETTINGS_PAGE[] PROGMEM = {\n  ')
    f.write(',\n  '.join(rows))
    f.write('\n};\n')
if len(sys.argv) > 1:                                    # also the plain page, to try it
    with open(sys.argv[1], 'w', encoding='utf-8') as f:
        f.write(page)
print('page %d bytes, gzipped %d' % (len(page.encode('utf-8')), len(data)))
