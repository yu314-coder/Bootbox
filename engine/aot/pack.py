#!/usr/bin/env python3
"""pack.py OUTDIR REC.txt.. [gen.py options] : recordings -> OUTDIR/pack.idx, one file: index, guest bytes, helper names and one wasm module per unit"""
import sys,os,re,json,struct,subprocess,shutil,tempfile
from concurrent.futures import ThreadPoolExecutor
D=os.path.dirname(os.path.abspath(__file__)); out=sys.argv[1]; W=out+'/units'; shutil.rmtree(W,ignore_errors=True); os.makedirs(W)
e=subprocess.run(['python3',D+'/gen.py',W,out+'/pack.json']+sys.argv[2:],capture_output=True,text=True); sys.stderr.write(e.stderr[-1500:]); assert e.returncode==0
J=json.load(open(out+'/pack.json')); U=J['units']
LL='/opt/homebrew/opt/llvm/bin/'; T=os.path.expanduser('~/.rustup/toolchains/stable-aarch64-apple-darwin')
CF='--target=wasm32 -O3 -msimd128 -mbulk-memory -mnontrapping-fptoint -matomics -mtail-call -fno-strict-aliasing -ffp-contract=off -nostdlib -fPIC -fvisibility=default -Wno-everything'.split()
LF='-flavor wasm --no-entry --experimental-pic -shared --import-memory --shared-memory --max-memory=4294967296 --import-table --export-dynamic --strip-all --unresolved-symbols=import-dynamic'.split()
def leb(b,i):
    r=s=0
    while 1:
        c=b[i]; i+=1; r|=(c&127)<<s; s+=7
        if c<128: return r,i
def info(b):
    i=8; mem=0; big=0
    while i<len(b):
        t=b[i]; n,j=leb(b,i+1)
        if t==0:
            l,k=leb(b,j)
            if b[k:k+l]==b'dylink.0':
                k+=l
                while k<j+n:
                    st=b[k]; sl,k2=leb(b,k+1)
                    if st==1: mem,_=leb(b,k2)
                    k=k2+sl
        if t==10:
            c,k=leb(b,j)
            for f in range(c): l,k=leb(b,k); big=max(big,l); k+=l
        i=j+n
    return mem,big
def one(u):
    f=f'{W}/u{u["n"]}'
    r=subprocess.run([LL+'clang',*CF,'-I',D,'-c',f+'.c','-o',f+'.o'],capture_output=True,text=True)
    if r.returncode: return None,0,r.stderr[:300]
    r=subprocess.run([T+'/lib/rustlib/aarch64-apple-darwin/bin/rust-lld',*LF,f+'.o','-o',f+'.wasm'],capture_output=True,text=True,env={**os.environ,'DYLD_LIBRARY_PATH':T+'/lib'})
    if r.returncode: return None,0,r.stderr[:300]
    b=open(f+'.wasm','rb').read(); m,big=info(b)
    bad=sorted({x.decode() for x in re.findall(rb'__(?:multi3|divti3|udivti3|modti3|umodti3|ashlti3|lshrti3)|mem(?:cpy|set|move)',b)})
    if bad: return None,0,f'unit {u["n"]}: needs {bad}, which the engine does not have'
    if big>100000: return None,0,f'unit {u["n"]}: a function of {big} bytes, WebKit would never optimize it'
    return b,m,''
AVX=1<<28   # the guest's AVX enable bit: cleared in the index for a block without VEX instructions, which then fits with AVX on or off
def vex():
    bs=[x for u in U for x in u['m']]
    open(W+'/blocks.s','w').write(''.join('b%d: .byte %s\n'%(i,','.join(map(str,bytes.fromhex(x['code'])))) for i,x in enumerate(bs)))
    subprocess.run([LL+'clang','-target','x86_64-linux-gnu','-c',W+'/blocks.s','-o',W+'/blocks.o'],check=True)
    has=set(); cur=None; seen=0
    for l in subprocess.run([LL+'llvm-objdump','-d','--no-show-raw-insn',W+'/blocks.o'],capture_output=True,text=True,check=True).stdout.splitlines():
        m=re.match(r'[0-9a-f]+ <b(\d+)>:',l)
        if m: cur=int(m[1]); seen+=1
        elif re.match(r'\s*[0-9a-f]+:\s+v[a-z]',l): has.add(cur)
    assert seen==len(bs)
    for i,x in enumerate(bs):
        if i not in has: x['flags']&=~AVX
    return len(has)
NV=vex()
with ThreadPoolExecutor(6) as p: R=list(p.map(one,U))
hd=b'';mm=[];code=b'';mods=b''; base=20+20*len(U)+32*sum(len(u['m']) for u in U)
for u,(b,m,er) in zip(U,R):
    if er: print(er)
    u['first']=len(mm)
    for x in u['m']:
        c=bytes.fromhex(x['code']); mm.append(struct.pack('<iIIIIIII',x['d'],x['size'],x['icount'],x['flags'],int(x['cs'],16),x['e'] if b else 0,len(code),0)); code+=c
names=b''.join(h.encode()+b'\0' for h in J['fn'])+b'\0'; base+=len(code)+len(names); pad=-base%16
for u,(b,m,er) in zip(U,R):
    hd+=struct.pack('<IIIII',len(u['m']),u['first'],base+pad+len(mods) if b else 0,len(b or b''),m)
    if b: mods+=b+bytes(-len(b)%16)
o=struct.pack('<IIIII',0x32544f41,len(U),len(mm),len(code),len(names))+hd+b''.join(mm)+code+names+bytes(pad)+mods
open(out+'/pack.idx','wb').write(o); print('units',len(U),'usable',sum(1 for b,_,_ in R if b),'blocks',len(mm),'file',len(o),'bytes; code of guest',len(code),'blocks with AVX',NV)
