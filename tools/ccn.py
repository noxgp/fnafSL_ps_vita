import struct, sys
class R:
    def __init__(s, data, pos=0, uni=True):
        s.d=data; s.p=pos; s.uni=uni
    def u8(s): v=s.d[s.p]; s.p+=1; return v
    def s8(s): v=struct.unpack_from('<b',s.d,s.p)[0]; s.p+=1; return v
    def u16(s): v=struct.unpack_from('<H',s.d,s.p)[0]; s.p+=2; return v
    def s16(s): v=struct.unpack_from('<h',s.d,s.p)[0]; s.p+=2; return v
    def s32(s): v=struct.unpack_from('<i',s.d,s.p)[0]; s.p+=4; return v
    def u32(s): v=struct.unpack_from('<I',s.d,s.p)[0]; s.p+=4; return v
    def bytes(s,n): v=s.d[s.p:s.p+n]; s.p+=n; return v
    def skip(s,n): s.p+=n
    def color(s): b=s.bytes(4); return (b[0],b[1],b[2])
    def str(s):
        if s.uni:
            e=s.p
            while s.d[e]|s.d[e+1]: e+=2
            v=s.d[s.p:e].decode('utf-16-le','replace'); s.p=e+2; return v
        e=s.d.index(b'\0',s.p); v=s.d[s.p:e].decode('latin1'); s.p=e+1; return v
    def strn(s,n):
        if s.uni:
            v=s.d[s.p:s.p+2*n].decode('utf-16-le','replace'); s.p+=2*n
        else:
            v=s.d[s.p:s.p+n].decode('latin1'); s.p+=n
        return v.split('\0')[0]
def chunks(r, end_id=0x7f7f):
    while True:
        cid=r.u16(); fl=r.u16(); sz=r.u32()
        yield cid,fl,sz,r.p
        r.p+=sz
        if cid==end_id: break
if __name__=='__main__':
    d=open(sys.argv[1],'rb').read()
    r=R(d,16)
    for cid,fl,sz,p in chunks(r):
        if cid==0x3333:
            print('FRAME at',p,sz)
        else:
            print(hex(cid),fl,sz,p)

# ---------------- events -----------------
def read_expr(r):
    toks=[]
    while True:
        start=r.p
        code=r.s32()
        if code==0:
            toks.append(('end',0)); break
        sz=r.s16()
        t={'code':code}
        lo=code & 0xffff; lo = lo-65536 if lo>=32768 else lo
        if code==-1 or code==-131073 or code==-65537 or (code>>16)==-1 and False: pass
        if code==65535: t['v']=r.s32()
        elif code==262143: t['s']=r.str()
        elif code==1572863:
            lo_=r.u32(); hi=r.s32(); t['d']=((hi<<32)|lo_)/65536.0/65536.0
        elif code in (1638399,3342335): r.skip(4); t['num']=r.s16()
        elif lo>=2 or lo==-7:
            t['oi']=r.s16(); t['oil']=r.s16()
            hi=code & 0xffff0000
            if hi in (0x100000,0x130000): t['num']=r.s16()
        r.p=start+sz
        toks.append(t)
    return toks

