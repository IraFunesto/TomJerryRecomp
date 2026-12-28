"""near.py OUT.png shell X Y Z F [W H] ... : a shell seen from in front of a place"""
import sys; sys.path.insert(0,'../levels'); import s3dlib as L,numpy as np
from PIL import Image
a=sys.argv; P=[]
for i in range(2,len(a),5):
    n,x,y,z,f=a[i],*map(float,a[i+1:i+5]); V,F,_=L.load(n); P.append(L.render([(V,F,(0,0,0),0)],760,560,persp=(x,y,z,f),pitch=0))
r=[np.concatenate(P[i:i+2]+[np.zeros_like(P[0])]*(2-len(P[i:i+2])),1) for i in range(0,len(P),2)]; Image.fromarray(np.concatenate(r)).save(a[1])
