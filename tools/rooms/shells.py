"""shells.py : a room's walls in high detail, made from the game's own faces: what a palette's picture shows (boards,
panels, skirting, bricks) is written once as a relief over the picture's texels, and laid on every face that has it."""
import math,numpy as np
from shapes import *
class T:
    """a relief: R (u0,v0,u1,v1, height, bevel in texels, colour, material); holes; lines u/v -> height; polygons; things"""
    def __init__(s,mat,col,*R,pu=(),pv=(),holes=(),poly=(),things=(),back=True,step=26,fit=None,rails=()):
        s.mat=mat; s.col=col; s.R=[tuple(r)+(None,)*(8-len(r)) for r in R]; s.pu=pu; s.pv=pv; s.holes=holes; s.poly=poly; s.things=things; s.back=back; s.step=step; s.fit=fit; s.rails=rails
        U=[];Q=[]
        for u0,v0,u1,v1,h,b,_,_ in s.R: b=b or .01; U+=[u0,u0+b,u1-b,u1]; Q+=[v0,v0+b,v1-b,v1]
        for u0,v0,u1,v1,h,b in rails: U+=[u0,u0+b,u1-b,u1]; Q+=[v0,v0+b,v1-b,v1]
        U+=[p[0] for p in pu]; Q+=[p[0] for p in pv]
        for u0,v0,u1,v1 in holes: U+=[u0,u1]; Q+=[v0,v1]
        s.U=U; s.V=Q
    def h(s,u,v):
        o=np.zeros(np.broadcast(u,v).shape)
        for u0,v0,u1,v1,h,b,_,_ in s.R:
            if h: o+=h*np.clip(np.minimum(np.minimum(u-u0,u1-u),np.minimum(v-v0,v1-v))/(b or .01),0,1)
        if len(s.pu): o+=np.interp(u,*zip(*s.pu))
        if len(s.pv): o+=np.interp(v,*zip(*s.pv))
        for u0,v0,u1,v1,h,b in s.rails: r=np.clip(np.minimum(np.minimum(u-u0,u1-u),np.minimum(v-v0,v1-v))/b,0,1); o=np.where(r>0,np.maximum(o,-1+(h+1)*r),o)     # over the grooves
        return o
    def look(s,u,v):
        m,c=s.mat,s.col
        for u0,v0,u1,v1,h,b,col,mat in s.R:
            if u0<=u<=u1 and v0<=v<=v1: c=col or c; m=mat or m
        return m,c
def clip(P,a,k,sg):
    """a polygon (rows: u, v) cut by coordinate a >= k (sg 1) or <= k (-1)"""
    o=[]; n=len(P)
    for i in range(n):
        p,q=P[i],P[(i+1)%n]; x,y=(p[a]-k)*sg,(q[a]-k)*sg
        if x>=0: o.append(p)
        if (x>=0)!=(y>=0): t=x/(x-y); o.append(p+(q-p)*t)
    return o
def frame(uv,p):
    """texels -> place: the map of a triangle, or None when the picture is a line on it"""
    A=np.c_[uv[:3],np.ones(3)]
    if abs(np.linalg.det(A))<1.5: return None
    return np.linalg.solve(A,p[:3])         # 3x3: (u,v,1) @ M
EDGE=[]
def edges(faces):
    """a room's faces as triangles, to know what is beyond the sides of each"""
    T_=[np.array(p,float)[list(t)] for p in faces for t in((0,1,2),(1,3,2))[:len(p)-2]]; T_=np.array(T_).reshape(-1,3,3); n=np.cross(T_[:,1]-T_[:,0],T_[:,2]-T_[:,0]); l=np.linalg.norm(n,axis=1); k=l>1e-2; EDGE[:]=[T_[k],n[k]/l[k,None]]
