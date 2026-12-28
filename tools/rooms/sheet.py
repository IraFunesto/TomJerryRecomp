import sys; sys.path.insert(0,'../levels'); import s3dlib as L
from PIL import Image,ImageDraw
from concurrent.futures import ProcessPoolExecutor as P
def one(n):
    if n[0]=='C' and n[1:].isdigit(): L.G='work/con/'
    V,F,_=L.load(n); a=Image.fromarray(L.render([(V,F,(0,0,0),0)],300,330,yaw=0,pitch=8)); b=Image.fromarray(L.render([(V,F,(0,0,0),0)],300,330,yaw=35,pitch=22)); o=Image.new('RGB',(600,350)); o.paste(a,(0,18)); o.paste(b,(300,18)); lo=V.min(0).astype(int); hi=V.max(0).astype(int); ImageDraw.Draw(o).text((4,3),'%s %s..%s'%(n,tuple(lo.tolist()),tuple(hi.tolist())),fill=(255,255,0)); return o
if __name__=='__main__':
    N=sys.argv[2:]
    with P(10) as p: R=list(p.map(one,N))
    W=int(__import__('os').environ.get('W',4)); o=Image.new('RGB',(W*600,-(-len(N)//W)*350))
    for i,r in enumerate(R): o.paste(r,(i%W*600,i//W*350))
    o.save(sys.argv[1])
