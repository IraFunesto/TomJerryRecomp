"""shapes.py : solid shapes for the rooms in high detail. y points down, the front looks at -z."""
import numpy as np, math
MAT=dict(paint=0,woodx=1,woody=2,woodz=3,cloth=4,paper=5,tiles=6,rug=7,brass=8,shade=9,gloss=10,leaf=11,clay=12,brick=13,glow=14,iron=15,woven=16,lawn=17,boards=18,carpet=19,paving=20,glass=21,bark=22,birch=23,wicker=24,bricks=25,water=26,sky=27,hedge=28,wtiles=29,leafy=30,rough=31,fish=32,hide=33,potion=34,wisp=35)
V3=lambda *a:np.array(a,float)
class Model:
    def __init__(s,name,at=(0,0,0)): s.name=name; s.at=V3(*at); s.P=[]; s.N=[]; s.C=[]; s.M=[]; s.keep=[]; s.dark=[]
    def add(s,P,F,mat,col,crease=42,out=None,lit=1.0,N=None):
        """out: None = a closed solid, turned outwards by itself; a direction or 'keep' for a sheet"""
        P=np.array(P,float); F=np.array(F,int); t=P[F]; e=np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0]); l=np.linalg.norm(e,axis=1); ok=l>1e-6; F=F[ok]; e=e[ok]; t=t[ok]
        if out is None:
            c=P.mean(0); fl=(np.einsum('ij,ij->i',t[:,0]-c,np.cross(t[:,1]-c,t[:,2]-c))).sum()<0
        elif isinstance(out,str): fl=False
        else: fl=(e@np.array(out,float)).sum()<0
        if fl: F=F[:,[0,2,1]]; e=-e; t=P[F]
        u=e/np.linalg.norm(e,axis=1)[:,None]
        _,w=np.unique(np.round(P,2),axis=0,return_inverse=True); w=w.ravel()[F].ravel(); o=np.argsort(w,kind='stable'); fo=o//3; ws=w[o]
        st=np.flatnonzero(np.r_[True,ws[1:]!=ws[:-1]]); cnt=np.diff(np.r_[st,len(ws)]); d=np.repeat(cnt,cnt); s0=np.repeat(st,cnt)       # every corner with every face round its point
        i=np.repeat(np.arange(len(ws)),d); j=np.arange(len(i))-np.repeat(np.cumsum(d)-d,d)+np.repeat(s0,d)
        ok=np.einsum('ij,ij->i',u[fo[i]],u[fo[j]])>=math.cos(math.radians(crease)); n=np.zeros((len(ws),3))
        for a_ in range(3): n[:,a_]=np.bincount(i[ok],e[fo[j[ok]],a_],len(ws))
        q=np.zeros_like(n); q[o]=n/np.maximum(np.linalg.norm(n,axis=1),1e-9)[:,None]; n=q.reshape(-1,3,3)
        col=np.array(col,float)
        if col.ndim==2: c=col[F]
        else: c=np.broadcast_to(col,(len(F),3,3)).copy()
        s.P.append(t); s.N.append(n); s.C.append(c); s.M.append(np.full(len(F),MAT[mat])); s.dark.append(np.full(len(F),lit)); return s
    def put(s,o,at=(0,0,0),A=None):
        """another model's shapes, moved (A: 3 rows, its directions; a mirror turns them round)"""
        A=np.eye(3) if A is None else np.array(A,float); fl=np.linalg.det(A)<0
        for P,N,C,M,K in zip(o.P,o.N,o.C,o.M,o.dark):
            P=P@A.T+np.array(at,float); N=N@A.T; N=N/np.maximum(np.linalg.norm(N,axis=2),1e-9)[...,None]
            if fl: P,N,C=P[:,[0,2,1]],N[:,[0,2,1]],C[:,[0,2,1]]
            s.P.append(P); s.N.append(N); s.C.append(C); s.M.append(M); s.dark.append(K)
        return s
    def done(s):
        return [np.concatenate(x) if x else np.zeros((0,3,3)) for x in(s.P,s.N,s.C)]+[np.concatenate(s.M) if s.M else np.zeros(0),np.concatenate(s.dark) if s.dark else np.zeros(0)]
