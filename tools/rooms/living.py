"""living.py : the living room in high detail -> tj_data/ROOMS/LIVING.TJR
Every shape is made here from nothing, on the places and sizes of the game's own pieces; of the originals stay
(named by their numbers) the television's picture, the flames, the two paintings and what is seen past the doors."""
import sys,os,struct,subprocess
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from shapes import *
OAK=(196,132,78); OAKL=(222,172,112); OAKD=(150,88,44); WAL=(122,72,40); BLUE=(152,178,206); TRIM=(236,234,236); BASE=(206,222,222); IRON=(46,42,54); GOLD=(226,186,92)
SOFA=(62,150,190); SOFAL=(86,176,212); MARB=(240,238,234)
lerp=lambda a,b,t:tuple(x+(y-x)*t for x,y in zip(a,b))
def leg(m,x,z,y0,h,s=1.0,out=9,mat='woody',col=OAK):
    """a bent leg, as an old table's: knee out, ankle in, foot out; x, z: its corner's signs go outwards"""
    a,b=math.copysign(1,x),math.copysign(1,z); k=lambda t,o:(x+a*o*out*.7,y0+h*t,z+b*o*out*.7)
    m_=curve([k(0,-.3),k(.14,.55),k(.38,.35),k(.72,-.55),k(.9,-.25),k(1,.55)],18); r=np.interp(np.linspace(0,1,18),(0,.14,.4,.74,.9,1),(6.6,7.4,5.4,3.5,4.2,5.2))*s
    m_[-1][1]=y0+h; tube(m,m_,r,mat,col,n=12,square=.35); ball(m,k(.985,.8),(5.6*s,3.2*s,5.6*s),mat,col,n=12)
def sofa():
    m=Model('sofa',(-1000,0,199))
    arch=lambda c,w,h:(lambda p:p+V3(0,-h*max(0,1-((p[0]-c)/w)**2)*max(0,min(1,(-120-p[1])/110)),0))
    box(m,(-214,-262,52),(214,-40,100),'cloth',SOFA,r=24,n=4,grid_=(10,5,1),bend=arch(0,214,14))
    for s in(-1,1):
        lo,hi=sorted((s*4,s*202)); c=(lo+hi)/2
        box(m,(lo,-262,2),(hi,-108,74),'cloth',SOFA,r=26,n=5,puff=(3,5,15),grid_=(9,7,2),bend=arch(c,100,12))
        ball(m,(c,-190,-12.5),(5,5,3),'cloth',SOFAL,n=10)
        lo,hi=sorted((s*1,s*180)); box(m,(lo,-126,-100),(hi,-80,56),'cloth',SOFAL,r=17,n=5,puff=(2,7,4),grid_=(9,1,7))
        e=[(lo+12,-116,-101),((lo+hi)/2,-119,-105),(hi-12,-116,-101)]; tube(m,curve(e,14),1.7,'cloth',lerp(SOFA,(0,0,0),.25),n=6)
        # the arm: a roll over an upright
        lo,hi=sorted((s*182,s*238)); box(m,(lo,-160,-92),(hi,-36,92),'cloth',SOFA,r=12,n=3,puff=(3,0,2),grid_=(2,4,5))
        n=26; G=[]
        for z,r in((-100,0),(-101,14),(-100.5,28),(-97,35),(-91,38.5),(-60,40),(0,40.5),(60,40),(88,38),(94,34),(97,20),(97,0)): G.append([(s*(216+r*1.12*math.cos(t)),-160+r*math.sin(t),z) for t in np.arange(n)*2*math.pi/n])
        sheet(m,G,'cloth',SOFA,out=None,wrap=True)
        tube(m,[(s*(216+38*1.1*math.cos(t)),-160+36.5*math.sin(t),-97.5) for t in np.linspace(0,2*math.pi,30)],1.9,'cloth',lerp(SOFA,(0,0,0),.25),n=6,cap=False)
        ball(m,(s*216,-160,-102),(6,6,2.6),'cloth',SOFAL,n=12)
    box(m,(-186,-92,-90),(186,-44,80),'cloth',SOFA,r=9,n=3,grid_=(10,2,4))
    box(m,(-232,-46,-88),(232,-34,92),'woodx',OAKD,r=4,n=3)
    for x in(-208,208):
        for z in(-72,72): lathe(m,[(0,-38),(19,-38),(20,-34),(15,-26),(18,-20),(20,-14),(15,-4),(12,0),(0,0)],(x,0,z),'woody',OAKD,n=20)
    return m