def read_param(r):
    start=r.p; sz=r.s16(); code=r.s16(); p={'pc':code}
    if code==1: p['oil']=r.s16(); p['oi']=r.s16(); p['type']=r.s16()
    elif code in (2,): p['timer']=r.s32(); p['loops']=r.s32()
    elif code in (3,4,10,11,12,17,26,31,32,37,43,49,50,57,58,60,61,67): p['v']=r.s16()
    elif code in (5,25,29,34,48,56): p['v']=r.s32()
    elif code in (6,7,35,36): p['snd']=r.s16(); p['sflags']=r.s16()
    elif code in (9,21,16,18):
        f=['parent','pflags','x','y','slope','angle']; 
        for k in f: p[k]=r.s16()
        p['dir']=r.s32(); p['tparent']=r.s16(); p['poil']=r.s16(); p['layer']=r.s16()
        if code in (9,21,18): p['hfii']=r.s16(); p['coi']=r.s16()
    elif code==13: p['delay']=r.s32(); p['cpt']=r.s32()
    elif code in (14,44): p['key']=r.s16()
    elif code in (15,22,23,27,28,45,46,52,53,54,59,62):
        p['cmp']=r.s16(); p['exp']=read_expr(r)
    elif code==19 or code==72: p['zone']=(r.s16(),r.s16(),r.s16(),r.s16())
    elif code==24: p['color']=r.color()
    elif code==38: p['gflags']=r.s16(); p['gid']=r.s16()
    elif code==39: r.skip(4); p['gid']=r.s16()
    elif code in (40,41,63,64): p['s']=r.str()
    elif code==42: p['timer']=r.s32(); p['loops']=r.s32(); p['cmp']=r.s16()
    elif code in (47,51): p['v1']=r.s16(); p['v2']=r.s16()
    elif code==55:
        n=r.s16(); r.skip(4); p['data']=r.bytes(n-6) if n>6 else b''
    elif code==68:
        fl=r.s32(); p['flags']=fl; p['masks']=r.s32(); p['vals']=r.s32()
        i2=1;i3=0
        while i3<4 and (fl&i2): i2<<=4; i3+=1
        vs=[]; i4=2; i=4
        for k in range(i3):
            i4<<=4; i<<=4
            g=(fl&i4)!=0; dbl=(fl&i)!=0
            idx=r.s32(); op=r.s32()
            if dbl:
                lo_=r.u32(); hi=r.s32(); val=((hi<<32)|lo_)/65536.0/65536.0
            else: val=r.s32(); r.skip(4)
            vs.append((g,idx,op,val,dbl))
        p['mv']=vs
    elif code==69:
        n=r.s32(); p['ois']=[r.s16() for _ in range(n*2)]; r.skip(4)
    else:
        p['unk']=True
    r.p=start+sz
    return p

def read_event(r, is_cond):
    start=r.p; sz=r.s16(); code=r.s32()
    e={'code':code,'oi':r.s16(),'oil':r.s16(),'fl':r.u8(),'fl2':r.u8(),'np':r.s8(),'deft':r.u8()}
    if is_cond: e['ident']=r.s16()
    e['params']=[read_param(r) for _ in range(e['np'])]
    r.p=start+sz
    return e

def read_events(r, end):
    groups=[]; info={}
    while r.p<end:
        tag=r.bytes(4)
        if tag==b'ER>>':
            info['maxobj']=r.s16(); info['maxoi']=r.s16(); info['nplayers']=r.s16()
            info['nconds']=[r.s16() for _ in range(17)]
            nq=r.s16(); info['quals']=[(r.s16(),r.s16()) for _ in range(nq)]
        elif tag==b'ERop':
            info['opflags']=r.s16(); info['nfastloops']=r.s16()
        elif tag==b'ERes':
            r.s32(); r.s32()
        elif tag==b'ERev':
            r.s32(); n=r.s32()
            for _ in range(n):
                gs=r.p; gsz=r.s16()
                g={'nc':r.u8(),'na':r.u8(),'fl':r.u16(),'line':r.s16(),'inh':r.s32(),'inhc':r.s32()}
                g['conds']=[read_event(r,True) for _ in range(g['nc'])]
                g['acts']=[read_event(r,False) for _ in range(g['na'])]
                r.p=gs-gsz
                groups.append(g)
        elif tag==b'<<ER':
            break
        else:
            raise Exception('bad tag %r at %d'%(tag,r.p))
    return info,groups

# ---------------- objects -----------------
def read_anims(d,base):
    r=R(d,base); r.skip(2); n=r.s16(); offs=[r.u16() for _ in range(n)]
    anims={}
    for i,o in enumerate(offs):
        if not o: continue
        ra=R(d,base+o); doffs=[ra.s16() for _ in range(32)]; dirs={}
        for j,do in enumerate(doffs):
            if not do: continue
            rd=R(d,base+o+do)
            dd={'min':rd.s8(),'max':rd.s8(),'rep':rd.s16(),'repf':rd.s16()}
            nf=rd.s16(); dd['frames']=[rd.u16() for _ in range(nf)]
            dirs[j]=dd
        anims[i]=dirs
    return n,anims

def read_moves(d,base):
    r=R(d,base); n=r.s32(); res=[]
    for i in range(n):
        r.p=base+4+i*16; nameoff=r.s32(); mid=r.s32(); dataoff=r.s32(); datalen=r.s32()
        rr=R(d,base+dataoff); ctrl=rr.s16(); typ=rr.s16(); mas=rr.s8(); opt=rr.s8(); rr.skip(2); dirstart=rr.s32()
        res.append({'type':typ,'ctrl':ctrl,'atstart':mas,'opt':opt,'dirstart':dirstart,'dataoff':base+dataoff+12,'len':datalen-12})
    return res