def grid(a,b,wrap=False):
    f=[]
    for i in range(a-1):
        for j in range(b if wrap else b-1): k=(j+1)%b; p,q,r,s=i*b+j,i*b+k,(i+1)*b+j,(i+1)*b+k; f+=[(p,q,r),(q,s,r)]
    return f
def sheet(m,G,mat,col,out='keep',wrap=False,**k): G=np.array(G,float); return m.add(G.reshape(-1,3),grid(G.shape[0],G.shape[1],wrap),mat,col,out=out,**k)
def box(m,lo,hi,mat,col,r=3,n=2,puff=(0,0,0),grid_=(1,1,1),bend=None,**k):
    """a box with round edges; puff: how far its faces swell, like a cushion's; bend: moves the points after"""
    lo,hi=V3(*lo),V3(*hi); c=(lo+hi)/2; h=(hi-lo)/2; r=min(r,h.min()*.999); P=[];F=[]
    for ax in range(3):
        a,b=[(1,2),(2,0),(0,1)][ax]
        def line(q):
            i=h[q]-r; L=[-h[q]+r*(1-math.cos(t*math.pi/2/n*.999))-0 for t in range(n)]; L=[-i-r*math.cos(t*math.pi/2/n) for t in range(n)]; return L+list(np.linspace(-i,i,grid_[q]+1))+[-x for x in L[::-1]]
        A,Bl=line(a),line(b)
        for sg in(-1,1):
            b0=len(P)
            for x in A:
                for y in Bl:
                    p=np.zeros(3); p[ax]=sg*h[ax]; p[a]=x; p[b]=y; q=np.clip(p,-(h-r),h-r); d=p-q
                    # the corner's round: directions, spread evenly
                    g=np.array([math.copysign(math.tan(min(abs(v)/r,1)*math.pi/4),v) if abs(v)>1e-9 else 0 for v in d]); g/=max(np.linalg.norm(g),1e-9); p=q+g*r
                    if any(puff):
                        u=np.clip(p/h,-1,1); w=np.array([(1-u[1]**2)*(1-u[2]**2),(1-u[0]**2)*(1-u[2]**2),(1-u[0]**2)*(1-u[1]**2)]); p=p+np.sign(u)*np.abs(u)**3*w*np.array(puff)
                    P.append(p+c)
            for f in grid(len(A),len(Bl)): F.append(tuple(b0+i for i in(f if sg>0 else f[::-1])))
    P=np.array(P)
    if bend: P=np.array([bend(p) for p in P])
    return m.add(P,F,mat,col,**k)
def lathe(m,prof,at,mat,col,n=28,sx=1,sz=1,**k):
    """prof: (radius, y) from the top down; closed when its ends are at radius 0"""
    G=[[(at[0]+r*sx*math.cos(t),at[1]+y,at[2]+r*sz*math.sin(t)) for t in np.arange(n)*2*math.pi/n] for r,y in prof]; return sheet(m,G,mat,col,out=k.pop('out',None),wrap=True,**k)
def curve(pts,n):
    """a smooth line through the points (Catmull-Rom), any number of columns"""
    p=np.array(pts,float); p=np.vstack([2*p[0]-p[1],p,2*p[-1]-p[-2]]); o=[]
    for t in np.linspace(0,len(pts)-1,n):
        i=min(int(t),len(pts)-2); u=t-i; a,b,c,d=p[i:i+4]; o.append(.5*(2*b+(c-a)*u+(2*a-5*b+4*c-d)*u*u+(3*b-a-3*c+d)*u**3))
    return np.array(o)
