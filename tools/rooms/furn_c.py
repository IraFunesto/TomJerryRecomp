"""furn_c.py : pieces made again after a closer look, and the furniture that things of the game share"""
from furn_b import *
import furn_a as A_, furn_b as B_
F={}
def reg(f): F[f.__name__]=f; return f
STARLEFT=True
def star(m,c,r,z,col,A=None,at=None):
    o=Model('s'); P=[(c[0]+r*(1 if k%2==0 else .45)*math.sin(k*math.pi/5),c[1]-r*(1 if k%2==0 else .45)*math.cos(k*math.pi/5)) for k in range(10)]; sheet(o,[[(c[0]+(x-c[0])*t,c[1]+(y-c[1])*t,z) for x,y in P] for t in(1,.01)],'paint',col,out=(0,0,-1),wrap=True); m.put(o,at or (0,0,0),np.eye(3) if A is None else A)
def moon(m,c,r,z,col,A,at=(0,0,0)):
    o=Model('m'); t=np.linspace(-2.2,2.2,18); P=[(c[0]-r*math.cos(a),c[1]+r*math.sin(a)) for a in t]; Q=[(c[0]+r*.28-r*.80*math.cos(a*.93),c[1]+r*.96*math.sin(a*.98)*.92) for a in t]; sheet(o,[[(*p,z) for p in P],[(*q,z) for q in Q]],'paint',col,out=(0,0,-1)); m.put(o,at,A)
def jackbox(m,at,h,s=1):
    """the box: star and moon on its sides, open on top, the green lid up behind it"""
    o=Model('jb'); R=(222,62,66); B=(66,104,226); Y=(250,210,50); L=(200,224,250)
    for i in range(4):
        q=Model('q'); bx(q,(-h,-2*h,-h),(h,0,-h+3),'paint',(R,B)[i%2],r=1,grid_=(2,2,1)); [bx(q,lo,hi,'paint',(Y,L)[i%2],r=.8,n=1) for lo,hi in(((-h,-2*h,-h-.8),(h,-2*h+3,-h+2)),((-h,-3,-h-.8),(h,0,-h+2)),((-h,-2*h,-h-.8),(-h+3,0,-h+2)),((h-3,-2*h,-h-.8),(h,0,-h+2)))]
        star(q,(0,-h+1),h*.70,-h-.7,Y) if i%2==0 else moon(q,(0,-h),h*.62,-h-.7,L,np.eye(3)); o.put(q,(0,0,0),turned((-90*i,'y')))
    sheet(o,[[(x,-h*1.4,z) for x in(-h+3,h-3)] for z in(-h+3,h-3)],'paint',(30,26,34),out=(0,-1,0)); l=Model('l'); bx(l,(-h,-2,-2*h),(h,2,0),'paint',(24,160,72),r=1.4,grid_=(2,1,2)); o.put(l,(0,-2*h-1,h),turned((-100,'x'))); m.put(o,at,np.array(turn(45))*s) if STARLEFT else m.put(o,at,np.array(turn(-45))*s)
def coil(m,a,b,r,n,w,col=(86,140,166)):
    a,b=V3(*a),V3(*b); d=b-a; u=np.cross(d,(0,0,1.)); u/=np.linalg.norm(u); v=np.cross(d,u); v/=np.linalg.norm(v); tube(m,[tuple(a+d*t+r*(u*math.cos(t*n*2*math.pi)+v*math.sin(t*n*2*math.pi))) for t in np.linspace(0,1,n*16)],w,'brass',col,n=7)
