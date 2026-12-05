#!/usr/bin/env python3
"""Disassembles a range of a 32-bit DLL of the game with objdump and annotates it: calls into other DLLs get the
demangled name of the imported function (llvm-undname), pushed addresses of texts get the text.

    python dis.py Script_Game.dll 0x1002de50 0x1002e3c8
    python dis.py Script_Game.dll --find GetProtection    -> where the script function of that name is registered

For reading how the game computes things (formulas, constants) and writing our own code that does the same.
The DLLs and their disassembly stay with you: do not commit them."""
import re
import struct
import subprocess
import sys
class PE:
    def __init__(s,p):
        d=s.d=open(p,'rb').read()
        pe=struct.unpack_from('<I',d,0x3c)[0]; n=struct.unpack_from('<H',d,pe+6)[0]; osz=struct.unpack_from('<H',d,pe+20)[0]
        s.base=struct.unpack_from('<I',d,pe+24+28)[0]; s.secs=[]
        for i in range(n):
            o=pe+24+osz+i*40; nm=d[o:o+8].rstrip(b'\0').decode(); vs,va,rs,ra=struct.unpack_from('<IIII',d,o+8); s.secs.append((nm,va,max(vs,rs),ra,rs))
    def off(s,va):
        r=va-s.base
        for nm,v,sz,ra,rs in s.secs:
            if v<=r<v+rs: return r-v+ra
    def va(s,off):
        for nm,v,sz,ra,rs in s.secs:
            if ra<=off<ra+rs: return s.base+v+off-ra
    def u32(s,va): return struct.unpack_from('<I',s.d,s.off(va))[0]
    def cstr(s,va):
        o=s.off(va); return s.d[o:s.d.index(b'\0',o)].decode('latin-1')
    def find_str(s,t):
        b=t.encode()+b'\0'; res=[]; i=s.d.find(b'\0'+b)
        while i>=0: res.append(s.va(i+1)); i=s.d.find(b'\0'+b,i+1)
        return res
    def refs(s,va):
        b=struct.pack('<I',va); res=[]; i=s.d.find(b)
        while i>=0: res.append(s.va(i)); i=s.d.find(b,i+1)
        return res

def imports(p):
    d=p.d; pe=struct.unpack_from('<I',d,0x3c)[0]; opt=pe+24
    imp_rva=struct.unpack_from('<I',d,opt+96+8)[0]; m={}
    o=p.off(p.base+imp_rva)
    while True:
        ilt,ts,fc,name,iat=struct.unpack_from('<5I',d,o)
        if name==0: break
        dll=p.cstr(p.base+name); k=0
        src=ilt or iat
        while True:
            e=struct.unpack_from('<I',d,p.off(p.base+src+4*k))[0]
            if e==0: break
            nm = ('#%d'%(e&0xffff)) if e&0x80000000 else p.cstr(p.base+e+2)
            m[p.base+iat+4*k]=dll+'!'+nm; k+=1
        o+=20
    return m


def find(dll, name):
    """The registrations: push <group text>, push <name text>, ..., push <function> right after the name."""
    p = PE(dll)
    for sv in p.find_str(name):
        for r in p.refs(sv):
            o = p.off(r)
            for k in range(o + 4, o + 40):
                if p.d[k - 1] == 0x68:   # push imm32
                    f = struct.unpack_from("<I", p.d, k)[0]
                    if p.off(f) is not None and f < p.base + 0xe4000:
                        print(f"{name}: text {sv:#x}, used at {r:#x}, function {f:#x}")
                        break


if __name__ == "__main__":
    if len(sys.argv) >= 4 and sys.argv[2] == "--find":
        find(sys.argv[1], sys.argv[3])
        sys.exit()
    if len(sys.argv) < 4:
        print(__doc__)
        sys.exit()
    dll,a,b=sys.argv[1],int(sys.argv[2],16),int(sys.argv[3],16)
    p=PE(dll); im=imports(p)
    out=subprocess.run(['objdump','-d','-M','intel','--start-address=%#x'%a,'--stop-address=%#x'%b,dll],capture_output=True,text=True).stdout
    def dem(n):
        try: return subprocess.run(['c++filt','-_'] if False else ['llvm-undname','--no-calling-convention','--no-access-specifier',n],capture_output=True,text=True).stdout.strip().splitlines()[-1]
        except Exception: return n
    for l in out.splitlines()[6:]:
        m=re.search(r'ds:0x([0-9a-f]+)',l)
        if m and int(m.group(1),16) in im: l+='   ; '+dem(im[int(m.group(1),16)].split('!')[1])
        m=re.search(r'push\s+0x(10[0-9a-f]{6})',l)
        if m:
            try:
                s=p.cstr(int(m.group(1),16))
                if len(s)>2 and s.isprintable(): l+='   ; "'+s+'"'
            except Exception: pass
        print(l)
