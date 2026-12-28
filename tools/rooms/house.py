"""house.py [KIND..] : the rooms in high detail -> OUT/<NAME>.TJR (OUT: work/ROOMS, or $OUT)
Shapes of our own on the places and sizes of the game's pieces: the walls from relief.py, the furniture from furn_*.py."""
import sys,os,struct,subprocess
H=os.path.dirname(os.path.abspath(__file__)); os.chdir(H); sys.path.insert(0,H); sys.path.insert(0,H+'/../levels')
import facel,look,inroom,s3dlib,frames
from cluts import SH
from floors import table
from shapes import *; from shells import *; from relief import W,ALWAYS,OWN; import extras
NAMES='HALL KITCHEN LIVING DINING LAUNDRY GAMES STUDY GARDEN ALLEY CELLAR LANDING BEDROOM NURSERY BATHROOM ATTIC'.split()
OUT=os.environ.get('OUT','work/ROOMS'); BIN=os.environ.get('LIGHT','work/light2.exe'); TMP=os.environ.get('TEMP','.').replace('\\','/')
MASK=(1<<64)-1
def sig(b,h):
    for i in range(0,len(b)-7,8): h=((h^int.from_bytes(b[i:i+8],'little'))*0x9E3779B97F4A7C15)&MASK; h^=h>>29
    return (h^h>>32)&0xffffffff
def key(name):
    """as fine_of in plugins/tomjerry_rooms.h"""
    b=frames.data(name); mv=set(frames.frms(b)[1]); w=lambda a:struct.unpack_from('<I',b,a)[0]; n=lambda a:struct.unpack_from('<h',b,a+4)[0]
    v=w(4); h=sig(b[v+8:v+8+8*n(v)],0x544A)
    for s in range(4):
        a=w(12+4*s); z=20 if s&1 else 16; at=0
        for f in sorted(f for q,f in mv if q==s)+[n(a)]: h=sig(b[a+8+z*at:a+8+z*f],h); at=f+1
    return h
def shell(name,kind):
    m=Model(name); m.sheet=True; V,F=facel.faces(name); F=[f for f in F]; done=set(); m.keep=[]
    ex=extras.SHELL.get(kind)
    if ex: done=ex(m,F,name) or set()
    edges([x[4] for x in F])
    for sec,f,cl,tp,p,uv,c in F:
        if (sec,f) in done: continue
        t=OWN.get((kind,cl)) or W.get(cl) if inroom.inside(kind,p) or cl in ALWAYS.get(kind,()) else None
        if not t: m.keep.append((sec|(256 if inroom.inside(kind,p) else 0),f)); continue
        lay(m,t,p,uv,.90 if kind in(7,8) else .94)
    return m
FLOOR={0:('boards',None),1:('tiles',None),2:('tiles',None),3:('carpet',None),4:('tiles',None),5:('carpet',None),6:('carpet',None),7:('lawn',None),8:('paving',None),9:('paving',None),10:('boards',None),11:('carpet',None),12:('carpet',None),13:('tiles',None),14:('boards',None)}
def floor(kind):
    w,d,g,_=FL[kind]; m=Model('floor'); mat=FLOOR[kind][0]; K=4; G=np.array(g,float)
    if kind in(7,8):                    # grass: the shade's edges soft, the squares gone
        gr=(G[...,1]>G[...,0]+60)&(G[...,1]>90); dk=gr&(G[...,1]<160); C=np.where(gr[...,None],np.where(dk[...,None],(76,136,52) if kind==8 else (56,108,44),(86,152,58)),(182,166,140)).astype(float)
    elif mat=='boards': C=G*0+G.reshape(-1,3).mean(0)*(1.08,1.02,.95)
    else:
        C=G*.93; lu=C.sum(2); hu=C/lu[...,None]
        for r in range(d):
            for c in range(w):              # a square darker than its like is the old picture's shadow
                like=np.abs(hu-hu[r,c]).sum(2)<.13; me=np.median(lu[like])
                if lu[r,c]<me*.86: C[r,c]*=me/lu[r,c]
    def at(x,z,r,c):
        if kind!=7: return C[r,c]
        x,z=x/87+w/2-.5,z/87+d/2-.5; x0,z0=int(math.floor(x)),int(math.floor(z)); a,b=x-x0,z-z0; q=lambda i,j:C[min(d-1,max(0,j)),min(w-1,max(0,i))]; return (q(x0,z0)*(1-a)+q(x0+1,z0)*a)*(1-b)+(q(x0,z0+1)*(1-a)+q(x0+1,z0+1)*a)*b
    P=[];Co=[];Ma=[]; N=(.5*(w&1),-1.,.5*(d&1))
    for r in range(d):
        for c in range(w):
            x0,z0=(c-w/2)*87,(r-d/2)*87; e=9 if kind==14 else 24; X=np.linspace(x0-(e if c==0 else 0),x0+87+(e if c==w-1 else 0),K+1); Z=np.linspace(z0-(12 if r==0 else 0),z0+87+(24 if r==d-1 else 0),K+1)     # (on under the walls: through a doorway the floor lies 3 lower)
            q=g[r][c]
            ma='lawn' if kind in(7,8) and q[1]>q[0]+60 and q[1]>90 else 'boards' if kind in(3,6) and q[1]>110 and q[0]<200 else mat
            for i in range(K):
                for j in range(K):
                    a,b,e,f=(X[i],0,Z[j]),(X[i+1],0,Z[j]),(X[i],0,Z[j+1]),(X[i+1],0,Z[j+1]); k=[at(v[0],v[2],r,c) for v in(a,b,e,f)]
                    for t in((0,2,1),(1,2,3)) if 0 else ((0,1,2),(1,3,2)): P.append([(a,b,e,f)[x] for x in t]); Co.append([k[x] for x in t]); Ma.append(MAT[ma])
    P=np.array(P,float); m.P=[P]; m.N=[np.broadcast_to(np.array(N),P.shape).copy()]; m.C=[np.array(Co,float)]; m.M=[np.array(Ma)]; m.dark=[np.full(len(P),1.)]
    if np.cross(P[0,1]-P[0,0],P[0,2]-P[0,0])[1]>0: m.P=[P[:,[0,2,1]]]; m.C=[m.C[0][:,[0,2,1]]]
    m.keep=[]; return m