@reg
def jackopen():
    m=Model('jackopen'); jackbox(m,(3,0,-4),28.5); coil(m,(3,-40,-3),(3,-168,-3),11,9,3.4)
    R=(212,48,26); C=(3,-206,-3)
    lathe(m,[(0,-176),(13,-176),(17,-174),(20,-164),(21,-158),(18,-155),(0,-155)],(3,0,-4),'cloth',(230,70,44),n=26); sheet(m,[[(C[0]+rx*np.sign(math.cos(a))*abs(math.cos(a))**.85+dx,y,-3+rz*math.sin(a)) for a in np.arange(30)*2*math.pi/30] for y,rx,rz,dx in((-257,1,1,2),(-255,14,8,2),(-248,24,14,2),(-236,30,18,1),(-220,32,20,0),(-204,30,19,-1),(-188,24,16,-1),(-176,17,13,0),(-172,14,12,0))],'gloss',R,out=None,wrap=True)
    tube(m,curve([(20,-186,-6),(36,-200,-8),(43,-218,-8),(43,-232,-7)],14),[9,10,11,11.5,12,12,12,12,11.5,11,10,8.6,6.6,3.6],'gloss',R,n=18); P=[(-18,-226),(-2,-236),(16,-238),(20,-212),(12,-186),(-2,-182),(-12,-190)]; sheet(m,[[(x*.98,y,-3-20*math.sqrt(max(0,1-(x/34)**2))-1.2+max(0,(-y-222)*.35)+max(0,(y+196)*.25)) for x in np.linspace(a,b,7)] for y,a,b in((-234,-4,14),(-226,-16,18),(-214,-18,20),(-202,-16,17),(-190,-10,12),(-183,-4,6))],'cloth',(232,212,124),out=(0,0,-1)); return m
@reg
def truck():
    """a child's cart: Tom & Jerry's red wagon"""
    m=Model('truck'); R=(222,28,46); D=(150,16,24); W_=(248,226,200); S=(206,206,216)
    L=[(-44,-84),(-30,-99),(35,-99),(49,-84),(49,96),(-44,96)]; q=[]; 
    def ring(k,y): c=(2.5,-1); return [(c[0]+(x-c[0])*k,y,c[1]+(z-c[1])*k) for x,z in dens]
    dens=[]; 
    for a,b in zip(L,L[1:]+L[:1]): n=max(2,int(math.hypot(b[0]-a[0],b[1]-a[1])/14)); dens+=[(a[0]+(b[0]-a[0])*t/n,a[1]+(b[1]-a[1])*t/n) for t in range(n)]
    sheet(m,[ring(1,y) for y in(-92,-84,-70,-58)],'gloss',R,out=None,wrap=True,crease=60); sheet(m,[ring(.94,y) for y in(-92,-76,-62)],'gloss',D,out='keep',wrap=True); P,N=m.P[-1],m.N[-1]; f=np.cross(P[:,1]-P[:,0],P[:,2]-P[:,0]); t=(f*(P.mean(1)-V3(2.5,-70,-1))*[1,0,1]).sum()
    if t>0: m.P[-1]=P[:,[0,2,1]]; m.N[-1]=-N[:,[0,2,1]]
    if (m.N[-1]*(m.P[-1]-V3(2.5,-70,-1))*[1,0,1]).sum()>0: m.N[-1]=-m.N[-1]
    sheet(m,[ring(k,-61) for k in(.94,.01)],'gloss',D,out=(0,-1,0),wrap=True); sheet(m,[ring(k,-57) for k in(1,.01)],'gloss',D,out=(0,1,0),wrap=True); tube(m,ring(.985,-93)+ring(.985,-93)[:1],2.6,'gloss',W_,n=8,cap=False)
    for x in(-44.6,49.6):
        o=Model('w'); word(o,'TOMRJERRY'.replace('R','R')[:0] or 'TOM',(-34,-75),15,0,W_,r=1.3); word(o,'JERRY',(28,-75),15,0,W_,r=1.3); m.put(o,(x,0,8),turned((90 if x<0 else -90,'y')))
    for z in(-79,77):
        tube(m,[(-42,-24.5,z),(47,-24.5,z)],2.6,'brass',S,n=10); tube(m,[(2.5,-24,z),(2.5,-58,z*.8)],3.4,'brass',S,n=10)
        for s,x in((-1,-44),(1,49)): disc(m,(x,-24.5,z),[(0,4),(5,3.6),(6.6,1.6)],'gloss',R,ax=(s,0,0),n=18); disc(m,(x,-24.5,z),[(6.6,1.6),(18,1.8),(19,1)],'gloss',(238,236,238),ax=(s,0,0),n=30); disc(m,(x,-24.5,z),[(19,1),(20,2.4),(23,2.6),(24.5,1),(24.5,-2),(23,-4),(19,-4),(0,-3)],'iron',(38,36,42),ax=(s,0,0),n=30)
    tube(m,[(2.5,-25,-77),(2.5,-25,77)],2.6,'brass',S,n=10); tube(m,[(2.5,-24,-82),(2.5,-178,-104)],2.8,'brass',S,n=10); tube(m,[(-26,-178,-104),(33,-178,-104)],3.4,'brass',S,n=10)
    beachball(m,(-8,-102,34),42); o=Model('g'); bx(o,(-20,-34,-20),(20,0,20),'paint',(222,62,66),r=2,grid_=(2,2,2)); star(o,(0,-17),13,-20.7,(250,210,50)); star(o,(0,-17),13,-20.7,(250,210,50),A=turned((90,'y'))); bx(o,(-21,-36,-21),(21,-31,21),'paint',(24,160,72),r=1.4); m.put(o,(14,-66,-50),np.eye(3)); block(m,(16,-114,-48),12,(30,100,200),'A',20)
    o=Model('t'); teddy(o); m.put(o,(24,-62,74),np.array(turn(30))*.72); return m
