"""the models inside CONGAME.BIN (thrown things, traps), as files C000.S3D ... in a work folder: never in the repository"""
import sys,os; sys.path.insert(0,os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','levels')); import s3dlib as L
D='work/con/'
def cut():
    b=open(L.G+'CONGAME.BIN','rb').read(); at=[];i=0
    while (i:=b.find(b'.S3D',i))>=0: at.append(i); i+=4
    for k,a in enumerate(at): open(D+'C%03d.S3D'%k,'wb').write(b[a:(at+[len(b)])[k+1]])
    return len(at)
if __name__=='__main__': print(cut())