FL=table()
# the light from everywhere, the daylight, where it comes from
ENV=dict(room=((.56,.58,.62),(.50,.485,.455),(-.42,-.72,-.58)),out=((.60,.62,.68),(.66,.63,.56),(-.50,-.78,-.42)),low=((.50,.50,.53),(.40,.38,.35),(-.30,-.78,-.50)),thing=((.78,.79,.82),(.16,.155,.14),(-.30,-.85,-.40)))
LAMPS={2:[(217,-365,245,.62,.47,.24,260,26),(217,-300,245,.50,.37,.18,240,20),(-160,-70,262,1.05,.48,.13,190,40)],9:[(-300,-330,-60,.40,.32,.20,320,20),(-418,-150,90,.30,.12,.04,140,20)],
 11:[(-124,-190,190,.42,.33,.18,170,16),(728,-190,190,.42,.33,.18,170,16)],14:[(0,-200,380,.35,.37,.42,300,40)]}
def order(d):
    """neighbours in space next to each other: the card is given runs of them"""
    c=d[0].mean(1); q=((c-c.min(0))/max(1,(c.max(0)-c.min(0)).max())*63).astype(int); k=np.zeros(len(q),int)
    for b in range(6):
        for a in range(3): k|=((q[:,a]>>b)&1)<<(3*b+a)
    o=np.argsort(k,kind='stable'); return [x[o] for x in d]
def lined(D,around):
    """a second face behind what is seen from its wrong side: the inside of a bowl, the back of a sheet (nothing would be drawn there)"""
    import tempfile; f,t=tempfile.mkstemp(); os.write(f,D[0].astype('<f4').tobytes()); os.close(f); subprocess.check_call([BIN.replace('light2','backs'),t,t+'o',str(int(around))]); k=np.fromfile(t+'o',np.uint8)>0; os.remove(t); os.remove(t+'o')
    k&=~np.isin(D[3],[MAT['glow'],MAT['sky']]); r=[0,2,1]; return [np.concatenate(x) for x in((D[0],D[0][k][:,r]),(D[1],-D[1][k][:,r]),(D[2],D[2][k][:,r]*.93),(D[3],D[3][k]),(D[4],D[4][k]))]
def place(P,N,at,a):
    A=np.array(turn(a)); return P@A.T+np.array(at,float),N@A.T