def teddy(m):
    C=(214,176,110); ball(m,(0,-26,0),(19,24,16),'cloth',C,n=20); ball(m,(0,-62,-2),(17,16,15),'cloth',C,n=20); [ball(m,(s*13,-76,0),(7,7,4),'cloth',C,n=12) for s in(-1,1)]; ball(m,(0,-58,-14),(8,6.6,6),'cloth',(244,220,170),n=14); ball(m,(0,-61,-20),(3,2.2,2),'gloss',(40,30,30),n=8); [ball(m,(s*6.4,-67,-14.6),2.2,'gloss',(30,24,26),n=8) for s in(-1,1)]; [tube(m,[(s*14,-42,-2),(s*28,-30,-10)],[7,6],'cloth',C,n=12) for s in(-1,1)]; [tube(m,[(s*10,-8,-4),(s*17,-6,-24)],[8,8],'cloth',C,n=12) for s in(-1,1)]
def jester(m,at,s):
    o=Model('j'); R=(214,40,66); Y=(250,206,60)
    lathe(o,[(0,-58),(10,-57),(15,-44),(17,-20),(20,0),(0,0)],(0,0,0),'cloth',R,n=22); [ball(o,(0,-8-12*i,-18+1.2*i),2.6,'gloss',Y,n=10) for i in range(4)]
    n=40; sheet(o,[[(r*(1+.10*(i%2))*math.cos(2*math.pi*i/n),y+1.6*(i%2),r*(1+.1*(i%2))*math.sin(2*math.pi*i/n)) for i in range(n)] for y,r in((-60,7),(-59,18),(-54,21),(-52,10))],'cloth',(250,250,246),out=None,wrap=True)
    ball(o,(0,-72,0),(13,14,12.5),'gloss',(250,214,186),n=22); ball(o,(0,-70,-13),3.6,'gloss',(230,70,60),n=12); [ball(o,(s_*5,-76,-11),(2,3,1.8),'gloss',(40,40,70),n=8) for s_ in(-1,1)]; tube(o,curve([(-6,-64,-11),(0,-61,-12.6),(6,-64,-11)],8),1.4,'gloss',(200,30,40),n=6)
    lathe(o,[(0,-92),(8,-90),(13.6,-82),(14.4,-79),(0,-79)],(0,0,0),'cloth',R,n=20); [(tube(o,curve([(0,-86,0),(a*.6,-98,0),(a,-102+abs(a)*.3,0)],10),[8,7.6,7,6.4,5.6,4.8,4,3.2,2.4,1.6],'cloth',R if a else Y,n=12),ball(o,(a,-103+abs(a)*.3-(6 if not a else 0),0),3.4,'gloss',Y,n=10)) for a in(-21,0,21)]
    for s_ in(-1,1):
        P=curve([(s_*10,-48,0),(s_*24,-50,-4),(s_*32,-68,-5)],12)
        for i in range(11): tube(o,[P[i],P[i+1]],5.4,'cloth',Y if i%2 else R,n=10)
        ball(o,(s_*33,-74,-5),(6.4,7.6,5),'cloth',(250,250,250),n=12); [ball(o,(s_*33+d,-82,-5),(1.9,5,1.9),'cloth',(250,250,250),n=8) for d in(-4,0,4)]
    m.put(o,at,np.eye(3)*s)