def telly():
    m=Model('telly',(-565,0,188)); m.keep=[(0,4),(0,25)]
    box(m,(-93,-282,-29),(96,-112,34),'woodx',WAL,r=13,n=5,grid_=(4,4,2))
    # the frame round the picture: a rounded ring, stepping in
    def ring(a,z): x0,x1,y0,y1,r=a; o=[]; 
    def rr(ix,r,z,n=9):
        x0,x1,y0,y1=-66-ix,72+ix,-265-ix,-174+ix; o=[]
        for cx,cy,s in((x1-r,y0+r,-90),(x1-r,y1-r,0),(x0+r,y1-r,90),(x0+r,y0+r,180)):
            for t in np.linspace(0,90,n): q=math.radians(s+t); o.append((cx+r*math.cos(q),cy+r*math.sin(q),z))
        return o
    G=[rr(12,20,-29),rr(12,20,-37),rr(11,19,-40),rr(8.5,17,-41.5),rr(6,15,-41),rr(4.4,13,-39.5)]; sheet(m,G,'woodx',(206,118,66),out=(0,0,-1),wrap=True)
    G=[rr(4.4,13,-39.5),rr(3,12,-38),rr(-3,9,-33.5),rr(-6,8,-32.6)]; sheet(m,G,'gloss',(52,40,38),out=(0,0,-1),wrap=True)
    box(m,(-86,-160,-36),(90,-118,-26),'woodx',(150,86,50),r=4,n=3)
    for i in range(6): box(m,(-42,-154+i*5.6,-38.5),(46,-151+i*5.6,-34),'gloss',(54,34,26),r=1.2,n=2)
    for x in(-64,70):
        lathe_z(m,(x,-139,-36),[(0,-9),(7,-9),(9.5,-7),(10.5,0)],'gloss',(228,222,214)); box(m,(x-1.3,-147,-46.4),(x+1.3,-138,-44),'gloss',(80,70,70),r=.8,n=2); lathe_z(m,(x,-139,-36),[(10,-1.6),(13.5,-1.8),(14,0)],'brass',GOLD)
    # the stand
    box(m,(-104,-112,-38),(104,-101,38),'gloss',IRON,r=4,n=3); box(m,(-88,-47,-32),(88,-38,30),'gloss',IRON,r=3.5,n=3)
    for s in(-1,1): tube(m,[(s*70,-101,8),(s*69,-60,-14),(s*67,-3.5,-44)],[4.5,4.5,4.2],'gloss',IRON,n=10,square=.3); tube(m,[(s*70,-101,-12),(s*69,-60,12),(s*67,-3.5,46)],[4.5,4.5,4.2],'gloss',IRON,n=10,square=.3); [ball(m,(s*67,-4,z),(6,4,6),'gloss',(70,66,80),n=12) for z in(-45,47)]
    box(m,(-60,-81,-21),(60,-47,22),'woodx',(150,92,56),r=4,n=3); box(m,(-50,-74,-23),(8,-58,-19),'gloss',(30,24,26),r=2,n=2); box(m,(-46,-68,-24),(4,-66,-20),'gloss',(110,80,60),r=.8,n=2)
    for x in(24,44): lathe_z(m,(x,-66,-21),[(0,-7),(5,-7),(6.6,-5),(7.2,0)],'gloss',(230,214,196))
    # the aerial
    lathe(m,[(0,-28)]+[(35*math.sin(t),-28*math.cos(t)) for t in np.linspace(.12,math.pi/2,9)]+[(38,1),(38,5),(0,5)],(1,-283,4),'brass',GOLD,n=32)
    for s in(-1,1): tube(m,[(1+s*8,-306,4),(1+s*41,-378,6)],[2.4,1.7],'gloss',(110,196,222),n=8); ball(m,(1+s*44,-384,6),9.5,'gloss',(214,34,36),n=20)
    return m
def lathe_z(m,at,prof,mat,col,n=20):
    G=[[(at[0]+r*math.cos(t),at[1]+r*math.sin(t),at[2]+z) for t in np.arange(n)*2*math.pi/n] for r,z in prof]; return sheet(m,G,mat,col,out=(0,0,-1),wrap=True)