def bake(rec,occ,env,lamps):
    """rec: [(P,N)] in the room; occ: triangles there"""
    import tempfile; qs=np.concatenate([np.concatenate([P.reshape(-1,3),N.reshape(-1,3)],1) for P,N in rec]); u,inv=np.unique(np.round(qs,2).astype(np.float32),axis=0,return_inverse=True)
    f,t=tempfile.mkstemp(); os.write(f,struct.pack('<3I',len(occ),len(u),len(lamps))+np.array(sum(env,()),'<f4').tobytes()+np.array(lamps,'<f4').tobytes()+occ.astype('<f4').tobytes()+u.astype('<f4').tobytes()); os.close(f)
    subprocess.check_call([BIN,t,t+'o']); L=np.fromfile(t+'o','<f4').reshape(-1,3); os.remove(t); os.remove(t+'o'); inv=inv.ravel(); tri=inv.reshape(-1,3); o=[];a=0
    for _ in range(4):                      # corners inside other things take the light of the corners beside them
        bad=L[:,0]<0
        if not bad.any(): break
        S=np.zeros_like(L); n=np.zeros(len(L)); v=L[tri]; g=(v[:,:,0]>=0); t=(v*g[:,:,None]).sum(1); c=g.sum(1)
        for k in range(3): np.add.at(S,tri[:,k],t); np.add.at(n,tri[:,k],c)
        w=bad&(n>0); L[w]=S[w]/n[w,None]
    L[L[:,0]<0]=.45; L=L[inv]
    for P,N in rec: o.append(L[a:a+3*len(P)].reshape(-1,3,3)); a+=3*len(P)
    return o
def pack(m,D,L,k,fl=0):
    P,N,C,M,K=D; n=len(P); q=np.zeros((3*n,16),np.uint8); L=np.where((K<0)[:,None,None],.80,L*np.abs(K)[:,None,None])
    r=P.reshape(-1,3)
    if np.abs(r).max()>2047: print('!! too far',m.name,np.abs(r).max())
    q[:,:6]=np.round(r*16).clip(-32767,32767).astype('<i2').view(np.uint8).reshape(-1,6); q[:,6:9]=np.round(N.reshape(-1,3)*127).clip(-127,127).astype(np.int8).view(np.uint8); q[:,9]=np.repeat(M,3); q[:,10:13]=C.reshape(-1,3).clip(0,255); q[:,13:16]=(L.reshape(-1,3)*128).round().clip(0,255)
    return struct.pack('<I2HI',k,len(m.keep),fl,n)+b''.join(struct.pack('<2H',*x) for x in m.keep)+q.tobytes()
SHADE=[MAT[x] for x in('shade','glow','sky','wisp')]
def build(kind,only=None):
    import furn; SHELLS=SH.get(kind,'living01').split(); fl=floor(kind); Df=order(fl.done()); furn_={}; out=[]; tot=0; pics={}
    def piece(n):
        if n not in furn_: f=furn.FURN.get(n); m=f() if f else None; furn_[n]=(m,order(lined(m.done(),0))) if m else None
        return furn_[n]
    moved=set(); lev={}
    for l in range(1,16):
        for o in look.room(kind,l): lev.setdefault(o[0],l)
    for i,sh in enumerate(SHELLS):
        if only and sh not in only: continue
        m=shell(sh,kind) if kind!=2 else furn.living_shell(); D=order(m.done()); put=[(n,(x,y,z),a) for n,x,y,z,a in look.room(kind,lev[sh]) if n!=sh]; new=[]
        if i==0 or only:
            for l in range(1,16): new+=[(n,(x,y,z),a) for n,x,y,z,a in look.room(kind,l) if n!=sh and n not in SHELLS and not any(q[0]==n for q in new) and piece(n)]
        occ=[D[0][D[4]>=0]]+[place(piece(n)[1][0][~np.isin(piece(n)[1][3],SHADE)],piece(n)[1][0]*0+1,at,a)[0] if 0 else place(piece(n)[1][0][~np.isin(piece(n)[1][3],SHADE)],np.zeros((1,3)),at,a)[0] for n,at,a in put if piece(n)]
        rec=[(D[0],D[1])]+([(Df[0],np.broadcast_to(np.array([0,-1.,0]),Df[0].shape))] if i==0 or only else [])+[place(piece(n)[1][0],piece(n)[1][1],at,a) for n,at,a in new]
        L=bake(rec,np.concatenate(occ),ENV['out' if kind in(7,8) else 'low' if kind in(9,14) else 'room'],LAMPS.get(kind,[]))
        out.append(pack(m,D,L[0],key(sh))); tot+=len(D[0]); msg='%s %d'%(sh,len(D[0])); pics[sh]=[(D,L[0],(0,0,0),0)]
        if i==0 or only:
            out.append(pack(fl,Df,L[1],FL[kind][0]<<16|FL[kind][1],0x8000|kind)); tot+=len(Df[0]); msg+=' floor %d'%len(Df[0]); pics['floor']=(Df,L[1],(0,0,0),0)
            for (n,at,a),l in zip(new,L[2:]): mm,d=piece(n); out.append(pack(mm,d,l,key(n))); out+=[] if key(n) in moved else moving(n); moved.add(key(n)); tot+=len(d[0]); msg+=' %s %d'%(n,len(d[0])); pics[n]=(d,l)
        pics[sh]+=[pics['floor']]+[pics[n]+(at,a) for n,at,a in put if n in pics]
        print(kind,msg,flush=True)
    if not only: open(OUT+'/'+NAMES[kind]+'.TJR','wb').write(b'TJR2'+struct.pack('<I',len(out))+b''.join(out))
    print(NAMES[kind],tot,'triangles',flush=True); return pics
