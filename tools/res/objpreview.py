"""Small flat-shaded preview of .obj files (PIL only). usage: objpreview.py OUT.png A.obj B.obj ..."""
import math, sys
from PIL import Image, ImageDraw
def load(p):
    V=[];F=[]
    for l in open(p):
        s=l.split()
        if s and s[0]=='v': V.append(tuple(map(float,s[1:4])))
        elif s and s[0]=='f': F.append([int(x)-1 for x in s[1:]])
    return V,F
def render(V,F,size=300,yaw=-35,pitch=20):
    cy,sy=math.cos(math.radians(yaw)),math.sin(math.radians(yaw))
    cp,sp=math.cos(math.radians(pitch)),math.sin(math.radians(pitch))
    def rot(v):
        x,y,z=v; x,z=x*cy-z*sy,x*sy+z*cy; y,z=y*cp-z*sp,y*sp+z*cp; return (x,y,z)
    R=[rot(v) for v in V]
    xs=[r[0] for r in R]; ys=[r[1] for r in R]
    s=(size-20)/max(max(xs)-min(xs),max(ys)-min(ys),1); ox=(max(xs)+min(xs))/2; oy=(max(ys)+min(ys))/2
    im=Image.new('RGB',(size,size),(250,250,250)); d=ImageDraw.Draw(im)
    tris=[]
    for f in F:
        P=[R[i] for i in f]
        ax,ay,az=[P[1][k]-P[0][k] for k in range(3)]; bx,by,bz=[P[2][k]-P[0][k] for k in range(3)]
        nx,ny,nz=ay*bz-az*by,az*bx-ax*bz,ax*by-ay*bx; ln=math.sqrt(nx*nx+ny*ny+nz*nz) or 1
        light=abs((nx*0.3+ny*0.6-nz*0.75)/ln)
        c=int(70+170*light)
        tris.append((sum(p[2] for p in P)/len(P),[(size/2+(p[0]-ox)*s,size/2-(p[1]-oy)*s) for p in P],(c,int(c*0.85),int(c*0.6))))
    for _,pts,col in sorted(tris,key=lambda t:-t[0]): d.polygon(pts,fill=col,outline=(60,60,60))
    return im
out=sys.argv[1]; ims=[]
for p in sys.argv[2:]:
    im=render(*load(p)); ImageDraw.Draw(im).text((8,6),p.replace('\\','/').split('/')[-1],fill=(0,0,0)); ims.append(im)
sheet=Image.new('RGB',(300*min(len(ims),4),300*((len(ims)+3)//4)),(255,255,255))
for i,im in enumerate(ims): sheet.paste(im,((i%4)*300,(i//4)*300))
sheet.save(out)