def fire():
    m=Model('fire07',(-160,0,266))
    # the bit of wall it stands against
    def wall(x0,x1,y0,y1,z=11.5): sheet(m,[[(x,y,z) for x in np.linspace(x0,x1,max(2,int((x1-x0)/14)))] for y in np.linspace(y0,y1,max(2,int((y1-y0)/14)))],'paper',BLUE,out=(0,0,-1))
    wall(-269.5,269.5,-432,-339); wall(-269.5,-222,-340,3); wall(226,269.5,-340,3)
    for s in(-1,1): sheet(m,[[(s*269,y,z) for z in(11.5,26,41,54)] for y in np.linspace(-432,3,30)],'paper',BLUE,out=(s,0,0))
    base(m,[(-269,54),(-269,11.5),(-226,11.5)]); base(m,[(230,11.5),(269,11.5),(269,54)])
    # the arch's line from the left foot over the top to the right one: half width w, its height h
    def arch(w,top,n=61):
        o=[]; k=9
        for y in np.linspace(0,-118,k)[:-1]: o.append((-w,y))
        for t in np.linspace(0,1,n-2*k+2): a=math.pi*(1-t); c,s=math.cos(a),math.sin(a); o.append((w*math.copysign(abs(c)**.86,c),-118-(top-118)*s**1.12))
        for y in np.linspace(-118,0,k)[1:]: o.append((w,y))
        return np.array(o)
    P=[(92,212,54),(92,212,12),(93,213,6),(95,215,3),(99,219,1.5),(104,224,2.5),(107,227,6),(110,230,6),(112,232,2),(116,236,-1),(121,241,-1),(125,245,2),(127,247,7),(128,248,11)]
    G=[[(x,y,z) for x,y in arch(w,t)] for w,t,z in P]; sheet(m,G[1:],'paint',MARB,out='keep' if 0 else (0,0,-1),crease=60)
    sheet(m,G[:2],'brick',(120,74,56),out=None) if 0 else inside(m,G[0],G[1])
    # the panel round the arch
    a=arch(128,248); n=len(a); edge=[]
    for i,(x,y) in enumerate(a):
        t=i/(n-1)
        if y>-118.5: edge.append((math.copysign(152,x),y))
        else:
            q=(x/128); edge.append((152*max(-1,min(1,q*1.35)),-118-(332-118)*min(1,(1-abs(q))*3.2)))
    G=[[(ax+(bx-ax)*u,ay+(by-ay)*u,11) for (ax,ay),(bx,by) in zip(a,edge)] for u in(0,.33,.66,1)]; sheet(m,G,'paint',MARB,out=(0,0,-1))
    slab(m,[(-17,-268),(17,-268),(12,-206),(-12,-206)],-8,12,'paint',(246,244,240),bev=3); ball(m,(0,-240,-9),(8,12,4),'paint',MARB,n=16)
    for s in(-1,1): box(m,(s*88-34,-312,4),(s*88+34,-284,13),'paint',MARB,r=3,n=3); box(m,(s*88-28,-307,1),(s*88+28,-289,8),'paint',(228,224,220),r=3,n=3)
    # the pillars, with three flutes cut in
    for x0,x1 in((-228,-146),(149,231)):
        c=(x0+x1)/2; h=(x1-x0)/2
        X=np.linspace(-1,1,49); Y=np.linspace(-326,-96,50); G=[]
        for y in Y:
            row=[]
            for u in X:
                d=0
                for f in(-.5,0,.5):
                    q=(u-f)/.17; e=max(0,abs(y+211)-92)/12; w=1-q*q-e*e; d=max(d,9*math.sqrt(w) if w>0 else 0)
                row.append((c+u*h,y,-31+d))
            G.append(row)
        sheet(m,G,'paint',MARB,out=(0,0,-1),crease=50)
        for s in(-1,1): sheet(m,[[(c+s*h,y,z) for z in(-31,-10,12)] for y in(-326,-210,-96)],'paint',MARB,out=(s,0,0))
        box(m,(x0-4,-100,-50),(x1+4,-90,14),'paint',MARB,r=4,n=3); box(m,(x0-1,-94,-46),(x1+1,-16,14),'paint',MARB,r=2.5,n=2); box(m,(x0-6,-18,-54),(x1+6,0,14),'paint',MARB,r=4,n=3)
        box(m,(x0+14,-80,-48.5),(x1-14,-30,-40),'paint',(230,226,222),r=3,n=3)
        box(m,(x0-4,-334,-40),(x1+4,-322,14),'paint',MARB,r=4,n=3); box(m,(x0-2,-318,-35),(x1+2,-311,14),'paint',MARB,r=3,n=2)
    for lo,hi,e,d in((-337,-330,250,36),(-346,-336,258,46),(-352,-345,264,53),(-364,-351,274,62)): box(m,(-e,lo,-d),(e,hi,12),'paint',(250,249,247),r=(hi-lo)*.42,n=4,grid_=(12,1,2))
    for i in range(23): x=-242+i*22; box(m,(x-6,-331,-41 if 0 else -39),(x+6,-322,-30 if abs(x)>140 else 12),'paint',MARB,r=1.6,n=2)
    # the hearth: logs on a grate, fire dogs of brass
    sheet(m,[[(x,-1,z) for x in np.linspace(-92,92,12)] for z in np.linspace(-4,54,5)],'brick',(104,64,48),out=(0,-1,0))
    for i,(x,y,z,l,a) in enumerate(((-4,-17,33,54,.05),(6,-15,20,58,-.06),(0,-28,27,46,.10))): tube(m,[(x-l,y+a*l,z),(x,y,z-1.5),(x+l,y-a*l,z)],[9.5,10.5,9],'woodx',(104,62,34),n=12); [ball(m,(x+s*l,y-s*a*l,z),(1.6,8.6,8.6),'paint',(214,164,104),n=12) for s in(-1,1)]
    for z in(6,): 
        for y in(-10,-22,-34): tube(m,curve([(-58,y,14),(-34,y,z),(0,y,z-4),(34,y,z),(58,y,14)],15),1.8,'iron',IRON,n=8)
        for x in(-44,-22,0,22,44): tube(m,[(x,-40,z-3+abs(x)*.13),(x,-3,z-3+abs(x)*.13)],1.6,'iron',IRON,n=8)
    for x in(-68,66): lathe(m,[(0,-86),(6,-85),(10.5,-80),(12,-74),(10,-67),(5,-62),(4,-58),(7,-55),(7.5,-52),(4.4,-48),(4,-40),(6.5,-33),(8.5,-27),(6,-20),(4.5,-15),(9,-11),(14,-6),(15,0),(0,0)],(x,0,-6),'brass',GOLD,n=24); tube(m,[(x,-8,-2),(x,-9,20),(x,-6,40)],3,'iron',IRON,n=8)
    for x in(-187,190): lathe(m,[(0,-60),(20,-64),(26,-68),(31,-70),(32,-67),(27,-62),(23,-55),(20,-46),(16,-38),(9,-31),(5.6,-27),(8,-23),(8.4,-20),(5.4,-16),(6.4,-11),(13,-6),(18,-3),(18.5,0),(0,0)],(x,-363,-26),'brass',(206,136,72),n=32); [tube(m,curve([(x+s*24,-424,-26),(x+s*38,-428,-26),(x+s*38,-410,-26),(x+s*21,-404,-26)],12),2.2,'brass',(206,136,72),n=8) for s in(-1,1)]
    return m