@reg
def drawers():
    m=Model('drawers'); G=(128,160,108); L=(172,204,150); bx(m,(-125,-232,-40),(125,-34,42),'paint',G,r=3,grid_=(4,4,2)); bx(m,(-133,-240,-47),(133,-229,43),'paint',L,r=4,n=3,grid_=(5,1,2)); bx(m,(-132,-38,-46),(132,-28,42),'paint',L,r=3,grid_=(5,1,2)); scallop(m,-128,128,-30,30,-42,-32,'paint',G); [bx(m,(x-9,-32,-43),(x+9,0,41),'paint',G,r=2.5) for x in(-121,121)]
    for a,b,y,h in((-116,-3,-222,50),(3,116,-222,50),(-116,116,-166,58),(-116,116,-102,58)): front(m,a,b,y,y+h,-40,'paint',lerp(G,L,.3),inset=9); knob(m,(a+b)/2,y+h/2,-46,7,(206,222,160))
    jackbox(m,(-49,-240,-6),21.5); jester(m,(-49,-272,-6),1.08)
    for c,ch,r,col in(((23,-251,-3),'B',14,(222,60,60)),((58,-251,0),'B',-10,(222,60,60)),((41,-272.5,0),'C',12,(50,160,90)),((88,-251,-29),'A',-22,(30,100,200))): block(m,c,10.6,col,ch,r)
    return m
def window(o,w,h,sh=(206,124,70),sill=True):
    bx(o,(-w,-h,-1),(w,h,2),'glass',(206,226,240),r=.6,n=1); [bx(o,lo,hi,'paint',(252,250,240),r=.8,n=1) for lo,hi in(((-w-2.4,-h-2.4,-3),(w+2.4,-h,2)),((-w-2.4,h,-3),(w+2.4,h+2.4,2)),((-w-2.4,-h,-3),(-w,h,2)),((w,-h,-3),(w+2.4,h,2)),((-1,-h,-2.4),(1,h,2)),((-w,-1,-2.4),(w,1,2)))]
    for s in(-1,1): c=s*(w+2.4+w*.42); bx(o,(c-w*.42,-h-2,-3.4),(c+w*.42,h+2,1),'paint',sh,r=.8,n=1); [bx(o,(c-w*.32,y-1.2,-4.4),(c+w*.32,y+1.2,-2),'paint',lerp(sh,(255,220,170),.25),r=.6,n=1) for y in np.linspace(-h+3,h-3,6)]
    if sill: bx(o,(-w*1.9,h+2.6,-6),(w*1.9,h+7,1),'paint',(214,206,140),r=1)
