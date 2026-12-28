"""inroom.py : the palettes of the faces that stand in a room itself (not past its doors), by area"""
import facel,numpy as np
from cluts import SH
from floors import table
FL=table()
def inside(kind,p):
    w,d=FL[kind][:2]; return abs(p[:,0]).max()<=w*43.5+(80 if kind==14 else 50) and p[:,2].max()<=d*43.5+60
if __name__=='__main__':
    for k in SH:
        G={}
        for n in SH[k].split():
            for sec,f,cl,tp,p,uv,c in facel.faces(n)[1]:
                if inside(k,p):
                    a=np.linalg.norm(np.cross(p[1]-p[0],p[2]-p[0]).astype(float))/(1 if len(p)==4 else 2); G.setdefault('%04X'%cl,[]).append((n[-2:],a,p))
        print(k,FL[k][0]*43.5,FL[k][1]*43.5)
        for cl,q in sorted(G.items(),key=lambda t:-sum(x[1] for x in t[1])):
            P=np.concatenate([x[2] for x in q]); print('   ',cl,'%dk n%d %s x%d..%d y%d..%d z%d..%d'%(sum(x[1] for x in q)/1000,len(q),'/'.join(sorted({x[0] for x in q})),*[f(P[:,a]) for a in range(3) for f in(np.min,np.max)]))