def inside(m,a,b):
    """the fireplace's inside: along the arch, from its mouth to the back, and the back"""
    a=np.array(a);b=np.array(b); G=np.array([b+(a-b)*u for u in np.linspace(0,1,5)]); P=G.reshape(-1,3); F=grid(*G.shape[:2]); c=V3(0,-100,30); t=P[np.array(F)]; e=np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0]); s=(e*(c-t.mean(1))).sum(); m.add(P,F if s>0 else [f[::-1] for f in F],'brick',(122,76,58),out='keep')
    rows=[[(x*u,y*(1 if 0 else 1)*v+0*(1-v),54) for (x,y),u in zip(a[:,:2],[1]*len(a))] for v in(1,)]
    G=[[(x*k,-100+(y+100)*k,53.5) for x,y,_ in a] for k in(1,.75,.5,.25,.01)]; sheet(m,G,'brick',(112,68,52),out=(0,0,-1),wrap=True)
def lamp():
    m=Model('biglamp',(217,0,260))
    lathe(m,[(0,-20),(8,-20),(10,-17),(9,-14),(24,-11),(46,-8.5),(58,-6),(62,-3),(61,0),(0,0)],(0,0,0),'woody',OAKD,n=36)
    pr=[(4,-330),(4.4,-300),(4.2,-262),(7.6,-256),(8.6,-250),(6,-244),(5,-238),(6.4,-200),(7.4,-160),(7.8,-120),(7,-84),(5.4,-60),(5,-54),(9,-49),(10.5,-43),(8,-37),(5.6,-32),(7,-26),(9,-20)]; lathe(m,pr,(0,0,0),'woody',OAK,n=20,out=(0,0,0) if 0 else 'keep') if 0 else sheet(m,[[(r*math.cos(t),y,r*math.sin(t)) for t in np.arange(20)*2*math.pi/20] for r,y in [(0,-330)]+pr+[(0,-20)]],'woody',OAK,out=None,wrap=True)
    n=72; pl=lambda j,r:r*(1+.018*math.cos(j*math.pi)); cs=lerp((255,214,132),(255,232,170),.4)
    S=[(38,-413),(41,-405),(46,-390),(52,-370),(58.5,-348),(64,-331),(67,-321)]
    G=[[(pl(j,r)*math.cos(2*math.pi*j/n),y,pl(j,r)*math.sin(2*math.pi*j/n)) for j in range(n)] for r,y in S]
    sheet(m,G,'shade',cs,out=None,wrap=True); g2=[[(x*.97,y,z*.97) for x,y,z in r] for r in G]; P=np.array(g2).reshape(-1,3); F=grid(len(g2),n,True); t=P[np.array(F)]; e=np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0]); inw=(e*(V3(0,-370,0)-t.mean(1))).sum()>0; m.add(P,F if inw else [f[::-1] for f in F],'shade',(255,240,190),out='keep')
    for r,y in((38.6,-413),(67.6,-321),(66,-327)): tube(m,[(r*math.cos(t),y,r*math.sin(t)) for t in np.linspace(0,2*math.pi,40)],1.9,'brass',GOLD,n=6,cap=False)
    for i in range(34): a=2*math.pi*i/34; x,z=66.6*math.cos(a),66.6*math.sin(a); lathe(m,[(0,0),(1.3,1),(1.1,7),(3.4,11),(3.8,14.5),(2.6,18),(0,20)],(x,-320,z),'brass',(246,208,120),n=8)
    ball(m,(0,-352,0),(13,16,13),'glow',(255,246,214),n=14)
    return m