@reg
def dollshse():
    m=Model('dollshse'); W_=(238,240,186); G=(104,146,90); T=(110,190,160)
    # the main house: its gable looks to the front; a wing at the right, behind
    bx(m,(-82,-108,-72),(82,0,93),'paint',W_,r=1.4,grid_=(5,3,5)); 
    for z in(-72,93): sheet(m,[[(x,-106-(y0+0)*0-(1-abs(x)/82)*91*t,z) for x in np.linspace(-82,82,13)] for t in np.linspace(0,1,5) for y0 in(0,)],'paint',W_,out=(0,0,np.sign(z)))
    for s in(-1,1):
        e=V3(s*90,-99,0); t=V3(0,-202,0); d=t-e; nn=V3(s*103,-90,0); nn/=np.linalg.norm(nn)
        for i in range(6):
            for j in range(8): z0=-80+22.6*j+(6 if i%2 and j else 0); z1=min(101,-80+22.6*(j+1)-1.2+(6 if i%2 else 0)); a=e+d*(i/6); b=e+d*min(1,(i+1.25)/6); sheet(m,[[a+nn*4+V3(0,0,z0),a+nn*4+V3(0,0,z1)],[b+nn*1.4+V3(0,0,z0),b+nn*1.4+V3(0,0,z1)]],'paint',lerp(G,(156,196,124),((i*3+j*5)%7)/13),out=tuple(nn)); sheet(m,[[a+nn*4+V3(0,0,z0),a+nn*4+V3(0,0,z1)],[a+V3(0,0,z0),a+V3(0,0,z1)]],'paint',lerp(G,(30,50,30),.4),out=tuple(-d))
        for z in(-80,101): sheet(m,[[e+d*k+nn*q+V3(0,0,z) for k in(0,.5,1)] for q in(4,-4)],'paint',(248,246,214),out=(0,0,np.sign(z)))
        sheet(m,[[e+d*k-nn*1+V3(0,0,z) for z in(-80,-72)] for k in(0,.5,1)],'paint',(190,190,140),out=tuple(-nn))
    tube(m,[(0,-203,-81),(0,-203,102)],2.6,'paint',G,n=8)
    bx(m,(-44,-226,31),(-7,-150,68),'bricks',(208,126,86),r=1.4,grid_=(2,4,2)); bx(m,(-48,-232,27),(-3,-224,72),'paint',(84,118,76),r=2)
    o=Model('w'); window(o,15,16); m.put(o,(2,-134,-72),np.eye(3)); o=Model('w'); window(o,17,20); m.put(o,(40,-48,-72),np.eye(3))
    for s in(-1,1):
        for z in(-32,46): o=Model('w'); window(o,14,20); m.put(o,(s*82,-52,z),turned((90 if s<0 else -90,'y')))
    bx(m,(-56,-60,-76),(-24,-1,-68),'paint',T,r=1.4); [bx(m,(-51,y0,-77.4),(-29,y1,-74),'paint',lerp(T,(255,255,255),.25),r=1) for y0,y1 in((-55,-34),(-29,-6))]; knob(m,-28.6,-30,-77,1.8); [bx(m,(x-3,-62,-79),(x+3,0,-68),'paint',(232,196,140),r=1) for x in(-60,-20)]; bx(m,(-63,-66,-79),(-17,-60,-68),'paint',(232,196,140),r=1)
    for s in(-1,1): a=V3(-40+s*30,-64,0); b=V3(-40,-86,0); nn=V3(s*22,-30,0)/37.2; [sheet(m,[[p+nn*k+V3(0,0,z) for z in(-96,-72)] for p in(a,b)],'paint',G,out=tuple(nn*q)) for k,q in((3,1),(0,-1))]; sheet(m,[[a+nn*3+V3(0,0,-96),b+nn*3+V3(0,0,-96)],[a+V3(0,0,-96),b+V3(0,0,-96)]],'paint',lerp(G,(255,255,255),.2),out=(0,0,-1))
    sheet(m,[[(-66,-65,-90),(-40,-84,-90),(-14,-65,-90)],[(-66,-63,-90),(-40,-63,-90),(-14,-63,-90)]],'paint',(238,214,160),out=(0,0,-1)); bx(m,(-64,-5,-92),(-16,0,-72),'paint',(206,196,160),r=1.4); return m
