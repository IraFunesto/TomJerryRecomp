"""look.py OUT.png KIND[:LEVEL] ... : the game's own rooms as they stand in a level"""
import sys,os; sys.path.insert(0,'../levels'); import s3dlib as L,numpy as np
from PIL import Image,ImageDraw
R='../../tj_data/RESOURCE/LEVELS/LEVEL%d/LEVEL%d.txt'
def room(kind,lev):
    r=None;o=[]
    for l in open(R%(lev,lev),errors='replace'):
        p=l.split()
        if not p: continue
        if p[0]=='room': r=int(p[1])
        if p[0]=='object' and r==kind: o.append((p[1].split(':')[0].lower(),*map(float,p[2:6])))
    return o
def first(kind):
    return next(l for l in range(1,16) if room(kind,l))
def pic(kind,lev,W=1200,H=520):
    it=[]
    for n,x,y,z,a in room(kind,lev):
        V,F,_=L.load(n); it.append((V,F,(x,y,z),-a if 0 else a))
    x0=it[0][0][:,0]; return L.render(it,W,H,persp=(0,-420,-1250,620),pitch=12)
if __name__=='__main__':
    P=[]
    for a in sys.argv[2:]:
        k,_,l=a.partition(':'); k=int(k); l=int(l) if l else first(k); im=Image.fromarray(pic(k,l)); ImageDraw.Draw(im).text((8,8),'room %d level %d: %s'%(k,l,' '.join(o[0] for o in room(k,l))),fill=(255,255,0)); P.append(im)
    o=Image.new('RGB',(P[0].width*2,P[0].height*((len(P)+1)//2)))
    for i,p in enumerate(P): o.paste(p,(p.width*(i%2),p.height*(i//2)))
    o.save(sys.argv[1])
