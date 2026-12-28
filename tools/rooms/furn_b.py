"""furn_b.py : garden, alley, cellar, landing, bedroom, nursery, bathroom, attic"""
from furn_a import *
import furn_a as A_
F={}
def reg(f): F[f.__name__]=f; return f
# ---------------------------------------------------------------- garden
def pot(m,c,y0,y1,r,z=0,sz=1,col=(206,120,72)):
    lathe(m,[(0,y0+5),(r*.86,y0+5),(r*.9,y0),(r,y0-1),(r*1.03,y0+3),(r*1.02,y0+(y1-y0)*.26),(r*.92,y0+(y1-y0)*.3),(r*.7,y1),(0,y1)],(c[0],0,z),'clay',col,n=28,sz=sz)
def foliage(m,c,R,seed,n=420,s=9,col=(84,150,74),dark=(40,96,52)):
    """a clipped bush: a rough body and leaves on it. R(y) -> radius"""
    q=random.Random(seed); y0,y1=c[1],c[2]; Y=np.linspace(y0,y1,26)
    sheet(m,[[(c[0]+R(y)*.93*(1+.05*math.sin(a*5+y*.13))*math.cos(a),y,c[3]+R(y)*.93*c[4]*(1+.05*math.sin(a*5+y*.13))*math.sin(a)) for a in np.arange(26)*2*math.pi/26] for y in Y],'leafy',lerp(col,dark,.55),out=None,wrap=True)
    for i in range(n):
        y=y0+(y1-y0)*q.random()**.8; a=q.uniform(0,2*math.pi); r=R(y); d=V3(math.cos(a),-.5,math.sin(a)*c[4]); d/=np.linalg.norm(d); p=V3(c[0]+r*.93*math.cos(a),y,c[3]+r*.93*c[4]*math.sin(a)); t=np.cross(d,(0,1,0)); t/=np.linalg.norm(t); up=V3(0,-1,0)+d*q.uniform(.15,.6); up/=np.linalg.norm(up); k=s*q.uniform(.7,1.2)*(.55+.45*min(1,r/25)); t=t*math.cos(q.uniform(-.7,.7))+up*math.sin(q.uniform(-.5,.5)); L=lerp(col,(186,226,120) if q.random()<.3 else dark,q.uniform(0,.5))
        sheet(m,[[p-t*.05*k,p+t*.05*k],[p+up*k*.8-t*.42*k+d*2,p+up*k*.8+t*.42*k+d*2],[p+up*k*1.9-t*.03*k+d*3,p+up*k*1.9+t*.03*k+d*3]],'leaf',L,out=d)
@reg
def firtree():
    m=Model('firtree'); foliage(m,(0,-276,-52,9,.82),lambda y:max(1,40*min(1,((-y-52)/44+.6))*min(1,((y+280)/150))**.60 if y>-279 else 1),5,n=520); tube(m,[(0,-56,8),(0,-40,8)],5,'bark',(120,80,48),n=8)
    pot(m,(3,0),-46,0,32,z=8,sz=.8); lathe(m,[(0,-41),(27,-40)],(3,0,8),'rough',(52,38,30),n=24,sz=.8,out=(0,-1,0)); return m
@reg
def grdntabl():
    m=Model('grdntabl'); C=(244,238,160); M_=(178,182,208)
    lathe(m,[(0,-121.5),(68,-121.5),(72,-120),(73,-117),(71,-114),(66,-113),(0,-113)],(0,0,0),'gloss',C,n=52); lathe(m,[(0,-113),(26,-112),(27,-104),(20,-98),(0,-97)],(0,0,0),'brass',M_,n=28)
    for a in(-90,30,150): c,s=math.cos(math.radians(a)),math.sin(math.radians(a)); tube(m,curve([(c*12,-100,s*12),(c*17,-60,s*17),(c*24,-22,s*24),(c*44,-5,s*44),(c*60,0,s*60)],16),4.2,'brass',M_,n=10); ball(m,(c*61,-1,s*61),(5,4,5),'iron',(110,112,130),n=10)
    g=(-22,0,14); lathe(m,[(0,-125),(11.6,-125),(12.4,-140),(13.4,-152)],g,'gloss',(246,232,150),n=26,out=None); lathe(m,[(0,-152),(13.2,-152)],g,'gloss',(250,242,190),n=24,out=(0,-1,0)); lathe(m,[(0,-121.8),(13,-121.8),(14,-124),(17,-174),(17.6,-176),(16.4,-176),(15.6,-172)],g,'glass',(222,216,240),n=28,out='keep') if 0 else None; lathe(m,[(13,-122),(14.4,-140),(15.4,-152.5)],g,'gloss',(246,234,166),n=28); lathe(m,[(15.4,-152.5),(17,-174),(17.8,-176)],g,'glass',(222,216,240),n=28); lathe(m,[(17.8,-176),(16.4,-175),(14.6,-152.4)],g,'glass',(204,198,228),n=28,out='keep') if 0 else tube(m,[(g[0]+17.3*math.cos(a),-175.6,g[2]+17.3*math.sin(a)) for a in np.linspace(0,2*math.pi,28)],1,'gloss',(240,238,250),n=6,cap=False)
    for (x0,x1,z) in((-30,-31,10),(-14,18,9)):
        for i in range(12): t0,t1=i/12,(i+1)/12; f=lambda t:(x0+(x1-x0)*t,-150-73*t*(1 if x0<-20 else .9),z); tube(m,[f(t0),f(t1)],3,'gloss',(218,40,54) if i%2 else (248,246,244),n=10)
    return m
def birch(m,P,R,seed):
    q=random.Random(seed); C=curve(P,26); r=np.interp(np.linspace(0,1,26),np.linspace(0,1,len(R)),R); tube(m,C,list(r),'birch',(232,226,228),n=18)
    for i in range(7): k=q.randrange(3,23); a=q.uniform(0,2*math.pi); d=V3(math.cos(a),0,math.sin(a)); p=V3(*C[k])+d*r[k]*.98; ball(m,p,(3.4+2*abs(d[2]),2.6,3.4+2*abs(d[0])),'bark',(86,72,70),n=8)
def soil(m,c,rx,rz,y=0,col=(84,62,42)):
    n=30; q=random.Random(int(c[0]*7+rx)); w=[1+.10*q.uniform(-1,1) for _ in range(n)]
    sheet(m,[[(c[0]+rx*k*w[i]*math.cos(2*math.pi*i/n),y-h,c[1]+rz*k*w[i]*math.sin(2*math.pi*i/n)) for i in range(n)] for k,h in((0,6),(.45,5.4),(.8,3),(.97,.4))],'rough',col,out=(0,-1,0),wrap=True)
    for i in range(n): a=2*math.pi*i/n+.1; p=V3(c[0]+rx*.93*w[i]*math.cos(a),y,c[1]+rz*.93*w[i]*math.sin(a)); [sheet(m,[[p+V3(-1.8,0,0),p+V3(1.8,0,0)],[p+V3(dx-.3,-13,dz),p+V3(dx+.3,-13,dz)]],'leaf',(104,170,70),out=o) for dx,dz in((q.uniform(-6,6),q.uniform(-5,5)),) for o in((0,0,-1),(0,0,1))]
@reg
def tree3():
    m=Model('tree3'); birch(m,[(-26,0,8),(-28,-140,2),(-35,-300,-30),(-38,-446,-54)],[15,11,10,8],1); birch(m,[(12,0,-10),(30,-130,-16),(42,-240,-24),(44,-440,-34)],[17,13.5,12,11],2); soil(m,(0,0),58,58); return m
@reg
def tree4():
    m=Model('tree4'); birch(m,[(10,0,0),(6,-160,-2),(-6,-310,-6),(-13,-470,-10)],[19,15,13,12],3); birch(m,[(8,-200,-2),(24,-330,-8),(48,-466,-18)],[10,8,5.5],4); soil(m,(12,0),42,42); return m
