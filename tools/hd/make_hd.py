"""The high-definition texture pack, made from the player's own disc files.

    python make_hd.py MODEL.pth [--uses FILE.bin ...] [--faces FILE.bin]

MODEL: a 4x upscaling network, 4x_PixelPerfectV4 is the one that keeps these drawings (spandrel reads it; chaiNNer's Python has all that
is needed). tj_data (the disc as files) -> tj_data/HD, which the game reads when
it starts. --uses: what PSX_HD_DUMP=FILE wrote down in a game (costumes and
whatever else is painted at run time). --faces: tools/res/icon_hd.c's output.
--no-tiny leaves out the imported Tiny Toon pictures; --out: another folder.

Every rectangle of a texture page is one region: where it is, a hash of its
texels and of its palette, and where its picture is in the atlas. The layers are
BC7 blocks (mode 6) with two smaller levels; runtime/src/hd_textures.c reads them.
What comes out is the game's own art: never in the repository."""
import sys, os, struct, glob, time, argparse
import numpy as np, torch, torch.nn.functional as NF
H=os.path.dirname(os.path.abspath(__file__)); sys.path[:0]=[H,os.path.join(H,'..','levels')]
from bs import decode
import s3dlib
D=os.path.join(H,'..','..','tj_data','RESOURCE',''); G=D+'GRAPHICS/GAME/'; FE=D+'GRAPHICS/FRONTEND/'
SIZE=8192; LEVELS=3; GUT=8; ANY=0xFFFF
rd=lambda p: open(p,'rb').read()
u2=lambda b: np.frombuffer(b,'<u2')

# ---- the sheets as they are in video memory
def sheets():
    M=np.zeros((512,1024),np.uint16)
    for i in range(8): M[:256,512+i*64:576+i*64]=u2(rd(G+'TPAGE%03d.RAW'%(8+i))[:32768]).reshape(256,64)
    M[256:,512:]=u2(rd(G+'ONE512.BOT')).reshape(256,512)
    F=np.zeros((512,1024),np.uint16); F[256:,320:]=u2(rd(FE+'FEONE.BOT')).reshape(256,704)
    o={'game':M,'menu':F}
    if os.path.exists(G+'TINYTOON.RAW'):
        T=np.zeros((512,1024),np.uint16); T[:,512:]=u2(rd(G+'TINYTOON.RAW')).reshape(512,512); o['tiny']=T
    return o
def texels(m,px,py,d,u,v,w,h):
    x=np.arange(u,u+w); y=(py+np.arange(v,v+h))&511; s=2-d; k=(1<<s)-1; b=4<<d
    return m[y][:,(px+(x>>s))&1023]>>((x&k)*b)&((1<<b)-1)
def palette(m,d,cx,cy): return m[cy&511,(cx+np.arange(256 if d else 16))&1023].copy()

# ---- what is looked up
class Pack:
    def __init__(s): s.regions=[]; s.pics={}; s.src=[]
    def pic(s,px,pal,hr=None):
        """one picture to enlarge: indices and palette (None: 15-bit pixels)"""
        k=(px.shape,px.tobytes(),None if pal is None else pal.tobytes())
        if k not in s.pics: s.pics[k]=len(s.src); s.src.append((px,pal,hr))
        return s.pics[k]
    def add(s,px,py,d,cx,cy,u,v,t,pal,pic,ox=0,oy=0):
        used=pal[np.unique(t)] if d<2 else np.zeros(1,np.uint16); used=used[used!=0]
        stp=int(len(used)>0 and (used>>15).mean()>.5)
        s.regions.append([px,py,cx,cy,d,stp,u,v,t.shape[1],t.shape[0],t,pal,pic,ox,oy])
def merge(rects):
    """overlapping rectangles become one (they are parts of one drawing)"""
    r=[list(x) for x in sorted(set(rects))]; again=True
    while again:
        again=False; o=[]
        for a in r:
            for b in o:
                if a[0]<=b[2] and b[0]<=a[2] and a[1]<=b[3] and b[1]<=a[3]:
                    b[:]=[min(a[0],b[0]),min(a[1],b[1]),max(a[2],b[2]),max(a[3],b[3])]; again=True; break
            else: o.append(a)
        r=o
    return r
