"""floors.py : the game's floor grids and colours, read from the exe: {kind: (w, d, [[(r,g,b)..]..])}"""
import struct,os,re
H=os.path.dirname(os.path.abspath(__file__)); TJ=os.path.join(H,'..','..','tj_data')
def table():
    b=open(os.path.join(TJ,'RESOURCE/GAME.OVL'),'rb').read(); A=lambda a:a-0x8003BD40
    S={}
    for l in range(1,16):
        r=None
        for t in open(os.path.join(TJ,'RESOURCE/LEVELS/LEVEL%d/LEVEL%d.txt'%(l,l)),errors='replace'):
            p=t.split()
            if p[:1]==['room']: r=int(p[1])
            if p[:1]==['size']: S.setdefault(r,set()).add((int(p[1]),int(p[2])))
    o={}; t=0x800660D0
    while struct.unpack_from('<b',b,A(t))[0]>=0 and t<0x8006619C:
        k=b[A(t)]; c=struct.unpack_from('<I',b,A(t+4))[0]
        if k in S:
            w,d=sorted(S[k])[0]; o[k]=(w,d,[[tuple(b[A(0x8006619C+4*b[A(c+(r+1)*w+x)])+i] for i in range(3)) for x in range(w)] for r in range(d)],S[k])
        t+=12
    return o
if __name__=='__main__':
    import collections
    for k,(w,d,g,s) in sorted(table().items()):
        n=collections.Counter(c for r in g for c in r); names={c:chr(65+i) for i,(c,_) in enumerate(n.most_common())}
        print(k,w,'x',d,s if len(s)>1 else '',{names[c]:c for c in names}); print('\n'.join('  '+''.join(names[c] for c in r) for r in g))