def read_oc(d, off, typ, uni=True):
    r=R(d,off); o={}
    if typ==0:
        r.skip(4); o['obst']=r.s16(); o['colmode']=r.s16(); o['cx']=r.s32(); o['cy']=r.s32()
        o['border']=r.s16(); o['bcolor']=r.color(); o['shape']=r.s16(); ft=r.s16(); o['fill']=ft
        if o['shape']==1: o['lineflags']=r.s16()
        elif ft==1: o['c1']=o['c2']=r.color()
        elif ft==2: o['c1']=r.color(); o['c2']=r.color(); o['gflags']=r.s32()
        elif ft==3: o['img']=r.u16()
        return o
    if typ==1:
        r.skip(4); o['obst']=r.s16(); o['colmode']=r.s16(); o['cx']=r.s32(); o['cy']=r.s32(); o['img']=r.u16(); return o
    base=off; r.skip(4)
    mov=r.u16(); val=r.u16(); r.skip(2); cnt=r.u16(); dat=r.u16(); ext=r.u16()
    o['oeflags']=r.s32(); o['quals']=[r.s16() for _ in range(8)]
    anim=r.u16(); r.skip(2); strs=r.u16(); o['flags2']=r.s16(); o['prefs']=r.s16(); o['ident']=r.s32(); o['bcolor']=r.color()
    fin=r.s32(); fout=r.s32()
    if mov: o['moves']=read_moves(d,base+mov)
    if val:
        rr=R(d,base+val); n=rr.s16(); o['values']=[rr.s32() for _ in range(n)]
        if o['flags2']&128: o['vflags']=rr.s32()
    if strs:
        rr=R(d,base+strs); n=rr.s16(); o['strings']=[rr.str() for _ in range(n)]
    if anim: o['nanim'],o['anims']=read_anims(d,base+anim)
    if cnt:
        rr=R(d,base+cnt); rr.skip(2); o['ctinit']=rr.s32(); o['ctmin']=rr.s32(); o['ctmax']=rr.s32()
    if ext:
        rr=R(d,base+ext); sz=rr.s32(); rr.skip(4); o['extver']=rr.s32(); o['extid']=rr.s32(); o['extpriv']=rr.s32()
        o['extdata']=rr.bytes(sz-20) if sz>20 else b''
    if fin: o['fadein']=base+fin
    if fout: o['fadeout']=base+fout
    if dat:
        rr=R(d,base+dat)
        if typ in (3,4):
            p0=rr.p; rr.skip(4); o['tcx']=rr.s32(); o['tcy']=rr.s32(); n=rr.s32(); offs=[rr.s32() for _ in range(n)]
            o['texts']=[]
            for of in offs:
                rt=R(d,p0+of); o['texts'].append({'font':rt.s16(),'flags':rt.s16(),'color':rt.color(),'text':rt.str()})
        elif typ in (5,6,7):
            rr.skip(4); o['ccx']=rr.s32(); o['ccy']=rr.s32(); o['player']=rr.s16(); dt=rr.s16(); o['dtype']=dt; o['dflags']=rr.s16(); o['font']=rr.s16()
            if dt==1:
                n=rr.s16(); o['cframes']=[rr.u16() for _ in range(n)]
            elif dt in (2,3,4,5):
                o['border']=rr.s16(); o['bcolor']=rr.color(); o['shape']=rr.s16(); ft=rr.s16(); o['fill']=ft
                if o['shape']==1: o['lineflags']=rr.s16()
                elif ft==1: o['c1']=rr.color()
                elif ft==2: o['c1']=rr.color(); o['c2']=rr.color(); o['gflags']=rr.s32()
    return o

def read_ois(d, pos):
    r=R(d,pos); n=r.s32(); ois={}
    for i in range(n):
        o={}
        for cid,fl,sz,p in chunks(r):
            rr=R(d,p)
            if cid==0x4444:
                o['h']=rr.s16()^29; o['type']=rr.s16(); o['flags']=rr.s16(); rr.skip(2); o['ink']=rr.s32(); o['inkp']=rr.s32()
            elif cid==0x4445: o['name']=rr.str()
            elif cid==0x4446: o['off']=p
            elif cid==0x4448:
                o['effidx']=rr.s32(); ne=rr.s32(); o['effdata']=[rr.s32() for _ in range(ne)]
        o['oc']=read_oc(d,o['off'],o['type'])
        ois[o['h']]=o
    return ois
