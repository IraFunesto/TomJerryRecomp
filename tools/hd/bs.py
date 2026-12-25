"""The game's drawn pages: pictures of the console's video chip (.BS), decoded
to the very same 15-bit pixels the emulated chip gives (runtime/src/mdec.c)."""
import numpy as np
_T='''11 0 1|011 1 1|0100 0 2|0101 2 1|00101 0 3|00111 3 1|00110 4 1|000110 1 2|000111 5 1|000101 6 1|000100 7 1|0000110 0 4|0000100 2 2|0000111 8 1|0000101 9 1
00100110 0 5|00100001 0 6|00100101 1 3|00100100 3 2|00100111 10 1|00100011 11 1|00100010 12 1|00100000 13 1|0000001010 0 7|0000001100 1 4|0000001011 2 3|0000001111 4 2|0000001001 5 2|0000001110 14 1|0000001101 15 1|0000001000 16 1
000000011101 0 8|000000011000 0 9|000000010011 0 10|000000010000 0 11|000000011011 1 5|000000010100 2 4|000000011100 3 3|000000010010 4 3|000000011110 6 2|000000010101 7 2|000000010001 8 2|000000011111 17 1|000000011010 18 1|000000011001 19 1|000000010111 20 1|000000010110 21 1
0000000011010 0 12|0000000011001 0 13|0000000011000 0 14|0000000010111 0 15|0000000010110 1 6|0000000010101 1 7|0000000010100 2 5|0000000010011 3 4|0000000010010 5 3|0000000010001 9 2|0000000010000 10 2|0000000011111 22 1|0000000011110 23 1|0000000011101 24 1|0000000011100 25 1|0000000011011 26 1'''
_V={}
for l in _T.replace('\n','|').split('|'):
    c,r,v=l.split(); _V[c]=(int(r),int(v))
for i in range(16): _V['000000000'+format(31-i,'05b')]=(0,16+i)
for i in range(9): _V['0000000000'+format(24-i,'05b')]=(0,32+i)
for i in range(7): _V['0000000000'+format(31-i,'05b')]=(1,8+i)
for c,r,v in ((19,1,15),(18,1,16),(17,1,17),(16,1,18),(20,6,3),(26,11,2),(25,12,2),(24,13,2),(23,14,2),(22,15,2),(21,16,2),(31,27,1),(30,28,1),(29,29,1),(28,30,1),(27,31,1)): _V['00000000000'+format(c,'05b')]=(r,v)
_L=[None]*65536
for c,(r,v) in _V.items():
    n=len(c); b=int(c,2)<<16-n
    for i in range(1<<16-n): _L[b|i]=(n,r,v)
_Z=[0,8,1,2,9,16,24,17,10,3,4,11,18,25,32,40,33,26,19,12,5,6,13,20,27,34,41,48,56,49,42,35,28,21,14,7,15,22,29,36,43,50,57,58,51,44,37,30,23,31,38,45,52,59,60,53,46,39,47,54,61,62,55,63]
_Q=np.array([2,16,16,19,16,19,22,22,22,22,22,22,26,24,26,27,27,27,26,26,26,26,27,27,27,29,29,29,34,34,34,29,
    29,29,27,27,29,29,32,32,34,34,37,38,37,35,35,34,35,38,38,40,40,40,48,48,46,46,56,56,58,69,69,83])    # in the bits' order
_C=np.array([[0x5A82,0x5A82,0x5A82,0x5A82,0x5A82,0x5A82,0x5A82,0x5A82],[0x7D8A,0x6A6D,0x471C,0x18F8,-0x18F9,-0x471D,-0x6A6E,-0x7D8B],[0x7641,0x30FB,-0x30FC,-0x7642,-0x7642,-0x30FC,0x30FB,0x7641],[0x6A6D,-0x18F9,-0x7D8B,-0x471D,0x471C,0x7D8A,0x18F8,-0x6A6E],[0x5A82,-0x5A83,-0x5A83,0x5A82,0x5A82,-0x5A83,-0x5A83,0x5A82],[0x471C,-0x7D8B,0x18F8,0x6A6D,-0x6A6E,-0x18F9,0x7D8A,-0x471D],[0x30FB,-0x7642,0x7641,-0x30FC,-0x30FC,0x7641,-0x7642,0x30FB],[0x18F8,-0x471D,0x6A6D,-0x7D8B,0x7D8A,-0x6A6E,0x471C,-0x18F9]],np.int64)
_S=(_C>>3).T      # [x][u]
def _m9(v):
    v=((v+256)&511)-256
    return np.clip(v,-128,127)
def decode(b,at,width,mbs=None):
    """-> the picture (rows, width) of 15-bit pixels; b[at:]: count, 0x3800, scale, version 2, bits"""
    n,k,q,ver=np.frombuffer(b[at:at+8],'<u2'); assert k==0x3800 and ver==2
    w=np.frombuffer(b[at+8:at+8+(len(b)-at-8)//2*2],'<u2').astype(np.int64); q=int(q)
    acc=0; have=0; p=0; blocks=[]
    def need(m):
        nonlocal acc,have,p
        while have<m:
            acc=acc<<16|(int(w[p]) if p<len(w) else 0); p+=1; have+=16
    while mbs is None or len(blocks)<6*mbs:
        t=np.zeros(64,np.int64); need(26); have-=10; c=acc>>have&1023; acc&=(1<<have)-1
        if mbs is None and c==0x1FF: break
        c=c-1024 if c>511 else c; k=0
        t[0]=np.clip((c*_Q[0]<<4)+(0 if c==0 else 8 if c<0 else -8),-0x4000,0x3FFF)
        while 1:
            need(22); x=acc>>have-16&0xFFFF
            if x>>14==2: have-=2; acc&=(1<<have)-1; break
            if x>>10==1: r=x>>4&63; c=acc>>have-22&1023; c=c-1024 if c>511 else c; have-=22
            else:
                if _L[x] is None: raise ValueError('bits at %d'%p)
                m,r,c=_L[x]; 
                if acc>>have-m-1&1: c=-c
                have-=m+1
            acc&=(1<<have)-1; k+=r+1
            if k>63: raise ValueError('block at %d'%p)
            t[_Z[k]]=np.clip((c*q*int(_Q[k])>>3<<4)+(0 if c==0 else 8 if c<0 else -8),-0x4000,0x3FFF)
        blocks.append(t)
    B=np.array(blocks).reshape(-1,8,8); B=B[:len(B)//6*6]
    T=(np.einsum('xu,ncu->nxc',_S,B)+0x4000)>>15; T=((T+32768)&65535)-32768
    O=_m9((np.einsum('xu,ncu->ncx',_S,T)+0x4000)>>15).reshape(-1,6,8,8)
    cr,cb=(np.repeat(np.repeat(O[:,i],2,1),2,2) for i in (0,1))
    y=np.concatenate([np.concatenate([O[:,2],O[:,3]],2),np.concatenate([O[:,4],O[:,5]],2)],1)
    r=_m9(y+((359*cr+128)>>8)); g=_m9(y+(((-88*cb&~31)+(-183*cr&~7)+128)>>8)); bl=_m9(y+((454*cb+128)>>8))
    f=lambda v: np.minimum((v+128+4)>>3,31)
    M=(f(r)|f(g)<<5|f(bl)<<10).astype(np.uint16)
    mw=width//16; mh=len(M)//mw
    return M[:mw*mh].reshape(mw,mh,16,16).transpose(1,2,0,3).reshape(mh*16,mw*16)
