#!/usr/bin/env python3
"""Katalog logiki Script_Game.dll (bez kopiowania kodu): dla każdego skryptu z src/gamescript_index.inc i każdej
funkcji pomocniczej, którą skrypty wołają, wypisuje:
  - wywołane skrypty (wprost) i funkcje pomocnicze (FUN_adres),
  - wywołane funkcje silnika (importy Script.dll / Game.dll / Engine.dll ...),
  - napisy, których używa (stany ZS_*, polecenia _AI_*, klucze SVM, szablony, zdarzenia gry...),
  - stałe liczbowe z .rdata (float / double), którymi liczy.

Użycie:  python3 skrypty_katalog.py <Script_Game.dll> [gamescript_index.inc] > katalog.txt
Wymaga: pip install pefile capstone
Wynik zawiera tylko nazwy, adresy i liczby (bez danych gry i bez pseudokodu) – zostaje poza repozytorium.
"""
import os, re, struct, sys
# (tools/dis.py of this folder would hide the module dis of Python, which capstone needs)
sys.path = [p for p in sys.path if os.path.abspath(p or '.') != os.path.dirname(os.path.abspath(__file__))]
from collections import defaultdict
import pefile, capstone

dll = sys.argv[1]
idx = sys.argv[2] if len(sys.argv) > 2 else __file__.rsplit('/', 2)[0] + '/src/gamescript_index.inc'

pe = pefile.PE(dll)
base = pe.OPTIONAL_HEADER.ImageBase
text = next(s for s in pe.sections if s.Name.rstrip(b'\0') == b'.text')
tlo = base + text.VirtualAddress
code = text.get_data()
thi = tlo + len(code)

def sect_of(a):
    for s in pe.sections:
        lo = base + s.VirtualAddress
        if lo <= a < lo + max(s.Misc_VirtualSize, s.SizeOfRawData):
            return s.Name.rstrip(b'\0').decode(errors='replace')
    return None

imports = {}
for e in pe.DIRECTORY_ENTRY_IMPORT:
    d = e.dll.decode()
    for i in e.imports:
        imports[i.address] = (d, (i.name or b'#%d' % i.ordinal).decode())

scripts = {}
for m in re.finditer(r'\{"([^"]+)", 0x([0-9a-f]+), gs::Kind::(\w+), "([^"]*)"\}', open(idx).read()):
    a = int(m.group(2), 16)
    if a:
        scripts[a] = (m.group(1), m.group(3), m.group(4))

def rd(a, n):
    try:
        return pe.get_data(a - base, n)
    except Exception:
        return None

def cstr(a):
    d = rd(a, 96)
    if not d:
        return None
    z = d.split(b'\0')[0]
    return z.decode() if len(z) >= 2 and all(32 <= c < 127 for c in z) else None

def const_at(a, size):
    d = rd(a, 8)
    if not d:
        return None
    if size == 8:
        v = struct.unpack('<d', d)[0]
        return '%g (double @0x%08x)' % (v, a)
    v = struct.unpack('<f', d[:4])[0]
    return '%g (float @0x%08x)' % (v, a)

# what every script does to get at its entities and strings: left out of the lists
NOISE = {'?AttachTo@Entity@@QAE_NPAVeCEntity@@@Z', '?GetSelfEntity@gCScriptProcessingUnit@@QAEPAVeCEntity@@XZ',
         '?GetOtherEntity@gCScriptProcessingUnit@@QAEPAVeCEntity@@XZ', '?GetTargetEntity@gCScriptProcessingUnit@@QAEPAVeCEntity@@XZ',
         '??8Entity@@QBE_NABV0@@Z', '??9Entity@@QBE_NABV0@@Z', 'None', '??BEntity@@QBEPAVeCEntity@@XZ',
         '_free', 'free', 'malloc', '_malloc', '??2@YAPAXI@Z', '??3@YAXPAX@Z'}

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
md.detail = True