def wider(a,b,n,g):
    """how much further than its side a..b the ground of a face goes: under the next one, unless that turns away from us"""
    if not EDGE: return 1.6
    T_,N_=EDGE; r=1.6
    for t in(.5,.12,.88):
        q=a+(b-a)*t; d=np.einsum('ij,ij->i',q-T_[:,0],N_); s=np.min([np.einsum('ij,ij->i',np.cross(T_[:,(i+1)%3]-T_[:,i],q-T_[:,i]),N_)/np.maximum(np.linalg.norm(T_[:,(i+1)%3]-T_[:,i],axis=1),1e-6) for i in range(3)],0)
        for k in np.flatnonzero((np.abs(d)<2)&(s>-2)&(np.abs(N_@n)<.995)):
            if ((T_[k]-a)@n).max()>1.5: r=max(r,g+4)          # it comes forward: a corner of the room
            else: return 0.
    return r
def lay(m,t,p,uv,k=1.0,depth=0.0,q=None):
    """relief t on one face: p its corners (3 or 4, the game's order), uv its texels"""
    p=np.array(p,float); q=np.array([(x&255,x>>8) for x in uv],float) if q is None else np.array(q,float); n=np.cross(p[1]-p[0],p[2]-p[0]); l=np.linalg.norm(n)
    if l<1e-3: return
    n/=l
    if t.fit and np.ptp(q[:,1])>4: q[:,1]=t.fit[0]+(q[:,1]-q[:,1].min())/np.ptp(q[:,1])*(t.fit[1]-t.fit[0])
    if len(p)==4:
        o=[0,1,3,2]
        if np.abs(p[0]+p[3]-p[1]-p[2]).max()>3 or np.abs(q[0]+q[3]-q[1]-q[2]).max()>2.1:
            lay(m,t,p[:3],0,k,depth,q[:3]); lay(m,t,p[[1,3,2]],0,k,depth,q[[1,3,2]]); return
        if frame(q,p) is not None and np.abs(q[0]+q[3]-q[1]-q[2]).max()>.01: q[3]=q[1]+q[2]-q[0]
        P,Q=p[o],q[o]
    else: P,Q=p,q
    M=frame(q,p)
    q0=q
    if M is None:                           # one colour, by its own measures
        a=p[1]-p[0]; L=np.linalg.norm(a); a/=L; b=np.cross(n,a); q=np.c_[(p-p[0])@a,(p-p[0])@b]/8; Q=q[[0,1,3,2]] if len(p)==4 else q; M=frame(q,p)
        if M is None: return
        c=t.look(*q0.mean(0)); t=T(c[0],c[1])
    su,sv=np.linalg.norm(M[0]),np.linalg.norm(M[1])
    def cuts(a,own,s):
        lo,hi=Q[:,a].min(),Q[:,a].max(); c=sorted({lo,hi}|{round(x,3) for x in own if lo+.02<x<hi-.02}); o=[c[0]]
        for x,y in zip(c,c[1:]):
            g=max(1,int(math.ceil((y-x)*s/t.step-.15))); o+=[x+(y-x)*i/g for i in range(1,g+1)]
        return np.array(o)
    U,V=cuts(0,t.U,su),cuts(1,t.V,sv); G=t.h(U[:,None],V[None,:])
    ax=lambda d:'woodxwoodywoodz'[5*int(np.argmax(np.abs(d))):][:5]; W_={'woodx':ax(M[0]),'woody':ax(M[1])}     # the grain along the texture's u or v, wherever that goes in the room
    if t.back:                              # (a little wider than the face: no gap where two of them meet)
        g_=-min(0,float(G.min()))+1.6; Qb=[]; e_=[]; w_=1 if sum(Q[a][0]*Q[(a+1)%len(Q)][1]-Q[a][1]*Q[(a+1)%len(Q)][0] for a in range(len(Q)))>0 else -1
        for a in range(len(Q)):
            a_,b_=Q[a],Q[(a+1)%len(Q)]; r_=wider(P[a],P[(a+1)%len(P)],n,g_); no=np.array([(b_-a_)[1],-(b_-a_)[0]])*w_; no=no/max(np.linalg.norm(no),1e-9); e_.append((a_+no*r_/max(1e-6,np.linalg.norm(no[0]*M[0]+no[1]*M[1])),b_-a_))
        for a in range(len(Q)):                 # where the two moved sides meet
            (p_,d_),(q_,f_)=e_[a-1],e_[a]; de=d_[0]*f_[1]-d_[1]*f_[0]; Qb.append(p_+d_*(((q_-p_)[0]*f_[1]-(q_-p_)[1]*f_[0])/de) if abs(de)>1e-6*np.linalg.norm(d_)*np.linalg.norm(f_) else q_)
        Qb=np.array(Qb)
        lim=np.ptp(Q,axis=0).max()*.5+40/max(1e-6,min(su,sv)); Qb=np.clip(Qb,Q.min(0)-(g_+6)/np.array([su,sv]),Q.max(0)+(g_+6)/np.array([su,sv])) if su>1e-6 and sv>1e-6 else Qb
        face(m,Qb,M,n,min(0,float(G.min()))-1.6+depth,W_.get(t.mat,t.mat),np.array(t.col,float)*k,lit=-1.,low=0. if P[:,1].max()<2 else None)
    X=U[:,None,None]*M[0]+V[None,:,None]*M[1]+M[2]+(G[...,None]+depth)*n*1.0
    s=np.sign(np.dot(np.cross(M[0],M[1]),n)) or 1; Pt=[];F=[];Co=[];Ma=[]
    # which cells lie wholly in the face
    e=[(Q[i],Q[(i+1)%len(Q)]) for i in range(len(Q))]; ar=sum(a[0]*b[1]-a[1]*b[0] for a,b in e); w=1 if ar>0 else -1
    ins=np.ones((len(U),len(V)),bool); 
    for a,b in e: ins&=((b[0]-a[0])*(V[None,:]-a[1])-(b[1]-a[1])*(U[:,None]-a[0]))*w>=-1e-3*max(1,np.abs(b-a).max())
    for i in range(len(U)-1):
        for j in range(len(V)-1):
            uc,vc=(U[i]+U[i+1])/2,(V[j]+V[j+1])/2
            if any(a<uc<c and b<vc<d for a,b,c,d in t.holes): continue
            mat,col=t.look(uc,vc); mat=W_.get(mat,mat); I=ins[i:i+2,j:j+2]
            if I.all(): pg=[X[i,j],X[i+1,j],X[i+1,j+1],X[i,j+1]]; hc=float(t.h(np.array(uc),np.array(vc))); d1=abs((G[i,j]+G[i+1,j+1])/2-hc); d2=abs((G[i+1,j]+G[i,j+1])/2-hc); tr=[(0,1,2),(0,2,3)] if d1<=d2 else [(0,1,3),(1,2,3)]
            else:
                c=list(Q)
                for a,k_,sg in((0,U[i],1),(0,U[i+1],-1),(1,V[j],1),(1,V[j+1],-1)):
                    c=clip(c,a,k_,sg)
                    if len(c)<3: break
                if len(c)<3: continue
                c=np.array(c); r=sum(c[a][0]*c[(a+1)%len(c)][1]-c[a][1]*c[(a+1)%len(c)][0] for a in range(len(c)))
                if abs(r)<1e-3: continue
                if r<0: c=c[::-1]
                hh=t.h(c[:,0],c[:,1]); pg=[u*M[0]+v*M[1]+M[2]+(h+depth)*n for (u,v),h in zip(c,hh)]; tr=[(0,a,a+1) for a in range(1,len(c)-1)]
            for a in tr: Pt.append([pg[x] for x in(a if s>0 else a[::-1])]); Co.append(col); Ma.append(MAT[mat])
    emit(m,Pt,np.array(Co,float)*k,Ma)
    for pts,h,col,mat in t.poly:
        c=[np.array(x,float) for x in pts]
        for i,(a,b) in enumerate(e):           # inside every side of the face
            nx=np.array([-(b-a)[1],(b-a)[0]])*w; c=[np.array([*x,(x-a)@nx]) for x in c]; c=[x[:2] for x in clip(c,2,0,1)] if len(c)>2 else []
        if len(c)>2: face(m,np.array(c),M,n,h+depth,W_.get(mat,mat),np.array(col,float)*k,part=24)
    for u0,v0,u1,v1,h,c,band in getattr(t,'books',()):
        a,b=max(u0,Q[:,0].min()),min(u1,Q[:,0].max()); vc=(v0+v1)/2; uc=(a+b)/2
        if b-a<.7 or not all(((b_[0]-a_[0])*(vc-a_[1])-(b_[1]-a_[1])*(uc-a_[0]))*w>=0 for a_,b_ in e): continue
        at=lambda u,v,z:u*M[0]+v*M[1]+M[2]+n*(z+depth); S=[(a,0),(a,h*.78),(a+(b-a)*.22,h),(b-(b-a)*.22,h),(b,h*.78),(b,0)]; c=np.array(c,float)*k
        sheet(m,[[at(u,v,z) for u,z in S] for v in(v0,v1)],'cloth',c,out='keep' if 0 else tuple(n)); sheet(m,[[at(u,v0,z) for u,z in S[1:5]],[at(a,v0,0),at(a+(b-a)*.3,v0,0),at(b-(b-a)*.3,v0,0),at(b,v0,0)]],'cloth',c*.9,out=tuple(-M[1]))
        if band: [sheet(m,[[at(u,v,z+.5) for u,z in S[1:5]] for v in(v_,v_+.7)],'brass',(214,180,110),out=tuple(n)) for v_ in(v0+1.6,v1-3)]
    for u,v,fn in t.things:
        x=np.array([u+.013,v+.017])
        if all(((b[0]-a[0])*(x[1]-a[1])-(b[1]-a[1])*(x[0]-a[0]))*w>0 for a,b in e):
            o=Model('t'); fn(o); m.put(o,x[0]*M[0]+x[1]*M[1]+M[2]+n*(float(t.h(x[0],x[1]))+depth),np.array([M[0]/su,M[1]/sv,-n]).T)
