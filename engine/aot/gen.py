#!/usr/bin/env python3
"""gen.py OUT.c OUT.json REC.txt... [-m MAX] [-only LO-HI,..] : recorded blocks (regdump) -> C, one function per unit, and the index
the engine matches guest code with."""
import sys,os,re,json,collections
args=[a for a in sys.argv[1:]]
MAXM=48; ONLY=None; GEN='-gen' in args; args=[x for x in args if x not in('-gen','-g')]
if '-m' in args: i=args.index('-m'); MAXM=int(args[i+1]); del args[i:i+2]
ENTS=set()
if '-ent' in args: i=args.index('-ent'); ENTS={int(x,16) for x in args[i+1].split(',')}; del args[i:i+2]
if '-only' in args: i=args.index('-only'); ONLY=[tuple(int(x,16) for x in r.split('-')) for r in args[i+1].split(',')]; del args[i:i+2]
OUT,IDX,*RECS=args
XLO,XHI,XT=0x350,0x750,0xb50
def slot(o): return XLO<=o<XHI or XT<=o<XT+0x40

class B: pass
def parse():
    blk={}; tcs={}; heads=set(); page={}; order=[]
    for f in RECS:
        tcs={}; raw=[]
        for l in open(f,errors='replace'):
            if ' ops=' not in l: continue
            h,ops=l.rstrip('\n').split(' ops=',1)
            m=dict(re.findall(r' (\w+)=(\S+)',h)); idn=re.match(r'\[regdump\] (\d+) (\d+)/(\d+)',h)
            if not idn or m.get('ok')!='1' or not ops.endswith('|') : continue
            raw.append((int(idn[1]),int(idn[2]),m,ops))
        for i,k,m,ops in raw:
            if k==0: page[int(m['phys'],16)>>12]=int(m['pc'],16)>>12
        for i,k,m,ops in raw:
            tcs[m['tc']]=int(m['phys'],16)
        for i,k,m,ops in raw:               # pages only known as the target of an indirect jump
            for n in '01':
                if 'ind'+n in m:
                    t=m['ind'+n].split(',')
                    if t[0] in tcs: page.setdefault(tcs[t[0]]>>12,int(t[4],16)>>12)
        for i,k,m,ops in raw:
            ph=int(m['phys'],16)
            if ph>>12 not in page or (ph&0xfff)+int(m['size'])>0x1000: continue
            b=blk.get(ph)
            if not b: b=blk[ph]=B(); b.ind=set(); b.n=0; b.head=False
            b.phys=ph; b.pc=(page[ph>>12]<<12)|(ph&0xfff); b.size=int(m['size']); b.icount=int(m['icount']); b.flags=int(m['flags'],16)
            b.cs=m['cs']; b.code=m['code']; b.ops=ops; b.n+=1; b.head|=k==0; b.m=m
            for n in '01':
                if 'ind'+n in m:
                    for t in m['ind'+n].split(',')[:4]:
                        if t in tcs: b.ind.add(tcs[t])
    bypc={}
    for b in blk.values(): bypc.setdefault((b.pc,b.flags),b)
    for b in blk.values(): b.ind={(blk[p].pc,blk[p].flags) for p in b.ind if p in blk}
    return bypc

