import struct,numpy as np,math,glob,os
G=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','tj_data','RESOURCE','GRAPHICS','GAME','')
VR=np.zeros((256,512),np.uint16)
for i in range(8): VR[:,i*64:(i+1)*64]=np.frombuffer(open(G+'TPAGE%03d.RAW'%(8+i),'rb').read()[:32768],'<u2').reshape(256,64)
V2=None
def texel(tp,cl,u,v):
    if cl&0x8000: return _texel2(tp,cl&0x7fff,u,v)
    bx=(tp&15)*64-512; u=np.clip(u.astype(int),0,255); v=np.clip(v.astype(int),0,255)
    w=VR[v,np.clip(bx+(u>>2),0,511)]; i=(w>>((u&3)*4))&15
    cx=(cl&63)*16-512; cy=(cl>>6)&255
    return VR[cy,np.clip(cx+i,0,511)]
def _texel2(tp,cl,u,v):
    """the second memory: models of Tiny Toon (tjedit --import-tiny)"""
    global V2
    if V2 is None: V2=np.frombuffer(open(G+'TINYTOON.RAW','rb').read(),'<u2').reshape(512,512)
    bx=(tp&15)*64-512; u=np.clip(u.astype(int),0,255); v=np.clip(v.astype(int),0,255)+(256 if tp&16 else 0)
    w=V2[v,np.clip(bx+(u>>2),0,511)]; i=(w>>((u&3)*4))&15
    return V2[(cl>>6)&511,np.clip((cl&63)*16-512+i,0,511)]
def rgb(c): return np.stack([(c&31)<<3,((c>>5)&31)<<3,((c>>10)&31)<<3],-1).astype(np.uint8)
CON=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','rooms','work','con','')      # (the things of CONGAME.BIN, cut out by rooms/conmodels.py)
def load(name):
    b=open((CON if name[:1]=='C' and name[1:].isdigit() else G)+name.upper()+'.S3D','rb').read(); off=struct.unpack_from('<7I',b,4); V=[];F=[]
    for o in off:
        if o==0 or o+8>len(b): continue
        tag=b[o:o+4]; n=struct.unpack_from('<H',b,o+4)[0]; p=o+8
        if tag[:4]==b'VERT': V=[struct.unpack_from('<3h',b,p+8*i) for i in range(n)]
        elif tag[:3]==b'FT3':
            for i in range(n):
                a,bb,c,uv2,uv0,cl,uv1,tp=struct.unpack_from('<8H',b,p+16*i); F.append(([a//8,bb//8,c//8],[uv0,uv1,uv2],tp,cl))
        elif tag[:3]==b'FT4':
            for i in range(n):
                a,bb,c,d,uv0,cl,uv1,tp,uv2,uv3=struct.unpack_from('<10H',b,p+20*i)
                F.append(([a//8,bb//8,c//8],[uv0,uv1,uv2],tp,cl)); F.append(([bb//8,d//8,c//8],[uv1,uv3,uv2],tp,cl))
    return np.array(V,float),F,[b[o:o+4] for o in off if 0<o<len(b)]
def render(items,W,H,yaw=0,pitch=12,fit=None,bg=(90,90,110),persp=None):
    """items: (V,F,(x,y,z),yawdeg); y down. orthographic fit, or persp=(camx,camy,camz,f)"""
    im=np.zeros((H,W,3),np.uint8); im[:]=bg; zb=np.full((H,W),1e9)
    cy,sy=math.cos(math.radians(yaw)),math.sin(math.radians(yaw)); cp,sp=math.cos(math.radians(pitch)),math.sin(math.radians(pitch))
    P=[]
    for V,F,pos,ang in items:
        a=math.radians(ang); X=V[:,0]*math.cos(a)+V[:,2]*math.sin(a)+pos[0]; Z=-V[:,0]*math.sin(a)+V[:,2]*math.cos(a)+pos[2]; Y=V[:,1]+pos[1]
        if persp: X=X-persp[0];Y=Y-persp[1];Z=Z-persp[2]
        x=X*cy-Z*sy; z=X*sy+Z*cy; y=Y*cp+z*sp*1.0; z2=z*cp-Y*sp
        if persp: y=Y*cp+z*sp if False else Y*cp-z*sp*-1
        P.append((x,y if not persp else (Y*cp - z*sp),z2 if not persp else (z*cp+Y*sp)))
    if persp: f=persp[3]
    else:
        ax=np.concatenate([p[0] for p in P]); ay=np.concatenate([-0+p[1]-2*0 for p in P])
        P=[(p[0],p[1],p[2]) for p in P]
        # y down, pitch looking down: screen y = Y*cos - Z*sin
        P=[]
        for V,F,pos,ang in items:
            a=math.radians(ang); X=V[:,0]*math.cos(a)+V[:,2]*math.sin(a)+pos[0]; Z=-V[:,0]*math.sin(a)+V[:,2]*math.cos(a)+pos[2]; Y=V[:,1]+pos[1]
            x=X*cy-Z*sy; z=X*sy+Z*cy; P.append((x,Y*cp-z*sp,z*cp+Y*sp))
        ax=np.concatenate([p[0] for p in P]); ay=np.concatenate([p[1] for p in P])
        s=min((W-8)/max(ax.max()-ax.min(),1),(H-8)/max(ay.max()-ay.min(),1)) if not fit else fit
        ox=(ax.max()+ax.min())/2; oy=(ay.max()+ay.min())/2
    for (V,F,pos,ang),(x,y,z) in zip(items,P):
        if persp: zz=np.maximum(z,1); sx=W/2+x/zz*f; syy=H/2+y/zz*f
        else: sx=W/2+(x-ox)*s; syy=H/2+(y-oy)*s
        for idx,uv,tp,cl in F:
            if persp and min(z[i] for i in idx)<60: continue
            X=sx[idx]; Y=syy[idx]; Z=z[idx]; d=(X[1]-X[0])*(Y[2]-Y[0])-(X[2]-X[0])*(Y[1]-Y[0])
            if abs(d)<1e-6: continue
            x0,x1=max(0,int(X.min())),min(W-1,int(X.max())+1); y0,y1=max(0,int(Y.min())),min(H-1,int(Y.max())+1)
            if x1<x0 or y1<y0: continue
            gx,gy=np.meshgrid(np.arange(x0,x1+1)+.5,np.arange(y0,y1+1)+.5)
            b1=((gx-X[0])*(Y[2]-Y[0])-(X[2]-X[0])*(gy-Y[0]))/d; b2=((X[1]-X[0])*(gy-Y[0])-(gx-X[0])*(Y[1]-Y[0]))/d; b0=1-b1-b2
            m=(b0>=-1e-4)&(b1>=-1e-4)&(b2>=-1e-4)
            if not m.any(): continue
            if persp: iz=b0/Z[0]+b1/Z[1]+b2/Z[2]; ZZ=1/iz; w=(b0/Z[0]*ZZ,b1/Z[1]*ZZ,b2/Z[2]*ZZ)
            else: w=(b0,b1,b2); ZZ=b0*Z[0]+b1*Z[1]+b2*Z[2]
            u=sum(w[i]*(uv[i]&255) for i in range(3)); v=sum(w[i]*(uv[i]>>8) for i in range(3))
            t=texel(tp,cl,u,v); m&=(t!=0)&(ZZ<zb[y0:y1+1,x0:x1+1])
            im[y0:y1+1,x0:x1+1][m]=rgb(t)[m]; zb[y0:y1+1,x0:x1+1][m]=ZZ[m]
    return im