def emit(m,Pt,Co,Ma,lit=1.):
    if not Pt: return
    P=np.array(Pt); e=np.cross(P[:,1]-P[:,0],P[:,2]-P[:,0]); l=np.linalg.norm(e,axis=1); ok=l>1e-4; P,e,l=P[ok],e[ok],l[ok]
    m.P.append(P); m.N.append(np.repeat((e/l[:,None])[:,None],3,1)); m.C.append(np.repeat(np.array(Co,float)[ok][:,None],3,1)); m.M.append(np.array(Ma)[ok]); m.dark.append(np.full(len(P),lit))
def face(m,Q,M,n,h,mat,col,lit=1.,part=None,low=None):
    s=np.sign(np.dot(np.cross(M[0],M[1]),n)); r=sum(Q[a][0]*Q[(a+1)%len(Q)][1]-Q[a][1]*Q[(a+1)%len(Q)][0] for a in range(len(Q)))
    if r*s<0: Q=Q[::-1]
    P=[u*M[0]+v*M[1]+M[2]+h*n for u,v in Q]
    if low is not None: P=[np.array((x[0],min(x[1],low),x[2])) for x in P]         # (not down through the floor)
    tr=[[P[0],P[a],P[a+1]] for a in range(1,len(P)-1)]
    while part:                                 # its longest sides cut in half
        o=[];go=0
        for t in tr:
            L=[np.linalg.norm(t[(i+1)%3]-t[i]) for i in range(3)]; i=int(np.argmax(L))
            if L[i]>part*1.5: a,b,c=t[i],t[(i+1)%3],t[(i+2)%3]; h_=(a+b)/2; o+=[[a,h_,c],[h_,b,c]]; go=1
            else: o.append(t)
        tr=o
        if not go: break
    emit(m,tr,[col]*len(tr),[MAT[mat]]*len(tr),lit)
