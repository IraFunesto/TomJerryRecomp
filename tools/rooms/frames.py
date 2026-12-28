"""frames.py : the models whose faces change while one plays (FRMS): frames, triangles, quads; first {face, clut, page, its uv}, then a frame {clut, page, uv shift} a face"""
import os,sys,struct; sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','levels')); import s3dlib
def data(name): return open((s3dlib.CON if name[:1]=='C' and name[1:].isdigit() else s3dlib.G)+name.upper()+'.S3D','rb').read()
def frms(b):
    """(frames, [(section, face)], [[(clut, page, shift)] a frame])"""
    o=struct.unpack_from('<I',b,8)[0]; n,t,q=struct.unpack_from('<3H',b,o+4)
    if b[o:o+4]!=b'FRMS' or not 0<n<=64 or not 0<t+q<=64: return 0,[],[]
    p=o+12; F=[];A=[]
    for i in range(t+q): F.append((int(i>=t),struct.unpack_from('<H',b,p)[0])); A.append(struct.unpack_from('<2H',b,p+2)+(0,)); p+=12 if i<t else 14
    R=[A]
    for k in range(1,n): R.append([struct.unpack_from('<3H',b,p+6*i) for i in range(t+q)]); p+=6*(t+q)
    return n,F,R
if __name__=='__main__':
    import numpy as np; from PIL import Image; out=[]
    for nm in sys.argv[2:]:
        b=data(nm); n,F,R=frms(b); print(nm,n,F,[[('%04x'%a,'%04x'%c) for a,_,c in r[:1]] for r in R])
        V,_,_=s3dlib.load(nm); row=[]
        for r in R:
            c=bytearray(b)
            for (s,f),(cl,tp,sh) in zip(F,r):
                e=struct.unpack_from('<I',b,12+4*s)[0]+8+(20 if s else 16)*f
                for k in ((8,12,16,18) if s else (6,8,12)): struct.pack_into('<H',c,e+k,(struct.unpack_from('<H',b,e+k)[0]+sh)&0xffff)
                struct.pack_into('<H',c,e+10,cl)
            I=set()
            t=s3dlib.CON+'zz.S3D'; 
            open(s3dlib.G+'../../../zz_tmp.bin','wb').close() if 0 else None
            o2=s3dlib.CON; import tempfile; d=tempfile.mkdtemp().replace('\\','/')+'/'; s3dlib.CON=d; open(d+'C999.S3D','wb').write(c); V,FF,_=s3dlib.load('C999'); s3dlib.CON=o2; os.remove(d+'C999.S3D'); os.rmdir(d)
            row.append(s3dlib.render([(V,FF,(0,0,0),0)],300,300,yaw=float(os.environ.get("YAW",0))))
        out.append(np.concatenate(row+[np.zeros((300,300,3),np.uint8)]*(8-len(row)),1))
    Image.fromarray(np.concatenate(out)).save(sys.argv[1])