def plant():
    m=Model('plant1',(391,0,259))
    lathe(m,[(0,-50),(27,-50),(29,-56),(30,-61),(34,-62.5),(36,-60),(36,-52),(34,-49),(31,-48),(29,-34),(26.5,-16),(24,-3),(22,0),(0,0)],(4,0,2),'clay',(206,122,78),n=36); lathe(m,[(0,-53),(16,-55),(28.5,-52)],(4,0,2),'paint',(74,48,32),n=24,out=(0,-1,0))
    G=(92,164,56)
    def leaf(base,yaw,pitch,l,w,dr=.8,c=G):
        """a broad leaf with a rib, folded along it and hanging at the end"""
        a,p=math.radians(yaw),math.radians(pitch); f=V3(math.cos(a)*math.cos(p),-math.sin(p),-math.sin(a)*math.cos(p)); s=np.cross(f,V3(0,-1,0)); s/=np.linalg.norm(s); u=np.cross(s,f); u*=-1 if u[1]>0 else 1; R=13; Q=9; A=[];K=[]
        for i in range(R):
            t=i/(R-1); wd=w*math.sin(math.pi*min(1,t**.72))**.8*(1-.15*t)+.05; ce=V3(*base)+f*l*t+V3(0,1,0)*dr*l*.42*t*t; r=[]
            for j in range(Q): q=-1+2*j/(Q-1); r.append(ce+s*wd*q+u*(abs(q)**1.3*wd*.34-1.2*math.exp(-(q*4)**2)+1.1*math.cos(t*22)*abs(q)*.8)); K.append(lerp(c,(156,206,96),.55*math.exp(-(q*5)**2)+.18*(math.cos(t*22+abs(q)*3)>.75)))
            A.append(r)
        P=np.array(A).reshape(-1,3); F=grid(R,Q); m.add(P,F,'leaf',np.array(K),out='keep'); m.add(P+V3(0,0,0),[x[::-1] for x in F],'leaf',np.array(K)*.8,out='keep')
    st=curve([(4,-52,2),(8,-78,0),(2,-104,4),(-8,-128,0),(-22,-150,-4),(-34,-166,0)],26); tube(m,st,np.linspace(3.6,1.6,26),'leaf',(84,92,44),n=10)
    for i,(k,yw,pt,l,w) in enumerate(((6,20,34,56,17),(9,200,30,50,16),(12,80,22,48,16),(14,330,38,52,17),(17,160,36,50,16),(19,250,30,46,15),(22,60,44,46,16),(25,190,40,50,17),(25,300,52,42,14),(24,110,58,38,13))):
        b=st[k]; a=math.radians(yw); e=b+V3(math.cos(a)*9,-6,-math.sin(a)*9); tube(m,curve([b,(b+e)/2+V3(0,-2.5,0),e],6),1.1,'leaf',(96,130,56),n=6); leaf(e,yw,pt,l*.94,w,c=lerp(G,(70,140,60),(i%3)/3))
    return m