@reg
def bath():
    m=B_.F['bath'](); C=(176,176,220); X=np.linspace(0,1,46); G=[]
    def rail(u):                                        # its line: along the front and round the end
        return (24+214*u/.72,-88) if u<.72 else (238+8*math.sin((u-.72)/.28*math.pi/2),-88+140*((u-.72)/.28))
    for t in np.linspace(0,1,12):
        r=[]
        for u in X: x,z=rail(u); k=(1-t)**1.1; x=x+(1-u)*52*k-(20*u*k); r.append((x+ (3*math.sin(u*70+1) if u>.72 else 0),-409+256*t+3*math.cos(u*70)*(1-t),z+(5*math.sin(u*70)*(.6+.4*t) if u<=.72 else 0)))
        G.append(r)
    sheet(m,G,'cloth',C,out=(0,0,-1)); sheet(m,[[(x+(-1.6 if i>33 else 0),y,z+(1.6 if i<=33 else 0)) for i,(x,y,z) in enumerate(r)] for r in G],'cloth',lerp(C,(120,120,170),.25),out=(0,0,1)); tube(m,[(x,y-2,z) for x,y,z in G[0]],3,'brass',CHROME,n=8); [tube(m,[(G[0][i][0]+5.5*math.cos(a),G[0][i][1]-2+5.5*math.sin(a),G[0][i][2]) for a in np.linspace(0,2*math.pi,12)],1,'brass',GOLD,n=5,cap=False) for i in range(2,45,6)]; return m
@reg
def bed():
    """the bed that folds up into the wall: in front the slats of its underside, behind it the cover and the pillows"""
    m=Model('bed'); B=(124,206,152); P=(196,240,212); S=(86,168,206); Y=(240,208,110); W_=(206,184,160)
    bx(m,(-224,-459,6),(224,0,30),'paint',(150,128,108),r=3,grid_=(4,6,1)); [bx(m,(x-9,-459,-2),(x+9,0,12),'woody',(214,192,168),r=3,grid_=(1,8,1)) for x in(-215,-8,8,196)]
    for i in range(12): y=-440+38.4*i; [bx(m,(a,y-10,2),(b,y+10,12),'woodx',lerp(W_,(180,150,120),(i*5%4)/6),r=2,grid_=(5,1,1)) for a,b in((-206,-17),(17,187))]
    bx(m,(-222,-458,26),(214,-6,84),'cloth',Y,r=9,n=3,grid_=(6,6,2)); [ball(m,(x,-56,94),(92,52,30),'cloth',(236,244,240),n=30) for x in(-100,92)]
    X=np.linspace(-1,1,44); G=[]
    def sec(t):
        r=[]; w=236+22*t
        for x in X:
            a=x*1.5; k=abs(x); r.append((w*np.sign(x)*min(1,k*1.18)**1.0+3*math.sin(t*9+x*3)*t,-459+362*t+8*math.sin(x*7)*t,(96+8*t-(max(0,k-.78)/.22)**1.6*118)+3*math.sin(x*11+t*6)*t))
        return r
    T=np.linspace(0,1,18); G=[sec(t) for t in T]; k=14
    sheet(m,G[:k],'cloth',B,out=(0,0,1)); sheet(m,G[k-1:],'cloth',P,out=(0,0,1)); I=[[(x*.985,y,z-3) for x,y,z in r] for r in G]; sheet(m,I,'cloth',lerp(B,(60,120,90),.3),out=(0,0,-1)); tube(m,[(x,y,z) for x,y,z in G[-1]],3.4,'cloth',(224,248,232),n=8)
    bx(m,(-216,-475,-16),(228,-458,136),'paint',S,r=5,n=3,grid_=(8,1,4)); [bx(m,(x-12,-478.5,0),(x+12,-473,120),'paint',lerp(S,(190,230,246),.4),r=2,grid_=(1,1,3)) for x in np.linspace(-180,192,10)]; [(bx(m,(x-8,-475,-58),(x+8,-460,104),'paint',lerp(S,(255,255,255),.15),r=4,grid_=(1,1,5)),[lathe(m,[(0,-478),(10,-477),(13,-469),(10,-461),(0,-460)],(x,0,z),'paint',(120,196,226),n=18) for z in(-66,112)]) for x in(-224,234)]; return m