def see(items,eye,yaw,pitch,f,W_=1200,H_=560):
    """a picture of baked pieces, without the game"""
    import tempfile; from PIL import Image; P=[];Q=[]
    for (p,n,c,m,k),l,at,a in items:
        P.append(place(p,n,at,a)[0]); l=np.where((k<0)[:,None,None],.8,l); q=np.power(np.maximum(l,0),.56)*1.13*c/255; q=np.where(np.isin(m,SHADE)[:,None,None],c/255,q); Q.append(q)
    P=np.concatenate(P); Q=np.concatenate(Q); f_,t=tempfile.mkstemp(); os.write(f_,struct.pack('<I6f',len(P),*eye,math.radians(yaw),math.radians(pitch),f)+P.astype('<f4').tobytes()+Q.astype('<f4').tobytes()); os.close(f_)
    subprocess.check_call([BIN.replace('light2','see'),t,t+'p',str(W_),str(H_)]); im=Image.open(t+'p').convert('RGB'); im.load(); os.remove(t); os.remove(t+'p'); return im
def moving(name):
    """what moves in it, a piece for each frame (0x4000 | frame; the same key)"""
    import moves; f=moves.MOVE.get(name); o=[]
    for k in range(frames.frms(frames.data(name))[0] if f else 0):
        m=f(k); D=order(lined(m.done(),1)); q=moves.LIGHT.get(name,.8); o.append(pack(m,D,q+(1-q)*.35*np.clip(-D[1][...,1:2]*.7-D[1][...,2:3]*.7,-1,1)*np.ones(3),key(name),0x4000|k))
    return o
def build_things():
    """the thrown things, the traps and the pieces that change (CONGAME.BIN), each in a light of its own: they are never in one place"""
    import things,furn,glob; from concurrent.futures import ThreadPoolExecutor; known={}; todo={}
    for f in glob.glob(s3dlib.G+'*.S3D'):
        n=os.path.basename(f)[:-4].lower()
        if n in furn.FURN: known[key(n)]=n; V=s3dlib.load(n)[0]; todo[V.tobytes()]=n
    J=[]
    for f in sorted(glob.glob(s3dlib.CON+'C*.S3D')):
        n=os.path.basename(f)[:-4]; k=key(n)
        if k in known: continue
        try: V=s3dlib.load(n)[0]
        except Exception: continue
        if n in things.T: J.append((n,things.T[n],k))
        elif V.tobytes() in todo: J.append((n,furn.FURN[todo[V.tobytes()]],k))
    def one(j):
        m=j[1](); D=order(lined(m.done(),1)); return pack(m,D,bake([(D[0],D[1])],D[0],ENV['thing'],[])[0],j[2]),len(D[0])
    with ThreadPoolExecutor(6) as e: o=list(e.map(one,J))
    mv=sum((moving(j[0]) for j in J),[])
    import moves
    for n in range(1,41): m=moves.band(n); D=order(m.done()); mv.append(pack(m,D,bake([(D[0],D[1])],D[0],ENV['thing'],[])[0],n,0x2000))
    open(OUT+'/THINGS.TJR','wb').write(b'TJR2'+struct.pack('<I',len(o)+len(mv))+b''.join(x for x,_ in o)+b''.join(mv)); print('THINGS',len(o),sum(n for _,n in o),'triangles',' '.join(j[0] for j in J if j[0] not in things.T))
if __name__=='__main__':
    if sys.argv[1:]==['things']: build_things(); sys.exit()
    K=[int(x) for x in sys.argv[1:]] or range(15); from PIL import Image
    for k in K:
        p=build(k)
        for s in SH.get(k,'living01').split():
            w,d=FL[k][:2]; see(p[s],(0,-330,-d*43.5-620),0,8,1200*(d*43.5+620-100)/(w*87+260),1600,520).save('work/pecos/h_%s.png'%s)