# the starts of functions: the scripts and every direct call target in .text
starts = set(scripts)
for ins in md.disasm(code, tlo):
    if ins.mnemonic == 'call' and ins.operands and ins.operands[0].type == capstone.x86.X86_OP_IMM:
        t = ins.operands[0].imm
        if tlo <= t < thi:
            starts.add(t)
order = sorted(starts)
nextof = {a: (order[i + 1] if i + 1 < len(order) else thi) for i, a in enumerate(order)}

def scan(a):
    info = {'scripts': [], 'helpers': [], 'engine': [], 'strings': [], 'consts': []}
    end = min(nextof.get(a, a + 0x4000), a + 0x8000)
    seen = defaultdict(set)
    def add(k, v):
        if v not in seen[k]:
            seen[k].add(v)
            info[k].append(v)
    for ins in md.disasm(code[a - tlo:end - tlo], a):
        for op in ins.operands:
            if op.type == capstone.x86.X86_OP_IMM:
                v = op.imm & 0xffffffff
                if ins.mnemonic == 'call' and tlo <= v < thi:
                    if v in scripts:
                        add('scripts', scripts[v][0])
                    else:
                        add('helpers', 'FUN_%08x' % v)
                elif sect_of(v) in ('.rdata', '.data'):
                    s = cstr(v)
                    if s:
                        add('strings', s)
            elif op.type == capstone.x86.X86_OP_MEM and op.mem.base == 0 and op.mem.index == 0:
                v = op.mem.disp & 0xffffffff
                if v in imports:
                    d, n = imports[v]
                    if n in NOISE or n.startswith(('??0bC', '??1bC', '??4bC', '??0Entity', '??1Entity', '??4Entity')):
                        continue
                    add('engine', n if d.lower() in ('script.dll', 'game.dll', 'engine.dll') else d + '!' + n)
                elif sect_of(v) == '.rdata' and (ins.mnemonic.startswith('f') or ins.mnemonic in
                                                 ('movss', 'movsd', 'comiss', 'comisd', 'mulss', 'addss', 'subss', 'divss')):
                    c = const_at(v, op.size if op.size in (4, 8) else 4)
                    if c:
                        add('consts', c)
        if ins.mnemonic in ('ret', 'retn') and ins.address + ins.size >= end:
            break
    return info

# the scripts first (by source file), then every helper they reach
out = []
done = set()
queue = []
bysrc = defaultdict(list)
for a, (n, k, src) in scripts.items():
    bysrc[src].append((n, a, k))
out.append('Katalog Script_Game.dll: %d skryptów, %d importów silnika\n' % (len(scripts), len(imports)))
for src in sorted(bysrc):
    out.append('\n######## %s' % src)
    for n, a, k in sorted(bysrc[src], key=lambda x: x[1]):
        info = scan(a)
        done.add(a)
        out.append('\n== %s (%s) 0x%08x' % (n, k, a))
        for key, label in (('scripts', 'skrypty'), ('helpers', 'pomocnicze'), ('engine', 'silnik'),
                           ('strings', 'napisy'), ('consts', 'stałe')):
            if info[key]:
                out.append('  %s: %s' % (label, ' | '.join(info[key])))
        queue += [int(h[4:], 16) for h in info['helpers']]
out.append('\n\n######## funkcje pomocnicze (wołane przez skrypty)')
while queue:
    a = queue.pop(0)
    if a in done:
        continue
    done.add(a)
    info = scan(a)
    out.append('\n== FUN_%08x' % a)
    for key, label in (('scripts', 'skrypty'), ('helpers', 'pomocnicze'), ('engine', 'silnik'),
                       ('strings', 'napisy'), ('consts', 'stałe')):
        if info[key]:
            out.append('  %s: %s' % (label, ' | '.join(info[key])))
    queue += [int(h[4:], 16) for h in info['helpers']]
print('\n'.join(out))