@reg
def bedsidet():
    m=Model('bedsidet'); W_=(232,230,240); bx(m,(-82,-164,-80),(82,-48,84),'paint',W_,r=3,grid_=(3,3,3)); bx(m,(-86,-171,-87),(86,-160,86),'woodx',OAK,r=4,n=3,grid_=(3,1,3))
    for y in(-156,-102): front(m,-72,72,y,y+48,-80,'paint',W_,d=5,inset=8); pull(m,0,y+24,-85,w=20,col=(230,220,90))
    [tube(m,[(x,-54,z),(x,0,z)],[9,7],'paint',W_,n=12,square=.7) for x in(-74,74) for z in(-76,76)]
    c=(-6,14); ball(m,(c[0],-192,c[1]),(27,22,23),'gloss',(120,160,214),n=30); lathe(m,[(0,-172),(16,-172),(17,-176),(0,-177)][::-1],(c[0],0,c[1]),'brass',GOLD,n=22); tube(m,[(c[0],-210,c[1]),(c[0],-240,c[1])],4,'brass',GOLD,n=10); lampshade(m,c,-272,-219,30,56,(240,206,130),(206,140,70)); return m
@reg
def wardrobe():
    m=Model('wardrobe'); W_=(214,166,104); L=(214,156,100); D=(120,80,46)
    bx(m,(-40,-436,-168),(86,-60,168),'woody',W_,r=3,grid_=(3,8,6)); bx(m,(-48,-444,-173),(89,-430,173),'woodz',(226,182,120),r=4,n=3,grid_=(2,1,6)); sheet(m,[[(-41.4,y,z) for z in np.linspace(-160,160,5)] for y in np.linspace(-428,-70,6)],'paint',(66,42,28),out=(-1,0,0))
    X=[(-54,-66),(-54,-3)]; bx(m,(-54,-68,-172),(88,-34,172),'woodz',L,r=3,grid_=(2,2,7))
    for z in(-172,172): bx(m,(-54,-38,z-14 if z>0 else z),(88,0,z if z>0 else z+14),'woodx',L,r=3,grid_=(3,1,1))
    for z in(-1,1): scallop_z(m,z*4 if 0 else (-165 if z<0 else 4),(-4 if z<0 else 165),-36,30,-54,-46,L)
    def door(o,s):
        bx(o,(0,-362,-5),(s*164,0,4) if s>0 else (0,0,4),'woody',L,r=3,grid_=(3,7,1)) if s>0 else bx(o,(-164,-362,-5),(0,0,4),'woody',L,r=3,grid_=(3,7,1))
        for a,b in((-346,-190),(-174,-16)): p=[(s*150,a),(s*14,a),(s*14,b),(s*150,b)]; [tube(o,[(*u,-5),(*v,-5)],2.6,'woody',(238,190,130),n=6) for u,v in zip(p,p[1:]+p[:1])]
        o_=(s*146,-182,-5); disc(o,o_,[(0,10),(7,8.6),(9,5),(4,1)],'brass',GOLD,n=16)
    a=Model('a'); door(a,1); b=Model('b'); door(b,-1)
    # local x along the front: with the front to -x, x runs to -z
    m.put(a,(-46,-68,-167),turned((-90+16,'y'))) if 0 else None
    A=lambda deg:np.array([[ -math.sin(math.radians(deg))*1.0,0,math.cos(math.radians(deg))],[0,1,0],[math.cos(math.radians(deg)),0,math.sin(math.radians(deg))]])
    # columns: where local x, y and z go; the door's face (-z) must look to -x
    def fr(xd,at,src): xd=V3(*xd); xd/=np.linalg.norm(xd); zd=np.cross(xd,(0,1,0)); zd=zd if zd[0]>0 else -zd; M=np.stack([xd,V3(0,1,0),zd],1); q=src; det=np.linalg.det(M); P0=len(m.P); m.put(q,at,M); 
    fr((0,0,-1),(-48,-68,167),a); fr((0.30,0,-1),(-48,-68,-167),b); return m
def scallop_z(m,z0,z1,y,h,x0,x1,col):
    o=Model('s'); scallop(o,z0,z1,y,h,-2,6,'woodx',col); m.put(o,(x0+2,0,0),np.array([[0,0,1.],[0,1,0],[-1,0,0]])@np.diag([-1.,1,1])@np.diag([1.,1,1]) if 0 else np.array([[0,0,1.],[0,1.,0],[1.,0,0]]))