def radio():
    m=Model('radiotab',(565,0,244)); W2=57
    def cath(ix,n=22):
        """the cabinet's outline: straight sides, a round pointed top"""
        w=W2-ix; o=[(-w,-108+0*ix),(-w,-186)]; 
        for t in np.linspace(0,1,n)[1:-1]: a=math.pi*(1-t); c,s=math.cos(a),math.sin(a); o.append((w*math.copysign(abs(c)**.9,c),-186-(62-ix)*s**.92))
        return o+[(w,-186),(w,-108)]
    o=cath(0); o=[(x-3,y) for x,y in o]; slab(m,o,-40,46,'woodz',(112,66,36),bev=6,seg=4)
    slab(m,[(x-3,y) for x,y in cath(5)],-46,-36,'woody',(74,46,28),bev=3,seg=3)
    # the front: brass line, cloth behind a fan of slats, the dial
    P=np.array([(x-3,y,-47) for x,y in cath(9)]); P=np.vstack([P,P[:1]]); tube(m,P,1.5,'brass',GOLD,n=6,cap=False)
    c=(-3,-192); G=[[(c[0]+r*36*math.cos(a),c[1]+4-r*40*math.sin(a),-47.2) for a in np.linspace(.0,math.pi,28)] for r in(.02,.4,.75,1)]; sheet(m,G,'glow',(255,226,120),out=(0,0,-1))
    for a in np.linspace(0,math.pi,8): tube(m,[(c[0]+7*math.cos(a),c[1]+4-7*math.sin(a),-48.5),(c[0]+38*math.cos(a),c[1]+4-41*math.sin(a),-48.5)],[1.6,2.8],'woody',(92,54,30),n=8)
    tube(m,[(c[0]+38*math.cos(a),c[1]+4-42*math.sin(a),-48) for a in np.linspace(0,math.pi,26)],2.6,'woody',(120,72,40),n=8); tube(m,[(c[0]-39,c[1]+4,-48),(c[0]+39,c[1]+4,-48)],2.6,'woody',(120,72,40),n=8)
    slab(m,[(-27,-180),(21,-180),(24,-166),(17,-152),(-23,-152),(-30,-166)],-50,-44,'brass',(204,158,76),bev=2); slab(m,[(-21,-176),(15,-176),(17,-166),(12,-156),(-18,-156),(-23,-166)],-51.4,-48,'glow',(255,232,140),bev=1); tube(m,[(-3,-157,-52),(6,-173,-52)],.8,'gloss',(170,30,26),n=6)
    for x in(-32,-3,26): lathe_z(m,(x,-130,-46),[(0,-9),(6,-9),(8,-7),(8.6,-2),(10.5,-1),(11,0)],'gloss',(236,206,120) if x!=-3 else (120,70,40))
    for s in(-1,1): 
        for k in range(3): box(m,(-3+s*47-1.4+0*k,-176+0*k,-48.5),(-3+s*47+1.4,-116,-45),'woody',(104,62,34),r=1,n=2) if k==0 else None
    box(m,(-63,-112,-50),(57,-104,50),'woodx',(96,58,32),r=3,n=3)
    # its table
    oc=[(-69,-43),(-43,-66),(43,-66),(69,-43),(69,43),(43,66),(-43,66),(-69,43)]; slab(m,oc,-106,-96,'woodx',OAK,bev=3.6,axis='y'); slab(m,[(x*.80,z*.78) for x,z in oc],-97,-82,'woodx',OAKD,bev=2,axis='y')
    for x in(-44,44):
        for z in(-38,38): leg(m,x,z,-94,94)
    return m
def table():
    m=Model('coftable',(-163,0,-86)); oc=[(-126,-52),(-100,-74),(100,-74),(126,-52),(126,52),(100,74),(-100,74),(-126,52)]
    slab(m,oc,-109,-97,'woodx',OAK,bev=4.5,axis='y',seg=4); slab(m,[(x*.93,z*.9) for x,z in oc],-109.6,-107,'woodx',OAKL,bev=.8,axis='y'); slab(m,[(x*.86,z*.82) for x,z in oc],-98,-86,'woodx',OAKD,bev=2,axis='y'); slab(m,[(x*.80,z*.72) for x,z in oc],-46,-38,'woodx',OAK,bev=3,axis='y')
    for x in(-97,97):
        for z in(-50,50): leg(m,x,z,-96,96,s=1.15,out=12)
    return m
def rug():
    m=Model('rug02',(-159,0,-58)); n=96; R=[0.01]+list(np.linspace(.08,.94,15))+[.965,.985,1]
    H=lambda r:-4.2*(1-max(0,(r-.94)/.06)**2)**.5 if r<1 else 0
    G=[[(222*r*math.cos(2*math.pi*j/n),H(r),149*r*math.sin(2*math.pi*j/n)) for j in range(n)] for r in R]; sheet(m,G,'rug',(255,255,255),out=(0,-1,0),wrap=True)
    return m