@reg
def hammockt():
    m=Model('hammockt'); birch(m,[(-350,0,30),(-356,-160,30),(-370,-300,34),(-398,-470,42)],[19,15,13,12],5); birch(m,[(-354,-190,30),(-336,-330,22),(-322,-462,14)],[10,8,6],6)
    birch(m,[(338,0,30),(322,-140,-10),(306,-290,-70),(290,-436,-124)],[16,12,10,8],7); birch(m,[(372,0,34),(388,-150,26),(402,-260,14),(404,-436,0)],[17,14,12,11],8); soil(m,(-347,38),42,44); soil(m,(360,38),58,60)
    f=lambda x:-150+54*(1-((x-15)/218)**2)*.9; X=np.linspace(-200,230,34); Z=np.linspace(-72,122,12)
    for k,(a,b) in enumerate(zip(X,X[1:])):
        c=(96,164,204) if (k//2)%2 else (142,196,222); [sheet(m,[[(x,f(x)+7*(1-((z-25)/97)**2)+dy,z) for x in(a,b)] for z in Z],'woven',c,out=(0,s,0)) for s,dy in((-1,0),(1,2.4))]
    for z in(-73,123):
        tube(m,[(x,f(x),z) for x in X],2.4,'cloth',(238,232,226),n=6)
        for x in np.linspace(-190,220,22): lathe(m,[(0,f(x)-1),(3,f(x)+2),(6,f(x)+15),(0,f(x)+12)],(x,0,z),'cloth',(246,242,236),n=8,out=None); tube(m,[(x+9,f(x),z),(x+9,f(x)+9,z)],1,'cloth',(238,232,226),n=5)
    for s,x,e in((-1,-200,(-356,-216,30)),(1,230,(384,-218,28))):
        tube(m,[(x,-150,-78),(x,-150,128)],4,'woodz',OAK,n=10); [tube(m,curve([(x,-150,z),(x+(e[0]-x)*.5,-176,z+(e[2]-z)*.5),e],8),1.5,'cloth',(226,208,220),n=6) for z in np.linspace(-68,118,8)]; tube(m,[(e[0]+17*math.cos(a),e[1]+3*math.sin(a),e[2]+17*math.sin(a)) for a in np.linspace(0,2*math.pi,20)],2.6,'cloth',(226,208,220),n=7,cap=False)
    return m
LET={'S':[[(5,-8),(2,-10),(-2,-10),(-5,-8),(-5,-3),(-2,0),(2,0),(5,3),(5,8),(2,10),(-2,10),(-5,8)]],'P':[[(-5,10),(-5,-10),(2,-10),(5,-8),(5,-2),(2,0),(-5,0)]],'I':[[(0,-10),(0,10)]],'K':[[(-5,-10),(-5,10)],[(5,-10),(-5,1),(5,10)]],'E':[[(5,-10),(-5,-10),(-5,10),(5,10)],[(-5,0),(3,0)]],'T':[[(-6,-10),(6,-10)],[(0,-10),(0,10)]],'O':[[(0,-10),(-5,-8),(-6,0),(-5,8),(0,10),(5,8),(6,0),(5,-8),(0,-10)]],'M':[[(-6,10),(-6,-10),(0,4),(6,-10),(6,10)]],'J':[[(5,-10),(5,6),(2,10),(-2,10),(-5,7)]],'R':[[(-5,10),(-5,-10),(2,-10),(5,-8),(5,-2),(2,0),(-5,0)],[(0,0),(5,10)]],'Y':[[(-6,-10),(0,0),(6,-10)],[(0,0),(0,10)]]}
def word(m,w,c,h,z,col,r=2.2,step=.72,flat=None):
    """letters as painted strokes in the plane z"""
    s=h/20
    for i,ch in enumerate(w):
        x=c[0]+(i-(len(w)-1)/2)*h*step
        for p in LET[ch]: tube(m,[(x+a*s,c[1]+b*s,z) for a,b in p],r,'gloss',col,n=6)
@reg
def kennel_1():
    m=Model('kennel_1'); Y=(232,190,84); R=(204,84,60)
    for s in(-1,1): sheet(m,[[(s*76,y,z) for z in np.linspace(-98,98,9)] for y in np.linspace(-122,0,6)],'paint',Y,out=(s,0,0)); [tube(m,[(s*76.6,-122,z),(s*76.6,0,z)],1.8,'paint',(244,226,170),n=6) for z in np.linspace(-98,98,7)]
    H=lambda x:-122-80*(1-abs(x)/76)
    n=20; arc=[(-46,0),(-46,-40)]+[(46*math.cos(a)*1,-44-34*math.sin(a)) for a in np.linspace(math.pi,0,n)]+[(46,-40),(46,0)]
    out=[(-76,0),(-76,-60)]+[(x,H(x)) for x in np.linspace(-76,76,n)]+[(76,-60),(76,0)]
    for z,o in((-98,(0,0,-1)),): sheet(m,[[(a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t,z) for a,b in zip(arc,out)] for t in np.linspace(0,1,5)],'paint',Y,out=o)
    sheet(m,[[(x*k,y*k if k else y,98) for x,y in out] for k in(1,.5,.01)],'paint',Y,out=(0,0,1)); sheet(m,[[(x,y,z) for x,y in arc] for z in(-98,-80,-20,60)],'paint',(120,80,40),out='keep') if 0 else [sheet(m,[[(x,y,z) for x,y in q] for z in(-98,-60,0,80)],'paint',(110,76,40),out=o) for q,o in((arc[:3],(1,0,0)),(arc[2:-2],(0,1,0)),(arc[-3:],(-1,0,0)))]
    sheet(m,[[(x,y,80) for x in np.linspace(-46,46,5)] for y in(-78,-40,0)],'paint',(46,34,24),out=(0,0,-1)); sheet(m,[[(x,-.6,z) for x in np.linspace(-46,46,4)] for z in(-98,0,80)],'boards',(120,86,50),out=(0,-1,0))
    tube(m,[(x,y,-100) for x,y in arc],3.4,'paint',(246,232,184),n=8)
    for x in(-58,58): tube(m,[(x,-2,-99),(x,H(x)+4,-99)],2.2,'paint',(246,232,184),n=6)
    bx(m,(-52,-140,-108),(52,-98,-98),'paint',(244,244,228),r=3); [bx(m,lo,hi,'paint',(206,170,96),r=2) for lo,hi in(((-55,-143,-111),(55,-137,-98)),((-55,-101,-111),(55,-95,-98)),((-55,-143,-111),(-49,-95,-98)),((49,-143,-111),(55,-95,-98)))]; word(m,'SPIKE',(0,-119),24,-109.5,(46,40,36),r=2.6)
    for s in(-1,1):
        e=V3(s*104,-90,0); t=V3(0,-212,0); d=t-e; nrm=V3(s*122,-104,0)/160.3
        for i in range(5):
            for j in range(7):
                a=e+d*(i/5); b=e+d*min(1,(i+1.25)/5); z0=-109+31.2*j+(8 if i%2 else 0)*(1 if j else 0); z1=min(109,-109+31.2*(j+1)-1.6+(8 if i%2 else 0)); q=((i*7+j*3)%5)/5
                sheet(m,[[a+nrm*5+V3(0,0,z0),a+nrm*5+V3(0,0,z1)],[b+nrm*1.6+V3(0,0,z0),b+nrm*1.6+V3(0,0,z1)]],'paint',lerp(R,(240,130,90),q*.4),out=tuple(nrm)); sheet(m,[[a+nrm*5+V3(0,0,z0),a+nrm*5+V3(0,0,z1)],[a+V3(0,0,z0),a+V3(0,0,z1)]],'paint',lerp(R,(90,20,20),.35),out=tuple(-d))
        for z,o in((-109,(0,0,-1)),(109,(0,0,1))): sheet(m,[[p+nrm*k+V3(0,0,z) for p in(e,e+d*.5,t)] for k in(5,-7)],'paint',(220,104,72),out=o); sheet(m,[[p-nrm*7+V3(0,0,zz) for p in(e,e+d*.5,t)] for zz in(z,z*.88)],'paint',(150,60,44),out=tuple(-nrm))
        sheet(m,[[p+V3(0,0,z)-nrm*1 for z in np.linspace(-109,109,5)] for p in(e,e+d*.5,t)],'paint',(150,60,44),out=tuple(-nrm))
    tube(m,[(0,-212,-110),(0,-212,110)],5,'paint',(224,104,72),n=10); return m
@reg
def mower():
    m=Model('mower'); G=(40,150,62); S=(126,156,184)
    Z=[(-61,-6),(-62,-24),(-54,-42),(-38,-55),(-18,-58),(0,-50),(8,-34)]; sheet(m,[[(x,y,z) for x in np.linspace(-54,54,9)] for z,y in Z],'gloss',G,out=(0,-1,-.5)); sheet(m,[[(x,y+3,z+(3 if z<-30 else 0)) for x in np.linspace(-54,54,9)] for z,y in Z],'iron',(40,60,44),out=(0,1,.4))
    for s in(-1,1): sheet(m,[[(s*54,y+(0 if k else 0)+(-8-y)*(1-k),z*k-24*(1-k)) for z,y in Z] for k in(1,.5,0)],'gloss',G,out=(s,0,0)); sheet(m,[[(s*54,y,z) for z,y in((8,-34),(8,-10),(-61,-6))]for y_ in(0,)]+[[(s*54,-14,-24)]*3],'gloss',G,out=(s,0,0)); disc(m,(s*50,-17,-4),[(0,8),(6,8),(8,6),(15,6),(17,3),(17,-6),(14,-8)],'iron',(58,56,60),ax=(s,0,0),n=26); disc(m,(s*50,-17,-4),[(0,9),(5,8.6),(9,6.4)],'gloss',(236,206,60),ax=(s,0,0),n=16)
    for i in range(6):
        a=i*math.pi/3; tube(m,[(x,-20+11*math.sin(a+x*.02),-30+11*math.cos(a+x*.02)) for x in np.linspace(-50,50,10)],1.5,'brass',CHROME,n=5)
    bx(m,(-29,-80,-24),(29,-42,34),'gloss',S,r=5,n=3,grid_=(3,2,3)); bx(m,(-24,-86,-14),(24,-78,24),'gloss',(168,190,210),r=3); [bx(m,(x-2.4,-76,-27),(x+2.4,-48,-22),'gloss',(40,140,190) if i%2 else (40,56,80),r=1.2,n=1) for i,x in enumerate(np.linspace(-22,22,8))]; tube(m,[(20,-84,6),(20,-98,6)],4,'brass',CHROME,n=10); lathe(m,[(0,-36),(41,-36),(42,-28),(41,-16),(0,-16)],(0,0,20),'gloss',(110,130,150),n=4) if 0 else bx(m,(-42,-38,8),(42,-14,34),'gloss',(118,140,162),r=4)
    for s in(-1,1): tube(m,[(s*36,-30,26),(s*38,-90,58),(s*38,-128,84)],3.8,'brass',(190,176,166),n=10); tube(m,curve([(s*38,-124,82),(s*38,-158,104),(s*34,-172,112),(s*18,-174,113),(0,-174,113)],12),4.8,'gloss',(74,52,42),n=10)
    return m
def reed(m,p,h,seed,col):
    q=random.Random(seed)
    for i in range(6):
        a=i*math.pi/3+q.uniform(-.3,.3); d=V3(math.cos(a),0,math.sin(a)); w=np.cross(d,(0,1,0)); k=h*q.uniform(.62,1); b=V3(*p)+d*3; S=[(0,2.6,0),(.3,3.8,.05),(.65,3,.16),(1,.2,.34)]
        G=[[b+V3(0,-k*t,0)+d*k*o-w*s,b+V3(0,-k*t,0)+d*(k*o-1),b+V3(0,-k*t,0)+d*k*o+w*s] for t,s,o in S]; c=lerp(col,(190,220,120),q.uniform(0,.3)); sheet(m,G,'leaf',c,out=tuple(d+V3(0,-.2,0))); sheet(m,G,'leaf',lerp(c,(20,50,20),.25),out=tuple(-d))
@reg
def pond2():
    m=Model('pond2'); q=random.Random(1)
    n=34
    for i in range(n):
        a0=2*math.pi*i/n; a=a0; e=lambda a,k:(k*131*np.sign(math.cos(a))*abs(math.cos(a))**.8,k*89*np.sign(math.sin(a))*abs(math.sin(a))**.8-2)
        x,z=e(a,1); x2,z2=e(a+.02,1); t=math.degrees(math.atan2(z2-z,x2-x)); o=Model('b'); L=math.hypot(*(V3(*e(a+math.pi/n,1),0)-V3(*e(a-math.pi/n,1),0))[:2]); bx(o,(-L*.47,-15,-14),(L*.47,0,13),'rough',lerp((176,112,86),(206,146,112),q.random()),r=3.4,n=2,grid_=(2,1,2)); m.put(o,(x,q.uniform(-1,1),z),turned((-t,'y')))
    sheet(m,[[(118*k*math.cos(a),-8,-3+78*k*math.sin(a)) for a in np.arange(36)*2*math.pi/36] for k in(0,.35,.7,1.04)],'water',(112,176,216),out=(0,-1,0),wrap=True)
    for i,(p,h,c) in enumerate((((-66,0,-80),75,0),((96,0,-79),80,0),((-82,0,-96),59,0),((-101,0,-78),85,0),((-130,0,-98),43,0),((-124,0,75),53,1),((107,0,-98),55,0),((72,0,21),52,1),((80,0,5),31,1),((-124,0,92),68,1),((-114,0,-94),80,0))): reed(m,p,h,i+3,((52,104,44),(140,190,92))[c])
    for x,z,r in((30,20,17),(10,34,12),(-40,8,15)): lathe(m,[(0,-9.6),(r*.6,-9.4),(r,-10.4),(r*.96,-8.6)],(x,0,z),'leaf',(96,164,78),n=18,out=(0,-1,0))
    disc(m,(28,-11,18),[(0,3),(4,3),(7,6),(9,9)],'cloth',(244,190,214),ax=(0,-1,0),n=8); return m
def stones(name,S):
    m=Model(name); q=random.Random(name)
    for x,z,rx,rz,t in S:
        n=26; w=[1+.055*math.sin(3*2*math.pi*i/n+t)+.03*q.uniform(-1,1) for i in range(n)]
        sheet(m,[[(x+rx*k*w[i]*math.cos(2*math.pi*i/n),-h,z+rz*k*w[i]*math.sin(2*math.pi*i/n)) for i in range(n)] for k,h in((0,5),(.5,5),(.86,4.6),(.95,3.4),(1,0))],'rough',(214,208,184),out=(0,-1,0),wrap=True)
    return m
F['stone01']=lambda:stones('stone01',((-26,0,56,46,0),(60,-46,20,18,1),(63,34,19,20,2),(-22,-66,24,13,3)))
F['stone02']=lambda:stones('stone02',((-32,-4,50,54,1),(44,34,38,34,2),(46,-54,18,16,0)))
F['stone03']=lambda:stones('stone03',((2,0,60,58,2),(-68,-60,14,13,1),(68,62,14,12,0)))
@reg
def tree_1():
    m=Model('tree_1'); n=44; C=curve([(0,6,10),(0,-60,8),(6,-200,4),(-4,-330,2),(2,-456,4)],34); G=[]
    for k,c in enumerate(C):
        t=k/33; r=41+30*math.exp(-t*9)+5*math.sin(t*5); G.append([(c[0]+(r*(1+(.20*math.exp(-t*8))*math.cos(a*5+.5))+3.2*math.sin(a*9+t*7+2*math.sin(t*9))+1.6*math.sin(a*17-t*11))*math.cos(a)*1.0,c[1],c[2]+(r*(1+(.2*math.exp(-t*8))*math.cos(a*5+.5))+3.2*math.sin(a*9+t*7+2*math.sin(t*9)))*math.sin(a)*.94) for a in np.arange(n)*2*math.pi/n])
    sheet(m,G,'bark',(130,104,72),out=None,wrap=True); soil(m,(0,18),96,98); return m
# ---------------------------------------------------------------- alley
@reg
def crate():
    m=Model('crate'); W_=(200,158,94); D=(146,112,62)
    bx(m,(-46,-84,-46),(46,-2,46),'boards' if 0 else 'woodx',D,r=1.5,grid_=(2,2,2))
    for y in(-80,-59,-38,-17):
        for s in(-1,1): bx(m,(-49,y-9,s*47-2.5),(49,y+9,s*47+2.5),'woodx',lerp(W_,D,((y*7)%5)/9),r=1.6,n=1,grid_=(3,1,1)); bx(m,(s*47-2.5,y-9,-49),(s*47+2.5,y+9,49),'woodz',lerp(W_,D,((y*3)%5)/9),r=1.6,n=1,grid_=(1,1,3))
    for x in(-43,43):
        for z in(-43,43): bx(m,(x-8,-93,z-8),(x+8,0,z+8),'woody',W_,r=2.4,grid_=(1,4,1))
    for i in range(5): z=-39+19.6*i; bx(m,(-51,-93,z-9),(51,-85,z+9),'woodx',lerp(W_,(226,190,128),(i*3%5)/5),r=2,grid_=(3,1,1)); [disc(m,(x,-93,z),[(0,1),(2,.8),(2.4,0)],'iron',(90,84,80),ax=(0,-1,0),n=8) for x in(-43,43)]
    for s in(-1,1): tube(m,[(-38,-16,s*51),(38,-76,s*51)],5,'woodx',W_,n=8,square=.4); tube(m,[(s*51,-16,-38),(s*51,-76,38)],5,'woodz',W_,n=8,square=.4)
    return m
PIPE=(150,152,158)
def pipe(m,P,r,J):
    tube(m,curve(P,40) if 0 else P,r,'brass',PIPE,n=20)
    for a,b,k in J: a,b=V3(*a),V3(*b); d=(b-a)/np.linalg.norm(b-a); tube(m,[a,a+d*2,b-d*2,b],[r+1,k,k,r+1],'brass',(168,170,176),n=20); [tube(m,[a+(b-a)*t-d*1.5,a+(b-a)*t+d*1.5],k+1.8,'brass',(196,198,204),n=20) for t in(.12,.88)]
def soft(P,k=14):
    """rounds the corners of a line"""
    P=[V3(*p) for p in P]; o=[P[0]]
    for a,b,c in zip(P,P[1:],P[2:]):
        u=(a-b)/np.linalg.norm(a-b); v=(c-b)/np.linalg.norm(c-b); d=min(k,np.linalg.norm(a-b)*.45,np.linalg.norm(c-b)*.45); p,q=b+u*d,b+v*d
        for t in np.linspace(0,1,7): o.append(p*(1-t)**2+b*2*t*(1-t)+q*t*t)
    return [tuple(p) for p in o+[P[-1]]]
@reg
def dpipe():
    m=Model('dpipe'); pipe(m,soft([(-182,-2,0),(-182,-62,0),(20,-150,0),(168,-172,0),(168,-356,0)],22),14,[((0,-141,0),(34,-152,0),18),((168,-226,0),(168,-262,0),18),((-182,-2,0),(-182,-16,0),16)]); return m
@reg
def dpipe2():
    m=Model('dpipe2'); pipe(m,soft([(-16,-2,0),(-24,-98,0),(26,-166,0),(12,-300,0),(13,-449,0)],20),14,[((12,-286,0),(13,-322,0),18),((-16,-2,0),(-17,-16,0),16)]); return m
@reg
def fence():
    m=Model('fence'); W_=(224,214,176)
    for z in(147,70,-6,-78,-148):
        o=Model('p'); slab(o,[(-19,-1),(-19,-216),(0,-250),(19,-216),(19,-1)],-9,9,'paint',W_,bev=3); m.put(o,(16,0,z),turned((90,'y')))
    for y in(-171,-69): bx(m,(-17,y-18,-164),(5,y+18,161),'paint',lerp(W_,(190,170,120),.25),r=3,grid_=(1,2,8)); [disc(m,(-17,y,z),[(0,1.6),(3,1.2),(3.8,0)],'iron',(150,146,140),ax=(-1,0,0),n=10) for z in(147,70,-6,-78,-148)]
    return m
@reg
def kmatress():
    """an old mattress, folded and thrown away, its springs out"""
    m=Model('kmatress'); L=(214,236,246); D=(108,180,212)
    def lay(ctr,h,w,sgn):
        n=44; k=30; G=[]
        for i,x in enumerate(np.linspace(-1,1,n)):
            c=ctr(x); e=(1-abs(x)**9)**.5 if abs(x)<1 else .05; G.append([(c[0]+0*a,c[1]+h*e*np.sign(math.sin(a))*abs(math.sin(a))**.62,c[2]+w*max(.35,e)*np.sign(math.cos(a))*abs(math.cos(a))**.4) for a in np.arange(k)*2*math.pi/k])
        for j in range(n-1): sheet(m,[G[j],G[j+1]],'cloth',D if j%4==0 else L,out='keep' if sgn else None,wrap=True)
        G2=[G[0],G[-1]]; [sheet(m,[g,[tuple(np.mean(g,0))]*k],'cloth',D,out=(s,0,0),wrap=True) for g,s in((G[0],-1),(G[-1],1))]
        for a in(.9,math.pi-.9,math.pi+.9,-.9): tube(m,[tuple(V3(*G[i][int((a%(2*math.pi))/(2*math.pi)*k)])) for i in range(1,n-1)],2.4,'cloth',(96,164,200),n=6)
    lay(lambda x:(2+240*x,-62-14*math.sin(x*3)-6*x,-6),58,70,0); lay(lambda x:(-2+240*x,-188-44*x-18*math.sin(x*2.6+.6),-2),74,70,0)
    tube(m,curve([(206,-290,-6),(214,-236,-4),(216,-150,0),(204,-66,-4)],16),[40,46,48,48,48,48,48,48,48,48,48,48,48,46,42,36],'cloth',L,n=18,square=.6)
    for c,r in(((-152,-96,-66),26),((76,-318,-44),24),((160,-236,-74),30)):
        P=[(c[0]+r*(1-.4*t)*math.cos(t*2*math.pi*2.6),c[1]+r*(1-.4*t)*math.sin(t*2*math.pi*2.6),c[2]+10-26*t) for t in np.linspace(0,1,54)]; tube(m,P,2.6,'iron',(110,112,118),n=7)
    return m
def mailbox(name,w,y0,y1,d,txt,h,pr):
    m=Model(name); R=(216,42,34); L=lambda k:[(d*k*math.cos(a),y1-(y1-y0)*.42-(y1-y0)*.56*k*math.sin(a)) for a in np.linspace(0,math.pi,15)]; X=np.linspace(-w,w,9)
    sheet(m,[[(x,y,z) for x in X] for z,y in[(d,y1)]+L(1)+[(-d,y1)]],'gloss',R,out='keep'); P=m.P[-1]; q=np.cross(P[:,1]-P[:,0],P[:,2]-P[:,0]); f=(q*(P.mean(1)-V3(0,(y0+y1)/2,0))).sum()
    if f<0: m.P[-1]=P[:,[0,2,1]]; m.N[-1]=-m.N[-1][:,[0,2,1]]
    sheet(m,[[(x,y1,z) for x in X] for z in(-d,d)],'gloss',R,out=(0,1,0)); o=[(d,y1)]+L(1)+[(-d,y1)]
    for s in(-1,1): sheet(m,[[(s*w,y,z) for z,y in o],[(s*w,(y0+y1)/2+4,0)]*len(o)],'gloss',lerp(R,(250,110,90),.2),out=(s,0,0)); tube(m,[(s*w,y,z) for z,y in o],w*.05,'gloss',(236,86,70),n=8)
    word(m,txt,(0,(y1-(y1-y0)*.24)),h,-d-.6,(250,214,40),r=h*.085,step=.76); tube(m,[(0,y1,0),(0,0,0)],pr,'paint',(224,232,232),n=14,square=.6); bx(m,(-pr*1.8,y1-1,-pr*1.8),(pr*1.8,y1+pr*1.4,pr*1.8),'paint',(170,192,194),r=1)
    s=w/38; tube(m,[(w+3*s,y1-10*s,0),(w+3*s,y0+4*s,0)],1.8*s,'gloss',(240,206,60),n=8); return m
F['mailboxj']=lambda:mailbox('mailboxj',20,-106,-74,10.6,'JERRY',10.5,3)
F['mailboxt']=lambda:mailbox('mailboxt',37,-184,-129,19.5,'TOM',24,5.6)
@reg
def trashcan():
    m=Model('trashcan'); S=(186,184,196); n=64; G=[]
    for y,r in((-160,51),(-156,53),(-150,51),(-146,50)): G.append([(r*math.cos(a),y,r*math.sin(a)) for a in np.arange(n)*2*math.pi/n])
    for y in np.linspace(-140,-26,9): r=50-3.4*(y+140)/114; G.append([(((r+(2.2 if i%4<2 else -1.8))*math.cos(2*math.pi*i/n)),y,(r+(2.2 if i%4<2 else -1.8))*math.sin(2*math.pi*i/n)) for i in range(n)])
    for y,r in((-20,46.6),(-15,49),(-4,49),(0,47)): G.append([(r*math.cos(a),y,r*math.sin(a)) for a in np.arange(n)*2*math.pi/n])
    sheet(m,G,'brass',S,out=None,wrap=True); lathe(m,[(0,-120),(46,-124),(50,-160)],(0,0,0),'iron',(70,68,74),n=40,out=(0,-1,0))
    o=Model('l'); lathe(o,[(0,-21),(16,-20.5),(20,-17),(36,-14),(50,-9),(58,-5),(61,-1),(60,3),(56,4),(0,0)],(0,0,0),'brass',(204,204,212),n=48); [tube(o,[(r*math.cos(a),y,r*math.sin(a)) for a in np.linspace(0,2*math.pi,48)],1.3,'brass',(226,226,232),n=6,cap=False) for r,y in((28,-16.6),(44,-12))]; tube(o,curve([(-15,-18,0),(-13,-29,0),(0,-31,0),(13,-29,0),(15,-18,0)],13),3,'brass',CHROME,n=8); m.put(o,(6,-163,-2),turned((8,'z'),(-5,'x')))
    for s in(-1,1): tube(m,curve([(s*49,-118,-12),(s*60,-116,-12),(s*62,-102,0),(s*60,-116,12),(s*49,-118,12)],15),2.6,'brass',CHROME,n=8)
    return m
# ---------------------------------------------------------------- cellar
@reg
def boiler():
    m=Model('boiler'); R=(196,52,42); D=(140,34,30)
    # its section seen from the side: x is towards the room
    S=[(0,-266),(112,-266),(140,-218),(144,-52),(152,-36),(154,0),(0,0)]; Z=np.linspace(-80,80,9)
    for a,b in((0,1),(1,2),(2,3)): sheet(m,[[(S[a][0]+(S[b][0]-S[a][0])*t,S[a][1]+(S[b][1]-S[a][1])*t,z) for z in Z] for t in np.linspace(0,1,4 if a!=2 else 7)],'gloss',R,out=((0,-1,0),(1,-1,0),(1,0,0))[a])
    for s in(-1,1): sheet(m,[[(x*k,y,s*80) for k in np.linspace(0,1,6)] for y,x in((-266,112),(-242,126),(-218,140),(-160,142),(-100,143),(-46,145))],'gloss',R,out=(0,0,s))
    for y,w,x in((-46,86,148),(-30,90,152),(-14,94,154)): bx(m,(0,y-2,-w),(x,y+15,w),'gloss',D,r=4,n=3,grid_=(3,1,4))
    bx(m,(0,-272,-84),(116,-262,84),'gloss',lerp(R,(250,120,100),.3),r=4,n=3,grid_=(3,1,4))
    for z in(-70,70):
        for y in(-200,-150,-100,-60): disc(m,(142,y,z),[(0,4),(3.4,3.2),(5,0)],'brass',(222,120,96),ax=(1,0,0),n=12)
    # the opening of the fire
    bx(m,(140,-150,-52),(150,-141,52),'iron',(70,60,64),r=3); bx(m,(140,-52,-52),(150,-43,52),'iron',(70,60,64),r=3); [bx(m,(140,-150,s*47-5),(150,-43,s*47+5),'iron',(70,60,64),r=3) for s in(-1,1)]; sheet(m,[[(143.4,y,z) for z in np.linspace(-44,44,7)] for y in np.linspace(-142,-52,6)],'glow',(255,120,30),out=(1,0,0))
    q=random.Random(3); [ball(m,(145,-58-q.uniform(0,14),z),(3,8,8),'glow',(255,190,60) if i%2 else (200,50,20),n=8) for i,z in enumerate(np.linspace(-40,40,9))]
    # pipes and the dial
    P=(136,168,190); tube(m,[(62,-266,0),(62,-396,0)],15,'brass',P,n=20); [lathe(m,[(15,y-7),(19,y-5),(19,y+5),(15,y+7)],(62,0,0),'brass',(162,190,208),n=20,out=None) for y in(-272,-330)]; tube(m,soft([(60,-240,78),(60,-240,146),(60,-393,146)],22),9,'brass',P,n=16); [lathe(m,[(9,y-5),(12,y-4),(12,y+4),(9,y+5)],(60,0,146),'brass',(162,190,208),n=16,out=None) for y in(-290,-350)]
    tube(m,[(40,-266,-57),(40,-284,-57)],5,'brass',GOLD,n=12); c=(40,-306,-58); disc(m,c,[(26,-10),(27,0),(26,10),(22,13),(20,11)],'brass',GOLD,n=32,ax=(0,0,-1)); disc(m,c,[(0,10.4),(21,10.4)],'gloss',(246,244,236),n=28); disc(m,(40,-306,-48),[(0,10),(26,9)],'brass',GOLD,ax=(0,0,1),n=28); [tube(m,[(40+16*math.cos(a),-306+16*math.sin(a),-69),(40+20*math.cos(a),-306+20*math.sin(a),-69)],1.1,'gloss',(210,40,40) if a>-.6 else (50,50,54),n=5) for a in np.linspace(-3.5,.4,9)]; tube(m,[(38,-304,-70),(51,-318,-70)],1.5,'gloss',(214,40,36),n=6); return m
@reg
def toolbox():
    m=Model('toolbox'); R=(206,34,46); 
    bx(m,(-74,-8,-40),(90,0,42),'gloss',R,r=2,grid_=(4,1,2)); [bx(m,(-74,-52,s*39-3),(90,0,s*39+3),'gloss',R,r=2.5,grid_=(5,2,1)) for s in(-1,1)]; [bx(m,(x-3,-52,-41),(x+3,0,41),'gloss',R,r=2.5,grid_=(1,2,3)) for x in(-73,89)]
    for x in(-74,90): slab_=[(-40,-50),(-14,-110),(-6,-114),(18,-114),(24,-110),(40,-50)]; o=Model('e'); slab(o,slab_,-3,3,'gloss',R,bev=2); m.put(o,(x,0,0),turned((-90,'y')))
    tube(m,[(-78,-107,5),(94,-107,5)],6,'brass',CHROME,n=14); [disc(m,(x,y,-42),[(0,2.4),(2.6,2),(3.4,0)],'brass',(230,170,170),n=10) for x in(-66,-52,68,82) for y in(-42,-26,-10)]; [bx(m,(x-3,-53,-43),(x+3,0,-38),'gloss',(230,70,76),r=1.4,n=1) for x in(-74,-45,61,90)]
    def put(o,at,*A): m.put(o,at,turned(*A))
    o=Model('saw'); slab(o,[(-60,-10),(58,-22),(60,10),(-60,12)],-1.6,1.6,'brass',(180,188,204),bev=1); slab(o,[(-60,-16),(-92,-22),(-98,10),(-88,24),(-60,16)],-5,5,'woodx',(232,184,92),bev=2.5); put(o,(8,-58,24),(12,'z'))
    o=Model('ham'); tube(o,[(0,44,0),(0,-34,0)],[5,4],'woody',(210,152,72),n=10); bx(o,(-20,-46,-7),(16,-32,7),'iron',(96,102,126),r=3); put(o,(28,-46,-6),(56,'z'),(-14,'x'))
    o=Model('scr'); tube(o,[(0,30,0),(0,-6,0)],[7,6],'gloss',(66,150,190),n=8); tube(o,[(0,-6,0),(0,-50,0)],2.4,'brass',CHROME,n=8); put(o,(-24,-58,-16),(40,'z'))
    o=Model('pl'); [tube(o,curve([(s*4,-14,0),(s*13,6,0),(s*9,36,0)],8),4,'gloss',(56,132,90),n=8) for s in(-1,1)]; slab(o,[(-8,-12),(-3,-34),(3,-34),(8,-12)],-4,4,'iron',(110,116,130),bev=2); put(o,(66,-66,30),(-24,'z'),(180,'x'))
    o=Model('wr'); tube(o,[(0,40,0),(0,-24,0)],4,'iron',(92,98,126),n=8); tube(o,[(11*math.cos(a),-35+11*math.sin(a),0) for a in np.linspace(-.9,math.pi+.9,16)],4,'iron',(92,98,126),n=8); put(o,(60,-52,-30),(-8,'z'))
    ball(m,(-64,-50,-28),(9,9,9),'gloss',(230,60,70),n=14); return m
@reg
def winerack():
    m=Model('winerack'); W_=(196,140,84); D=(168,112,64); q=random.Random(6)
    for z in(-108,108):
        for x in(-31,31): bx(m,(x-6,-290,z-5),(x+6,-44,z+5),'woody',W_,r=2.5,grid_=(1,6,1)); tube(m,[(x,-46,z),(x*1.05,0,z*1.0)],[7,5],'woody',D,n=10,square=.6)
    bx(m,(-38,-297,-113),(38,-286,113),'woodz',W_,r=3,grid_=(2,1,6)); bx(m,(-36,-52,-112),(38,-42,112),'woodz',W_,r=3,grid_=(2,1,6))
    for y in(-252,-218,-184,-150,-116,-82): [bx(m,(x-4,y-3,-104),(x+4,y+3,104),'woodz',W_,r=2,n=1,grid_=(1,1,5)) for x in(-31,31)]; [bx(m,(-31,y-3,z-3),(31,y+3,z+3),'woodx',D,r=1.5,n=1) for z in(-104,104)]
    for z in(-62,-20,22,64): [bx(m,(x-3,-287,z-3),(x+3,-48,z+3),'woody',D,r=1.6,n=1,grid_=(1,6,1)) for x in(-31,31)]
    for i,y in enumerate((-256,-222,-188,-154,-120,-86)):
        for j,z in enumerate((-84,-41,1,43,84)):
            if (i*5+j*3+1)%7 in(0,2): lathe_c=(66,128,74) if (i+j)%2 else (110,40,44); disc(m,(4,y-14,z),[(0,-34),(11,-34),(12.4,-30),(12.4,6),(9,14),(4.6,20),(4.4,34),(5.2,35),(5.2,39),(0,40)][::-1],'gloss',lathe_c,ax=(-1,0,0),n=14,out=None if 0 else (-1,0,0)) if 0 else tube(m,[(38,y-14,z),(-2,y-14,z),(-10,y-14,z),(-17,y-14,z),(-31,y-14,z),(-38,y-14,z)],[12,12.4,11,5,4.4,5],'gloss',lathe_c,n=14)
    champagne(m,(-2,-297,-87)); web(m,(-34,-287,112),(0,34,0),(0,0,-60)); web(m,(-34,-44,40),(0,34,0),(0,0,56)); return m
def champagne(m,at,s=1,ax=None):
    o=Model('c') ; lathe(o,[(0,-54),(4,-54),(4.4,-52),(4.6,-44),(7,-38),(12.4,-30),(13.4,-24),(13.4,-3),(12,0),(0,0)],(0,0,0),'gloss',(30,132,56),n=24); lathe(o,[(0,-93+38),(4.6,-55),(5.2,-50),(5.4,-40),(6,-37)],(0,0,0),'brass',(240,200,70),n=20,out=None); lathe(o,[(0,-64),(4.6,-63.4),(5.4,-60),(4.6,-57),(4,-55)],(0,0,0),'brass',(240,206,84),n=18,out=None); lathe(o,[(13.7,-22),(13.8,-6)],(0,0,0),'paint',(246,240,224),n=24,out=None); [sheet(o,[[(13.95*math.cos(a),y,13.95*math.sin(a)) for a in np.linspace(-2.2+k*.0,-.9,8)] for y in(-16,-12)],'paint',(206,50,46),out=(0,0,-1)) for k in(0,)]; m.put(o,at,(np.eye(3) if ax is None else ax)*s*1.45)
def web(m,c,a,b,n=6,k=6,r=.5):
    """a cobweb in the corner c between the ways a and b"""
    c,a,b=V3(*c),V3(*a),V3(*b); W=(236,236,240); f=lambda t,s:c+(a*math.cos(t)+b*math.sin(t))*s
    T=np.linspace(0,math.pi/2,n); [tube(m,[c,f(t,1)],r,'cloth',W,n=4,cap=False) for t in T]
    for s in np.linspace(.18,.94,k): tube(m,[f(t0+(t1-t0)*u,s*(1-.10*math.sin(u*math.pi))) for t0,t1 in zip(T,T[1:]) for u in np.linspace(0,1,5)],r,'cloth',W,n=4,cap=False)
@reg
def cobweb2():
    m=Model('cobweb2'); c=V3(24,20,0); W=(238,238,242); q=random.Random(9); A=[(-100,-10),(-92,-88),(-50,-90),(-10,-90),(60,-92),(100,-60),(102,0),(96,50),(40,58),(-20,90),(-70,60)]
    P=[V3(x,y,0) for x,y in A]; [tube(m,[tuple(c),tuple(p)],.7,'cloth',W,n=5,cap=False) for p in P]
    for s in np.linspace(.12,.92,9): L=[c+(p-c)*s for p in P]; tube(m,[tuple((a+(b-a)*u)*1+(c-(a+b)/2)*.14*math.sin(u*math.pi)) for a,b in zip(L,L[1:]+L[:1]) for u in np.linspace(0,1,5)],.6,'cloth',W,n=4,cap=False)
    return m
# ---------------------------------------------------------------- landing, bedroom
F['landrug']=A_.F['landrug']
@reg
def bed():
    """folded up against the wall: its mattress, covers and legs"""
    m=Model('bed'); B=(140,204,160); S=(126,180,206)
    bx(m,(-228,-459,-2),(228,-6,40),'cloth',(238,232,206),r=12,n=4,grid_=(10,9,2)); [ball(m,(x,y,-2),(3.4,3.4,2),'gloss',(200,184,140),n=8) for x in np.linspace(-190,190,7) for y in np.linspace(-420,-60,7)]
    n=30; X=np.linspace(-262,262,40); G=[]
    for t in np.linspace(0,1,24): y=-459+(368)*t; G.append([(x*(1-.05*t*0),y+6*math.sin(x*.06)*t*1.2,42+66*(math.sin(min(1,t*1.4)*math.pi/2)**.6)*(1-abs(x/262)**8)*1.0-34*t*t*0+3*math.sin(x*.05+t*5)) for x in X])
    sheet(m,G,'cloth',B,out=(0,0,1)); [sheet(m,[[(s*262,y,z) for z in np.linspace(-34,42,6)] for y in np.linspace(-455,-92,14)],'cloth',B,out=(s,0,0)) for s in(-1,1)]
    for s in(-1,1): sheet(m,[[(s*(262-36*t),y+5*math.sin(y*.05)*t,-36+2*math.sin(y*.09)*t) for t in np.linspace(0,1,5)] for y in np.linspace(-455,-96,24)],'cloth',lerp(B,(220,240,210),.25),out=(0,0,-1)); sheet(m,[[(s*(262-36*t),-94,-36+36*t) for t in(0,1)],[(s*(262-36*t),-94,40) for t in(0,1)]],'cloth',B,out=(0,1,0))
    bx(m,(-222,-478,-40),(230,-460,132),'paint',S,r=4,n=3,grid_=(8,1,4)); [bx(m,(x-7,-480,-58),(x+7,-462,100),'paint',lerp(S,(255,255,255),.2),r=4,grid_=(1,1,4)) for x in(-222,234)]; [lathe(m,[(0,-479),(9,-478),(11,-470),(8,-462),(0,-461)],(x,0,z),'brass',CHROME,n=16) for x in(-223,234) for z in(-65,112)]
    X=np.linspace(-190,172,24); sheet(m,[[(x,y+7*math.sin(x*.045),106+26*math.sin((y+114)/114*2.6)+3*math.sin(x*.07)) for x in X] for y in np.linspace(-114,-2,9)],'cloth',(232,240,234),out=(0,0,1)); sheet(m,[[(x,y+7*math.sin(x*.045),102+20*math.sin((y+114)/114*2.6)+3*math.sin(x*.07)) for x in X] for y in np.linspace(-114,-2,9)],'cloth',(206,216,212),out=(0,0,-1)); return m
def lampshade(m,c,y0,y1,r0,r1,col,trim):
    n=48; f=lambda i:1+.025*(i%2); sheet(m,[[(c[0]+(r0+(r1-r0)*t)*f(i)*math.cos(2*math.pi*i/n),y0+(y1-y0)*t,c[1]+(r0+(r1-r0)*t)*f(i)*math.sin(2*math.pi*i/n)) for i in range(n)] for t in np.linspace(0,1,6)],'shade',col,out=None,wrap=True); sheet(m,[[(c[0]+(r0+(r1-r0)*t)*.96*math.cos(a),y0+(y1-y0)*t,c[1]+(r0+(r1-r0)*t)*.96*math.sin(a)) for a in np.arange(n)*2*math.pi/n] for t in np.linspace(0,1,4)],'glow',(255,236,170),out=(0,1,0),wrap=True)
    for y,r in((y0,r0),(y1,r1)): tube(m,[(c[0]+r*1.02*math.cos(a),y,c[1]+r*1.02*math.sin(a)) for a in np.linspace(0,2*math.pi,48)],1.8,'cloth',trim,n=6,cap=False)
@reg
def bedsidet():
    m=Model('bedsidet'); W_=(228,226,236); bx(m,(-82,-164,-80),(82,-52,84),'paint',W_,r=3,grid_=(3,3,3)); bx(m,(-86,-171,-87),(86,-160,86),'woodx',OAKL,r=4,n=3,grid_=(3,1,3)); front(m,-66,66,-152,-66,-80,'paint',W_,d=5,inset=12); knob(m,0,-109,-86,8,(246,232,196)); [tube(m,[(x,-54,z),(x,0,z)],[9,6],'paint',W_,n=12,square=.7) for x in(-74,74) for z in(-76,76)]
    c=(-6,14); lathe(m,[(0,-172),(26,-172),(28,-176),(20,-181),(9,-184),(8,-190),(15,-198),(17,-206),(13,-216),(6,-221),(5,-232)][::-1],(c[0],0,c[1]),'gloss',(150,166,214),n=28); lampshade(m,c,-272,-219,30,56,(240,206,130),(206,160,90)); return m
def dressing_(name,things):
    m=Model(name); O=(236,182,104); L=[(-126,72),(-126,-20),(-76,-70),(76,-70),(126,-20),(126,72)]
    slab(m,[(x*1.035,z*1.05 if z<0 else z+2) for x,z in L],-207,-196,'woodx',OAKL,bev=3,axis='y') ; P=[(x,z) for x,z in L]
    for a,b in zip(P,P[1:]): d=V3(b[0]-a[0],0,b[1]-a[1]); nn=np.cross(d,(0,1,0)); nn=nn if nn@V3((a[0]+b[0])/2,0,(a[1]+b[1])/2-20)>0 else -nn; sheet(m,[[(a[0]+(b[0]-a[0])*t,y,a[1]+(b[1]-a[1])*t) for t in np.linspace(0,1,5)] for y in np.linspace(-197,-50,6)],'woody' if a[0]!=-76 else 'woodx',OAK,out=tuple(nn))
    sheet(m,[[(x*k,-50,z*k) for x,z in P] for k in(1,.01)],'woodx',OAKD,out=(0,1,0)); [(front(m,-68,68,y,y+60,-70,'woodx',O,inset=9),pull(m,0,y+30,-75,w=22,col=GOLD)) for y in(-188,-122)]
    for x,z in((-74,-62),(74,-62),(-116,62),(116,62)): tube(m,[(x,-52,z),(x,0,z)],[8,5],'woody',OAKD,n=10,square=.7)
    for x in(-81,83): tube(m,[(x,-206,66),(x,-386,66)],5,'woody',OAK,n=10,square=.5); lathe(m,[(0,-396),(6,-394),(7,-388),(4,-383),(0,-383)],(x,0,66),'brass',GOLD,n=14)
    n=8; O_=[(4,-491),(66,-456),(95,-360),(62,-262),(4,-234),(-56,-262),(-88,-360),(-58,-456)]; slab(m,O_,46,58,'gloss',(166,170,120),bev=4); I=[(4+(x-4)*.84,-362+(y+362)*.86) for x,y in O_]; slab(m,I,43,50,'mirror' if 0 else 'glass',(176,190,214),bev=1.5); tube(m,[(x,y,45) for x,y in I+I[:1]],2.6,'brass',GOLD,n=8,cap=False); [tube(m,[(s*84+1,-360,52),(s*84+1,-360,66)],5,'brass',GOLD,n=10) for s in(-1,1)]
    if things:
        lathe(m,[(0,-234),(15,-233),(16,-230),(22,-227),(29,-218),(30,-209),(28,-207),(0,-207)],(28,0,-4),'gloss',(236,232,196),n=30); ball(m,(28,-236,-4),5,'brass',GOLD,n=12)
        o=Model('brush'); tube(o,[(-58,0,0),(-10,0,0)],[4.4,3.6],'gloss',(140,196,224),n=10); ball(o,(20,0,0),(30,5,14),'gloss',(140,196,224),n=22); [tube(o,[(x,2,z),(x,11,z)],1.3,'cloth',(246,240,224),n=4) for x in range(-2,44,6) for z in(-7,0,7)]; m.put(o,(62,-222,-22),turned((14,'y')))
        lathe(m,[(0,-206.4),(17,-207),(19,-214),(18,-222),(11,-228),(6,-230),(6,-233),(0,-233)],(-68,0,-9),'gloss',(30,176,168),n=24,sz=.55); lathe(m,[(0,-244),(6,-243),(9,-238),(6,-233),(0,-233)],(-72,0,-9),'brass',(236,176,60),n=16); tube(m,curve([(-66,-238,-6),(-56,-236,2),(-50,-238,10)],8),1.6,'cloth',(236,176,60),n=6); ball(m,(-50,-238,12),(10,9,8),'gloss',(30,190,180),n=14)
    return m
F['dresser2']=lambda:dressing_('dresser2',True)
@reg
def rug01():
    m=Model('rug01'); B=(40,128,146); O=(214,116,54); R=[(0,28,O),(28,33,(238,196,120)),(33,120,B),(120,125,(238,196,120)),(125,149,O)]; n=64
    for a,b,c in R: k=max(2,int((b-a)/9)); sheet(m,[[((a+(b-a)*t)*math.cos(2*math.pi*i/n),-3.4 if b<149 or t<1 else -.6,(a+(b-a)*t)*math.sin(2*math.pi*i/n)) for i in range(n)] for t in np.linspace(0,1,k)],'woven',c,out=(0,-1,0),wrap=True)
    for i in range(12): a=2*math.pi*i/12; c=V3(76*math.cos(a),0,76*math.sin(a)); d=V3(math.cos(a),0,math.sin(a)); w=V3(-d[2],0,d[0]); sheet(m,[[c+d*t*26-w*s*8+V3(0,-4,0),c+d*t*26+V3(0,-4,0),c+d*t*26+w*s*8+V3(0,-4,0)] for t,s in((-1,.05),(-.4,.8),(.2,1),(1,.05))],'woven',(96,176,184),out=(0,-1,0))
    return m
@reg
def wardrobe():
    m=Model('wardrobe'); W_=(204,146,92); L=(224,170,112)
    bx(m,(-44,-436,-168),(86,-60,168),'woody',W_,r=3,grid_=(3,8,6)); bx(m,(-54,-446,-174),(90,-430,174),'woodz',L,r=5,n=3,grid_=(2,1,6)); bx(m,(-54,-68,-173),(88,-4,173),'woodz',L,r=4,n=3,grid_=(2,2,6)); [bx(m,(x-9,-8,z-9),(x+9,0,z+9),'woodz',OAKD,r=2) for x in(-42,76) for z in(-160,160)]
    def door(o): 
        bx(o,(-164,-362,-5),(0,0,5),'woody',L,r=3,grid_=(4,7,1))
        for a,b in((-348,-190),(-174,-14)): p=[(-150,a),(-14,a),(-14,b),(-150,b)]; [tube(o,[(*u,-5),(*v,-5)],2.4,'woody',(240,194,138),n=6) for u,v in zip(p,p[1:]+p[:1])]
        disc(o,(-148,-182,-5),[(9,0),(8,6),(0,8)][::-1],'brass',GOLD,n=16)
    o=Model('d'); door(o); m.put(o,(-46,-68,3),turned((90,'y')))
    o=Model('e'); door(o); M=Model('e2'); M.put(o,(0,0,0),np.diag([-1.,1,1])); M.P=[p[:,[0,2,1]] for p in M.P]; M.N=[p[:,[0,2,1]] for p in M.N]; m.put(M,(-46,-68,-2),turned((90,'y'))@np.eye(3)) if 0 else None
    for lo,hi in(((-52,-430,2),(-42,-68,168)),((-52,-430,-168),(-42,-68,-2))):
        bx(m,lo,hi,'woody',L,r=3,grid_=(1,7,4)); z0,z1=lo[2]+15,hi[2]-15
        for a,b in((-416,-256),(-240,-82)): p=[(a,z0),(a,z1),(b,z1),(b,z0)]; [tube(m,[(-52,*u),(-52,*v)],2.4,'woody',(240,194,138),n=6) for u,v in zip(p,p[1:]+p[:1])]
    m.P=m.P; [disc(m,(-52,-248,z),[(9,0),(8,6),(0,8)][::-1],'brass',GOLD,ax=(-1,0,0),n=16) for z in(-14,14)]; return m
# ---------------------------------------------------------------- nursery
@reg
def cot():
    m=Model('cot'); W_=(214,214,238); B=(150,216,232)
    for x in(-165,165):
        for z in(-86,85): tube(m,[(x,-250,z),(x,2,z)],6,'paint',W_,n=12,square=.5); ball(m,(x,-256,z),(8,8,8),'gloss',(250,214,120),n=14)
        Z=np.linspace(-80,80,17); f=lambda z,x=x:-(232 if x<0 else 208)-(28 if x<0 else 12)*math.cos(z/80*math.pi/2); tube(m,[(x,f(z),z) for z in Z],6.5,'paint',W_,n=10); sheet(m,[[(x+s*3,f(z)+(-52-f(z))*t,z) for z in Z] for s in(-1,) for t in np.linspace(0,1,8)],'paint',(228,228,246),out=(-1,0,0)); sheet(m,[[(x+3,f(z)+(-52-f(z))*t,z) for z in Z] for t in np.linspace(0,1,8)],'paint',(228,228,246),out=(1,0,0)); bx(m,(x-6,-62,-82),(x+6,-46,82),'paint',W_,r=3,grid_=(1,1,4))
        for s in(-1,1): c=(x+s*4,-150,0); [ball(m,(c[0],c[1]+dy,c[2]+dz),(2.4,ry,rz),'paint',(250,196,120),n=16) for dy,dz,ry,rz in((0,0,24,24),(-22,-20,10,10),(-22,20,10,10))]; [ball(m,(c[0]+s*2,c[1]+dy,dz),(1.6,3.4,3.4),'gloss',(70,50,50),n=8) for dy,dz in((-6,-9),(-6,9),(4,0))]
    for z in(-86,84):
        for y in(-219,-54): bx(m,(-160,y-7,z-5),(160,y+7,z+5),'paint',W_,r=3,grid_=(6,1,1))
        for i,x in enumerate(np.linspace(-146,146,13)): tube(m,[(x,-214,z),(x,-58,z)],3.8,'paint',W_,n=10); 
        for x,c in((-97,(250,120,120)),(-73,(120,200,130)),(0,(250,214,90)),(73,(120,170,240)),(97,(250,150,200))): ball(m,(round((x+146)/24.333)*24.333-146,-190,z),7,'gloss',c,n=14)
    bx(m,(-158,-128,-76),(158,-60,76),'cloth',B,r=13,n=4,grid_=(7,2,4)); ball(m,(-112,-134,0),(38,15,52),'cloth',(246,250,252),n=22); sheet(m,[[(x,-130-5*math.sin(x*.05)-3*math.sin(z*.08+x*.03),z) for x in np.linspace(-54,160,16)] for z in np.linspace(-78,78,12)],'cloth',(176,224,240),out=(0,-1,0)); return m
@reg
def dollshse():
    m=Model('dollshse'); W_=(234,224,170); G=(104,146,90)
    bx(m,(-82,-110,-72),(82,0,93),'paint',W_,r=2,grid_=(4,3,4)); E=(-88,88); 
    # roof: slopes to front and back, gables at the sides
    r=(-199,10); e0,e1=(-106,-80),(-106,99)
    for (y,z),s in((e0,-1),(e1,1)):
        d=V3(0,r[0]-y,r[1]-z); nn=V3(0,-abs(d[2]),s*abs(d[1])); nn/=np.linalg.norm(nn)
        for i in range(5):
            for j in range(8): a=V3(-90+22.4*j+(5 if i%2 and j else 0),y,z)+d*(i/5); b=a+d*(1.2/5 if i<4 else .2); w=V3(21.4,0,0); sheet(m,[[a+nn*4,a+w+nn*4],[b+nn*1.6,b+w+nn*1.6]],'paint',lerp(G,(150,190,120),((i*3+j*5)%7)/14),out=tuple(nn)); sheet(m,[[a+nn*4,a+w+nn*4],[a,a+w]],'paint',lerp(G,(30,50,30),.4),out=(0,1,s))
        [sheet(m,[[V3(x,y,z)+d*t+nn*k for t in np.linspace(0,1,5)] for k in(4,-5)],'paint',(246,240,206),out=(np.sign(x),0,0)) for x in E]
    for x in(-82,82): sheet(m,[[(x,-108+(-91*0),z) for z in np.linspace(-72,93,7)],[(x,-150,10+(z-10)*.52) for z in np.linspace(-72,93,7)],[(x,-196,10) for z in range(7)]],'paint',W_,out=(np.sign(x),0,0))
    bx(m,(-42,-232,32),(-9,-150,67),'bricks',(204,124,84),r=1.5,grid_=(2,4,2)); bx(m,(-46,-238,28),(-5,-229,71),'paint',(120,150,100),r=2); [lathe(m,[(0,-250),(6,-250),(7,-238),(0,-238)],(x,0,50),'clay',(210,120,76),n=12) for x in(-33,-18)]
    def win(x,y,w,h,n=(0,0,-1),z=-72):
        o=Model('w'); bx(o,(-w,-h,-3),(w,h,3),'glass',(150,196,226),r=.8,n=1); [bx(o,lo,hi,'paint',(250,250,246),r=1,n=1) for lo,hi in(((-w-3,-h-3,-5),(w+3,-h,3)),((-w-3,h,-7),(w+3,h+3,3)),((-w-3,-h,-5),(-w,h,3)),((w,-h,-5),(w+3,h,3)),((-1.3,-h,-4.4),(1.3,h,3)),((-w,-1.3,-4.4),(w,1.3,3)))]; [bx(o,(s*(w+11)-7,-h-2,-4),(s*(w+11)+7,h+2,2),'paint',(110,156,110),r=1,n=1,grid_=(1,1,1)) for s in(-1,1)]; m.put(o,(x,y,z) if n[2] else (n[0]*82,y,x),np.eye(3) if n[2] else turned((90*n[0],'y')) if n[0]<0 else turned((90,'y'))@np.diag([-1.,1,-1]))
    win(34,-52,17,20); win(0,-140,12,14,z=-56) if 0 else None; [win(z,-54,15,18,n=(s,0,0)) for s in(-1,1) for z in(-30,46)]
    bx(m,(-60,-62,-76),(-22,-2,-68),'paint',(208,80,70),r=1.6); knob(m,-29,-30,-76,2.6); [bx(m,(x-3,-68,-94),(x+3,0,-88),'paint',(250,250,246),r=1.4) for x in(-64,-18)]; bx(m,(-70,-80,-97),(-12,-70,-66),'paint',G,r=3); bx(m,(-68,-6,-95),(-14,0,-72),'paint',(210,200,170),r=1.5)
    q=random.Random(5); [ball(m,(x,-7,-80),(9,8,7),'leafy',(96,160,80),n=12) for x in(8,24,40,56,72)]; [ball(m,(8+q.uniform(0,66),-13+q.uniform(-1,3),-86+q.uniform(-1,3)),2.2,'gloss',c,n=8) for c in((240,90,110),(250,220,90),(240,240,250))*4]; return m
@reg
def drawers():
    m=Model('drawers'); G=(128,160,108); L=(172,204,150); bx(m,(-125,-232,-40),(125,-34,42),'paint',G,r=3,grid_=(4,4,2)); bx(m,(-133,-240,-47),(133,-229,43),'paint',L,r=4,n=3,grid_=(5,1,2)); bx(m,(-132,-38,-46),(132,-28,42),'paint',L,r=3,grid_=(5,1,2)); scallop(m,-128,128,-30,30,-42,-32,'paint',G); [bx(m,(x-9,-32,-43),(x+9,0,41),'paint',G,r=2.5) for x in(-121,121)]
    for y in(-220,-160,-100): [(front(m,a,b,y,y+52,-40,'paint',lerp(G,L,.35),inset=9),knob(m,(a+b)/2,y+26,-46,7,(250,216,130))) for a,b in((-116,-3),(3,116))]
    blocks(m,(((-39,-261,-12),20,0,(96,132,226)),((-37,-240.1+0,0),.1,0,(0,0,0)))[:1]); block(m,(-39,-261,-6),21,(86,122,220),'A',4); block(m,(43,-261,0),21,(222,90,70),'B',-6)
    o=Model('car'); block(m,(-63,-304,18),20,(40,170,90),'C',8) ; lathe(m,[(0,-282.4),(27,-282.4),(27,-292),(0,-292)],(-49,0,-6),'gloss',(60,54,66),n=24) if 0 else bx(m,(-80,-286,-34),(-19,-281,24),'gloss',(84,72,90),r=2)
    clown(m,(-49,-286,-8),.62)
    for x,y,z in((88,-250,-31),(58,-249,0),(23,-250,-6)): marbleball(m,(x,y+(0),z),10.4,((214,90,60),(90,130,220),(110,180,100))[int(x)%3])
    marbleball(m,(43,-293,0),10.4,(226,180,70)); return m
def marbleball(m,c,r,col): beachball(m,c,r,(col,lerp(col,(255,255,255),.55)),ax=(.5,-1,.4),n=16)
def blocks(m,L): pass
def block(m,c,h,col,ch,rot=0):
    """a child's letter block"""
    o=Model('bl'); bx(o,(-h,-h,-h),(h,h,h),'paint',(236,206,150),r=h*.14,n=2); k=h*.78
    for A in(np.eye(3),turned((90,'y')),turned((180,'y')),turned((-90,'y')),turned((90,'x'))): f=Model('f'); sheet(f,[[(-k,-k,-h-.35),(k,-k,-h-.35)],[(-k,k,-h-.35),(k,k,-h-.35)]],'paint',col,out=(0,0,-1)); S={'A':[[(-6,10),(0,-10),(6,10)],[(-3.6,3),(3.6,3)]],'B':[[(-5,10),(-5,-10),(3,-9),(4,-4),(-5,0),(4,2),(5,8),(-5,10)]],'C':[[(6,-7),(0,-10),(-6,-5),(-6,5),(0,10),(6,7)]]}[ch]; [tube(f,[(a*h*.058,b*h*.058,-h-.4) for a,b in p],h*.075,'paint',(252,250,240),n=5) for p in S]; o.put(f,(0,0,0),A)
    m.put(o,c,turned((rot,'y')))
def clown(m,at,s):
    o=Model('clown'); R=(214,50,40); Y=(244,206,70); lathe(o,[(0,-70),(8,-69),(12,-62),(26,-30),(30,-4),(26,0),(0,0)],(0,0,0),'cloth',R,n=24); [ball(o,(0,-14-18*i,-25+5*i),4,'cloth',Y,n=12) for i in range(3)]; lathe(o,[(10,-74),(22,-70),(24,-67),(12,-64)],(0,0,0),'cloth',(250,246,240),n=24,out=None)
    ball(o,(0,-92,0),(20,22,19),'gloss',(250,226,206),n=24); ball(o,(0,-90,-20),6,'gloss',(226,40,40),n=14); [ball(o,(s_*8,-98,-16),(3.4,5,2.6),'gloss',(40,40,60),n=10) for s_ in(-1,1)]; tube(o,curve([(-10,-80,-16),(0,-75,-19),(10,-80,-16)],8),2,'gloss',(214,40,40),n=6); [ball(o,(s_*21,-98,2),(10,11,10),'cloth',(236,120,40),n=12) for s_ in(-1,1)]; lathe(o,[(0,-150),(3,-148),(17,-109),(18,-106),(0,-106)],(0,0,0),'cloth',(70,110,210),n=20); ball(o,(0,-151,0),6,'cloth',Y,n=12)
    for s_ in(-1,1): tube(o,curve([(s_*12,-60,0),(s_*28,-50,-8),(s_*36,-64,-16)],8),6,'cloth',Y,n=10); ball(o,(s_*37,-68,-17),7,'cloth',(250,250,246),n=12)
    m.put(o,at,np.eye(3)*s)
@reg
def jackopen():
    m=Model('jackopen'); C=((90,130,226),(226,100,66),(50,176,92),(236,196,80))
    for i in range(4):
        o=Model('s'); bx(o,(-40,-56,-43),(40,0,-37),'paint',C[i],r=1.6,grid_=(2,2,1)); disc(o,(0,-28,-43),[(0,1.2),(17,1),(18,0)],'paint',(250,240,214),n=26); S=[(0,-14)]; P=[(14*(1 if k%2==0 else .42)*math.sin(k*math.pi/5),-28-14*(1 if k%2==0 else .42)*math.cos(k*math.pi/5)) for k in range(10)]; slab(o,P,-45.6,-43,'paint',C[(i+1)%4],bev=.6); m.put(o,(3,0,0),turned((90*i,'y')))
    for x in(-37,43):
        for z in(-40,40): tube(m,[(x,-57,z),(x,0,z)],3,'paint',(250,226,120),n=8)
    sheet(m,[[(x,-50,z) for x in(-36,42)] for z in(-39,39)],'paint',(40,40,50),out=(0,-1,0)); bx(m,(-39,-112,38),(45,-54,45),'paint',(50,176,92),r=2) if 0 else None; o=Model('lid'); bx(o,(-41,-3,-82),(41,3,0),'paint',(50,176,92),r=2,grid_=(2,1,2)); m.put(o,(3,-57,42),turned((-104,'x')) if 0 else turned((76,'x')))
    P=[(4+15*math.cos(t)+0*t,-44-108*t/(2*math.pi*7),-4+15*math.sin(t)) for t in np.linspace(0,2*math.pi*7,130)]; tube(m,P,2.2,'brass',CHROME,n=7); clown(m,(5,-150,-4),.70); tube(m,[(43,-30,0),(54,-30,0),(54,-16,0)],2,'brass',CHROME,n=8) if 0 else None; return m
@reg
def truck():
    m=Model('truck'); R=(210,40,44); Y=(244,200,70)
    bx(m,(-34,-40,-104),(39,-26,104),'gloss',(70,72,84),r=3,grid_=(2,1,5)); bx(m,(-42,-62,-26),(48,-38,106),'gloss',Y,r=4,n=3,grid_=(3,1,4)); [bx(m,(x-3,-92,-24),(x+3,-58,104),'gloss',Y,r=2.5,grid_=(1,1,4)) for x in(-40,46)]; bx(m,(-42,-92,98),(48,-58,105),'gloss',Y,r=2.5,grid_=(3,1,1)); bx(m,(-42,-98,-28),(48,-58,-20),'gloss',Y,r=2.5)
    bx(m,(-40,-74,-106),(45,-36,-66),'gloss',R,r=8,n=3,grid_=(3,2,2)); bx(m,(-38,-126,-76),(43,-60,-30),'gloss',R,r=8,n=3,grid_=(3,3,2)); sheet(m,[[(x,y,-77) for x in(-28,2,33)] for y in(-114,-84)],'glass',(170,206,232),out=(0,0,-1)); [sheet(m,[[(x,y,z) for z in(-68,-38)] for y in(-114,-84)],'glass',(170,206,232),out=(np.sign(x),0,0)) for x in(-38.6,43.6)]
    [disc(m,(x,-56,-106),[(0,4),(6,3.4),(8,1),(8.4,-1)],'gloss',(252,240,180),n=16) for x in(-28,33)]; [tube(m,[(-16,y,-107),(21,y,-107)],1.8,'brass',CHROME,n=6) for y in(-66,-60,-54,-48)]; bx(m,(-44,-36,-112),(49,-26,-104),'brass',CHROME,r=3,grid_=(3,1,1))
    for z in(-79,76):
        for s,x in((-1,-40),(1,45)): disc(m,(x,-24.5,z),[(0,7),(7,7),(9,4),(14,4),(15,7),(21,7.4),(24.5,4),(24.5,-9),(18,-11)],'iron',(54,52,58),ax=(s,0,0),n=30); disc(m,(x,-24.5,z),[(0,8),(6,7.6),(8,5),(13.6,4.6)],'gloss',Y,ax=(s,0,0),n=24)
    beachball(m,(-8,-102,36),42); block(m,(24,-74,82),16,(90,130,226),'A',12); block(m,(26,-74,-2),13,(50,176,92),'B',-10)
    tube(m,curve([(3,-34,-104),(6,-60,-118),(4,-120,-112),(30,-178,-96)],16),1.6,'cloth',(250,240,220),n=6); ball(m,(31,-180,-95),6,'gloss',R,n=12); return m
# ---------------------------------------------------------------- bathroom
def oval(m,c,P,mat,col,n=44,p=.8,out=None,**k): return sheet(m,[[(c[0]+rx*np.sign(math.cos(a))*abs(math.cos(a))**p,y,c[1]+oz+rz*np.sign(math.sin(a))*abs(math.sin(a))**p) for a in np.arange(n)*2*math.pi/n] for rx,rz,y,oz in P],mat,col,out=out,wrap=True,**k)
def tap(m,x,y,z,h=36,reach=-32,col=CHROME): lathe(m,[(0,y-h),(5,y-h),(6,y-h+4),(5,y-6),(9,y),(0,y)],(x,0,z),'brass',col,n=14); tube(m,curve([(x,y-h*.62,z),(x,y-h*.72,z+reach*.6),(x,y-h*.5,z+reach),(x,y-h*.3,z+reach)],10),3.4,'brass',col,n=10); [tube(m,[(x-dx,y-h-3,z-dz),(x+dx,y-h-3,z+dz)],2.8,'brass',col,n=8) for dx,dz in((11,0),(0,11))]
@reg
def basin():
    m=Model('basin'); C=(238,230,212); oval(m,(0,0),[(0,0,-150,0),(40,36,-151,0),(66,60,-162,0),(80,76,-190,0),(84,80,-208,0),(84,80,-214,0),(80,77,-217,0),(70,60,-216,-10),(66,55,-210,-10),(56,46,-180,-10),(30,24,-168,-10),(0,0,-167,-10)],'gloss',C,p=.7); lathe(m,[(0,-168.6),(7,-168.6),(8,-167)],(0,0,-10),'brass',CHROME,n=14,out=(0,-1,0))
    for x,z in((-46,-70),(39,-70),(-76,-46),(76,-46),(-60,58),(60,58)): tube(m,[(x,-172,z),(x,-4,z)],3.4,'brass',(166,172,206),n=10); ball(m,(x,-3,z),(5,4,5),'brass',(166,172,206),n=10)
    [tube(m,p,2.4,'brass',(166,172,206),n=8) for p in([(-46,-60,-70),(39,-60,-70)],[(-60,-60,58),(60,-60,58)])]; [tap(m,x,-216,64) for x in(-34,34)]; tube(m,curve([(-3,-150,0),(-3,-116,0),(-3,-104,14),(-3,-112,30),(-3,-124,50),(-3,-124,76)],18),7,'brass',(200,96,92),n=12); [lathe(m,[(7,y-4),(10,y-3),(10,y+3),(7,y+4)],(-3,0,0),'brass',(222,130,120),n=14,out=None) for y in(-140,-122)]
    bx(m,(-84,-457,20),(84,-334,81),'gloss',(236,238,244),r=5,n=3,grid_=(4,3,2)); [bx(m,lo,hi,'gloss',(214,218,232),r=2.5) for lo,hi in(((-84,-457,14),(84,-447,22)),((-84,-344,14),(84,-334,22)),((-84,-457,14),(-74,-334,22)),((74,-457,14),(84,-334,22)))]; sheet(m,[[(x,y,17.6) for x in np.linspace(-75,75,5)] for y in np.linspace(-448,-343,4)],'glass',(196,210,228),out=(0,0,-1)); knob(m,64,-396,14,5,CHROME); return m
@reg
def bath():
    m=Model('bath'); C=(244,238,222); P=[(0,0,-26,0),(150,50,-28,0),(200,74,-44,0),(232,94,-90,0),(248,102,-140,0),(256,108,-152,0),(280,125,-150,0),(284,127,-157,0),(281,125,-165,0),(268,113,-167,0),(250,100,-164,0),(240,92,-146,0),(222,82,-90,0),(180,62,-52,0),(0,0,-46,0)]
    oval(m,(2,0),P,'gloss',C,n=56,p=.72); lathe(m,[(0,-48.5),(9,-48.5),(11,-46)],(-190+40,0,0),'brass',CHROME,n=14,out=(0,-1,0))
    for x in(-190,104):
        for s in(-1,1): tube(m,curve([(x,-62,s*70),(x+6,-46,s*86),(x-4,-24,s*84),(x+2,-6,s*88)],10),[12,12,11,9,8,7.5,7.5,8,9,10],'brass',(232,206,120),n=12); ball(m,(x+2,-6,s*91),(12,7,13),'brass',(232,206,120),n=16)
    for z in(-40,38): tap(m,-258,-165,z,h=40,reach=0); 
    tube(m,curve([(-262,-165,0),(-262,-196,0),(-252,-210,0),(-226,-210,0),(-208,-204,0),(-206,-186,0)],16),6,'brass',CHROME,n=12); tube(m,[(-268,-165,9),(-268,-386,9)],4,'brass',CHROME,n=10); [lathe(m,[(4,y-7),(9,y-5),(9,y+5),(4,y+7)],(-268,0,9),'brass',CHROME,n=14,out=None) for y in(-380,-62)]; tube(m,[(-268,-60,9),(-268,0,9)],4,'brass',CHROME,n=10)
    # the curtain rail and what hangs on it are the game's shower
    return shower(m)
def shower(m):
    # a rail over the bath with its towel, as in the game's picture
    return m
@reg
def toilet():
    m=Model('toilet'); C=(240,232,214); oval(m,(0,0),[(0,0,1,0),(46,50,1,0),(47,51,-6,0),(36,40,-16,0),(30,32,-40,4),(38,40,-66,2),(58,70,-96,-6),(70,84,-124,-8),(74,86,-140,-6),(74,86,-146,-6),(66,78,-148,-6),(54,64,-144,-10),(44,50,-118,-10),(20,20,-96,-10),(0,0,-94,-10)],'gloss',C,p=.86); oval(m,(0,0),[(20,20,-112,-10),(0,0,-112,-10)][::-1],'water',(170,206,226),out=(0,-1,0))
    n=44; O=[(math.cos(a),math.sin(a)) for a in np.arange(n)*2*math.pi/n]; sheet(m,[[(rx*c,y,-18+rz*s) for c,s in O] for rx,rz,y in((50,46,-148),(50,46,-156),(54,50,-160),(72,68,-160),(78,75,-155),(77,74,-148))],'woodx',(206,150,92),out='keep',wrap=True); P=m.P[-1]; q=np.cross(P[:,1]-P[:,0],P[:,2]-P[:,0]); u=P.mean(1); w=u-V3(0,-150,-18); w[:,1]*=3; rr=np.hypot(w[:,0],w[:,2]); f=(q[:,1]*(u[:,1]<-158)).sum()
    if f>0: m.P[-1]=P[:,[0,2,1]]; m.N[-1]=-m.N[-1][:,[0,2,1]]
    bx(m,(-65,-300,40),(65,-172,102),'gloss',C,r=9,n=4,grid_=(3,3,2)); bx(m,(-70,-310,34),(70,-296,104),'gloss',lerp(C,(255,255,255),.3),r=5,n=3,grid_=(3,1,2)); tube(m,[(44,-272,40),(44,-272,28),(76,-268,26)],3.6,'brass',(214,206,130),n=10); ball(m,(78,-268,26),(6,6,5),'brass',(214,206,130),n=12); lathe(m,[(0,-174),(20,-174),(17,-150),(0,-150)],(0,0,70),'gloss',C,n=20); [disc(m,(x,-156,44),[(0,4),(6,3),(7,0)],'brass',CHROME,ax=(0,-1,0),n=12) for x in(-24,24)]; tube(m,soft([(17,-150,80),(17,-60,92),(17,0,92)],20),5,'gloss',C,n=12); return m
# ---------------------------------------------------------------- attic
@reg
def flplank1():
    m=Model('flplank'); 
    for i in range(3): z=-28+28*i; L=-168+(i*37)%9; bx(m,(L,-5.6,z-13.2),(-1,0,z+13.2),'boards' if 0 else 'woodx',((196,150,96),(180,134,84),(204,160,106))[i],r=1.5,n=1,grid_=(5,1,1)); [disc(m,(x,-5.6,z+dz),[(0,1),(2.4,.8),(3,0)],'iron',(60,56,56),ax=(0,-1,0),n=10) for x in(-158,-12) for dz in(-6,6)]
    return m
F['flplank2']=F['flplank3']=F['flplank1']; F['trunkclo']=A_.F['trunkclo']
