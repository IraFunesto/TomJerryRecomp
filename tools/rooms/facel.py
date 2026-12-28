"""every face of a model: section, number, clut, page, box, mean colour"""
import sys,struct; sys.path.insert(0,'../levels')
import s3dlib as L,numpy as np
def faces(name):
    b=open(L.G+name.upper()+'.S3D','rb').read(); W=lambda a:struct.unpack_from('<I',b,a)[0]; H=lambda a:struct.unpack_from('<h',b,a)[0]; U=lambda a:struct.unpack_from('<H',b,a)[0]
    vs=W(4); V=np.array([struct.unpack_from('<3h',b,vs+8+8*i) for i in range(H(vs+4))]); o=[]
    for sec in range(4):
        s=W(12+4*sec); n=H(s+4); q=sec&1
        for f in range(n):
            e=s+8+(20 if q else 16)*f; vi=[U(e+2*k)>>3 for k in range(4 if q else 3)]; uv=[U(e+8),U(e+12),U(e+16) if q else U(e+6)]+([U(e+18)] if q else []); cl=U(e+10); tp=U(e+14)
            u=np.linspace(.1,.9,5); g=np.array([(a,c) for a in u for c in u if q or a+c<1]); uu=np.array([x&255 for x in uv],float); vv=np.array([x>>8 for x in uv],float)
            w=np.stack([(1-g[:,0])*(1-g[:,1]),g[:,0]*(1-g[:,1]),(1-g[:,0])*g[:,1],g[:,0]*g[:,1]],1) if q else np.stack([1-g.sum(1),g[:,0],g[:,1]],1)
            t=L.texel(tp&0x1ff,cl,w@uu,w@vv); c=L.rgb(t)[t!=0]; o.append((sec,f,cl,tp,V[vi],uv,c.mean(0) if len(c) else np.zeros(3)))
    return V,o
if __name__=='__main__':
    V,o=faces(sys.argv[1])
    for sec,f,cl,tp,p,uv,c in o: print('%d.%d cl%04X tp%04X x%d..%d y%d..%d z%d..%d rgb%s'%(sec,f,cl,tp,p[:,0].min(),p[:,0].max(),p[:,1].min(),p[:,1].max(),p[:,2].min(),p[:,2].max(),tuple(int(x) for x in c)))
