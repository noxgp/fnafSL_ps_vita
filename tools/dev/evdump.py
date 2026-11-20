import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from ccn import *
import json,sys
N=json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'names.json')))
if len(sys.argv) < 3: sys.exit('usage: evdump.py application.ccn FRAME')
d=open(sys.argv[1],'rb').read()
_p=16
while _p+8<=len(d):
    _c,_f,_s=struct.unpack_from('<HHI',d,_p)
    if _c==0x2229: break
    _p+=8+_s
ois=read_ois(d,_p+8)
def sname(code,kind):
    lo=code&0xffff; lo=lo-65536 if lo>=32768 else lo; hi=code>>16
    nm=N[kind].get(str(code))
    if nm is None and 2<=lo<32: nm=N[kind].get(str(code & -65536))
    if kind=='exp' and lo==0: nm={2:'+',4:'-',6:'*',8:'/',10:'mod',12:'pow',14:'and',16:'or',18:'xor'}.get(hi,'op%d'%hi)
    if nm is None: nm='%s(%d,%d)'%(kind,lo,hi)
    return nm
def oname(oi):
    if oi in ois: return ois[oi]['name']
    return 'oi%d'%oi
def fexp(toks):
    out=[]
    for t in toks:
        if t==('end',0): break
        c=t['code']; nm=sname(c,'exp')
        if 'v' in t: out.append(str(t['v']))
        elif 's' in t: out.append(repr(t['s']))
        elif 'd' in t: out.append(str(t['d']))
        elif 'oi' in t: out.append('%s[%s]%s'%(nm,oname(t['oi']),'#%d'%t['num'] if 'num' in t else ''))
        elif 'num' in t: out.append('%s#%d'%(nm,t['num']))
        else: out.append(nm)
    return ' '.join(out)
def fparam(p):
    q=dict(p); pc=q.pop('pc')
    if 'exp' in q: return 'P%d(cmp%d: %s)'%(pc,q['cmp'],fexp(q['exp']))
    if pc==1: return 'P1(%s)'%oname(q['oi'])
    return 'P%d%s'%(pc,q)
def fev(e,kind):
    o=e['oi']; 
    neg='NOT ' if kind=='cnd' and e['fl2']&1 else ''
    return '%s%s %s %s'%(neg,sname(e['code'],kind), '<'+oname(o)+'>' if o>=0 else '', ' '.join(fparam(p) for p in e['params']))
r=R(d,16); frames=[]
for cid,fl,sz,p in chunks(r):
    if cid==0x3333: frames.append(p)
fi=int(sys.argv[2])
rr=R(d,frames[fi])
for cid,fl,csz,cp in chunks(rr):
    if cid==0x333d:
        info,groups=read_events(R(d,cp),cp+csz)
        for gi,g in enumerate(groups):
            print('--- #%d fl=%x line=%d'%(gi,g['fl'],g['line']))
            for c in g['conds']: print('   C',fev(c,'cnd'))
            for a in g['acts']: print('   A',fev(a,'act'))
