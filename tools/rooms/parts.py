"""parts.py NAME.. : a model's pieces by palette: connected faces, their box, mean colour"""
import sys,facel,numpy as np
def parts(n):
    V,F=facel.faces(n); par={}
    def fi(a):
        while par.setdefault(a,a)!=a: a=par[a]
        return a
    for s,f,cl,tp,p,uv,c in F:
        k=[(cl,)+tuple(q) for q in p.tolist()]
        for q in k[1:]: par[fi(q)]=fi(k[0])
    G={}
    for s,f,cl,tp,p,uv,c in F: G.setdefault(fi((cl,)+tuple(p[0].tolist())),[]).append((p,c,cl,s,f))
    return V,F,G
if __name__=='__main__':
    for n in sys.argv[1:]:
        V,F,G=parts(n); print('##',n,len(V),'v',len(F),'f x%d..%d y%d..%d z%d..%d'%tuple(int(f(V[:,a])) for a in range(3) for f in(np.min,np.max)))
        for g in sorted(G.values(),key=lambda g:-len(g))[:22]:
            P=np.concatenate([x[0] for x in g]); print('  %04X n%d x%d..%d y%d..%d z%d..%d %s'%(g[0][2],len(g),*[int(f(P[:,a])) for a in range(3) for f in(np.min,np.max)],tuple(int(v) for v in np.mean([x[1] for x in g],0))))