def models(S):
    use={}; names=[os.path.basename(p)[:-4] for p in glob.glob(G+'*.S3D')]
    for p in glob.glob(D+'LEVELS/*/*.S3D'): names.append('../../LEVELS/'+os.path.relpath(p,D+'LEVELS')[:-4].replace('\\','/'))
    for n in names:
        try: _,F,_=s3dlib.load(n)
        except Exception as e: print('  not read:',n,e); continue
        for _,uv,tp,cl in F:
            if (tp>>7)&3: continue
            uv=[int(q) for q in uv]; us=[q&255 for q in uv]; vs=[q>>8 for q in uv]
            sh='tiny' if cl&0x8000 else 'game'; cl&=0x7fff
            use.setdefault((sh,(tp&15)*64,(tp&16)*16,(cl&63)*16,cl>>6),[]).append((min(us),min(vs),max(us),max(vs)))
    return use
def frames(S,use):
    """a moving picture (the clock's pendulum): the model names the first, the game goes
    on to those beside it on the sheet, each with the palette after the last one's"""
    M=S['game']; pal=lambda c: M[c>>6,(c&63)*16:(c&63)*16+16]; more={}
    named={}; taken={}                                         # palettes the models use on each page
    for sh,px,py,cx,cy in use:
        if sh=='game': named.setdefault((px,py),set()).add(cy<<6|cx>>4); taken.setdefault((px,py),set()).update(use[sh,px,py,cx,cy])
    for (sh,px,py,cx,cy),rs in use.items():
        if sh!='game': continue
        for x0,y0,x1,y1 in set(rs):
            w,h=x1-x0+1,y1-y0+1; c=cy<<6|cx>>4
            if w<6 or h<6: continue
            for k in range(1,8):
                n=c+k; u=x0+k*w
                if (n&63)<60 or u+w>256 or n in named[px,py] or not pal(n).any(): break     # palettes: 4 a row, words 960 on
                if any(X0<=u+w-1 and u<=X1 and Y0<=y1 and y0<=Y1 for X0,Y0,X1,Y1 in taken[px,py]): break      # another's picture
                t=texels(M,px,py,0,u,y0,w,h)
                if (pal(n)[t]!=0).mean()<.05: break
                more.setdefault((sh,px,py,(n&63)*16,n>>6),[]).append((u,y0,u+w-1,y1))
    for k,v in more.items(): use.setdefault(k,[]).extend(v)
    print('frames of moving pictures:',sum(len(set(v)) for v in more.values()))
def tims(b):
    for i in range(0,len(b)-20,4):
        if b[i:i+4]!=b'\x10\0\0\0' or b[i+4] not in (2,8,9) or b[i+5:i+8]!=b'\0\0\0': continue
        f=b[i+4]; p=i+8; pal=None; at=None
        if f&8:
            n,x,y,w,h=struct.unpack_from('<I4H',b,p)
            if n!=12+w*h*2 or w not in (16,256): continue
            pal=u2(b[p+12:p+n]).copy(); at=(x,y); p+=n
        n,x,y,w,h=struct.unpack_from('<I4H',b,p)
        if not 0<=n-12-w*h*2<4 or p+n>len(b): continue
        yield f&3,pal,at,(x,y,w,h),u2(b[p+12:p+12+w*h*2]).reshape(h,w)
def read_uses(f):
    b=np.fromfile(f,'<u2'); i=0
    while i+12<=len(b):
        bank,px,py,d,cx,cy,u,v,w,h=map(int,b[i+1:i+11]); i+=12; pal=None
        if d<2: k=256 if d else 16; pal=b[i:i+k]; i+=k
        if i+w*h>len(b): break
        if d<2: yield bank,px,py,d,cx,cy,u,v,w,h,pal,b[i:i+w*h].reshape(h,w)
        i+=w*h