CT={'0':'u32','1':'u64'}
GL={}
def translate(b,unit,idx):
    """one block -> list of C lines; b.succ = in-unit pcs it reaches directly"""
    temps={};glob={};lines=b.ops.split('|'); body=[]; env={}
    # split
    for l in lines:
        if l.startswith('T '):
            p=l.split(' ')
            nm=p[1]; 
            if p[3]=='2': glob[nm]=(p[2],int(p[5])); temps[nm]=p[2]
            elif p[3] in '01': temps[nm]=p[2]
        elif l.strip(): body.append(l.strip())
    b.glob=glob; pre=f'b{idx}_'
    out=[]; used=set(); wr=set(); slots=set(); swr=set(); b.fp=False; decl=set()
    def V(a,t):
        if a.startswith('$L'): return pre+a[1:]
        if a.startswith('$'):
            v=int(a[1:],16)&0xffffffffffffffff
            return f'0x{v&0xffffffff:x}u' if t==0 else f'0x{v:x}ull'
        if a=='env': return '(u32)E'
        if a in glob: used.add(a); return a
        decl.add(a); return pre+a
    def W(a):
        if a in glob: used.add(a); wr.add(a); return a
        decl.add(a); env.pop(a,None); return pre+a
    # group by instruction
    insns=[[None,[]]]
    for l in body:
        if l.startswith('----'):
            w=l.split(); insns.append([(int(w[1],16),int(w[2],16)),[]])
        else: insns[-1][1].append(l)
    b.exits=[]; S={'rk':collections.defaultdict(set),'live':True,'fr':collections.defaultdict(set)}
    b.uses_bail=False
    def E_(o,t,w=False):
        o=int(o[1:],16)&0xffffffff; o=o-(1<<32) if o>>31 else o
        sz={'m8':1,'m16':2,'m32':4,'m64':8,'m128':16}[t]
        if o>=0 and slot(o):
            assert (o&15)+sz<=16,(o,t)
            slots.add(o&~15)
            if w: swr.add(o&~15)
            return f'(*({t}*)((u8*)&X{o&~15:x}+{o&15}))'
        return f'(*({t}*)(E+({o})))'
    def P(a,sz,w=False):                          # lvalue for a pointer operand of a helper
        if a not in env: raise KeyError(a)
        return E_('$0x%x'%(env[a]&0xffffffff),{4:'m32',8:'m64',16:'m128'}[sz],w)
    def PF(a,sz):                                 # a scalar float operand
        if a not in env: raise KeyError(a)
        o=env[a]; L='f64x2' if sz==8 else 'f32x4'
        if slot(o): slots.add(o&~15); return f'wasm_{L}_extract_lane(X{o&~15:x},{(o&15)//sz})'
        return f"{'U2D' if sz==8 else 'U2F'}({P(a,sz)})"
    def PS(a,sz,v,base=None):                     # its result; base: where the other lanes come from
        o=env[a]; L='f64x2' if sz==8 else 'f32x4'
        if slot(o):
            slots.add(o&~15); swr.add(o&~15); src=o if base is None else env[base]; slots.add(src&~15)
            return f'X{o&~15:x}=wasm_{L}_replace_lane(X{src&~15:x},{(o&15)//sz},{v});'
        if base is not None and env[base]!=o: raise NotImplementedError('lanes')
        return f"{P(a,sz,True)}={'D2U' if sz==8 else 'F2U'}({v});"
    def bail(ii,snap):
        b.uses_bail=True
        return f'goto {pre}x{ii}'
    CMP={'eq':'==','ne':'!=','ltu':'<','leu':'<=','gtu':'>','geu':'>=','lt':'<','le':'<=','gt':'>','ge':'>='}
    def cond(a,c,x,t):
        s={0:'i32',1:'i64'}[t] if c in('lt','le','gt','ge') else {0:'u32',1:'u64'}[t]
        return f'(({s}){V(a,t)}{CMP[c]}({s}){V(x,t)})'
    ripk=0                                        # rip = block start + ripk, None: not known
    BIN={'add':'+','sub':'-','and':'&','or':'|','xor':'^','mul':'*'}
    for ii,(st,ops) in enumerate(insns):
        save=(len(out),set(used),set(wr),set(slots),set(swr),dict(env),ripk,b.fp); emitted=[]; hasb=False
        mem=[o.split()[0] for o in ops if re.match(r'qemu_|bb_(ld|st)128',o)]
        bad=False
        # a store, then another access that can miss, after a load: not repeatable
        seen_st=False
        for i,o in enumerate(mem):
            if seen_st and any(q.startswith(('qemu_ld','bb_ld')) for q in mem): bad=True
            if '_st' in o: seen_st=True
        o2=[]
        try:
            if bad: raise NotImplementedError('mem order')
            for o in ops:
                op,_,r=o.partition(' '); a=r.split(',')
                t=1 if op.endswith('i64') else 0; T='u64' if t else 'u32'; IT='i64' if t else 'i32'; b0=op.rsplit('_',1)[0]
                if op=='discard':
                    if a[0] in glob: o2.append(f'{W(a[0])}=0;')
                elif op=='mb':
                    if int(op and a[0].split()[0],16)&0xc0: o2.append('FENCE;')
                elif b0=='mov':
                    x=V(a[1],t); src=env.get(a[1]); o2.append(f'{W(a[0])}={x};')
                    if src is not None: env[a[0]]=src
                    if a[0]=='rip': ripk=None
                elif b0 in BIN:
                    x,y=V(a[1],t),V(a[2],t)
                    if op=='add_i32' and a[1]=='env' and a[2][0]=='$':
                        W(a[0]); env[a[0]]=int(a[2][1:],16); decl.discard(a[0]) if False else None
                        o2.append(f'{pre}{a[0]}=0;'); continue
                    if op=='add_i64' and a[0]=='rip':
                        if a[1]=='rip' and a[2][0]=='$' and ripk is not None:
                            v=int(a[2][1:],16); ripk+=v-(1<<64) if v>>63 else v
                        else: ripk=None
                    elif a[0]=='rip': ripk=None
                    o2.append(f'{W(a[0])}={x}{BIN[b0]}{y};')
                elif b0=='andc': x,y=V(a[1],t),V(a[2],t); o2.append(f'{W(a[0])}={x}&~{y};')
                elif b0 in('shl','shr'): x,y=V(a[1],t),V(a[2],t); o2.append(f"{W(a[0])}={x}{'<<' if b0=='shl' else '>>'}({y}&{63 if t else 31});")
                elif b0=='sar': x,y=V(a[1],t),V(a[2],t); o2.append(f'{W(a[0])}=({T})(({IT}){x}>>({y}&{63 if t else 31}));')
                elif b0 in('rotl','rotr'):
                    x,y=V(a[1],t),V(a[2],t); n=64 if t else 32; q='<<','>>'; q=q if b0=='rotl' else q[::-1]
                    o2.append(f'{{{T} _x={x},_n={y}&{n-1};{W(a[0])}=(_x{q[0]}_n)|(_x{q[1]}((-_n)&{n-1}));}}')
                elif b0=='neg': x=V(a[1],t); o2.append(f'{W(a[0])}=-{x};')
                elif b0=='not': x=V(a[1],t); o2.append(f'{W(a[0])}=~{x};')
                elif re.match(r'ext(8|16|32)(s|u)$',b0):
                    m=re.match(r'ext(8|16|32)(s|u)$',b0); x=V(a[1],t); o2.append(f"{W(a[0])}=({T})({'i' if m[2]=='s' else 'u'}{m[1]}){x};")
                elif op=='extu_i32_i64': x=V(a[1],0); o2.append(f'{W(a[0])}={x};')
                elif op=='ext_i32_i64': x=V(a[1],0); o2.append(f'{W(a[0])}=(u64)(i32){x};')
                elif op=='extrl_i64_i32': x=V(a[1],1); o2.append(f'{W(a[0])}=(u32){x};')
                elif op=='extrh_i64_i32': x=V(a[1],1); o2.append(f'{W(a[0])}=(u32)({x}>>32);')
                elif b0 in('extract','sextract'):
                    x=V(a[1],t); of,ln=int(a[2][1:],16),int(a[3][1:],16); n=64 if t else 32
                    if b0=='extract': o2.append(f'{W(a[0])}=({x}>>{of})&(({T})-1>>{n-ln});')
                    else: o2.append(f'{W(a[0])}=({T})(({IT})({x}<<{n-ln-of})>>{n-ln});')
                elif b0=='extract2': x,y=V(a[1],t),V(a[2],t); of=int(a[3][1:],16); n=64 if t else 32; o2.append(f'{W(a[0])}=({x}>>{of})|({y}<<{n-of});')
                elif b0=='deposit':
                    x,y=V(a[1],t),V(a[2],t); of,ln=int(a[3][1:],16),int(a[4][1:],16); n=64 if t else 32
                    o2.append(f'{{{T} _m=(({T})-1>>{n-ln})<<{of};{W(a[0])}=({x}&~_m)|(({y}<<{of})&_m);}}')
                elif b0=='bswap64' : x=V(a[1],1); o2.append(f'{W(a[0])}=__builtin_bswap64({x});')
                elif b0=='bswap32' and t==0 : x=V(a[1],0); o2.append(f'{W(a[0])}=__builtin_bswap32({x});')
                elif b0=='setcond': c=cond(a[1],a[3],a[2],t); o2.append(f'{W(a[0])}={c};')
                elif b0=='negsetcond': c=cond(a[1],a[3],a[2],t); o2.append(f'{W(a[0])}=-({T}){c};')
                elif b0=='movcond':
                    c=cond(a[1],a[5],a[2],t); x,y=V(a[3],t),V(a[4],t); o2.append(f'{W(a[0])}={c}?{x}:{y};')
                    if a[0]=='rip': ripk=None
                elif b0 in('muls2','mulu2'):
                    if t:
                        x,y=V(a[2],1),V(a[3],1); o2.append(f"{{u64 _x={x},_y={y};{W(a[0])}=_x*_y;{W(a[1])}={'mulhs' if b0=='muls2' else 'mulhu'}(_x,_y);}}")
                        continue
                    x,y=V(a[2],t),V(a[3],t); W2=('i128' if t else 'i64') if b0=='muls2' else ('u128' if t else 'u64'); cs=IT if b0=='muls2' else T; n=64 if t else 32
                    o2.append(f'{{{W2} _p=({W2})({cs}){x}*({cs}){y};{W(a[0])}=({T})_p;{W(a[1])}=({T})(_p>>{n});}}')
                elif b0 in('div','divu','rem','remu'):
                    x,y=V(a[1],t),V(a[2],t); cs=T if b0.endswith('u') else IT; o2.append(f"{W(a[0])}=({T})(({cs}){x}{'/' if b0[0]=='d' else '%'}({cs}){y});")
                elif b0 in('clz','ctz'):
                    x,y=V(a[1],t),V(a[2],t); o2.append(f"{W(a[0])}={x}?__builtin_{b0}{'ll' if t else ''}({x}):{y};")
                elif b0=='ctpop': x=V(a[1],t); o2.append(f"{W(a[0])}=__builtin_popcount{'ll' if t else ''}({x});")
                elif b0 in('brcond',):
                    if st is None and a[2]=='lt':                 # the interrupt test: done where control enters or loops
                        continue
                    S['rk'][a[3]].add(ripk); S['fr'][a[3]].add(ii); o2.append(f'if({cond(a[0],a[2],a[1],t)}) goto {pre}{a[3][1:]};')
                elif op=='br': S['rk'][a[0]].add(ripk); S['fr'][a[0]].add(ii); S['live']=False; o2.append(f'goto {pre}{a[0][1:]};')
                elif op=='set_label':
                    o2.append(f'{pre}{a[0][1:]}:;')
                    if any(q<ii for q in S['fr'][a[0]]):
                        XL['label first' if len(o2)==1 else 'label later']+=1; o2.append(('SNAP',))
                    env.clear(); ks=S['rk'].get(a[0],set())|({ripk} if S['live'] else set()); ripk=ks.pop() if len(ks)==1 else None; S['live']=True
                elif re.match(r'(ld|st)(8|16|32)?(s|u)?$',b0):
                    m=re.match(r'(ld|st)(8|16|32)?(s|u)?$',b0); w=int(m[2]) if m[2] else (64 if t else 32)
                    if a[1]!='env' and a[1] in env: o=env[a[1]]+int(a[2][1:],16)
                    elif a[1]=='env': o=int(a[2][1:],16)
                    else: raise NotImplementedError('env ptr')
                    if m[1]=='ld':
                        if st is None and o&0xffffffff==0xfffffff8: continue
                        x=E_('$0x%x'%o,f'm{w}'); s='i' if m[3]=='s' else 'u'; o2.append(f'{W(a[0])}=({T})({s}{w}){x};')
                    else:
                        if st is None and o&0xffffffff==0xfffffffc and a[0]=='$0x0': continue
                        x=V(a[0],t); o2.append(f"{E_('$0x%x'%o,f'm{w}',True)}={x};")
                elif op.startswith('qemu_') or op in('bb_ld128_env','bb_st128_env'):
                    if op[0]=='q':
                        ld=op[5]=='l'; m=re.match(r'^(?:(?:noat|w16|w16p|sub|pair)\+)?(un|al\d*)\+(ub|sb|leuw|lesw|leul|lesl|leq|beuw|beul|beq|besw|besl)$',a[2])
                        if not m: raise NotImplementedError('memop '+a[2])
                        k=m[2]; sg=k!='leq' and k!='beq' and 's' in k; w={'b':8,'w':16,'l':32,'q':64}[k[-1]]; al=(w//8 if m[1]=='al' else 1 if m[1]=='un' else int(m[1][2:])); mmu=int(a[3]); v=a[0]; ad=a[1]
                        if k[:2]=='be' : raise NotImplementedError('be')
                    else:
                        ld=op=='bb_ld128_env'; oi=int(a[1][1:],16); mmu=oi&15; w=128; ad=a[0]
                        al=(oi>>9)&7; al=16 if al==7 else 1<<al
                    sz=w//8; hasb=True; b.mmu.add(mmu)
                    A=V(ad,1); chk=f'_a+{sz-al}ull' if al<sz else '_a'
                    f='r' if ld else 'w'
                    head=f'u64 _a={A};struct tlbe*_e=(struct tlbe*)ent(tm{mmu},tt{mmu},_a);if(UNL(_e->{f}!=(({chk})&0x{(~0xfff&0xffffffffffffffff)|(al-1):x}ull)))goto {pre}x{ii};'
                    if ld:
                        if w==128: tgt=E_(a[2],'m128',True); val='_v'; o2.append(f'{{{head}{tgt}=*(m128*)((u32)_a+_e->add);}}')
                        else: o2.append(f"{{{head}{T} _v=({T})({'i' if sg else 'u'}{w})*(m{w}*)((u32)_a+_e->add);{W(v)}=_v;}}")
                    else:
                        x=E_(a[2],'m128') if w==128 else V(v,t)
                        o2.append(f"{{{head}*(m{w}*)((u32)_a+_e->add)={'' if w==128 else f'(u{w})'}{x};}}")
                elif op=='bb_mov128_env': x=E_(a[1],'m128'); o2.append(f"{E_(a[0],'m128',True)}={x};")
                elif op=='goto_tb': S['gtb']=int(a[0][1:],16)
                elif op=='exit_tb':
                    v=int(a[0][1:],16); n=v&3; S['live']=False
                    if S.get('gtb') is not None:
                        n=S.pop('gtb'); tgt=None
                        if isinstance(ripk,int): tgt=(b.pc+ripk,b.flags)
                        o2.append(('GTB',n,tgt))
                    elif n==3: o2.append(('IRQ',))
                    else: o2.append(('EXIT0',))
                elif op=='goto_ptr': S['live']=False; o2.append(('GPTR',))
                elif op=='call':
                    h=a[0]; nout=int(a[2][1:]); q=a[3:]
                    if h=='lookup_tb_ptr': continue
                    if h=='cc_compute_c': x=f'cc_c({V(q[1],1)},{V(q[2],1)},{V(q[3],1)},{V(q[4],0)})'; o2.append(f'{W(q[0])}={x};')
                    elif h=='cc_compute_all': x=f'cc_all({V(q[1],1)},{V(q[2],1)},{V(q[3],1)},{V(q[4],0)})'; o2.append(f'{W(q[0])}={x};')
                    elif h in('muluh_i64','mulsh_i64'):
                        o2.append(f"{W(q[0])}={'mulhu' if h[3]=='u' else 'mulhs'}({V(q[1],1)},{V(q[2],1)});")
                    elif re.match(r'(add|sub|mul|div|min|max|sqrt)(ss|sd)$',h):
                        m=re.match(r'(\w+)(ss|sd)$',h); s=m[2]=='sd'; sz=8 if s else 4; F='double' if s else 'float'; tof='U2D' if s else 'U2F'; tou='D2U' if s else 'F2U'
                        d,v,x=q[1],q[2],q[3]; b.fp=True; vv=PF(v,sz); xx=PF(x,sz)
                        if m[1]=='sqrt': e=f"__builtin_sqrt{'' if s else 'f'}(_y)"
                        elif m[1]=='min': e='(_x<_y?_x:_y)'
                        elif m[1]=='max': e='(_y<_x?_x:_y)'
                        else: e='_x'+{'add':'+','sub':'-','mul':'*','div':'/'}[m[1]]+'_y'
                        g='' if m[1] in('min','max') else f'if(UNL(_r!=_r))goto {pre}x{ii};'; hasb|=bool(g)
                        o2.append(f'{{{F} _x={vv},_y={xx},_r={e};{g}{PS(d,sz,"_r",v)}}}')
                    elif re.match(r'(add|sub|mul|div|min|max|sqrt)(ps|pd)_xmm$',h):
                        m=re.match(r'(\w+)(ps|pd)_xmm$',h); L='f32x4' if m[2]=='ps' else 'f64x2'; b.fp=True
                        if m[1]=='sqrt': y=P(q[2],16); e=f'wasm_{L}_sqrt(_y)'; ld_=f'v4 _y={y}'
                        else:
                            ld_=f'v4 _x={P(q[2],16)},_y={P(q[3],16)}'
                            e={'min':f'wasm_v128_bitselect(_x,_y,wasm_{L}_lt(_x,_y))','max':f'wasm_v128_bitselect(_x,_y,wasm_{L}_lt(_y,_x))'}.get(m[1],f'wasm_{L}_{m[1]}(_x,_y)')
                        g='' if m[1] in('min','max') else f'if(UNL(wasm_v128_any_true(wasm_{L}_ne(_r,_r))))goto {pre}x{ii};'; hasb|=bool(g)
                        o2.append(f'{{{ld_};v4 _r={e};{g}{P(q[1],16,True)}=_r;}}')
                    elif re.match(r'cmp(eq|lt|le|unord|neq|nlt|nle|ord)(ss|sd)$',h):
                        m=re.match(r'cmp(\w+)(ss|sd)$',h); s=m[2]=='sd'; sz=8 if s else 4; F='double' if s else 'float'; tof='U2D' if s else 'U2F'; b.fp=True
                        e={'eq':'_x==_y','lt':'_x<_y','le':'_x<=_y','unord':'_x!=_x||_y!=_y','neq':'_x!=_y','nlt':'!(_x<_y)','nle':'!(_x<=_y)','ord':'_x==_x&&_y==_y'}[m[1]]
                        x,y=PF(q[2],sz),PF(q[3],sz)
                        if env[q[1]]!=env[q[2]]: raise NotImplementedError('cmp 3op')
                        o2.append(f"{{{F} _x={x},_y={y};{P(q[1],sz,True)}=({e})?{'~0ull' if s else '~0u'}:0;}}")
                    elif re.match(r'u?comis[sd]$',h):
                        s=h[-1]=='d'; sz=8 if s else 4; F='double' if s else 'float'; tof='U2D' if s else 'U2F'; b.fp=True; x,y=PF(q[2],sz),PF(q[3],sz)
                        o2.append(f'{{{F} _x={x},_y={y};{W(q[0])}=_x<_y?1:_x==_y?0x40:_x>_y?0:0x45;}}')
                    elif re.match(r'cvtts[sd]2s[iq]$',h):
                        s=h[5]=='d'; sz=8 if s else 4; tof='U2D' if s else 'U2F'; b.fp=True; x=PF(q[2],sz); o2.append(f"{W(q[0])}={'td64' if h[-1]=='q' else 'tf32'}({x});")
                    elif re.match(r'cvts[iq]2s[sd]$',h):
                        s=h[-1]=='d'; sz=8 if s else 4; F='double' if s else 'float'; tou='D2U' if s else 'F2U'; b.fp=True; x=V(q[2],1 if h[4]=='q' else 0)
                        o2.append(PS(q[1],sz,f"({F})({'i64' if h[4]=='q' else 'i32'}){x}"))
                    elif h=='cvtss2sd': b.fp=True; hasb=True; x=PF(q[3] if len(q)>3 else q[2],4); o2.append(f'{{double _r=(double){x};if(UNL(_r!=_r))goto {pre}x{ii};{PS(q[1],8,"_r")}}}') if len(q)<4 or env[q[1]]==env[q[2]] else (_ for _ in ()).throw(NotImplementedError(h))
                    elif h=='cvtsd2ss': b.fp=True; hasb=True; x=PF(q[3] if len(q)>3 else q[2],8); o2.append(f'{{float _r=(float){x};if(UNL(_r!=_r))goto {pre}x{ii};{PS(q[1],4,"_r")}}}') if len(q)<4 or env[q[1]]==env[q[2]] else (_ for _ in ()).throw(NotImplementedError(h))
                    elif re.match(r'punpck([lh])(bw|wd|dq|qdq)_xmm$',h):
                        m=re.match(r'punpck([lh])(bw|wd|dq|qdq)_xmm$',h); sz={'bw':1,'wd':2,'dq':4,'qdq':8}[m[2]]; n=16//sz; f0=n//2 if m[1]=='h' else 0
                        ix=','.join(str(f0+k//2+(n if k&1 else 0)) for k in range(n))
                        o2.append(f"{{v4 _x={P(q[2],16)},_y={P(q[3],16)};{P(q[1],16,True)}=wasm_i{8*sz}x{n}_shuffle(_x,_y,{ix});}}")
                    elif h=='cvtps2pd_xmm' and not GEN: b.fp=True; hasb=True; x=P(q[2],16); o2.append(f'{{v4 _r=wasm_f64x2_promote_low_f32x4({x});if(UNL(wasm_v128_any_true(wasm_f64x2_ne(_r,_r))))goto {pre}x{ii};{P(q[1],16,True)}=_r;}}')
                    elif h=='cvtpd2ps_xmm': b.fp=True; hasb=True; x=P(q[2],16); o2.append(f'{{v4 _r=wasm_f32x4_demote_f64x2_zero({x});if(UNL(wasm_v128_any_true(wasm_f32x4_ne(_r,_r))))goto {pre}x{ii};{P(q[1],16,True)}=_r;}}')
                    elif h=='cvttps2dq_xmm': b.fp=True; x=P(q[2],16); o2.append(f'{P(q[1],16,True)}=cvttps({x});')
                    elif h=='cvtdq2ps_xmm': b.fp=True; x=P(q[2],16); o2.append(f'{P(q[1],16,True)}=wasm_f32x4_convert_i32x4({x});')
                    elif h in('divl_EAX','idivl_EAX','divq_EAX','idivq_EAX'):
                        hasb=True; y=V(q[1],1); glob.setdefault('rax',('1',0)); glob.setdefault('rdx',('1',16))
                        a_,d_=W('rax'),W('rdx'); x=f'goto {pre}x{ii}'
                        if h=='divl_EAX': o2.append(f'{{u64 _n=({d_}<<32)|(u32){a_};u32 _y=(u32){y};if(UNL(_y<=(u32){d_})){x};{a_}=(u32)(_n/_y);{d_}=(u32)(_n%_y);}}')
                        elif h=='idivl_EAX': o2.append(f'{{i64 _n=(i64)(({d_}<<32)|(u32){a_});i32 _y=(i32){y};if(UNL(_y==0||_y==-1)){x};i64 _q=_n/_y;if(UNL(_q!=(i32)_q)){x};{a_}=(u32)_q;{d_}=(u32)(_n%_y);}}')
                        elif h=='divq_EAX': o2.append(f'{{u64 _n={a_},_y={y};if(UNL({d_}!=0||_y==0)){x};{a_}=_n/_y;{d_}=_n%_y;}}')
                        else: o2.append(f'{{i64 _n=(i64){a_},_y=(i64){y};if(UNL({d_}!=(u64)(_n>>63)||_y==0||_y==-1)){x};{a_}=(u64)(_n/_y);{d_}=(u64)(_n%_y);}}')
                    elif re.match(r'atomic_(cmpxchg|xchg|fetch_(add|and|or|xor)|(add|and|or|xor)_fetch)(b|[wlq]_le)$',h):
                        m=re.match(r'atomic_(cmpxchg|xchg|fetch_(?:add|and|or|xor)|(?:add|and|or|xor)_fetch)(b|[wlq]_le)$',h); sz={'b':1,'w':2,'l':4,'q':8}[m[2][0]]; w=8*sz
                        oi=int(q[-1][1:],16); mmu=oi&15; b.mmu.add(mmu); hasb=True; tt=1 if sz==8 else 0
                        A=V(q[2],1); pt=f'(u{w}*)((u32)_a+_e->add)'; v=f'(u{w})({V(q[3],tt)})'
                        if m[1]=='cmpxchg': x=f'u{w} _o={v};__atomic_compare_exchange_n({pt},&_o,(u{w})({V(q[4],tt)}),0,5,5);'; y='_o'
                        else:
                            f={'xchg':'exchange_n'}.get(m[1],m[1]); x=f'u{w} _o=__atomic_{f}({pt},{v},5);'; y='_o'
                        pg=0xfffffffffffff000|(sz-1)
                        o2.append(f'{{u64 _a={A};struct tlbe*_e=(struct tlbe*)ent(tm{mmu},tt{mmu},_a);if(UNL(_e->w!=(_a&0x{pg:x}ull)||_e->r!=(_a&0xfffffffffffff000ull)))goto {pre}x{ii};{x}{W(q[0])}={y};}}')
                    elif re.match(r'f(pop|push|xchg_ST0_STN|chs_ST0|abs_ST0|mov_\w+|ld1_ST0|ldz_ST0|ildll?_(ST0|FT0)|ld[sl]_(ST0|FT0)|st[sl]_ST0|(add|sub|subr|mul|div|divr|comi|ucomi|com|ucom)_\w+)$',h) and nout<=1:
                        ar=[];ty_=[]                              # x87: they work on env, flags included
                        for z in q[nout:]:
                            if z=='env': ar.append('E');ty_.append('u8*')
                            elif z[0]=='$' and h in('fxchg_ST0_STN','fmov_STN_ST0','fmov_ST0_STN','fmov_FT0_STN') or z[0]=='$' and h.endswith('_STN_ST0'): ar.append(str(int(z[1:],16)));ty_.append('u32')
                            elif z in temps and temps[z] in '01': ar.append(V(z,int(temps[z])));ty_.append('u64' if temps[z]=='1' else 'u32')
                            else: raise NotImplementedError('call '+h)
                        fi=FN.setdefault(h,len(FN)); hasb=True; b.fp=True; rt=CT[temps[q[0]]] if nout else 'void'
                        o2.append(f"{{u32 _f=HF({fi});if(UNL(!_f))goto {pre}x{ii};SYNC_ {W(q[0])+'=' if nout else ''}(({rt}(*)({','.join(ty_)}))_f)({','.join(ar)});RELD_}}")
                    elif int(a[1][1:],16)&1 and nout<=1 and h!='flush_page':    # flush_page may move the lookup table          # touches no globals, so it cannot fault either
                        pre_='';post='';ar=[];ty_=[]
                        for z in q[nout:]:
                            if z=='env': ar.append('E');ty_.append('u8*')
                            elif z in env:
                                o=env[z]; ar.append(f'E+({o})');ty_.append('u8*')
                                if o>=0 and slot(o):
                                    k=o&~15; slots.add(k); swr.add(k); pre_+=f'*(m128*)(E+{k})=X{k:x};'; post+=f'X{k:x}=*(m128*)(E+{k});'
                            elif z in temps and temps[z] in '01' or z in glob: ar.append(V(z,int(temps[z])));ty_.append('u64' if temps[z]=='1' else 'u32')
                            else: raise NotImplementedError('call '+h)
                        if nout and temps.get(q[0]) not in('0','1'): raise NotImplementedError('call '+h)
                        fi=FN.setdefault(h,len(FN)); b.fp=True
                        rt=CT[temps[q[0]]] if nout else 'void'
                        o2.append(f"{{u32 _f=HF({fi});if(UNL(!_f))goto {pre}x{ii};{pre_}{W(q[0])+'=' if nout else ''}(({rt}(*)({','.join(ty_)}))_f)({','.join(ar)});{post}}}"); hasb=True
                    else: raise NotImplementedError('call '+h)
                else: raise NotImplementedError(op)
        except (NotImplementedError,KeyError) as e:
            NI[str(e)]+=1; WH.setdefault(str(e),set()).add('%x'%b.pc)
            _,u,w,s1,s2,ev,ripk,b.fp=save; used=u; wr=w; slots=s1; swr=s2; env=ev; hasb=True
            # V/W closures hold the old sets: put the contents back in place
            o2=[f'goto {pre}x{ii};']; b.trunc=True
            out.append((ii,st,o2,True)); break
        # where labels are reached from: rip at each branch
        out.append((ii,st,o2,hasb))
    if b.trunc:                                         # jumps to what was cut off: give up at the jump instead
        have={l for _,_,o2,_ in out for x in o2 if isinstance(x,str) for l in re.findall(r'(?:^|[;\s])('+pre+r'L\d+):',x)}
        for n_,(ii,st,o2,hb) in enumerate(out):
            new=[re.sub(r'goto ('+pre+r'L\d+);',lambda m:m[0] if m[1] in have else f'goto {pre}x{ii};',x) if isinstance(x,str) else x for x in o2]
            if new!=o2: out[n_]=(ii,st,new,True)
    b.out=out; b.decl=decl; b.temps=temps; b.used=used; b.wr=wr; b.slots=slots; b.swr=swr; b.pre=pre
    return b
FN={}; NI=collections.Counter(); XL=collections.Counter(); WH={}

def ripfix(b):
    """rip at labels: every branch to a label carries the rip offset of its place (exits after a hammock)"""
    pass

bypc=parse()
sys.stderr.write(f'{len(bypc)} blocks\n')
def inr(pc): return ONLY is None or any(lo<=pc<hi for lo,hi in ONLY)
# first pass on its own to learn direct successors
for i,(k,b) in enumerate(bypc.items()):
    b.mmu=set(); b.trunc=False; translate(b,None,0); b.succ=set()
    for ii,st,o2,h in b.out:
        for x in o2:
            if isinstance(x,tuple) and x[0]=='GTB' and x[2] and x[2] in bypc: b.succ.add(x[2])
json_units=[]; done=set(); units=[]
order=sorted((k for k in bypc if inr(k[0])),key=lambda k:(-bypc[k].head,k[0]))
for k in order:
    if k in done: continue
    u=[];q=[k];done.add(k)
    pred=collections.defaultdict(set)
    while q and len(u)<MAXM:
        x=q.pop(0);u.append(x)
        for y in sorted(bypc[x].succ)+sorted(bypc[x].ind):
            if y not in done and y in bypc and inr(y[0]) and abs(y[0]-u[0][0])<1<<30: done.add(y);q.append(y)
        if not q:                                   # blocks that lead here
            for z in order:
                if z not in done and abs(z[0]-u[0][0])<1<<30 and (bypc[z].succ|bypc[z].ind)&set(u) and len(u)<MAXM: done.add(z);q.append(z);break
    for x in q: done.discard(x)
    units.append(u)
sys.stderr.write(f'{XL}\n'); sys.stderr.write('units %s\n'%sorted((len(u) for u in units),reverse=True)[:30]); sys.stderr.write('left to the engine: '+' '.join('%s*%d(%s)'%(k,n,','.join(x for x in sorted(WH[k]) if inr(int(x,16)))) for k,n in NI.most_common(40))+'\n')

C=['#include "aotrt.h"\n']; UC={}
for un,u in enumerate(units):
    pos={k:i for i,k in enumerate(u)}; bs=[bypc[k] for k in u]
    for i,b in enumerate(bs): b.mmu=set(); b.trunc=False; translate(b,u,i)
    base=bs[0].pc
    # where control may enter: heads, indirect targets, loop heads (targets of a jump back in address order)
    ent={0}; loop=set()
    for i,b in enumerate(bs):
        if b.head: ent.add(i)
        for k in b.ind:
            if k in pos: ent.add(pos[k])
        for ii,st,o2,h in b.out:
            for x in o2:
                if isinstance(x,tuple) and x[0]=='GTB' and x[2] in pos and x[2][0]<=b.pc: loop.add(pos[x[2]])
    ent|=loop; poll=set(ent)
    # one function per place where control may enter: a single way in keeps the loops loops
    succ={i:[] for i in range(len(bs))}
    for i,b in enumerate(bs):
        for ii,st,o2,h in b.out:
            for x in o2:
                if isinstance(x,tuple) and x[0]=='GTB' and x[2] in pos: succ[i].append(pos[x[2]])
                elif isinstance(x,tuple) and x[0]=='GPTR': succ[i]+=[pos[k] for k in sorted(b.ind) if k in pos]
    def walk(r):
        back=set();col={r:1};order_=[r];st=[(r,iter(succ[r]))]
        while st:
            x,it=st[-1]
            for y in it:
                if col.get(y)==1: back.add(y)
                elif y not in col: col[y]=1;order_.append(y);st.append((y,iter(succ[y])));break
            else: col[x]=2;st.pop()
        return order_,back
    haspred={y for x in succ for y in succ[x] if y!=x}; ent={i for i in range(len(bs)) if i not in haspred}; cov=set()
    for r in sorted(ent): o_,bk=walk(r); cov|=set(o_); ent|=bk
    for i in range(len(bs)):
        if i not in cov: ent.add(i); o_,bk=walk(i); cov|=set(o_); ent|=bk
    ent|={i for i,b in enumerate(bs) if b.pc in ENTS}          # -ent: asked for (tests)
    while True:                                     # every loop head can be entered, whichever way in reaches it
        m_=set().union(*(walk(r)[1] for r in ent))-ent
        if not m_: break
        ent|=m_
    allbs=bs
    for en in sorted(ent):
        reach,poll=walk(en); rs=sorted(reach); bs=[allbs[i] for i in rs]
        G={};
        for b in bs:
            for g in b.used: G[g]=b.glob[g]
        wr=set().union(*(b.wr for b in bs)); slots=sorted(set().union(*(b.slots for b in bs))); swr=set().union(*(b.swr for b in bs)); mmus=sorted(set().union(*(b.mmu for b in bs))); fp=any(b.fp for b in bs)
        G['rip']=bs[0].glob['rip']; G['cc_op']=bs[0].glob['cc_op']; wr|={'rip','cc_op'}
        ty=lambda g:'u64' if G[g][0]=='1' else 'u32'
        mt=lambda g:'m64' if G[g][0]=='1' else 'm32'
        o=[f'u32 u{un}_{en}(struct ctx*C){{u8*E=C->env;struct unit*R=UT[{un}];']
        o.append('E[-4]=0;u32 lc=0;')
        if any(b.uses_bail for b in bs) or True: pass
        for m in mmus: o.append(f'u32 tm{m}=*(u32*)(E+({int(bs[0].m["tlb"])+8*m})),tt{m}=*(u32*)(E+({int(bs[0].m["tlb"])+8*m+4}));')
        for g in sorted(G): o.append(f'{ty(g)} {g}=*({mt(g)}*)(E+{G[g][1]});')
        for s in slots: o.append(f'v4 X{s:x}=*(m128*)(E+{s});')
        for b in bs:
            o.append(''.join(f'{ty(g)} {b.pre}s_{g}=0;' for g in sorted(b.wr))+''.join(f'v4 {b.pre}s_X{s:x}=X{s:x};' for s in sorted(b.swr) if s<XT))
            for t in sorted(b.decl): o.append(f"{'u64' if b.temps[t]=='1' else 'u32'} {b.pre}{t}=0;")
        fpchk='(E[R->fpr]|E[R->fpz]|E[R->fpd])'
        jc=int(bs[0].m['jc'])
        sync='#undef SYNC%d\n#define SYNC%d %s%s\n'%(un,un,''.join(f'*({mt(g)}*)(E+{G[g][1]})={g};' for g in sorted(wr)),''.join(f'*(m128*)(E+{s})=X{s:x};' for s in sorted(swr) if s<XT))
        sync+='#undef SYNC_\n#define SYNC_ SYNC%d\n#undef RELD_\n#define RELD_ %s%s\n'%(un,''.join(f'{g}=*({mt(g)}*)(E+{G[g][1]});' for g in sorted(G)),''.join(f'X{s:x}=*(m128*)(E+{s});' for s in slots))
        o.append(f'const u32 in={en}; if(UNL(R->broken|(R->m[in].tc!=C->tb_ptr))){{C->do_init=1;C->deopt=2;return 0;}}')
        if fp: o.append(f'if(UNL({fpchk})){{C->do_init=1;C->deopt=1;return 0;}}')
        o.append(f'u64 rb=rip-DL[in];')
        o.append('switch(in){'+''.join(f'case {i}:goto M{i};' for i in [en])+'default:C->do_init=1;C->deopt=1;return 0;}')
        o[-2]=f'static const u32 DL[]={{{",".join(str((b.pc-base)&0xffffffff) for b in allbs)}}};u64 rb=rip-(u64)(i64)(i32)DL[in];'
        hop=lambda j,cur: f'goto M{j};'
        for i,b in zip(rs,bs):
            o.append(f'M{i}:;/*{b.pc:x}*/')
            o.append(f'rip=rb+({(b.pc-base)}ll);')
            if i in poll: o.append(f'if(UNL(*(volatile i32*)(E-8)<0)){{SYNC{un} EXIT(R->m[{i}].tb|3);}}if(UNL(++lc>4000)){{SYNC{un} LEAVE(R->m[{i}].tc);}}')
            tail=[]; anyx=False; last=None
            for ii,st,o2,h in b.out:
                if h:                                  # state at the start of the instruction, for the way out
                    o.append('{'); 
                L=[]
                for x in o2:
                    if not isinstance(x,tuple): L.append(x); continue
                    if x[0]=='SNAP':
                        if h: L.append(''.join(f'{b.pre}s_{g}={g};' for g in sorted(b.wr))+''.join(f'{b.pre}s_X{s:x}=X{s:x};' for s in sorted(b.swr) if s<XT))
                        continue
                    if x[0]=='GTB':
                        j=pos.get(x[2]); 
                        if j is not None: L.append(f'goto M{j};');continue
                        L.append(f'{{SYNC{un} GTB({i},{x[1]});}}')
                    elif x[0]=='IRQ': L.append(f'{{SYNC{un} EXIT(R->m[{i}].tb|3);}}')
                    elif x[0]=='EXIT0': L.append(f'{{SYNC{un} EXIT(0);}}')
                    else:
                        c=sorted(pos[k] for k in b.ind if k in pos)
                        if c: L.append(f'{{u64 _h=rip^(rip>>5);u8*_j=*(u8**)(E+({jc}))+R->jcarr+((((u32)(_h>>5)&0x3f80)|((u32)_h&127))<<4);if(LIKELY(*(u64*)(_j+8)==rip)){{u32 _t=*(u32*)_j;'+''.join(f'if(_t==R->m[{j}].tb&&rip==rb+({allbs[j].pc-base}ll))goto M{j};' for j in c)+'}}')
                        L.append(f'{{SYNC{un} GPTR();}}')
                if h:
                    # copies of everything this block writes
                    sv=sorted(b.wr); ss=sorted(s for s in b.swr if s<XT)
                    o[-1]='{'+''.join(f'{b.pre}s_{g}={g};' for g in sv)+''.join(f'{b.pre}s_X{s:x}=X{s:x};' for s in ss)
                    o+=L
                    # reached only by goto from inside this instruction
                    eip=f'rip=rb+(u64)(i64){b.pc-base+st[0]-(b.pc&0xfff)};' if st else ''
                    cc=f'cc_op={st[1]};' if st and st[1] else ''
                    first=st is not None and all(q[1] is None or q[0]>=ii for q in b.out)
                    rest=''.join(f'{g}={b.pre}s_{g};' for g in sv)+''.join(f'X{s:x}={b.pre}s_X{s:x};' for s in ss)
                    o.append(f'if(0){{{b.pre}x{ii}:;{rest}'+(f'goto XF{i};' if first else f'{eip}{cc}goto XB;')+'}}')
                else: o+=L
            o.append('__builtin_unreachable();' if False else f'{{SYNC{un} EXIT(0);}}')
        # one way out for all: WebKit optimizes no function above 100000 bytes
        for i in rs: o.append(f'if(0){{XF{i}:;SYNC{un} BAIL0({i});}}')
        o.append(f'if(0){{XB:;SYNC{un} BAIL();}}')
        o.append('}')
        C.append(sync); C.append('\n'.join(o)+'\n'); UC[un]=UC.get(un,'')+sync+C[-1]
    bs=allbs
    json_units.append({'n':un,'m':[{'d':b.pc-base,'pc':'%x'%b.pc,'size':b.size,'icount':b.icount,'flags':b.flags,'cs':b.cs,'code':b.code,'e':int(i in ent)} for i,b in enumerate(bs)]})
if os.path.isdir(OUT):                                 # a directory: one file per unit, for pack.py
    for n,t in UC.items(): open(f'{OUT}/u{n}.c','w').write('#include "aotrt.h"\n'+t)
    json.dump({'fn':list(FN),'units':json_units},open(IDX,'w')); sys.exit(0)
open(OUT,'w').write(''.join(C)); json.dump(json_units,open(IDX,'w'))
import struct
hd=[];mm=[];code=b''
for u in json_units:
    hd+=[len(u['m']),len(mm)]
    for m in u['m']:
        c=bytes.fromhex(m['code']); mm.append(struct.pack('<iIIIIIII',m['d'],m['size'],m['icount'],m['flags'],int(m['cs'],16),m['e'],len(code),0)); code+=c
open(IDX.replace('.json','.idx'),'wb').write(struct.pack('<IIIII',0x31544f41,len(json_units),len(mm),len(code),65536)+struct.pack(f'<{len(hd)}I',*hd)+b''.join(mm)+code+b''.join(h.encode()+b'\0' for h in FN)+b'\0')
if '-g' in sys.argv:
    for k,b in sorted(bypc.items()):
        if inr(k[0]): print('%x f=%x n=%d ic=%d succ=%s ind=%s'%(k[0],k[1],b.n,b.icount,['%x'%y[0] for y in b.succ],['%x'%y[0] for y in b.ind]))
