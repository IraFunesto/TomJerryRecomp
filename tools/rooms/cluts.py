"""cluts.py OUT.png ROOMKIND.. : the pictures a room's walls are made of, by palette: area, place, colour"""
import sys,glob; sys.path.insert(0,'../levels'); import facel,s3dlib as L,numpy as np
from PIL import Image,ImageDraw
SH={0:'hall01 hall06 hall07 hall11 hall13',1:'kitchn01 kitchn04 kitchn06 kitchn11 kitchn12',3:'dinroom',4:'washrm01 washrm06',5:'gamerm02 gamerm03',6:'study03',7:'garden04 garden06',8:'alley06',9:'basemt06',10:'lnding07 lnding08 lnding09',11:'bedrm07 bedrm08',12:'nursery8',13:'bathrm07 bathrm08',14:'attic09 attic12'}
def tex(cl,tp,uv):
    u=uv&255; v=uv>>8; g=np.meshgrid(np.arange(u.min(),u.max()+1),np.arange(v.min(),v.max()+1)); return L.rgb(L.texel(tp&0x1ff,cl,g[0].ravel(),g[1].ravel())).reshape(g[0].shape+(3,))
if __name__=='__main__':
    cells=[]
    for k in map(int,sys.argv[2:]):
        G={}
        for n in SH[k].split():
            for sec,f,cl,tp,p,uv,c in facel.faces(n)[1]: G.setdefault((cl,tp&0x1f),[]).append((n,p,np.array(uv),tp,c))
        for (cl,t),q in sorted(G.items()):
            P=np.concatenate([x[1] for x in q]); ar=sum(np.linalg.norm(np.cross(x[1][1]-x[1][0],x[1][2]-x[1][0]))/(1 if len(x[1])==4 else 2) for x in q)
            col=np.mean([x[4] for x in q],0); s='%d %04X t%X %s n%d a%dk x%d..%d y%d..%d z%d..%d rgb%s'%(k,cl,t,'all' if len({x[0] for x in q})==len(SH[k].split()) else '/'.join(sorted({x[0][-2:] for x in q})),len(q),ar/1000,*[f(P[:,a]) for a in range(3) for f in(np.min,np.max)],tuple(int(v) for v in col)); print(s); cells.append((s,tex(cl,q[0][3],np.concatenate([x[2] for x in q]))))
    W=8; o=Image.new('RGB',(W*200,-(-len(cells)//W)*175),(60,0,60)); d=ImageDraw.Draw(o)
    for i,(s,t) in enumerate(cells):
        im=Image.fromarray(t); z=min(190/im.width,150/im.height,4); x,y=i%W*200,i//W*175; o.paste(im.resize((max(1,int(im.width*z)),max(1,int(im.height*z))),0),(x,y+14)); d.text((x,y),' '.join(s.split()[:2])+' '+s.split()[5],fill=(255,255,0))
    o.save(sys.argv[1])
