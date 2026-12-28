"""holes.py : pieces where one sees the wrong side of a sheet (nothing is drawn there): share of the picture, from above in front and from the sides, by NAME"""
import sys,numpy as np,math
import furn,things,house
from shapes import *
def look_(D,yaw,pitch,n=220):
    P=D[0]; c=(P.reshape(-1,3).max(0)+P.reshape(-1,3).min(0))/2; a,b=math.radians(yaw),math.radians(pitch)
    R=np.array([[1,0,0],[0,math.cos(b),math.sin(b)],[0,-math.sin(b),math.cos(b)]])@np.array([[math.cos(a),0,math.sin(a)],[0,1,0],[-math.sin(a),0,math.cos(a)]]); q=(P-c)@R.T; k=n*.47/np.abs(q[...,:2]).max(); q=q*k; q[...,:2]+=n/2
    z=np.full((n,n),1e9); s=np.zeros((n,n),int)
    s_=((q[:,1,0]-q[:,0,0])*(q[:,2,1]-q[:,0,1])-(q[:,1,1]-q[:,0,1])*(q[:,2,0]-q[:,0,0]))*globals().get('FRONT',1); q=q[np.argsort(s_<=0,kind='stable')]    # of two back to back the right one is seen
    for t in q:
        e=(t[1,0]-t[0,0])*(t[2,1]-t[0,1])-(t[1,1]-t[0,1])*(t[2,0]-t[0,0])
        if abs(e)<1e-6: continue
        x0,x1=int(max(0,t[:,0].min())),int(min(n-1,t[:,0].max()+1)); y0,y1=int(max(0,t[:,1].min())),int(min(n-1,t[:,1].max()+1))
        if x1<x0 or y1<y0: continue
        Y,X=np.mgrid[y0:y1+1,x0:x1+1]; X=X+.5;Y=Y+.5
        w0=((t[1,0]-X)*(t[2,1]-Y)-(t[1,1]-Y)*(t[2,0]-X))/e; w1=((t[2,0]-X)*(t[0,1]-Y)-(t[2,1]-Y)*(t[0,0]-X))/e; w2=1-w0-w1; Z=w0*t[0,2]+w1*t[1,2]+w2*t[2,2]
        m=(w0>=0)&(w1>=0)&(w2>=0)&(Z<z[y0:y1+1,x0:x1+1]-.02*k); z[y0:y1+1,x0:x1+1][m]=Z[m]; s[y0:y1+1,x0:x1+1][m]=1 if e*FRONT>0 else 2
    return (s==2).sum()/max(1,(s>0).sum()),s
m=Model('b'); box(m,(-9,-9,-9),(9,9,9),'paint',(1,1,1)); FRONT=1; r,_=look_(m.done(),20,20); FRONT=1 if r<.5 else -1
if __name__=='__main__':
    from concurrent.futures import ProcessPoolExecutor
    N=[(n,'f') for n in furn.FURN]+[(n,'t') for n in things.T]
    for n,k in N[int(sys.argv[1])::int(sys.argv[2])]:
        D=(furn.FURN if k=='f' else things.T)[n]().done(); D=house.lined(D,k=='t') if __import__('os').environ.get('LINED') else D; v=[(round(float(100*look_(D,y,p)[0]),1),y,p) for y,p in((0,-18),(35,-22),(-35,-22),(80,-20),(180,-20))]; b=max(v)
        if b[0]>.6: print(n,v,flush=True)
