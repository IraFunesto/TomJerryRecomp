"""pair.py OUT.png NAME.. : the game's piece beside ours, from in front and from the side"""
import sys,house,furn,things,s3dlib as L,numpy as np
from shapes import *
from PIL import Image,ImageDraw
C=6; N=sys.argv[2:]; N=[n for a in N for n in(sorted(things.T)[int(a[1:].split('-')[0]):int(a.split('-')[1])] if a[0]=='#' else [a])]; w,h=300,300; o=Image.new('RGB',(C*4*w//2*1,((len(N)+C-1)//C)*(2*h//1)//1),(60,60,70)); d=ImageDraw.Draw(o)
import concurrent.futures as cf
def one(n):
    V,F_,_=L.load(n); r=[]
    for yaw in(0,32): r.append(Image.fromarray(L.render([(V,F_,(0,0,0),0)],w,h,yaw=yaw,pitch=10)))
    m=(things.T if n in things.T else furn.FURN)[n](); D=house.order(m.done()); l=house.bake([(D[0],D[1])],D[0],house.ENV['room'],[])[0]; P=D[0].reshape(-1,3); lo,hi=V.min(0),V.max(0); a,b=P.min(0),P.max(0)
    msg='%s %d'%(n,len(D[0]))+(' OUT %s %s'%((a-lo).round().astype(int),(b-hi).round().astype(int)) if max(np.abs(a-lo).max(),np.abs(b-hi).max())>12 else '')
    c=(lo+hi)/2; s=min(w,h)*.86/max(np.linalg.norm((hi-lo)[[0,2]]),(hi-lo)[1])
    for yaw in(0,32): r.append(house.see([(D,l,(0,0,0),0)],tuple(c),yaw,10,-s,w,h))
    return n,r,msg
with cf.ThreadPoolExecutor(4) as ex:
    for i,(n,r,msg) in enumerate(ex.map(one,N)):
        x,y=i%C*2*w,i//C*2*h
        for k,p in enumerate(r): o.paste(p,(x+k%2*w,y+k//2*h))
        d.text((x+4,y+2),msg,fill=(255,255,0)); print(msg)
o.save(sys.argv[1])
