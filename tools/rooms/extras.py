"""extras.py : parts of the walls too much their own to be a relief, by room: fn(model, faces, name) -> the faces they replace"""
from shells import *; from shapes import *; from relief import *
SHELL={}
W_=(238,240,246)
def turned_post(m,x,y0,y1,z,r,mat='paint',col=W_,n=20):
    """a baluster from y1 (its foot) up to y0, thick and thin"""
    h=y1-y0; p=[(0,0),(.62,.0),(.62,.05),(.95,.08),(.95,.12),(.5,.16),(.42,.20),(.55,.30),(.86,.42),(1,.52),(.9,.62),(.5,.72),(.45,.76),(.95,.80),(1.05,.84),(.8,.88),(1.1,.91),(1.1,1),(0,1)]
    lathe(m,[(a*r,y0+b*h) for a,b in p],(x,0,z),mat,col,n=n)
def hall(m,F,name):
    done={(s,f) for s,f,cl,tp,p,uv,c in F if cl==0x003D and 240<p[:,2].min() and p[:,2].max()<262 and p[:,0].min()>=-512 and p[:,0].max()<=480 and np.ptp(p[:,1])>60}
    if len(done)<14: print('!! hall stairs not found in',name)
    z=254.; L=lambda x:-195-(x+417)*.5805
    t=T('paint',W_,*grooves_v([-390+43.4*i for i in range(21)],2.6,-4.5,(-1000,1000)),(-1000,-24,1000,50,7,3))
    for q in([(-7,-433),(477,-433),(-7,1),(477,1)],[(-417,-195),(-7,-433),(-417,1),(-7,1)]): lay(m,t,[(x,y,z) for x,y in q[::2]+q[1::2]],0,q=q[::2]+q[1::2])
    slab(m,[(-419,-194),(-7,-432),(-84,-432),(-419,-240)],z-12,z+6,'paint',W_,bev=3)
    tube(m,[(-419,-192,z-4),(-5,-432,z-4)],5,'paint',(226,218,232),n=10)
    for k in range(3):
        x,y=-412+105*k,-315-67*k
        sheet(m,[[(a,b,z+3) for a in np.linspace(x+8,x+112,5)] for b in np.linspace(max(y+4,-433),min(L(x)+20,y+150),6)],'paint',(228,230,238),out=(0,0,-1))
        if y>-433: box(m,(x,y,z-14),(x+122,y+13,z+76),'paint',W_,r=5,n=3,grid_=(4,1,2)); turned_post(m,x+58,-436,y,z+22,17 if k else 19)
    box(m,(-508,-224,z-10),(-416,3,z+70),'paint',W_,r=4,n=3,grid_=(3,7,2)); box(m,(-496,-200,z-12.5),(-428,-34,z),'paint',(226,230,238),r=3,n=2,grid_=(2,5,1)); box(m,(-513,-26,z-15),(-411,3,z+72),'paint',W_,r=4,n=2)
    box(m,(-513,-247,z-16),(-411,-223,z+74),'paint',W_,r=8,n=4,grid_=(3,1,2)); turned_post(m,-463,-436,-246,z+26,30,n=28)
    sheet(m,[[(x,y,z+84) for x in np.linspace(-509,20,16)] for y in np.linspace(-434,-190,8)],'paint',(150,166,190),out=(0,0,-1))
    # the gate on the first step, where it is shut
    g={(s,f) for s,f,cl,tp,p,uv,c in F if cl in(0x0DBF,0x0DFC,0x0DBE) and p[:,2].max()<320}
    if g:
        done|=g; I=(236,238,232); y0,y1=-309,-104; zc=267
        tube(m,curve([(-713,y0,zc),(-620,y0,zc),(-528,y0,zc),(-517,y0+8,zc),(-516,(y0+y1)/2,zc),(-519,y1-12,zc),(-534,y1,zc),(-620,y1,zc),(-713,y1,zc)],50),5,'paint',I,n=10)
        for i in range(6): x=-692+i*31; tube(m,[(x,y0,zc),(x,y1,zc)],3.6,'paint',I,n=10,cap=False)
        box(m,(-544,y0-8,zc-9),(-512,y0+14,zc+9),'paint',I,r=4,n=3)
        box(m,(-758,-314,252),(-712,-95,272),'paint',(226,216,246),r=4,n=3,grid_=(2,8,1)); r=[(-749,-303),(-722,-303),(-722,-106),(-749,-106)]
        for a,b in zip(r,r[1:]+r[:1]): tube(m,[(*a,251.4),(*b,251.4)],1.7,'paint',(240,120,140),n=6,cap=False)
        for x in(-737,-566): box(m,(x-15,-97,254),(x+15,-88,290),'iron',(92,60,36),r=3,n=2)
    return done