def base(m,line,col=BASE,h=33):
    """a skirting board along a line on the floor (x, z), its face to the line's right as seen from above"""
    pr=[(0,-h),(2.2,-h),(3.4,-h+2),(3.4,-h+4),(5,-h+6.5),(5,-9),(6,-7.5),(6,3)]; G=[]; L=[V3(*p) for p in line]
    for d,y in pr:
        row=[]
        for i,p in enumerate(L):
            q=[]
            if i>0: a=L[i]-L[i-1]; q.append(V3(-a[1],a[0],0)[:2]/np.linalg.norm(a))
            if i<len(L)-1: a=L[i+1]-L[i]; q.append(V3(-a[1],a[0],0)[:2]/np.linalg.norm(a))
            k=sum(q); k=k/max(k@q[0],1e-6); row.append((p[0]-k[0]*d,y,p[1]-k[1]*d))
        G.append(row)
    # more points along it, for the light
    G=np.array(G); T=[]
    for i in range(len(L)-1):
        s=max(1,int(np.linalg.norm(L[i+1]-L[i])/18)); T+=[G[:,i]*(1-u)+G[:,i+1]*u for u in np.arange(s)/s]
    T.append(G[:,-1]); T=np.array(T).transpose(1,0,2); e=np.cross(T[4,1]-T[4,0],T[5,0]-T[4,0]); a=L[1]-L[0]; s=e[0]*a[1]-e[2]*a[0]      # (grid: p, along, down)
    sheet(m,T if s>0 else T[:,::-1],'paint',col,out='keep',crease=30)
def shell():
    m=Model('living01'); m.exact=[]; import facel
    V,F=facel.faces('living01')
    for sec,f,cl,tp,p,uv,c in F:
        door=cl in(0x057C,0x057D); wall=cl==0x0D7D
        if not(wall or door): m.keep.append((sec,f))
        if cl in(0x11BC,0x113D): m.exact.append((sec,f))
    def wall(x0,x1,y0=-404,y1=3,z=307): sheet(m,[[(x,y,z) for x in np.linspace(x0,x1,max(2,int((x1-x0)/15)))] for y in np.linspace(y0,y1,max(2,int((y1-y0)/15)))],'paper',BLUE,out=(0,0,-1))
    def side(x,z0,z1,s,y0=-404): sheet(m,[[(x,y,z) for z in np.linspace(z0,z1,max(2,int((z1-z0)/15)))] for y in np.linspace(y0,3,28)],'paper',BLUE,out=(s,0,0))
    wall(-1271,-956.5); wall(-957,-719,-288); wall(-719.5,-402); wall(86,323.5); wall(323,516,-287); wall(515.5,740); wall(1046,1275)
    side(-1269,-288,-202,1); side(-1269,70,307,1); side(1273,-288,-146,-1); side(1273,165,307,-1)
    sheet(m,[[(x,y,70) for x in np.linspace(-1331,-1268.4,5)] for y in np.linspace(-404,3,28)],'paper',BLUE,out=(0,0,-1))
    base(m,[(-1269,307),(-402,307)][::1]); base(m,[(86,307),(738,307)]); base(m,[(1057,307),(1273,307),(1273,165)]); base(m,[(1273,-153),(1273,-288)]); base(m,[(-1269,-288),(-1269,-202)]); base(m,[(-1331,70),(-1269,70),(-1269,307)])
    # door frames: boards with a moulding, the reveals
    def frame_x(x0,x1,z,zb):
        for lo,hi in((x0-31,x0),(x1,x1+31)):
            for a,b,d in((0,31,7),(3,9,11),(12,19,9),(22,28,11)): 
                q=(lo+a,lo+b) if lo<x0 else (hi-b,hi-a); box(m,(q[0],-404,z-d),(q[1],3,z+2),'paint',TRIM,r=2.2,n=3,grid_=(1,24,1))
            box(m,(lo-3,-26,z-13),(hi+3,3,z+2),'paint',TRIM,r=3,n=2)
        for x,s in((x0,1),(x1,-1)): sheet(m,[[(x,y,zz) for zz in np.linspace(z-6,zb,4)] for y in np.linspace(-404,3,28)],'paint',TRIM,out=(s,0,0))
    frame_x(766.5,1022,307,346.5)
    def frame_z(z0,z1,x,xb):
        s=1 if xb>x else -1
        for lo,hi in((z0-34,z0),(z1,z1+30)):
            for a,b,d in((0,30,7),(3,9,11),(12,19,9),(22,28,11)):
                q=(lo+a,lo+b) if lo<z0 else (hi-b,hi-a); xs=sorted((x-s*d,x+s*2)); box(m,(xs[0],-404,q[0]),(xs[1],3,q[1]),'paint',TRIM,r=2.2,n=3,grid_=(1,24,1))
        for lo,hi in((z0-34,z0),(z1,z1+30)): xs=sorted((x-s*13,x+s*2)); box(m,(xs[0],-26,lo-3),(xs[1],3,hi+3),'paint',TRIM,r=3,n=2)
        for z,k in((z0,1),(z1,-1)): sheet(m,[[(xx,y,z) for xx in np.linspace(x-s*6,xb,4)] for y in np.linspace(-404,3,28)],'paint',TRIM,out=(0,0,k))
    frame_z(-117,136,1273,1314)
    # frames for the paintings: the pictures stay, a carved frame lies over their edge
    def pic(x0,x1,y1,col,w):
        for a,b,d in((0,w,9),(w*.12,w*.42,14),(w*.6,w*.9,11)):
            box(m,(x0+a,-404,307-d),(x0+b,y1-a,309),'brass',col,r=3,n=3,grid_=(1,8,1)); box(m,(x1-b,-404,307-d),(x1-a,y1-a,309),'brass',col,r=3,n=3,grid_=(1,8,1)); box(m,(x0+a,y1-b,307-d),(x1-a,y1-a,309),'brass',col,r=3,n=3,grid_=(12,1,1))
    pic(-954,-722,-289,(226,206,120),26); pic(328,511,-288,(224,212,180),28)
    return m