F['dressing']=lambda:B_.dressing_('dressing',False)
F['trunko']=lambda:A_.trunk_open('trunko')
@reg
def cobweb1():
    m=Model('cobweb1'); web(m,(20,-94,0),(-40,0,0),(0,44,0),r=.4); return m
def shelf(name,x0,x1,H,z0,z1,Y,open_z=False):
    m=Model(name)
    for x in(x0+4,x1-4):
        if open_z: [bx(m,(x-6,-H,z-4),(x+6,0,z+4),'woody',OAK,r=2.5,grid_=(1,8,1)) for z in(z0+4,z1-4)]
        else: bx(m,(x-5,-H,z0),(x+5,0,z1),'woody',OAK,r=2.5,grid_=(1,8,2))
    [bx(m,(x0+2,y,z0+2),(x1-2,y+11,z1-2),'woodx' if x1-x0>z1-z0 else 'woodz',OAKL if not open_z else OAK,r=2.5,grid_=(3,1,2)) for y in Y]; return m
F['wshelvs2']=lambda:shelf('wshelvs1',-125,125,504,-64,64,(-448,-338,-210,-90))
F['wshelvs1']=lambda:shelf('wshelvs2',-42,42,338,-84,84,(-300,-232,-150,-60),True)
@reg
def wshelffi():
    o=shelf('o',-42,42,365,-83,83,(-371+4,-258,-160,-60),True); m=Model('wshelffi'); m.put(o,(0,-6,-15),np.eye(3)); q=random.Random(1)
    for y,z in((-371,-44),(-262,6),(-165,14)): [bx(m,(-34+q.uniform(-4,4),y-8.6*(i+1),z-32),(33+q.uniform(-4,4),y-8.6*i-.6,z+32),'cloth',(248,249,252) if i%2 else (226,232,240),r=4,n=3,grid_=(3,1,3)) for i in range(6)]
    bx(m,(-18,-315,-104),(27,-261,-72),'paint',(222,146,96),r=1.6); disc(m,(4,-284,-104),[(0,1),(15,.8),(16,0)],'paint',(250,230,120),n=20); X=np.linspace(-24,50,9); sheet(m,[[(x,y+(x+24)*.1,-88+3*math.sin(x*.1+y*.05)) for x in X] for y in np.linspace(-172,-128,7)],'cloth',(248,249,252),out=(0,0,-1)); return m
@reg
def shoerack():
    m=Model('shoerack'); W_=(240,196,90)
    for x in(-86,80): o=Model('e'); slab(o,[(-35,0),(-35,-96),(-20,-122),(20,-122),(33,-96),(33,0)],-5,5,'woody',W_,bev=2); m.put(o,(x,0,0),np.array([[0,0,1.],[0,1,0],[1,0,0]]) if 0 else turned((90,'y')))
    [tube(m,[(-84,y,z),(78,y,z)],4.4,'woodx',(206,164,76),n=10) for y,z in((-82,14),(-82,-8),(-34,-16),(-34,8))]
    for x in(-59,-18):
        N=(40,42,74); P=[(-88,14,17,14),(-76,8,18,17),(-62,-2,19,18),(-50,-14,19,17),(-42,-24,17,14),(-37,-32,10,8)]; n=22; sheet(m,[[(x,-92,16)]*n]+[[(x+w*np.sign(math.cos(a))*abs(math.cos(a))**.8,y+h*.5*math.sin(a),z-h*.55*math.cos(0)*math.sin(a)*.9) for a in np.arange(n)*2*math.pi/n] for y,z,w,h in P]+[[(x,-36,-34)]*n],'gloss',N,out=None,wrap=True)
        lathe(m,[(9,-116),(14,-114),(16,-100),(17,-84),(12,-82)],(x,0,16),'cloth',(196,166,104),n=22,out=None); [tube(m,[(x-9,-80+i*8,-6-i*5.4),(x+9,-76+i*8,-6-i*5.4)],1.5,'cloth',(120,130,190),n=5) for i in range(4)]
    return m