def covered(P):
    ix={}
    for r in P.regions: ix.setdefault((r[0],r[1],r[4],r[2],r[3]),[]).append(r)
    def f(px,py,d,cx,cy,u,v,t,pal):
        for r in ix.get((px,py,d,cx,cy),()):
            if u>=r[6] and v>=r[7] and u+t.shape[1]<=r[6]+r[8] and v+t.shape[0]<=r[7]+r[9] and np.array_equal(r[11],pal) and np.array_equal(r[10][v-r[7]:v-r[7]+t.shape[0],u-r[6]:u-r[6]+t.shape[1]],t): return True
        return False
    return f
def collect(a):
    P=Pack(); S=sheets(); use=models(S); frames(S,use)
    # small pictures: the menus' and the match's
    for sh,f in (('game',G+'ONE.INF'),('menu',FE+'FEONE.INF')):
        b=rd(f)
        for i in range(len(b)//16):
            x,y,cx,cy,w,h,fl,_=struct.unpack_from('<8H',b,16*i)
            if w<2 or h<2 or x>1023 or y>511: continue
            d=1 if fl&3==1 or (sh=='menu' and w==50) else 0
            px=x&~63; py=y&256; u=(x-px)<<(2-d); W=w<<(2-d) if not d else w*2
            if u+W>256 or (y&255)+h>256: print('  odd entry',sh,i,(x,y,cx,cy,w,h,fl)); continue
            t=texels(S[sh],px,py,d,u,y&255,W,h); pal=palette(S[sh],d,cx,cy)
            if not (pal[t]!=0).any(): continue
            P.add(px,py,d,cx,cy,u,y&255,t,pal,P.pic(t,pal))
    late=[]
    if a.uses:
        for f in a.uses:
            for r in read_uses(f):
                bank,px,py,d,cx,cy,u,v,w,h,pal,t=r
                for sh in ('game','menu','tiny'):
                    if sh in S and np.array_equal(palette(S[sh],d,cx,cy),pal) and np.array_equal(texels(S[sh],px,py,d,u,v,w,h),t):
                        if d==0: late.append((sh,px,py,cx,cy,u,v,w,h,pal,t)); break
                else: late.append((None,px,py,d,cx,cy,u,v,pal,t))
    has=covered(P)
    for r in late:
        if r[0] and not has(r[1],r[2],0,r[3],r[4],r[5],r[6],r[10],r[9]) and r[7]*r[8]>1: use.setdefault((r[0],)+r[1:5],[]).append((r[5],r[6],r[5]+r[7]-1,r[6]+r[8]-1))
    for (sh,px,py,cx,cy),rs in sorted(use.items()):
        if sh not in S or (sh=='tiny' and a.no_tiny): continue
        pal=palette(S[sh],0,cx,cy)
        for x0,y0,x1,y1 in merge(rs):
            t=texels(S[sh],px,py,0,x0,y0,x1-x0+1,y1-y0+1)
            if (pal[t]!=0).any(): P.add(px,py,0,cx,cy,x0,y0,t,pal,P.pic(t,pal))
    print('sheets:',len(P.regions),'regions'); has=covered(P)
    # drawn at run time by the mod
    if a.faces:
        b=rd(a.faces); i=0
        while i<len(b):
            who,e,w,h,n=struct.unpack_from('<5i',b,i); i+=20
            pal=u2(b[i:i+2*n]).copy(); i+=2*n; t=np.frombuffer(b[i:i+w*h],np.uint8).reshape(h,w).astype(np.uint16); i+=w*h; hr=None
            if who<3: hr=np.frombuffer(b[i:i+w*h*64],np.uint8).reshape(h*4,w*4,4); i+=w*h*64
            k=P.pic(t,pal,hr); P.add(ANY,0,1 if n==256 else 0,0,0,0,0,t,pal,k)
            # turned round, the game reads it from the second column to one past the last
            if n<256 and not pal[t[:,0]].any(): P.add(ANY,0,0,0,0,0,0,np.roll(t,-1,1),pal,k,1)
    # and what else was seen: painted costumes. One picture for all of a page's touching pieces
    grp={}; known={(r[4],r[10].shape,r[10].tobytes(),r[11].tobytes()) for r in P.regions}; mine=set()
    for r in late:
        if r[0] is not None: continue
        _,px,py,d,cx,cy,u,v,pal,t=r; k=(d,t.shape,t.tobytes(),pal.tobytes())
        if k in known or k in mine or t.size<2 or t.shape[0]*t.shape[1]>128*128 or not (pal[t]!=0).any(): continue
        mine.add(k); grp.setdefault((px,py,d,cx,cy,pal.tobytes()),[]).append((u,v,t,pal))
    for (px,py,d,_,_,_),rs in grp.items():
        big=np.zeros((256,256),np.int32)-1; ok=[]
        for u,v,t,pal in rs:
            c=big[v:v+t.shape[0],u:u+t.shape[1]]
            if c.shape==t.shape and ((c<0)|(c==t)).all(): c[:]=t; ok.append((u,v,t,pal))
            else: P.add(ANY,0,d,0,0,0,0,t,pal,P.pic(t,pal))
        for x0,y0,x1,y1 in merge([(u,v,u+t.shape[1]-1,v+t.shape[0]-1) for u,v,t,_ in ok]):
            c=big[y0:y1+1,x0:x1+1].copy(); c[c<0]=0; c=c.astype(np.uint16); pal=ok[0][3]; n=P.pic(c,pal)
            for u,v,t,_ in ok:
                if x0<=u and u+t.shape[1]-1<=x1 and y0<=v and v+t.shape[0]-1<=y1: P.add(ANY,0,d,0,0,0,0,t,pal,n,u-x0,v-y0)
    print('with what is painted:',len(P.regions)-0)
    # the book's pages (256 colours) and the drawn pages (15 bit)
    seen=set()
    for f in ('BKBIN1P.BIN','BKBIN2P.BIN'):
        for d,pal,at,(x,y,w,h),px in tims(rd(FE+f)):
            m=np.zeros((512,1024),np.uint16); m[y:y+h,x:x+w]=px; bx=x&~63; W=w*2 if d==1 else w*4
            t=texels(m,bx,y&256,d,(x-bx)*2 if d==1 else 0,y&255,min(W,256),h); P.add(bx,y&256,d,at[0],at[1],(x-bx)*2,y&255,t,pal,P.pic(t,pal))
    pages=[]
    for f in ('CONMENU.BIN','CONSCR.BIN','CRED.BIN','BOOK2.BS'):
        b=rd(FE+f)
        for i in range(0,len(b)-8,2):
            n,k,q,v=struct.unpack_from('<4H',b,i)
            if k==0x3800 and v==2 and 0<q<64:
                try: p=decode(b,i,640)
                except ValueError: continue
                if p.shape[0]==384: p=decode(b,i,512)
                pages.append(p)
        for d,pal,at,r,px in tims(b):
            if d==2 and r[2]>=256: pages.append(px)
    # the loading screen's: drawn from video memory as sprites (depth 3: where they are)
    for d,pal,at,(x,y,w,h),px in tims(rd(FE+'CONLOAD.BIN')):
        if d!=2: continue
        pal,t=np.unique(np.append(px.ravel(),0),return_inverse=True); t=t[:-1].reshape(h,w).astype(np.uint16)
        P.regions.append([x,y,0,0,3,0,0,0,w,h,px,np.zeros(1,np.uint16),P.pic(t,pal.astype(np.uint16)),0,0])
    for p in pages:
        if p.tobytes() in seen: continue
        seen.add(p.tobytes()); P.add(0,0,2,0,0,0,0,p,None,P.pic(p,None))
    print('all:',len(P.regions),'regions,',len(P.src),'pictures,',sum(s[0].size for s in P.src)*16/1e6,'Mpx',flush=True)
    return P,late,S

# ---- making them larger
def rgb(v): return np.stack([(v>>s&31)*(1/31) for s in (0,5,10)],-1).astype(np.float32)
def fill(c,m):
    """colours for the empty points, from those around"""
    c=c*m[...,None]; m=m.astype(np.float32)
    for _ in range(max(m.shape)):
        if m.all(): break
        q=np.pad(c,((1,1),(1,1),(0,0))); w=np.pad(m,1); s=0; n=0
        for dy in (0,1,2):
            for dx in (0,1,2): s=s+q[dy:dy+m.shape[0],dx:dx+m.shape[1]]; n=n+w[dy:dy+m.shape[0],dx:dx+m.shape[1]]
        z=(m==0)&(n>0); c[z]=(s/np.maximum(n,1)[...,None])[z]; m[z]=1
    return c
def mend(v):
    """the drawn outlines are full of points left empty (black is what the console
    does not draw): dashes at 4x. Closed where a dark line goes on at both sides
    along the shape, and where the hole is 3 points or less among dark ones."""
    on=v!=0; h,w=on.shape
    if on.all() or not on.any() or min(h,w)<3: return v
    o=np.pad(on,1); dark=o&(np.pad(rgb(v).max(-1),1)<.3); lit=o&~dark
    at=lambda m,dy,dx: m[1+dy:1+dy+h,1+dx:1+dx+w]
    gap=np.zeros((h,w),bool); near=np.zeros((h,w),bool)
    for dy,dx in ((0,1),(1,0),(1,1),(1,-1)): gap|=at(dark,dy,dx)&at(dark,-dy,-dx); near|=at(lit,dy,dx)|at(lit,-dy,-dx)
    shut=~on&gap&near
    seen=on|shut
    for y,x in zip(*np.nonzero(~on)):
        if seen[y,x]: continue
        todo=[(y,x)]; seen[y,x]=True; part=[]; edge=False
        while todo:
            a,b=todo.pop(); part.append((a,b))
            for c,d in ((a+1,b),(a-1,b),(a,b+1),(a,b-1)):
                if not(0<=c<h and 0<=d<w): edge=True
                elif not seen[c,d]: seen[c,d]=True; todo.append((c,d))
        if edge or len(part)>3: continue
        ring={(a+i,b+j) for a,b in part for i in (-1,0,1) for j in (-1,0,1)}-set(part)
        if sum(dark[a+1,b+1] for a,b in ring)*5>=len(ring)*2:
            for a,b in part: shut[a,b]=True
    v=v.copy(); v[shut]=0x0421                       # nearly black, drawn
    return v
class Big:
    def __init__(s,path):
        from spandrel import ModelLoader
        s.name=os.path.basename(path); s.m=ModelLoader().load_from_file(path); assert s.m.scale==4; s.m=s.m.cuda().eval().model.half()
    @torch.inference_mode()
    def net(s,x):
        p=12; q=NF.pad(x,(p,p,p,p),mode='replicate'); y=s.m(q.half()).float()[:,:,4*p:-4*p,4*p:-4*p]
        d=x-NF.avg_pool2d(y,4)                       # the same colours as the original
        d=NF.avg_pool2d(NF.pad(d,(1,1,1,1),mode='replicate'),3,1)
        return (y+NF.interpolate(d,scale_factor=4,mode='bilinear',align_corners=False)).clamp(0,1)
    def __call__(s,px,pal):
        v=px if pal is None else mend(pal[px]); on=np.ones(v.shape,bool) if pal is None else v!=0
        t=lambda a: torch.from_numpy(a).permute(2,0,1)[None].cuda()
        c=s.net(t(fill(rgb(v),on)))[0]
        if on.all(): a=torch.ones_like(c[:1])
        else: a=((s.net(t(np.repeat(on[...,None],3,2).astype(np.float32)))[0].mean(0,keepdim=True)-.5)*1.6+.5).clamp(0,1)
        return (torch.cat([c,a]).permute(1,2,0)*255+.5).byte().cpu().numpy()

def keep(d,net,px,pal):
    """--cache FOLDER: what has been enlarged before"""
    if not d: return net(px,pal)
    import hashlib
    p=os.path.join(d,hashlib.md5(net.name.encode()+repr(px.shape).encode()+px.tobytes()+(b'' if pal is None else pal.tobytes())).hexdigest()+'.npz')
    if os.path.exists(p): return np.load(p)['a']
    os.makedirs(d,exist_ok=True); b=net(px,pal); np.savez_compressed(p,a=b); return b

# ---- BC7, mode 6: two ends of 7 bits + 1 and 16 steps between them
_W=torch.tensor([0,4,9,13,17,21,26,30,34,38,43,47,51,55,60,64]).float().cuda()/64
@torch.inference_mode()
def bc7(im):
    """uint8 (h, w, 4) -> blocks"""
    h,w,_=im.shape; x=torch.from_numpy(im).cuda().float().reshape(h//4,4,w//4,4,4).permute(0,2,1,3,4).reshape(-1,16,4)
    mean=x.mean(1,keepdim=True); q=x-mean; cov=q.transpose(1,2)@q; v=torch.ones(len(x),4,1,device='cuda')+cov.sum(2,keepdim=True)
    for _ in range(8): v=cov@v; v=v/(v.norm(dim=1,keepdim=True)+1e-9)
    t=(q@v)[...,0]; lo=mean[:,0]+t.amin(1,keepdim=True)*v[...,0]; hi=mean[:,0]+t.amax(1,keepdim=True)*v[...,0]
    best=None
    for turn in range(2):
        for p in range(4):
            pa,pb=p&1,p>>1; ea=((lo-pa)/2).round().clamp(0,127); eb=((hi-pb)/2).round().clamp(0,127); A=ea*2+pa; B=eb*2+pb
            c=A[:,None]+(B-A)[:,None]*_W[None,:,None]; dd=B-A
            f=((x-A[:,None])*dd[:,None]).sum(2)/((dd*dd).sum(1,keepdim=True)+1e-9)
            k=(f[...,None]-_W).abs().argmin(2); e=((torch.gather(c,1,k[...,None].expand(-1,-1,4))-x)**2).sum((1,2))
            r=[ea,eb,torch.full_like(e,pa),torch.full_like(e,pb),k,e]
            if best is None: best=r
            else:
                z=e<best[5]
                best=[torch.where(z.view(-1,*[1]*(n.dim()-1)),n,o) for n,o in zip(r,best)]
        if turn==0:      # the ends that fit those steps best
            s=_W[best[4]]; aa=((1-s)**2).sum(1); bb=(s*s).sum(1); ab=(s*(1-s)).sum(1); dt=aa*bb-ab*ab
            xa=((1-s)[...,None]*x).sum(1); xb=(s[...,None]*x).sum(1); z=(dt>1e-3)[:,None]; dt=dt.clamp(min=1e-3)[:,None]
            lo=torch.where(z,(xa*bb[:,None]-xb*ab[:,None])/dt,lo).clamp(0,255); hi=torch.where(z,(xb*aa[:,None]-xa*ab[:,None])/dt,hi).clamp(0,255)
    ea,eb,pa,pb,k,_=best; z=k[:,0]>7; k=torch.where(z[:,None],15-k,k)
    ea,eb=torch.where(z[:,None],eb,ea),torch.where(z[:,None],ea,eb); pa,pb=torch.where(z,pb,pa),torch.where(z,pa,pb)
    ea,eb,pa,pb=(i.long().cpu().numpy().astype(np.uint64) for i in (ea,eb,pa,pb)); k=k.cpu().numpy().astype(np.uint64)
    L=np.full(len(k),64,np.uint64)
    for c in range(4): L|=ea[:,c]<<np.uint64(7+14*c)|eb[:,c]<<np.uint64(14+14*c)
    L|=pa<<np.uint64(63); R=pb|k[:,0]<<np.uint64(1)
    for i in range(1,16): R|=k[:,i]<<np.uint64(4*i)
    return np.stack([L,R],1)

# ---- the hashes of hd_textures.c
def fnv(rows):
    """of each row at once"""
    h=np.full(len(rows),0xCBF29CE484222325,np.uint64); m=np.uint64(0x100000001B3)
    with np.errstate(over='ignore'):
        for c in np.asarray(rows).astype(np.uint64).T: h=(h^c)*m
    return h
def fnv1(v):
    h=0xCBF29CE484222325
    for x in v: h=((h^x)*0x100000001B3)&0xFFFFFFFFFFFFFFFF
    return h
def main():
    ap=argparse.ArgumentParser(); ap.add_argument('model'); ap.add_argument('--uses',nargs='*'); ap.add_argument('--faces'); ap.add_argument('--list',action='store_true'); ap.add_argument('--show'); ap.add_argument('--cache'); ap.add_argument('--no-tiny',action='store_true'); ap.add_argument('--out'); a=ap.parse_args()
    t0=time.time(); P,late,S=collect(a)
    if a.list: return
    out=os.path.join(a.out or os.path.join(D,'..','HD'),''); os.makedirs(out,exist_ok=True); net=Big(a.model)
    order=sorted(range(len(P.src)),key=lambda i:(-P.src[i][0].shape[0],-P.src[i][0].shape[1])); al=lambda n:(n+3)//4*4
    place={}; shelves=[]; layer=0; top=0
    for i in order:
        h,w=P.src[i][0].shape; W,HH=al(w*4)+2*GUT,al(h*4)+2*GUT
        for s in shelves:
            if s[2]>=HH and s[3]+W<=SIZE: break
        else:
            if top+HH>SIZE: layer+=1; top=0
            s=[layer,top,HH,0]; shelves.append(s); top+=HH
        place[i]=(s[0],s[3]+GUT,s[1]+GUT); s[3]+=W
    n=layer+1; lay=[np.zeros((SIZE,SIZE,4),np.uint8) for _ in range(n)]
    print('atlas:',n,'layers',flush=True)
    for c,i in enumerate(order):
        px,pal,hr=P.src[i]; big=keep(a.cache,net,px,pal)
        if hr is not None:
            if hr.shape[0]==400:                     # over the ring, enlarged without its face
                al4=hr[...,3:].astype(np.float32)/255; big=np.concatenate([(hr[...,:3]*al4+big[...,:3]*(1-al4)+.5),np.maximum(hr[...,3:],big[...,3:])],2).astype(np.uint8)
            else:
                on=hr[...,3]>0; big=np.concatenate([(fill(hr[...,:3].astype(np.float32),on)+.5).astype(np.uint8),hr[...,3:]],2)
        l,x,y=place[i]; h,w=big.shape[:2]; q=np.pad(big,((GUT,GUT+al(h)-h),(GUT,GUT+al(w)-w),(0,0)),mode='edge')
        lay[l][y-GUT:y-GUT+q.shape[0],x-GUT:x-GUT+q.shape[1]]=q
        if c%200==0: print('  %d of %d, %.0f s'%(c,len(order),time.time()-t0),flush=True)
    for l,im in enumerate(lay):
        if a.show: from PIL import Image; Image.fromarray(im).resize((2048,2048)).save(a.show%l)
        with open(out+'layer%d.bc7'%l,'wb') as f:
            for k in range(LEVELS):
                for y in range(0,im.shape[0],512): f.write(bc7(im[y:y+512]).tobytes())
                im=((im[::2,::2].astype(np.uint16)+im[1::2,::2]+im[::2,1::2]+im[1::2,1::2]+2)>>2).astype(np.uint8)
    b=struct.pack('<4I',0x32444854,n,SIZE,len(P.regions)); rows=[]; tc={}; pc={}
    for px,py,cx,cy,d,stp,u,v,w,h,t,pal,i,ox,oy in P.regions:
        l,x,y=place[i]
        if d==2: rows.append(fnv(t)); th=ph=0
        else:
            k=t.tobytes(); q=pal.tobytes()
            if (w,k) not in tc: tc[w,k]=fnv1(t.ravel().tolist())
            if q not in pc: pc[q]=fnv1(pal.tolist())
            th,ph=tc[w,k],pc[q]
        b+=struct.pack('<4H2B4H2Q3H',px,py,cx,cy,d,stp,u,v,w,h,th,ph,l,x+4*ox,y+4*oy)
    open(out+'pack.bin','wb').write(b); open(out+'rows.bin','wb').write(np.concatenate(rows).tobytes() if rows else b'')
    print('done, %.0f s'%(time.time()-t0))
if __name__=='__main__': main()