SHELL[0]=hall
def steps(m,x0,x1,z,n,rise,run,lean,mat,col,top,mt,wall,y1,side=0):
    """a flight that goes up and away, seen through an opening from x0 to x1 up to y1; lean: how far each step starts further right"""
    for k in range(n):
        y=-rise*(k+1); a=x0+4+lean*k; zz=z+run*k
        if y<y1-20: break
        box(m,(a,y+9,zz),(x1+2,2,zz+run*(n-k)+4),mat,col,r=2,n=2,grid_=(5,2,1)); box(m,(a-7,y,zz-8),(x1+2,y+11,zz+run+3),mt,top,r=4,n=3,grid_=(5,1,1))
    zb=z+run*n+2
    sheet(m,[[(x,y,zb) for x in np.linspace(x0-2,x1+2,8)] for y in np.linspace(y1,3,12)],'rough',wall,out=(0,0,-1))
    for x,s in((x0,1),(x1,-1)): sheet(m,[[(x,y,q) for q in np.linspace(z-2,zb,6)] for y in np.linspace(y1,3,12)],'rough',wall,out=(s,0,0))
def landing(m,F,name):
    done={(s,f) for s,f,cl,tp,p,uv,c in F if cl==0x10FF}
    if done:
        steps(m,-764,-510,296,6,72,24,38,'paint',(214,212,222),(92,152,118),'cloth',(226,214,206),-428)
        tube(m,curve([(-752,-190,300),(-700,-262,330),(-640,-350,370),(-590,-430,410)],16),8,'woodx',(206,160,116),n=12)
    return done
SHELL[10]=landing
def cellar(m,F,name):
    done={(s,f) for s,f,cl,tp,p,uv,c in F if cl==0x00FE}
    if done:
        P=np.concatenate([p for s,f,cl,tp,p,uv,c in F if cl==0x00FE]); steps(m,P[:,0].min(),P[:,0].max(),440,6,64,24,38,'rough',(214,202,184),(226,214,196),'rough',(206,192,172),-444)
    return done
SHELL[9]=cellar
def bedroom(m,F,name):
    done={(s,f) for s,f,cl,tp,p,uv,c in F if cl in(0x07BC,0x07BD)}
    a=lambda x:-246-50*math.exp(-((x-298)/120)**4*1.0) if abs(x-298)<234 else -246
    X=np.linspace(64,532,53); G=lambda z:[[(x,y,z+(2.5 if any(abs(x-g)<5 for g in(142,220,298,376,454)) else 0)) for x in X] for y in [0]]
    sheet(m,[[(x,a(x)+(0-a(x))*t,300+(3 if any(abs(x-g)<4.6 for g in(142,220,298,376,454)) else 0)) for x in X] for t in np.linspace(0,1,14)],'woody',(96,166,200),out=(0,0,-1))
    tube(m,curve([(x,a(x),304) for x in np.linspace(60,536,27)],70),8,'woodx',(150,206,232),n=12)
    for x in(62,534): box(m,(x-9,-262,294),(x+9,0,314),'woody',(120,184,214),r=4,n=3,grid_=(1,8,1)); ball(m,(x,-270,304),12,'gloss',(170,216,236),n=16)
    return done
SHELL[11]=bedroom
def dress(m,F,name): return set()