def shell2():
    m=shell(); m.keep=[(a|(256 if (a,b) in m.exact else 0),b) for a,b in m.keep]; return m
def floor():
    """the game's 30 x 7 tiles in its two colours; on a little under the walls"""
    m=Model('floor'); C=((130,130,180),(140,140,190)); K=6
    for r in range(7):
        for c in range(30):
            x0,z0=c*87-1305,r*87-304.5; X=np.linspace(x0,x0+87,K+1); Z=np.linspace(z0,z0+87+(8 if r==6 else 0),K+1)
            sheet(m,[[(x,0,z) for x in X] for z in Z],'tiles',C[(r+c)&1],out=(0,-1,0))
    return m
if __name__=='__main__':
    import facel
    MD=[shell(),sofa(),telly(),fire(),lamp(),plant(),radio(),table(),rug(),floor()]; D=[m.done() for m in MD]; out=os.path.abspath(sys.argv[1] if len(sys.argv)>1 else 'LIVING.TJR'); tmp=out+'.tmp'
    # neighbours in space next to each other: the card is given runs of them, those in the picture
    def order(d):
        c=d[0].mean(1); q=((c-c.min(0))/max(1,(c.max(0)-c.min(0)).max())*63).astype(int); k=np.zeros(len(q),int)
        for b in range(6):
            for a_,s_ in((0,0),(1,1),(2,2)): k|=((q[:,a_]>>b)&1)<<(3*b+s_)
        o=np.argsort(k,kind='stable'); return [x[o] for x in d]
    D=[order(d) for d in D]
    # what throws shadows: everything but the lamp's shade and the rug; the floor and a front wall do not matter
    occ=np.concatenate([(P+m.at)[(M!=MAT['shade'])&(M!=MAT['glow'])] for m,(P,N,C,M,K) in zip(MD,D)]); qs=np.concatenate([np.concatenate([(P+m.at).reshape(-1,3),N.reshape(-1,3)],1) for m,(P,N,C,M,K) in zip(MD,D)])
    u,inv=np.unique(np.round(qs,2).astype(np.float32),axis=0,return_inverse=True)
    with open(tmp,'wb') as f: f.write(struct.pack('<2I',len(occ),len(u))); f.write(occ.astype('<f4').tobytes()); f.write(u.astype('<f4').tobytes())
    subprocess.check_call([os.environ.get('LIGHT','work/light.exe'),tmp,tmp+'2']); L=np.fromfile(tmp+'2','<f4').reshape(-1,3)[inv.ravel()]; os.remove(tmp); os.remove(tmp+'2')
    at=0; b=b''; tot=0
    for m,(P,N,C,M,K) in zip(MD,D):
        n=len(P); l=L[at:at+3*n]; at+=3*n; tot+=n; key=(0,0,0,0,0)
        if m.name!='floor': V,F=facel.faces(m.name); key=(len(V),)+tuple(sum(1 for f in F if f[0]==s) for s in range(4))
        q=np.zeros((3*n,16),np.uint8); q[:,:6]=np.round(P.reshape(-1,3)*16).clip(-32767,32767).astype('<i2').view(np.uint8).reshape(-1,6); q[:,6:9]=np.round(N.reshape(-1,3)*127).astype(np.int8).view(np.uint8); q[:,9]=np.repeat(M,3); q[:,10:13]=C.reshape(-1,3).clip(0,255); q[:,13:16]=(l*128).round().clip(0,255)
        b+=struct.pack('<5h2HI',*key,len(m.keep),2 if m.name=='floor' else 0,n)+b''.join(struct.pack('<2H',s|(256 if m.name!='living01' or (s,f) in m.exact else 0),f) for s,f in m.keep)+q.tobytes(); print('%-9s %6d triangles, light %.2f..%.2f mean %.2f'%(m.name,n,l.min(),l.max(),l.mean()))
    open(out,'wb').write(b'TJR1'+struct.pack('<I',len(MD))+b); print(tot,'triangles',len(b)//1024,'KB')