def tube(m,path,rad,mat,col,n=10,square=0,cap=True,flat=1,**k):
    """a bar along a line; square: 0 round .. 1 nearly square; flat: thinner across"""
    path=np.array(path,float); rad=np.broadcast_to(np.array(rad,float),(len(path),))
    if len(path)==2:                            # its ends stand in other pieces: corners in the open too, for the light
        l=np.linalg.norm(path[1]-path[0]); e=rad.max()*2.2
        if l>3*e: u=np.array((0,e/l,.5,1-e/l,1)); path=path[0]+(path[1]-path[0])*u[:,None]; rad=rad[0]+(rad[1]-rad[0])*u
    t=np.gradient(path,axis=0); t/=np.linalg.norm(t,axis=1)[:,None]
    up=V3(0,0,1) if abs(t[0][2])<.9 else V3(1,0,0); G=[]
    for i in range(len(path)):
        a=np.cross(up,t[i]); a/=np.linalg.norm(a); b=np.cross(t[i],a); ring=[]
        for q in np.arange(n)*2*math.pi/n+math.pi/n:
            c,s=math.cos(q),math.sin(q)
            if square: e=1/(abs(c)**(2+6*square)+abs(s)**(2+6*square))**(1/(2+6*square)); c*=e; s*=e
            ring.append(path[i]+rad[i]*(a*c+b*s*flat))
        G.append(ring)
    if not cap:
        q=np.array(G); e=np.cross(q[1,0]-q[0,0],q[0,1]-q[0,0])       # (its rings: along, round)
        if e@(q[0,0]-path[0])>0: G=[r[::-1] for r in G]
    if cap: G=[[path[0]]*n]+G+[[path[-1]]*n]
    return sheet(m,G,mat,col,out=None if cap else 'keep',wrap=True,**k)
def ball(m,c,r,mat,col,n=16,**k):
    r=np.broadcast_to(np.array(r,float),(3,)); return sheet(m,[[(c[0]+r[0]*math.sin(a)*math.cos(t),c[1]-r[1]*math.cos(a),c[2]+r[2]*math.sin(a)*math.sin(t)) for t in np.arange(n)*2*math.pi/n] for a in np.linspace(0,math.pi,n//2+1)],mat,col,out=None,wrap=True,**k)
def slab(m,poly,z0,z1,mat,col,bev=2,axis='z',seg=3,**k):
    """a flat piece cut to a line that never turns inwards; its edge is round. axis: across which it is thick"""
    p=np.array(poly,float); c=p.mean(0); G=[]
    def lay(z,ins):
        q=[]; n=len(p)
        for i in range(n):
            a=p[i]-p[i-1]; b=p[(i+1)%n]-p[i]; na=V3(a[1],-a[0],0)[:2]/max(np.linalg.norm(a),1e-9); nb=V3(b[1],-b[0],0)[:2]/max(np.linalg.norm(b),1e-9); s=na+nb; s/=max(np.linalg.norm(s),1e-9); s*=np.sign(s@(p[i]-c)) or 1; q.append(p[i]-s*ins/max(.5,abs(s@na)))
        return [{'z':(x,y,z),'y':(x,z,y),'x':(z,x,y)}[axis] for x,y in q]
    mid=lambda z:[{'z':(c[0],c[1],z),'y':(c[0],z,c[1]),'x':(z,c[0],c[1])}[axis]]*len(p)
    A=[(1-math.sin(t),1-math.cos(t)) for t in np.linspace(0,math.pi/2,seg+1)]
    G=[mid(z0)]+[lay(z0+bev*(1-math.sin(t)) if 0 else z0+bev*(1-math.cos(t)),bev*(1-math.sin(t))) for t in np.linspace(0,math.pi/2,seg+1)]+[lay(z1-bev*(1-math.cos(t)),bev*(1-math.sin(t))) for t in np.linspace(math.pi/2,0,seg+1)]+[mid(z1)]
    return sheet(m,G,mat,col,out=None,wrap=True,**k)

def turn(a,ax='y'):
    """the directions of a model turned by a degrees"""
    c,s=math.cos(math.radians(a)),math.sin(math.radians(a)); return {'y':[[c,0,s],[0,1,0],[-s,0,c]],'x':[[1,0,0],[0,c,-s],[0,s,c]],'z':[[c,-s,0],[s,c,0],[0,0,1]]}[ax]
def turned(*a):
    A=np.eye(3)
    for q,ax in a: A=np.array(turn(q,ax))@A
    return A
