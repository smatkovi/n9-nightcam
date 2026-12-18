#!/usr/bin/env python3
"""Dump the vtables of an ARM shared library: slot -> demangled function.
Uses pyelftools-free parsing via readelf/nm output."""
import subprocess, sys, re, struct
lib = sys.argv[1]
want = sys.argv[2:] 
syms = {}   # addr -> name (functions)
vt = {}     # name -> (addr,size)
out = subprocess.run(['nm', '-DS', '--defined-only', lib], capture_output=True, text=True).stdout
for l in out.splitlines():
    p = l.split()
    if len(p) == 4:
        a, s, t, n = int(p[0], 16), int(p[1], 16), p[2], p[3]
        if n.startswith('_ZTV'):
            vt[n] = (a, s)
        elif t in 'TtWw':
            syms.setdefault(a & ~1, n)
dem = lambda n: subprocess.run(['c++filt', n], capture_output=True, text=True).stdout.strip()
# relocations: offset -> symbol name (ABS32) or None (RELATIVE)
rel = {}
for l in subprocess.run(['readelf', '-rW', lib], capture_output=True, text=True).stdout.splitlines():
    m = re.match(r'^([0-9a-f]{8})\s+[0-9a-f]+\s+(R_ARM_\w+)\s*(?:([0-9a-f]+)\s+(\S+))?', l)
    if m:
        rel[int(m.group(1), 16)] = (m.group(2), m.group(4))
data = open(lib, 'rb').read()
# map vaddr -> file offset via program headers
phs = []
for l in subprocess.run(['readelf', '-lW', lib], capture_output=True, text=True).stdout.splitlines():
    m = re.match(r'\s*LOAD\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+0x[0-9a-f]+\s+0x([0-9a-f]+)', l)
    if m:
        phs.append((int(m.group(2), 16), int(m.group(1), 16), int(m.group(3), 16)))
def off(va):
    for v, o, sz in phs:
        if v <= va < v + sz:
            return o + va - v
for n, (a, s) in sorted(vt.items()):
    d = dem(n)
    if want and not any(w in d for w in want):
        continue
    print('==', d)
    for i in range(s // 4):
        va = a + 4 * i
        word = struct.unpack('<I', data[off(va):off(va) + 4])[0]
        r = rel.get(va)
        if r and r[1]:
            name = dem(r[1].split('@')[0])
        elif word & ~1 in syms:
            name = dem(syms[word & ~1])
        else:
            name = '0x%x' % word
        print('  [%2d] %s' % (i - 2, name))
