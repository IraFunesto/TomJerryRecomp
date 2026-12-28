"""furn_a.py : hall, kitchen, dining room, laundry, games room, study. Every shape our own, on the places of the game's"""
from shapes import *; import random
from living import lathe_z,leg,lerp
from extras import turned_post
OAK=(196,132,78); OAKL=(222,176,118); OAKD=(150,88,44); GRN=(126,158,108); GRND=(98,130,86); CHROME=(206,214,226); GOLD=(226,186,92); WHT=(240,240,238); CREAM=(236,228,188); RED=(208,36,44)
def bx(m,lo,hi,mat,col,r=2.5,n=2,**k): return box(m,lo,hi,mat,col,r=r,n=n,**k)
def disc(m,at,prof,mat,col,n=24,ax=(0,0,-1),**k):
    """turned about ax: prof (radius, how far out)"""
    a=V3(*ax); a/=np.linalg.norm(a); u=np.cross(a,V3(0,1,0) if abs(a[1])<.9 else V3(1,0,0)); u/=np.linalg.norm(u); v=np.cross(a,u)
    return sheet(m,[[V3(*at)+r*(u*math.cos(t)+v*math.sin(t))+a*h for t in np.arange(n)*2*math.pi/n] for r,h in prof],mat,col,out=k.pop('out',ax),wrap=True,**k)
def plate(m,x,y,z,r,ax=(0,-.18,-1),col=(246,246,244),rim=(196,206,212)):
    disc(m,(x,y,z),[(r,0),(r*.99,1.8),(r*.86,.6),(r*.80,-.8)],'gloss',col,ax=ax,n=28); disc(m,(x,y,z),[(r*.80,-.8),(r*.72,-1.6)],'gloss',rim,ax=ax,n=28); disc(m,(x,y,z),[(r*.72,-1.6),(r*.60,-3),(r*.5,-3.2),(0,-3.2)],'gloss',col,ax=ax,n=28)
def pile(m,x,y,z,n,r,seed,step=6.2,col=(246,246,246)):
    """a stack of plates that is about to fall"""
    q=random.Random(seed); a=0
    for i in range(n):
        a+=q.uniform(-3,3); d=q.uniform(-2.5,2.5); lathe(m,[(0,0),(r*.5,0),(r*.62,-1.5),(r*.95,-4.6),(r,-5.4),(r*.96,-5.8),(r*.6,-3),(0,-2.6)][::-1],(x+a,y-i*step,z+d),'gloss',col if i%4 else (226,230,236),n=20)
def pull(m,x,y,z,w=17,col=CHROME): tube(m,curve([(x-w,y,z+1),(x-w,y,z-7),(x,y,z-9),(x+w,y,z-7),(x+w,y,z+1)],11),2.3,'brass',col,n=6,cap=False)
def knob(m,x,y,z,r=6,col=GOLD): disc(m,(x,y,z),[(r*.4,0),(r*.4,r*.6),(r*.9,r),(r,r*1.5),(r*.7,r*1.95),(0,r*2.1)][::-1],'brass',col,n=14,out=None if 0 else (0,0,-1))
def front(m,x0,x1,y0,y1,z,mat,col,d=5,panel=True,inset=9):
    """a drawer or a door: a board with a moulded field"""
    bx(m,(x0,y0,z-d),(x1,y1,z+3),mat,col,r=2.6)
    if panel:
        w=inset; o=[(x0+w,y0+w),(x1-w,y0+w),(x1-w,y1-w),(x0+w,y1-w)]
        for a,b in zip(o,o[1:]+o[:1]): tube(m,[(*a,z-d),(*b,z-d)],1.9,mat,lerp(col,(255,255,255),.12),n=6)
def scallop(m,x0,x1,y,h,z0,z1,mat,col,n=2):
    """an apron cut in waves along its foot"""
    X=np.linspace(x0,x1,41); f=lambda x:y+h*(.35+.65*abs(math.cos((x-x0)/(x1-x0)*math.pi*n))**.7); 
    for z,o in((z0,(0,0,-1)),(z1,(0,0,1))): sheet(m,[[(x,y+(f(x)-y)*t,z) for x in X] for t in(0,.5,1)],mat,col,out=o)
    sheet(m,[[(x,f(x),z) for x in X] for z in(z0,z1)],mat,col,out=(0,1,0))
F={}
def reg(f): F[f.__name__]=f; return f
# ---------------------------------------------------------------- hall
@reg
def coat():
    m=Model('coat'); G=(58,84,34); D=(40,60,24)
    P=[]; 
    for j,y in enumerate(np.linspace(-20,194,26)):
        t=(y+20)/214; w=26+30*min(1,t*3.2)**.7+4*t; d=20+13*math.sin(min(1,t*1.5)*math.pi/2); row=[]
        for i in range(36):
            a=2*math.pi*i/36; f=1+.05*math.cos(a*7+t*2)*min(1,t*2); row.append((w*f*math.cos(a)*(1 if abs(math.cos(a))<.98 else 1),y+4*math.cos(a*5)*t,-14+d*f*math.sin(a)*.8))
        P.append(row)
    sheet(m,[[(0,-24,-14)]*36]+P+[[(0,192,-14)]*36],'cloth',G,out=None,wrap=True)
    tube(m,curve([(2,-14,-34),(4,40,-41),(3,110,-42),(2,192,-41)],14),2.4,'cloth',D,n=6)
    for s in(-1,1): tube(m,curve([(s*30,2,-16),(s*47,40,-24),(s*51,90,-33),(s*46,138,-40)],14),[13,14,14.5,14.5,14.5,14.5,14.5,14.5,14.5,14.5,14.5,14.5,14.5,14.5],'cloth',lerp(G,D,.3),n=14); ball(m,(s*45,146,-41),(11,9,11),'cloth',D,n=12); slab(m,[(s*8,-20),(s*30,-8),(s*25,34),(s*6,48)],-43,-34,'cloth',lerp(G,(255,255,255),.08),bev=2)
    bx(m,(14,112,-48),(48,122,-40),'cloth',D); [disc(m,(-8,y,-43),[(0,3),(3.6,2.6),(4.4,0)],'gloss',(206,206,196),n=12) for y in(40,78,116,154)]
    for (x,y),c in(((-70,-8),(230,30,34)),((78,-4),(240,206,30)),((-40,20),(40,180,50)),((40,20),(40,120,170))): tube(m,[(x*.3,24,-6),(x,y,-4)],2.2,'iron',(110,110,112),n=8); ball(m,(x*1.05,y-3,-4),11 if abs(x)>50 else 8,'gloss',c,n=18)
    return m
def umbrella(m,B=(74,132,214)):
    """rolled up, the handle at y -17, the point at 146: eight pleats laid one over the other the same way round"""
    n=80; Y=[36.5,38,41,46,54,64,76,88,100,112,122,130,134]; R_=[13.6,15.6,16.4,16.2,15.0,13.4,11.4,10.2,8.4,6.4,4.6,3.2,2.4]; G=[]; K=[]
    for y,r in zip(Y,R_):
        q=[]
        for i in range(n):
            a=2*math.pi*i/n; f=(8*i/n+(y-36)*.010)%1; k=f**.7 if f<.86 else (1-f)/.14                # a pleat rises slowly and ends over the next
            pinch=1-.20*math.exp(-((y-78)/5)**2); rr=r*pinch*(.74+.26*k); drop=2.6*math.sin(f*math.pi) if y<40 else 0
            q.append((rr*math.cos(a),y-drop,rr*math.sin(a))); K.append(lerp(lerp(B,(26,56,120),.62),lerp(B,(170,206,250),.22),k*.9+.1))
        G.append(q)
    D=[lerp(B,(20,40,90),.7)]*n
    sheet(m,[[(0,41,0)]*n]+G+[[(0,136,0)]*n],'cloth',D+K+D,out=None,wrap=True,crease=38)
    for i in range(8):                                      # the ribs' ends
        a=2*math.pi*(i+.62)/8; tube(m,[(14.6*math.cos(a),37,14.6*math.sin(a)),(15.4*math.cos(a),32.6,15.4*math.sin(a))],[1.0,.8],'brass',CHROME,n=7); ball(m,(15.4*math.cos(a),32.2,15.4*math.sin(a)),1.3,'brass',CHROME,n=8)
    q=[(9.9*math.cos(a),78+.6*math.sin(a),9.9*math.sin(a)) for a in np.linspace(0,2*math.pi,30)]; sheet(m,[[(x*k,y+d,z*k) for x,y,z in q] for d,k in((-2.6,.98),(-2.3,1.03),(2.3,1.03),(2.6,.98))],'cloth',lerp(B,(20,44,110),.45),out=None)
    disc(m,(2,78,-10.2),[(0,1.3),(1.6,1.1),(2.2,.3)],'brass',GOLD,ax=(.2,0,-1),n=14)
    tube(m,[(0,132,0),(0,137,0)],[3.0,2.4],'brass',CHROME,n=14); tube(m,[(0,137,0),(0,146,0)],[1.7,.8],'brass',CHROME,n=12)
    lathe(m,[(0,4),(2.5,4),(2.5,40),(0,41)],(0,0,0),'woody',(150,78,38),n=14); lathe(m,[(2.6,1),(4.2,1.6),(4.4,3),(4.4,8),(4.2,9.4),(2.6,10)],(0,0,0),'brass',GOLD,n=20,out=None)
    tube(m,curve([(0,3,0),(0,-6,0),(-3,-13,0),(-10,-15.4,0),(-18,-13,0),(-22,-6,0),(-22.6,1,0)],26),[3.5]*3+[3.9]*20+[3.8,3.4,2.4],'gloss',(214,150,70),n=16)
    return m
@reg
def elefoot():
    """an elephant's foot that holds umbrellas"""
    m=Model('elefoot'); H=V3(126,124,146); n=56; G=[]; K=[]; R0=lambda y:(lambda t:47-5.5*math.sin(min(1,t*1.15)*math.pi)+6*t**3)((y+80)/95); q=random.Random(5); W=[(q.uniform(-70,2),q.uniform(1.4,3.2),q.uniform(0,6.28),q.uniform(.6,1.6)) for _ in range(15)]
    for t in np.linspace(0,1,46):
        y=-80+95*t; r=47-5.5*math.sin(min(1,t*1.15)*math.pi)+6*t**3; row=[]
        for a in np.arange(n)*2*math.pi/n:
            f=0
            for wy,d,ph,s in W:                             # folds that go round it, not quite level, some only part of the way
                k=(y-wy-4.5*math.sin(a*1+ph)-1.6*math.sin(a*3+ph*2))/3.1; f-=d*math.exp(-k*k)*(.25+.75*max(0,math.sin(a*s+ph)))
            f+=1.5*math.sin(y*.09+a*2)
            row.append(((r+f)*math.cos(a),y,(r+f)*math.sin(a))); K.append(lerp(H,(60,56,80),min(1,max(0,-f)/4.2)) if f<0 else lerp(H,(160,158,176),min(1,f/6)))
        G.append(row)
    foot=[[(k*x/abs(1),15+dy,k*z) for x,_,z in G[-1]] for k,dy in((.97,1.6),(.9,2.2))]
    sheet(m,G+foot+[[(0,17.2,0)]*n],'hide',K+[lerp(H,(50,46,60),.5)]*(3*n),out=None,wrap=True)
    for i in range(5):                                      # flat nails, let into the skin
        a=math.radians(-150+30*i); u=V3(math.cos(a),0,math.sin(a)); v=V3(-math.sin(a),0,math.cos(a)); g=[]; wd=11.5-1.2*abs(i-2)
        for s in np.linspace(-1,1,13):
            g.append([u*(R0(-6.5+20.5*p)+.6+4.0*math.sqrt(max(0,1-.72*s*s))*(.35+.65*math.sin(min(1,p*1.25+.12)*math.pi/2))-(3.6 if p==0 or abs(s)==1 else 0))+v*(s*wd*(.80+.20*p))+V3(0,-6.5+20.5*p+4.2*s*s*(1-p),0) for p in np.linspace(0,1,9)])
        sheet(m,g,'gloss',[lerp((206,186,154),(236,222,196),p) for _ in range(13) for p in np.linspace(0,1,9)],out=tuple(u)); g2=[[p for p in r][-1] for r in g]; sheet(m,[g2,[p-u*7 for p in g2]],'gloss',(180,160,130),out=(0,1,0))
    sheet(m,[[(r*math.cos(a),y,r*math.sin(a)) for a in np.arange(56)*math.pi/28] for r,y in((47,-72),(50.4,-73.4),(51.4,-77),(51.4,-86),(50.2,-90),(47.4,-91.6),(44.4,-90),(43.2,-86),(42.4,-60),(41,-40),(0,-38))],'gloss',[(120,72,42)]*(56*7)+[(64,42,30)]*(56*4),out=(0,-1,0),wrap=True,crease=50)
    for y in(-75.4,-87.6): tube(m,[(51.6*math.cos(a),y,51.6*math.sin(a)) for a in np.linspace(0,2*math.pi,60)],1.1,'brass',GOLD,n=8,cap=False)
    [ball(m,(51.6*math.cos(a),-81.5,51.6*math.sin(a)),1.9,'brass',GOLD,n=10) for a in np.arange(24)*2*math.pi/24]
    o=Model('u'); umbrella(o); ax=V3(-.24,1,.55); ax/=np.linalg.norm(ax); x=np.cross(ax,V3(0,0,1.)); x/=np.linalg.norm(x); z=np.cross(x,ax); m.put(o,V3(8,-60,12)-ax*96,np.array([x*1.12,ax*1.12,z*1.12]).T)
    return m
@reg
def grandclk():
    m=Model('grandclk'); C=(158,92,66); D=(112,60,42)
    bx(m,(-73,-20,-66),(73,-8,0),'woodx',C,r=4); [bx(m,(s*56-16,-10,-65),(s*56+16,0,-2),'woodx',D,r=3) for s in(-1,1)]
    bx(m,(-60,-136,-56),(60,-18,0),'woody',C,r=4,grid_=(3,3,1)); front(m,-42,42,-118,-32,-55,'woody',(172,104,76),d=4); knob(m,31,-76,-59,6)
    bx(m,(-66,-146,-61),(66,-134,0),'woodx',(176,108,78),r=4); bx(m,(-58,-154,-55),(58,-145,0),'woodx',C,r=3)
    for s in(-1,1): bx(m,(s*44-9,-402,-54),(s*44+9,-150,0),'woody',C,r=4,grid_=(1,8,1)); tube(m,[(s*33,-398,-52),(s*33,-156,-52)],2.6,'brass',GOLD,n=8)
    sheet(m,[[(x,y,-14) for x in np.linspace(-38,38,5)] for y in np.linspace(-402,-150,14)],'woody',(70,40,30),out=(0,0,-1))
    for s in(-1,1): sheet(m,[[(s*36,y,z) for z in(-50,-32,-12)] for y in np.linspace(-402,-150,14)],'woody',(82,46,34),out=(-s,0,0))
    for x,y0,y1 in((-26,-402,-300),(20,-402,-250)): tube(m,[(x,y0,-24),(x,y1,-24)],1,'brass',GOLD,n=6); lathe(m,[(0,0),(7,1),(8,5),(8,44),(7,48),(0,49)],(x,y1,-24),'brass',(222,176,80),n=16)
    return m
def longrug(name,A,B,C_,F_):
    m=Model(name); X=np.linspace(-690,690,70); Z=np.linspace(-124,124,17)
    def col(x,z):
        e=min(690-abs(x),124-abs(z)); return A if e>42 else C_ if e>36 else B if e>14 else A if e>8 else B
    Xs=sorted(set(list(X)+[s*(690-e) for e in(8,14,36,42) for s in(-1,1)])); Zs=sorted(set(list(Z)+[s*(124-e) for e in(8,14,36,42) for s in(-1,1)]))
    for a,b in zip(Xs,Xs[1:]):
        for c,d in zip(Zs,Zs[1:]): sheet(m,[[(a,-3,c),(b,-3,c)],[(a,-3,d),(b,-3,d)]],'woven',col((a+b)/2,(c+d)/2),out=(0,-1,0))
    for s in(-1,1):
        sheet(m,[[(x,y,s*z) for x in X] for y,z in((-3,124),(0,126))],'woven',B,out=(0,-.5,s))
        for i,z in enumerate(np.linspace(-120,120,34)): q=((i*37)%11-5)*1.0; tube(m,curve([(s*688,-2.4,z),(s*722,-2,z+q*.5),(s*758,-1.2,z+q)],5),[2.2,1.9,1.8,1.7,1.1],'cloth',F_,n=5)
    return m
@reg
def hallrug(): return longrug('hallrug',(168,156,220),(232,192,130),(204,160,108),(236,204,150))
@reg
def landrug(): return longrug('landrug',(104,164,80),(150,200,104),(82,140,66),(164,206,116))
@reg
def phonetab():
    m=Model('phonetab'); oc=[(-70,-46),(-46,-63),(46,-63),(70,-46),(70,46),(46,63),(-46,63),(-70,46)]
    slab(m,oc,-150,-138,'woodx',OAKL,bev=4,axis='y'); bx(m,(-58,-139,-54),(58,-114,50),'woodx',OAK,r=3)
    for x in(-51,50):
        for z in(-46,42): tube(m,[(x*.96,-116,z),(x*1.0,-60,z),(x*1.06,0,z*1.08)],[8.4,7.4,5.6],'woody',OAK,n=12,square=.6)
    for z in(-48,45): bx(m,(-46,-50,z-4),(46,-32,z+4),'woodx',OAKL,r=2)
    N=(38,40,66); slab(m,[(-32,-151),(38,-151),(34,-166),(26,-194),(-20,-194),(-28,-166)],-32,20,'gloss',N,bev=6,seg=4)
    c=(3,-176,-34); disc(m,c,[(0,3),(19,3),(21,1.4),(22,-3)],'gloss',(232,232,238),n=32); disc(m,c,[(9,4.4),(10,4),(10.4,2.6)],'gloss',N,n=24); disc(m,c,[(0,4.6),(9,4.4)],'gloss',(240,214,150),n=24)
    for i in range(10): a=math.radians(-60+30*i); disc(m,(c[0]+15*math.cos(a),c[1]+15*math.sin(a),c[2]-3.1),[(0,.2),(2.7,.2),(3.1,0)],'gloss',(48,50,76),n=10)
    for s in(-1,1): tube(m,[(4+s*13,-192,-6),(4+s*13,-203,-6)],4,'brass',CHROME,n=10); lathe(m,[(0,-4),(9,-3),(12,1),(12.6,9),(11,12),(0,12)],(5+s*37,-197,-6),'gloss',N,n=20)
    tube(m,curve([(-35,-199,-6),(-22,-209,-6),(5,-212,-6),(32,-209,-6),(45,-199,-6)],17),6.4,'gloss',(50,52,82),n=12)
    tube(m,[(-39+4*math.cos(t*2.2)*1,-190+t*3.2,-4+4*math.sin(t*2.2)) for t in np.linspace(0,12,60)],1.2,'gloss',N,n=5)
    return m
# ---------------------------------------------------------------- kitchen
def bottle(m,x,y,z,s=1,col=(246,240,206)):
    lathe(m,[(0,-90),(7,-90),(8.4,-88),(8.2,-84),(6.8,-81),(7,-72),(11,-62),(16,-50),(17.4,-42),(17.4,-6),(15,0),(0,0)],(x,y,z),'gloss',col,n=20,sx=s,sz=s); lathe(m,[(0,-92.5),(7.6,-92),(8.8,-88),(8.4,-84)],(x,y,z),'gloss',(206,60,60),n=16,sx=s,sz=s,out='keep') if 0 else None
def fridge_box(m,C):
    """its body, open in front"""
    for s in(-1,1): bx(m,(s*98-11,-380,-70),(s*98+11,-14,72),'gloss',C,r=8,n=3,grid_=(1,8,3))
    bx(m,(-104,-388,-70),(104,-356,72),'gloss',C,r=12,n=4,grid_=(4,1,3)); bx(m,(-104,-48,-70),(104,-14,72),'gloss',C,r=8,n=3,grid_=(4,1,3)); bx(m,(-92,-370,58),(92,-30,72),'gloss',lerp(C,(150,176,196),.4),r=3,grid_=(4,8,1))
    for s in(-1,1):
        for z in(-54,56): lathe(m,[(0,-17),(11,-17),(10,-4),(12,0),(0,0)],(s*88,0,z),'gloss',(178,196,206),n=16)
@reg
def frimain():
    m=Model('frimain'); C=(200,226,234); fridge_box(m,C)
    for y in(-284,-167,-60):
        for z in(-54,54): tube(m,[(-87,y,z),(87,y,z)],2.2,'brass',CHROME,n=6)
        for x in np.linspace(-80,80,17): tube(m,[(x,y,-54),(x,y,54)],1.3,'brass',CHROME,n=5,cap=False)
    # what is in it: a melon and cheese, ham and cabbage, a pie and milk
    ball(m,(24,-316,-12),(54,31,29),'gloss',(122,164,96),n=32); [tube(m,[(24+54.4*math.sin(t)*1,-316-31.4*math.cos(t)*math.cos(a),-12+29.4*math.cos(t)*math.sin(a)) for t in np.linspace(-1.5,1.5,17)],1.3,'gloss',(82,128,68),n=5,cap=False) for a in np.linspace(-1.9,1.1,7)]
    slab(m,[(-74,-286),(-22,-286),(-26,-306),(-56,-330)],-46,-22,'paint',(246,206,96),bev=3); [disc(m,(x,y,-46.4),[(0,.4),(r,.3),(r+.6,-.6)],'paint',(222,170,62),n=12) for x,y,r in((-56,-302,4.4),(-42,-296,3),(-49,-316,3.4),(-34,-300,2.4))]
    plate(m,-30,-172,-18,56,ax=(0,-1,0)); ball(m,(-34,-210,-20),(44,40,24),'gloss',(236,186,140),n=26); disc(m,(-24,-206,-43),[(0,2.6),(19,2),(25,-1)],'gloss',(226,92,52),n=24); disc(m,(-24,-206,-45.6),[(0,1.6),(5.6,1.2),(7.4,-.6)],'paint',(250,236,214),n=14); tube(m,[(4,-236,-20),(20,-252,-22)],[7,4.6],'gloss',(248,238,220),n=12); ball(m,(23,-255,-22),(8,7,7),'gloss',(250,242,226),n=12)
    ball(m,(46,-206,-30),(35,33,29),'leaf',(150,196,120),n=22); [slab(m,[(46+32*math.cos(a)+13*math.cos(b),-206+28*math.sin(a)+13*math.sin(b)) for b in np.arange(9)*2*math.pi/9],-60,-55,'leaf',(172,212,142),bev=2) for a in(2.5,.9,-.7)]
    plate(m,-28,-64,-20,56,ax=(0,-1,0)); lathe(m,[(0,-20),(30,-21),(36,-19),(38,-15),(36,-9),(30,-3),(0,-2)],(-28,-63,-26),'clay',(226,160,82),n=32,sz=.7); lathe(m,[(0,-23),(26,-22),(30,-20)],(-28,-63,-26),'gloss',(216,96,44),n=28,sz=.7,out=(0,-1,0))
    bottle(m,64,-63,-44); bottle(m,37,-63,-22)
    return m
def cupboard(m,x0,x1,y0,z0,z1,drawer=True,feet=30,col=GRN):
    """a green one with two doors (and a drawer over them), waves at its foot"""
    bx(m,(x0,y0,z0+3),(x1,-feet,z1),'paint',col,r=3,grid_=(3,4,3)); bx(m,(x0-4,y0-7,z0-4),(x1+4,y0+4,z1),'paint',lerp(col,(255,255,255),.12),r=4,n=3,grid_=(4,1,3))
    y=y0+8; c=(x0+x1)/2
    if drawer: front(m,x0+8,x1-8,y,y+38,z0+3,'paint',col); knob(m,c,y+19,z0-2,6); y+=46
    for a,b,k in((x0+7,c-2,c-14),(c+2,x1-7,c+14)): front(m,a,b,y,-feet-6,z0+3,'paint',col,inset=12); knob(m,k,(y-feet)/2-6,z0-2,6)
    scallop(m,x0+2,x1-2,-feet-2,feet,z0+3,z0+14,'paint',col); [bx(m,(x-7 if x>c else x,-feet-2,z0+3),(x if x>c else x+7,0,z1-2),'paint',col,r=2) for x in(x0+1,x1-1)]
def rack(m,x0,x1,y0,y1,z0,z1,shelves,col=GRN,back=GRND):
    """open shelves with plates standing on them"""
    for x in(x0,x1): bx(m,(x-7 if x>0 else x-3,y0,z0),(x+3 if x>0 else x+7,y1,z1),'paint',col,r=3,grid_=(1,8,2))
    sheet(m,[[(x,y,z1-3) for x in np.linspace(x0,x1,9)] for y in np.linspace(y0,y1,10)],'paint',back,out=(0,0,-1)); [tube(m,[(x,y0+6,z1-3),(x,y1,z1-3)],1.2,'paint',lerp(back,(0,0,0),.3),n=5) for x in np.linspace(x0,x1,8)[1:-1]]
    bx(m,(x0-6,y0-6,z0-6),(x1+6,y0+7,z1),'paint',lerp(col,(255,255,255),.14),r=4,n=3,grid_=(5,1,2))
    for y in shelves: bx(m,(x0+3,y,z0+2),(x1-3,y+9,z1-2),'paint',lerp(col,(255,255,255),.08),r=2.5,grid_=(5,1,2)); tube(m,[(x0+6,y-3,z0+15),(x1-6,y-3,z0+15)],1.8,'paint',col,n=6)
@reg
def kitshelv():
    m=Model('kitshelv'); cupboard(m,-118,118,-206,-50,48,drawer=False); rack(m,-116,116,-482,-206,-44,48,(-340,))
    scallop(m,-112,112,-476,30,-42,-36,'paint',GRN,n=3); scallop(m,-112,112,-332,20,-42,-36,'paint',GRN,n=3)
    for y in(-374,-240): [plate(m,x,y,z,33,ax=(0,-.22,-1)) for x,z in((-78,-2),(-2,-2),(74,-2))]
    return m
@reg
def swbin():
    m=Model('swbin'); B=(150,186,216); lathe(m,[(0,-146),(45,-146),(47,-142),(46,-132),(45,-128),(45,-14),(48,-10),(48,-2),(46,0),(0,0)],(0,0,-24),'gloss',B,n=40,sz=.52*1.0)
    [tube(m,[(45.4*math.cos(a),-126,-24+23.8*math.sin(a)),(45.4*math.cos(a),-16,-24+23.8*math.sin(a))],1.5,'gloss',(196,220,238),n=5) for a in np.arange(24)*2*math.pi/24]
    lathe(m,[(0,-205),(10,-204),(22,-199),(33,-189),(40,-176),(44,-161),(45.6,-150),(45,-144)],(0,0,-24),'brass',(176,200,228),n=40,sz=.54,out=None); slab(m,[(-22,-190),(22,-190),(31,-160),(-31,-160)],-49,-38,'gloss',(214,230,244),bev=3); tube(m,[(-16,-166,-50),(16,-166,-50)],2.2,'brass',CHROME,n=8)
    return m
@reg
def tcupbord():
    m=Model('tcupbord'); cupboard(m,-80,80,-334,-80,84)
    lathe(m,[(0,-339),(34,-339),(43,-374),(44,-384),(41,-384),(39,-374),(30,-344),(0,-343)],(-40,0,-58),'gloss',(214,206,192),n=30); [pile(m,-26,-342,38,11,40,3),pile(m,2,-420,28,6,30,4)]
    lathe(m,[(0,-392),(16,-392),(20,-398),(18,-392),(14,-386),(0,-386)],(18,0,-46),'iron',(70,58,60),n=20) if 0 else None; tube(m,[(-4,-384,-52),(46,-388,-46),(86,-398,-40)],[3.4,3.8,4.8],'gloss',(60,44,48),n=10); ball(m,(86,-398,-40),(8,5,5),'gloss',RED,n=12)
    return m
def units(name):
    m=Model(name); Y=(224,214,158); op=name=='units06'; TOP=(232,224,232); W2=(238,236,226)
    def base(x0,x1): bx(m,(x0,-214,-82),(x1,-26,90),'paint',Y,r=2.5,grid_=(6,3,2)); sheet(m,[[(x,y,-64) for x in np.linspace(x0,x1,8)] for y in(-27,-12,1)],'paint',(92,130,138),out=(0,0,-1))
    def top(x0,x1): bx(m,(x0,-226,-90),(x1,-211,90),'woodx',(196,122,66),r=3,grid_=(8,1,3)); bx(m,(x0+1,-229,-88),(x1-1,-222,90),'gloss',TOP,r=2.4,grid_=(8,1,4))
    base(-586,24); top(-588,195); base(412,586); top(412,588); bx(m,(24,-212,60),(195,-190,90),'paint',Y)
    def dr(x0,x1,y0,y1): front(m,x0,x1,y0,y1,-82,'paint',(230,220,166),inset=7); pull(m,(x0+x1)/2,(y0+y1)/2,-87)
    for a,b in((-580,-418),(418,580)): [dr(a,b,y,y+54) for y in(-206,-147,-88)]
    for a,b in((-411,-282),(-278,-150)): dr(a,b,-206,-164); front(m,a,b,-159,-32,-82,'paint',(230,220,166),inset=10); tube(m,[(b-15,-120,-91),(b-15,-96,-91)],2.6,'brass',CHROME,n=8)
    front(m,-145,20,-206,-32,-82,'paint',(230,220,166),inset=12); tube(m,[(-128,-140,-91),(-128,-110,-91)],2.6,'brass',CHROME,n=8)
    # the sink and its taps
    n=24; R=[(1,-231),(1.0,-232.5),(.94,-232.5),(.90,-228),(.86,-206),(.7,-198),(0,-198)]; sheet(m,[[(-276+84*r*np.sign(math.cos(a))*abs(math.cos(a))**.4,y,-12+50*r*np.sign(math.sin(a))*abs(math.sin(a))**.4) for a in np.arange(n)*2*math.pi/n] for r,y in R],'brass',(214,222,228),out=(0,-1,0),wrap=True)
    tube(m,curve([(-280,-226,46),(-280,-262,46),(-279,-272,32),(-278,-268,12),(-278,-258,6)],16),4.6,'brass',CHROME,n=10); [(lathe(m,[(0,-256),(4,-256),(5,-240),(9,-228),(0,-228)],(x,0,50),'brass',CHROME,n=14),tube(m,[(x-15,-259,50),(x+15,-259,50)],3.4,'brass',(150,176,186),n=8),tube(m,[(x,-259,35),(x,-259,65)],3.4,'brass',(150,176,186),n=8)) for x in(-330,-236)]
    pile(m,-90,-230,26,15,42,7); pile(m,-26,-230,10,9,40,9); plate(m,56,-262,40,33,ax=(-.3,-.25,-1),col=(240,226,120),rim=(206,188,84))
    # shelves on the wall
    for a,b in((20,195),(407,586)): bx(m,(a,-352,4),(b,-341,90),'woodx',(196,122,66),r=3,grid_=(4,1,2)); [bx(m,(x-3,-341,40),(x+3,-318,90),'woodx',OAKD,r=2) for x in(a+20,b-20)]
    [plate(m,x,-386,50,34) for x in(62,146)]; pile(m,452,-353,42,7,30,2); plate(m,536,-386,48,34,col=(240,226,120),rim=(206,188,84))
    # the cooker
    bx(m,(197,-204 if op else -226,-84),(411,-18,90),'gloss',W2,r=5,n=3,grid_=(4,4,3)) if not op else None
    if op:
        for x in(206,402): bx(m,(x-9,-226,-84),(x+9,-18,90),'gloss',W2,r=4,grid_=(1,4,3))
        bx(m,(199,-40,-84),(409,-18,90),'gloss',W2,r=4); K=(66,66,92); sheet(m,[[(x,y,80) for x in np.linspace(212,396,7)] for y in np.linspace(-200,-38,7)],'iron',K,out=(0,0,-1)); [sheet(m,[[(x,y,z) for z in np.linspace(-80,80,6)] for y in np.linspace(-200,-38,7)],'iron',K,out=(s,0,0)) for x,s in((215,1),(393,-1))]; sheet(m,[[(x,-41,z) for x in np.linspace(212,396,6)] for z in np.linspace(-82,80,5)],'iron',K,out=(0,-1,0))
        for y in(-150,-100): [tube(m,[(214,y,z),(394,y,z)],1.6,'brass',CHROME,n=5) for z in np.linspace(-70,70,8)]
    bx(m,(194,-229,-92),(414,-203,90),'gloss',W2,r=5,n=3,grid_=(4,1,3)); bx(m,(196,-330,62),(412,-222,90),'gloss',W2,r=8,n=3,grid_=(4,3,1))
    for i in range(4): x=238+44*i; disc(m,(x,-292,62),[(0,10),(7,9.6),(9,8),(9.6,2),(13,1.6),(14,0)],'gloss',(92,92,112),n=20); bx(m,(x-1.4,-301,50),(x+1.4,-285,56),'gloss',WHT,r=.8,n=1)
    for x,z in((254,-44),(354,-44),(254,26),(354,26)):
        disc(m,(x,-228.6,z),[(0,1),(25,1),(30,1.6),(32,0)],'iron',(54,48,56),n=30,ax=(0,-1,0)); [tube(m,[(x+r*math.cos(a),-231.4,z+r*math.sin(a)) for a in np.linspace(0,2*math.pi,28)],2.2,'iron',(82,70,74),n=6,cap=False) for r in(8,16,24)]
    if not op: front(m,212,396,-190,-44,-84,'gloss',(244,242,234),d=7,inset=16); tube(m,curve([(238,-168,-90),(240,-170,-102),(304,-172,-105),(368,-170,-102),(370,-168,-90)],13),4,'brass',CHROME,n=8)
    [bx(m,(270+i*12,-33,-86),(276+i*12,-24,-82),'iron',(60,60,70),r=1,n=1) for i in range(6)]
    if op: lathe(m,[(0,-234),(34,-234),(46,-246),(47,-249),(43,-248),(32,-238),(0,-238)],(346,0,-58),'iron',(96,86,82),n=30); tube(m,[(390,-247,-52),(430,-254,-44),(476,-266,-34)],[3.4,4.4,5],'gloss',(70,48,52),n=10); ball(m,(478,-266,-34),(6,5,5),'gloss',RED,n=10); lathe(m,[(0,-240.4),(26,-240.4),(33,-239)],(346,0,-58),'gloss',(232,190,90),n=24,out=(0,-1,0))
    return m
F['units01']=lambda:units('units01'); F['units06']=lambda:units('units06')
# ---------------------------------------------------------------- dining room
@reg
def candle():
    m=Model('candle'); S=(196,204,220)
    lathe(m,[(0,-78),(4,-78),(5,-72),(9,-68),(10,-63),(6,-57),(3.4,-52),(4.6,-44),(3.4,-36),(6,-28),(3,-20),(4,-14),(12,-9),(20,-4),(21,0),(0,0)],(0,0,0),'brass',S,n=24)
    for s in(-1,1): tube(m,curve([(0,-24,0),(s*8,-16,0),(s*18,-20,0),(s*22,-34,0),(s*21,-46,0)],18),2.4,'brass',S,n=8); lathe(m,[(0,-70),(4,-70),(5,-64),(7,-58),(5,-50),(2.6,-44),(0,-43)],(s*21,0,0),'brass',S,n=18)
    for x,y,h in((-21,-70,40),(0,-79,44),(21,-70,40)):
        lathe(m,[(0,-3),(11,-3.4),(12.4,-1.6),(10,0),(0,0)],(x,y,0),'brass',S,n=22); lathe(m,[(0,-h),(4.6,-h-1),(5.6,-h+3),(5.8,-h*.6),(6.2,-3),(0,-3)],(x,y,0),'gloss',(206,34,48),n=18); tube(m,[(x,y-h,0),(x+.6,y-h-6,0)],.9,'iron',(50,40,40),n=5)
    return m
@reg
def ddresser():
    m=Model('ddresser'); L=(150,184,128); bx(m,(-166,-206,-38),(166,-24,76),'paint',GRN,r=3,grid_=(5,3,3)); bx(m,(-170,-214,-44),(170,-203,77),'paint',L,r=4,n=3,grid_=(6,1,3))
    for y in(-192,-112): front(m,-150,150,y,y+72,-38,'paint',GRN,inset=11,d=6); knob(m,0,y+36,-44,8,(200,214,160))
    scallop(m,-164,164,-26,26,-38,-26,'paint',GRN); [bx(m,(x-8 if x>0 else x,-28,-38),(x if x>0 else x+8,0,74),'paint',GRN,r=2) for x in(-166,166)]; bx(m,(-168,-34,-42),(168,-25,-30),'paint',L,r=3)
    rack(m,-164,164,-472,-212,6,76,(-326,),col=L,back=(92,126,80)); scallop(m,-158,158,-466,16,8,14,'paint',L,n=4)
    for y in(-384,-262): [plate(m,x,y+4,44,48,ax=(0,-.16,-1)) for x in(-102,4,108)]
    return m
@reg
def dintable():
    m=Model('dintable'); C=(240,232,140); w,d=336,122
    n=120; G=[]
    def ring(k,y,wav):
        r=[]
        for i in range(n):
            a=2*math.pi*(i+.5)/n; c,s=math.cos(a),math.sin(a); e=1/(abs(c)**7+abs(s)**7)**(1/7); f=1+wav*.020*math.cos(a*22)*(1+.4*math.cos(a*3)); r.append(((w+k)*c*e*f if abs(c*e)<.999 or 1 else 0,y+wav*5*math.cos(a*9+1),(d+k)*s*e*(1+wav*.05*math.cos(a*22+.6))))
        return r
    G=[[(x*q,-201,z*q) for x,_,z in ring(0,0,0)] for q in(0,.3,.6,.85,.97)]+[ring(1.5,-200,0),ring(3,-196,0),ring(4,-184,.25),ring(7,-160,.6),ring(9,-130,.85),ring(12,-100,1),ring(13,-74,1.1)]
    sheet(m,G,'cloth',C,out=None,wrap=True,crease=60); inn=[[(x*.985,y,z*.97) for x,y,z in r] for r in G[6:]]; sheet(m,[[tuple(p) for p in r] for r in inn][::-1],'cloth',lerp(C,(120,100,40),.3),out='keep',wrap=True)
    for x in(-303,303):
        for z in(-80,95): leg(m,x,z,-104,104,s=1.25,out=9)
    return m
@reg
def vacuum():
    m=Model('vacuum'); S=(206,212,222); G=(34,96,58)
    slab(m,[(-74,-88),(74,-88),(58,-20),(34,40),(-34,40),(-58,-20)],-14,2,'iron',(110,114,124),bev=3,axis='y')
    P=[(-14,74,88,1),(-22,72,86,1),(-34,58,74,1),(-52,38,50,1),(-68,22,30,1),(-73,12,18,1)]; n=36
    sheet(m,[[(0,-14,-20)]*n]+[[(w*np.sign(math.cos(a))*abs(math.cos(a))**.55,y,-24+(-1 if math.sin(a)<0 else .82)*d*.75*abs(math.sin(a))**.6) for a in np.arange(n)*2*math.pi/n] for y,w,d,_ in P]+[[(0,-74,-22)]*n],'gloss',S,out=None,wrap=True)
    for y,q in((-30,.94),(-44,.70)): tube(m,[(66*q*np.sign(math.cos(a))*abs(math.cos(a))**.55,y,-25-60*q*abs(math.sin(a))**.6) for a in np.linspace(math.pi,2*math.pi,24)],1.6,'gloss',(150,158,172),n=6)
    for x in(-30,31): disc(m,(x+7*np.sign(x),-10,40),[(0,1),(7,1),(11,-1),(12,-6),(11,-12)],'iron',(70,76,84),ax=(np.sign(x),0,0),n=20)
    tube(m,curve([(26,-72,-24),(34,-82,-24),(40,-84,-24)],6),2,'brass',CHROME,n=6); ball(m,(41,-84,-24),7,'gloss',(214,40,54),n=14)
    tube(m,curve([(-13,-46,40),(-20,-70,22),(0,-82,14),(20,-70,22),(13,-46,40)],14),3,'brass',CHROME,n=8); tube(m,[(0,-60,16),(0,-190,11),(0,-318,8)],5,'brass',S,n=12)
    G_=[]; 
    for t in np.linspace(0,1,24): y=-306+252*t; r=30*math.sin(math.pi*min(1,.12+t*.86))**.45*(.72+.28*math.sin(t*2.6)); G_.append([(r*math.cos(a)*(1+.03*math.cos(a*9)),y,44+6*math.sin(t*3)+r*.92*math.sin(a)) for a in np.arange(26)*2*math.pi/26])
    sheet(m,[[(0,-310,40)]*26]+G_+[[(0,-52,44)]*26],'cloth',G,out=None,wrap=True); [tube(m,[(0,y,12),(0,y,24)],4,'iron',(60,64,70),n=8) for y in(-292,-110)]
    tube(m,curve([(0,-314,8),(0,-340,14),(0,-364,28),(0,-378,44)],12),[6,7,8,8.6,9,9,9,9,8.6,8,7,5],'gloss',(26,70,42),n=12)
    return m
# ---------------------------------------------------------------- laundry
def towel(m,x0,x1,y0,y1,z,over,col=(246,248,250),band=(120,150,216)):
    """hung over a rail at height y0"""
    X=np.linspace(x0,x1,22); f=lambda x,t:2.6*math.sin((x-x0)*.16)*t+1.4*math.sin((x-x0)*.4+1)*t; L=[]
    for d,s in((over,1),(y1-y0,-1)): L.append((d,s))
    rows=[]; col_=[]
    for t in np.linspace(1,0,6)[:-1]: rows.append([(x,y0+over*t,z+5+f(x,t)) for x in X]); col_.append(0)
    for a in np.linspace(0,math.pi,7): rows.append([(x,y0-5*math.sin(a),z+5*math.cos(a)) for x in X]); col_.append(0)
    for t in np.linspace(0,1,17)[1:]: rows.append([(x,y0+(y1-y0)*t+1.6*math.sin(x*.09)*t,z-5+f(x,t)) for x in X]); col_.append(1 if .80<t<.90 else 0)
    P=np.array(rows); C=np.array([[band if c else col]*len(X) for c in col_],float).reshape(-1,3); q=grid(len(rows),len(X)); e=np.cross(P[-1,1]-P[-1,0],P[-2,0]-P[-1,0]); 
    m.add(P.reshape(-1,3),q if e[2]>0 else [t[::-1] for t in q],'cloth',C,out='keep'); m.add(P.reshape(-1,3)*1.0,[t[::-1] for t in q] if e[2]>0 else q,'cloth',C*.92,out='keep')
@reg
def chorse():
    m=Model('chorse'); 
    for x in(-120,120): 
        s=np.sign(x); tube(m,[(x,-333,-36),(x,0,68)],6.4,'woody',OAKL,n=10,square=.6); tube(m,[(x-s*7,-333,34),(x-s*7,0,-68)],6.4,'woody',OAKL,n=10,square=.6); disc(m,(x+s*6,-166,8),[(0,3),(4,2),(5,0)],'brass',GOLD,ax=(s,0,0),n=12)
    for y,z in((-318,-33),(-318,33),(-162,43),(-156,-48),(-10,61),(-10,-61)): tube(m,[(-118,y,z),(118,y,z)],5.6,'woodx',OAKL,n=10)
    towel(m,-28,106,-324,-248,-33,52); towel(m,-100,-30,-162,-90,-48,44)
    return m
@reg
def ironbd():
    m=Model('ironbd'); L=[(-76,-6),(-76,-292),(-62,-340),(-40,-396),(-20,-426),(0,-436),(20,-426),(40,-396),(62,-340),(76,-292),(76,-6),(70,0),(-70,0)]
    slab(m,L,-3,10,'cloth',(238,238,226),bev=5,seg=4); m.P=[p for p in m.P]
    for i in range(8): y=-30-i*52; sheet(m,[[(x-6,yy,-4.4),(x+6,yy,-4.4)] if 0 else [(-w,yy,-4.6),(w,yy,-4.6)] for yy,w in((y+25,1),(y+12,7+3*(i%2)),(y,11+3*(i%2)),(y-12,7+3*(i%2)),(y-25,1))for x in(0,)],'cloth',(176,176,140) if i%2 else (150,152,116),out=(0,0,-1))
    return m
@reg
def lbasket():
    m=Model('lbasket'); W_=(222,160,92); n=52; R=[(-133,34),(-120,40),(-100,46),(-78,49),(-56,48),(-34,44),(-14,39),(0,36)]; cx,cz=0,9
    rr=lambda y:np.interp(y,[a for a,_ in R],[b for _,b in R]); Y=np.linspace(-131,0,34)
    sheet(m,[[(cx+(rr(y)+1.1*(1 if (i//2+j)%2 else -1))*math.cos(2*math.pi*i/n),y,cz+(rr(y)+1.1*(1 if (i//2+j)%2 else -1))*1.12*math.sin(2*math.pi*i/n)) for i in range(n)] for j,y in enumerate(Y)]+[[(cx,0,cz)]*n],'wicker',W_,out=None,wrap=True)
    G=[[(cx+(rr(y)-4)*math.cos(2*math.pi*i/n),y,cz+(rr(y)-4)*1.12*math.sin(2*math.pi*i/n)) for i in range(n)] for y in(-131,-110,-90)]+[[(cx,-84,cz)]*n]; sheet(m,G,'wicker',lerp(W_,(90,50,20),.35),out=(0,-1,0),wrap=True)
    for y,r in((-133,36),(-2,38)): tube(m,[(cx+r*math.cos(a),y+1.6*math.sin(a*16),cz+r*1.12*math.sin(a)) for a in np.linspace(0,2*math.pi,60)],4,'wicker',(236,178,108),n=8,cap=False)
    for i,(w,d) in enumerate(((46,40),(45,41),(47,39),(44,40),(46,41),(43,39))): bx(m,(-99-w,-12*(i+1),7-d),(-99+w,-12*i-.6,7+d),'cloth',(246,248,250) if i%2 else (226,232,240),r=5.6,n=3,grid_=(4,1,3))
    X=np.linspace(0,1,14); rows=[[(-128+92*t+34*t*t,-72-60*t**.8+(6 if t>.96 else 0),-32+66*u+4*math.sin(t*6+u*5)) for u in np.linspace(0,1,12)] for t in X]; sheet(m,rows,'cloth',(248,249,252),out=(0,-1,0)); sheet(m,[[(x,y+1,z) for x,y,z in r] for r in rows],'cloth',(220,226,236),out=(0,1,0))
    return m
@reg
def washline():
    m=Model('washline'); R=(214,60,44); W_=(246,238,230); n=9
    def cloth(P,T,mat,c1,c2=None,ck=0):
        for i in range(len(P)-1):
            for j in range(len(P[0])-1):
                k=(i//ck+j//ck)%2 if ck else 0; q=[[P[i][j],P[i][j+1]],[P[i+1][j],P[i+1][j+1]]]; c=c2 if k else c1
                sheet(m,q,mat,c,out=(0,0,-1)); sheet(m,[[(x,y,z+1) for x,y,z in r] for r in q],mat,c,out=(0,0,1))
    P=[[(-104+(44+7*t)*u+0,112*t+4*u*u*0,-8*math.cos(u*3)*t+5*math.sin(u*9)*t) for u in np.linspace(-1,1,13)] for t in np.linspace(0,1,13)]; cloth(P,0,'cloth',R,W_,1)
    A=[(-32,0+7),(-20,7),(-17,44),(-3,56),(8,44),(12,7),(24,7),(28,58),(44,150),(38,170),(0,180),(-42,166),(-52,150),(-36,58)]
    def poly(p,z0,z1,mat,c):
        """a cut-out: rows from side to side"""
        import itertools; ys=np.linspace(min(y for _,y in p),max(y for _,y in p),34)
        for a,b in zip(ys,ys[1:]):
            def cuts(y): 
                o=[]; 
                for (x0,y0),(x1,y1) in zip(p,p[1:]+p[:1]):
                    if (y0<=y<y1) or (y1<=y<y0): o.append(x0+(x1-x0)*(y-y0)/(y1-y0))
                return sorted(o)
            c0,c1=cuts(a+.02),cuts(b-.02)
            if len(c0)!=len(c1): c0=c1=cuts((a+b)/2)
            for k in range(0,len(c0)-1,2):
                for z,o in((z0,(0,0,-1)),(z1,(0,0,1))): S=np.linspace(0,1,7); sheet(m,[[(l+(r-l)*s,y,z+4*math.sin((l+(r-l)*s)*.12)*(y/180)) for s in S] for y,l,r in((a,c0[k],c0[k+1]),(b,c1[k],c1[k+1]))],mat,c,out=o)
    poly(A,-9,-6,'cloth',(232,230,222))
    sk=[(76,2),(106,2),(107,60),(109,92),(104,108),(88,114),(66,113),(52,106),(51,94),(62,86),(74,78),(77,60)]; poly(sk,-7,5,'cloth',(36,128,64)); [tube(m,[(x,4,-7.6),(x+.6,64,-8)],1.5,'cloth',(60,156,84),n=5) for x in range(80,106,6)]
    for x in(-140,-104,-66,-26,18,80,102): bx(m,(x-2.6,-9,-5),(x+2.6,13,-1),'woody',OAKL,r=1.2,n=1); bx(m,(x-2.6,-9,1),(x+2.6,13,5),'woody',OAKL,r=1.2,n=1)
    return m
@reg
def washmach():
    m=Model('washmach'); W_=(244,240,232); bx(m,(-81,-14,-80),(81,0,80),'gloss',(130,150,170),r=3); bx(m,(-85,-198,-85),(85,-12,85),'gloss',W_,r=9,n=4,grid_=(4,4,4))
    slab(m,[(-68,-150),(-52,-172),(52,-172),(68,-150),(66,-24),(-66,-24)],-89,-80,'gloss',(238,214,234),bev=3); c=(0,-102,-90.5)
    disc(m,c,[(38,3),(39,6),(44,8),(50,6.4),(52,2),(52,-3)],'gloss',(248,240,248),n=44); tube(m,[(51*math.cos(a),c[1]+51*math.sin(a),-91) for a in np.linspace(0,2*math.pi,44)],1.6,'gloss',(226,120,214),n=6,cap=False); disc(m,c,[(0,-1),(16,-.4),(28,1),(37,4),(39,6)],'glass',(92,112,190),n=40)
    bx(m,(-30,-191,-92),(-4,-178,-84),'gloss',(226,226,238),r=2); [disc(m,(x,-184,-86),[(0,7),(6,6.4),(8,4),(8.6,0)],'gloss',(140,130,190),n=16) for x in(22,46)]; bx(m,(-62,-191,-90),(-40,-178,-84),'gloss',(200,210,236),r=2); slab(m,[(-24,-40),(24,-40),(18,-28),(-18,-28)],-92,-86,'gloss',(226,204,226),bev=2); return m
# ---------------------------------------------------------------- games room
@reg
def cueholde():
    m=Model('cueholde'); bx(m,(-34,-18,-26),(34,0,18),'woodx',OAK,r=4,n=3); bx(m,(-5,-130,8),(5,-10,17),'woody',OAKD,r=2)
    bx(m,(-33,-134,-19),(36,-110,10),'woodx',OAKL,r=4,n=3)
    for a,b in(((-14,-6,0),(-36,-260,-14)),((-4,-6,-6),(38,-293,18)),((10,-6,-8),(47,-236,6))): a,b=V3(*a),V3(*b); f=lambda t:tuple(a+(b-a)*t); tube(m,[f(0),f(.34)],[6,5],'gloss',(150,34,34),n=12); tube(m,[f(.34),f(.36)],5.4,'gloss',(236,222,170),n=12); tube(m,[f(.36),f(.98)],[4.8,3.2],'gloss',(230,184,84),n=12); tube(m,[f(.98),f(1)],3.1,'cloth',(70,110,170),n=10)
    return m
@reg
def gumball():
    m=Model('gumball'); R=(232,70,66); lathe(m,[(0,-162),(9,-162),(9,-36),(12,-28),(24,-20),(33,-12),(36,-5),(35,0),(0,0)],(0,0,-2),'gloss',R,n=32)
    G=(108,196,104); lathe(m,[(0,-196),(32,-196),(33,-190),(24,-182),(21,-172),(26,-160),(36,-152),(39,-148),(38,-145),(0,-145)],(0,0,0),'gloss',G,n=36); slab(m,[(-13,-178),(13,-178),(15,-150),(-15,-150)],-38,-18,'gloss',(90,172,88),bev=3); disc(m,(0,-167,-38),[(0,5),(5,4.6),(6.4,3),(7,0)],'brass',CHROME,n=16); bx(m,(-7,-157,-40),(7,-149,-34),'gloss',(40,36,36),r=1.4)
    q=random.Random(4); C=((226,40,44),(250,244,240),(240,200,50),(70,150,220),(236,120,170)); 
    for i in range(170):
        y=q.uniform(-226,-192); a=q.uniform(0,2*math.pi); r=min(46,math.sqrt(max(0,48**2-(y+236)**2)))*.93; ball(m,(r*math.cos(a),y,r*.88*math.sin(a)),4.8,'gloss',C[i%5 if i%3 else 0],n=8)
    lathe(m,[(0,-222),(30,-222),(41,-218)],(0,0,0),'gloss',(230,90,90),n=20,out=(0,-1,0)); G2=[(48*math.sin(t),-236-48*math.cos(t)) for t in np.linspace(0,1.72,12)]
    lathe(m,G2,(0,0,0),'glass',(186,214,240),n=36,sz=.9,out=None); lathe(m,[(0,-288),(9,-287),(11,-283),(8,-280),(0,-280)],(0,0,0),'gloss',R,n=16); return m
@reg
def pooltab1():
    m=Model('pooltab1'); W_=(176,104,54); D=(140,78,36); B=(98,116,196)
    n=5; S=[(-196,305,156),(-190,305,156),(-71,283,134)]
    for sx in(-1,1): sheet(m,[[(sx*(300-24*t),-184+113*t,z) for z in np.linspace(-150+18*t,140-18*t,9)] for t in np.linspace(0,1,6)],'woodz',W_,out=(sx,0,0))
    for sz,z0 in((-1,-160),(1,150)): sheet(m,[[(x*(1-.07*t),-184+113*t,z0-sz*20*t) for x in np.linspace(-298,298,15)] for t in np.linspace(0,1,6)],'woodx',W_,out=(0,0,sz))
    sheet(m,[[(x,-72,z) for x in(-280,0,280)] for z in(-145,130)],'woodx',D,out=(0,1,0))
    sheet(m,[[(x,-183,z) for x in np.linspace(-272,272,20)] for z in np.linspace(-133,119,10)],'cloth',B,out=(0,-1,0))
    for z,s in((-150,-1),(137,1)):
        for a,b in((-268,-22),(22,268)): bx(m,(a,-198,z-18),(b,-180,z+18),'woodx',(196,122,68),r=5,n=3,grid_=(5,1,1)); bx(m,(a+4,-192,z-s*20-4),(b-4,-180,z-s*20+4),'cloth',(84,100,180),r=3); [disc(m,(a+(b-a)*k/4,-198,z+s*4),[(0,.6),(2.6,.5),(3,0)],'gloss',WHT,ax=(0,-1,0),n=10) for k in(1,2,3)]
    for x in(-287,287): bx(m,(x-18,-198,-116),(x+18,-180,102),'woodz',(196,122,68),r=5,n=3,grid_=(1,1,4)); bx(m,(x-np.sign(x)*20-4,-192,-112),(x-np.sign(x)*20+4,-180,98),'cloth',(84,100,180),r=3)
    for x in(-286,0,286):
        for z in(-150,137): lathe(m,[(0,-186),(13,-186),(15,-200),(20,-201),(24,-198),(25,-180),(0,-180)],(x,0,z),'brass',(214,218,224),n=24); lathe(m,[(0,-199.4),(14,-199.6)],(x,0,z),'iron',(26,24,26),n=20,out=(0,-1,0)); bx(m,(x-17,-182,z-(12 if z<0 else 2)),(x+17,-76,z+(2 if z<0 else 12)),'brass',(206,210,218),r=5,grid_=(1,4,1)) if x else None
    for x in(-206,204):
        for z in(-98,74): sheet(m,[[(0+x,-74,z)]*20]+[[(x+(66-12*t)*np.sign(math.cos(a))*abs(math.cos(a))**.4,-73+73*t,z+(25-5*t)*np.sign(math.sin(a))*abs(math.sin(a))**.4) for a in np.arange(20)*math.pi/10] for t in np.linspace(0,1,5)]+[[(x,0,z)]*20],'woody',D,out=None,wrap=True)
    q=random.Random(3); BC=((240,240,236),(236,190,40),(40,70,170),(206,40,40),(110,50,140),(230,110,40),(30,120,70),(120,30,40),(26,26,28)); [ball(m,(x,-191,z),8,'gloss',c,n=16) for (x,z),c in zip(((-150,-10),(96,20),(112,10),(112,30),(128,0),(128,20),(128,40),(40,-60),(-30,60)),BC)]
    return m
def trunk_body(m,H=92):
    """an old trunk's lower half: boards, iron at the corners and across"""
    W_=(170,108,58); I=(76,70,88)
    bx(m,(-99,-H,-67),(99,0,67),'woodx',W_,r=4,n=3,grid_=(6,3,4))
    for y in(-H+14,-48,-18): bx(m,(-102,y-6,-70),(102,y+6,70),'woodx',(196,128,72),r=3,grid_=(5,1,3))
    for x in(-94,0,94): [bx(m,(x-8,-H-1,z0),(x+8,1,z1),'iron',I,r=3,grid_=(1,4,1)) for z0,z1 in((-72,-58),(58,72))]; [disc(m,(x,y,-72),[(0,2.6),(2.2,2),(3,0)],'brass',(170,170,190),n=10) for y in(-80,-48,-18)]
    [bx(m,(-102,y0,s*68-3),(102,y1,s*68+3),'iron',I,r=2.5,grid_=(5,1,1)) for y0,y1 in((-H-2,-H+5),(-6,1)) for s in(-1,1)]; [bx(m,(s*99-3,y0,-71),(s*99+3,y1,71),'iron',I,r=2.5,grid_=(1,1,4)) for y0,y1 in((-H-2,-H+5),(-6,1)) for s in(-1,1)]
    for x in(-54,54): slab(m,[(x-12,-H-2),(x+12,-H-2),(x+9,-H+24),(x,-H+34),(x-9,-H+24)],-75,-68,'iron',(98,92,112),bev=2)
def lidline(n=13,hh=58,d=67): return [(-d*math.cos(a),-hh*math.sin(a)**.8) for a in np.linspace(0,math.pi,n)]
def trunk_lid(m,at,A,hollow=False):
    W_=(176,112,60); I=(76,70,88); o=Model('lid'); L=lidline(); X=np.linspace(-99,99,9)
    sheet(o,[[(x,y,z) for x in X] for z,y in L],'woodx',W_,out=(0,-1,0),crease=30)
    for s in(-1,1): sheet(o,[[(s*99,y*k,z) for z,y in L] for k in(1,.5,0)],'woodz',W_,out=(s,0,0))
    if hollow:
        sheet(o,[[(x,y*.93,z*.94) for x in X] for z,y in L],'woodx',(196,136,82),out=(0,1,0)); [sheet(o,[[(s*95,y*k,z*.95) for z,y in L] for k in(.95,.5,0)],'woodz',(184,124,74),out=(-s,0,0)) for s in(-1,1)]
    for x in(-92,0,92):
        G=[[(x+dx,y*k-(k-1)*0,z*k) for dx in(-10,10)] for z,y in L for k in(1.05,)]; sheet(o,G,'iron',I,out=(0,-1,0)); [tube(o,[(x+dx,y*1.05,z*1.05) for z,y in L],1.6,'iron',I,n=6) for dx in(-10,10)]
    for i in(2,4,8,10): z,y=L[i]; tube(o,[(-100,y*1.03,z*1.03),(100,y*1.03,z*1.03)],4,'woodx',(200,132,74),n=8)
    for z in(-67,67): bx(o,(-102,-7,z-4),(102,1,z+4),'iron',I,r=2)
    [bx(o,(s*99-4,-7,-67),(s*99+4,1,67),'iron',I,r=2) for s in(-1,1)]; bx(o,(-14,-14,-75),(14,12,-66),'brass',(150,150,170),r=3); m.put(o,at,A)
@reg
def trunkclo():
    m=Model('trunkclo'); trunk_body(m); trunk_lid(m,(0,-92,0),np.eye(3)); return m
def trunk_open(name):
    m=Model(name); trunk_body(m); trunk_lid(m,(0,-96,66),np.array(turn(-88,'x')) if 0 else turned((78,'x')) if 0 else turned((-74,'x')),hollow=True) if 0 else None
    A=turned((-98,'x')); o=Model('t'); trunk_lid(o,(0,0,-67),np.eye(3),hollow=True); m.put(o,(0,-95,66),A)
    sheet(m,[[(x,-88,z) for x in np.linspace(-92,92,8)] for z in(-62,0,62)],'cloth',(70,44,30),out=(0,-1,0)); return m
def racket(m,at,A,col=(240,196,70)):
    o=Model('r'); tube(o,[(32*math.cos(a),-70+40*math.sin(a),0) for a in np.linspace(0,2*math.pi,40)],3.2,'gloss',col,n=8,cap=False)
    for i in range(-4,5): h=40*math.sqrt(1-(i/4.7)**2); w=32*math.sqrt(1-(i/4.7)**2); tube(o,[(i*6.8,-70-h,0),(i*6.8,-70+h,0)],.8,'gloss',(250,240,200),n=4,cap=False); tube(o,[(-w,-70+i*8.5,0),(w,-70+i*8.5,0)],.8,'gloss',(250,240,200),n=4,cap=False)
    tube(o,[(0,-31,0),(0,-14,0),(0,30,0)],[3.4,4.6,5],'gloss',col,n=10); [tube(o,[(s*14,-34,0),(0,-14,0)],2.4,'gloss',col,n=6) for s in(-1,1)]; tube(o,[(0,4,0),(0,31,0)],5.6,'cloth',(150,40,40),n=10); m.put(o,at,A)
def beachball(m,c,r,cols=((236,40,36),(250,226,40),(48,70,220),(250,226,40)),ax=(.3,-1,-.2),n=32):
    a=V3(*ax); a/=np.linalg.norm(a); u=np.cross(a,(0,0,1.)); u/=np.linalg.norm(u); v=np.cross(a,u); k=len(cols)*2; q=n//k
    for s in range(k): sheet(m,[[V3(*c)+r*(a*math.cos(p)+(u*math.cos(t)+v*math.sin(t))*math.sin(p)) for t in np.linspace(s*2*math.pi/k,(s+1)*2*math.pi/k,q+1)] for p in np.linspace(0,math.pi,17)],'gloss',cols[s%len(cols)] if s%2==0 or 1 else WHT,out='keep')
    P=m.P[-k:]
    for i in range(k):
        j=len(m.P)-k+i; f=np.einsum('ij,ij->i',np.cross(m.P[j][:,1]-m.P[j][:,0],m.P[j][:,2]-m.P[j][:,0]),m.P[j].mean(1)-V3(*c)).sum()
        if f<0: m.P[j]=m.P[j][:,[0,2,1]]
        w=m.P[j]-V3(*c); m.N[j]=w/np.maximum(np.linalg.norm(w,axis=2),1e-6)[...,None]
@reg
def trunkf():
    m=trunk_open('trunkf'); beachball(m,(-44,-98,-2),46); racket(m,(44,-96,36),turned((14,'z'),(-14,'x'))); ball(m,(68,-94,-28),30,'gloss',(58,36,42),n=28); [disc(m,(68+a,-94+b,-28-math.sqrt(900-a*a-b*b)+.6),[(0,.6),(4,.5),(4.6,-1)],'iron',(16,12,14),n=12) for a,b in((-6,-10),(6,-12),(1,0))]
    tube(m,[(20,-84,-20),(96,-160,4)],2.6,'brass',CHROME,n=8); slab(m,[(88,-150),(104,-164),(110,-158),(98,-144)],-3,9,'woody',(120,46,26),bev=3); tube(m,[(-10,-80,-46),(-62,-104,-54),(-100,-148,-80)],[8,7,4],'gloss',(236,216,166),n=12); tube(m,[(-80,-60,60),(-80,-200,62)],[4,3],'gloss',(228,182,84),n=10)
    tube(m,[(-6,-80,-20),(14,-138,-34)],[9,5],'woody',OAKL,n=12); return m
# ---------------------------------------------------------------- study
@reg
def oscarshe():
    m=Model('oscarshe'); P=(228,214,224); W_=(222,222,232)
    for s in(-1,1): bx(m,(s*127-8,-488,-36),(s*127+8,-20,40),'paint',W_,r=3,grid_=(1,10,2))
    bx(m,(-134,-494,-42),(134,-482,40),'paint',P,r=4,grid_=(5,1,2)); sheet(m,[[(x,y,36) for x in np.linspace(-120,120,8)] for y in np.linspace(-484,-46,12)],'paint',(176,180,200),out=(0,0,-1))
    bx(m,(-126,-484,-34),(126,-324,38),'paint',P,r=3,grid_=(4,3,2)); front(m,-124,-2,-480,-328,-34,'paint',P,inset=13); front(m,2,124,-480,-328,-34,'paint',P,inset=13); [knob(m,x,-402,-40,7,(244,240,240)) for x in(-20,20)]
    for y in(-206,-50): bx(m,(-120,y,-30),(120,y+9,36),'paint',W_,r=2.5,grid_=(5,1,2))
    for x,y in((-94,-207),(-41,-207),(12,-207),(58,-207),(-3,-51),(65,-51)):
        lathe(m,[(0,-18),(14,-18),(16,-15),(16,-3),(18,0),(0,0)],(x,y,-13),'gloss',(70,68,74),n=20); G_=GOLD; lathe(m,[(0,-22),(9,-22),(10,-18),(0,-18)],(x,y,-13),'brass',G_,n=16)
        for s in(-1,1): tube(m,[(x+s*3,y-22,-13),(x+s*3.4,y-42,-13),(x+s*5,y-54,-13)],[3,3.4,4.4],'brass',G_,n=10)
        ball(m,(x,y-61,-13),(9,12,6),'brass',G_,n=16); ball(m,(x,y-80,-13),(6,7,6),'brass',G_,n=14); [tube(m,curve([(x+s*8,y-68,-13),(x+s*11,y-58,-17),(x+s*2,y-54,-21)],7),2.4,'brass',G_,n=8) for s in(-1,1)]
    for a,b in((-122,-1),(1,122)):
        for lo,hi in(((a,-322,-42),(a+9,-50,-34)),((b-9,-322,-42),(b,-50,-34)),((a,-322,-42),(b,-313,-34)),((a,-59,-42),(b,-50,-34))): bx(m,lo,hi,'paint',W_,r=2.5,grid_=(1,5,1) if hi[1]-lo[1]>50 else (3,1,1))
    for x in(-14,14): tube(m,[(x,-216,-46),(x,-164,-46)],3,'brass',CHROME,n=8)
    bx(m,(-130,-52,-40),(130,-24,38),'paint',W_,r=3,grid_=(5,1,2)); scallop(m,-130,130,-26,26,-40,-28,'paint',W_); [bx(m,(x-10,-28,-40),(x+10,0,38),'paint',W_,r=3) for x in(-122,122)]
    return m
@reg
def studydes():
    m=Model('studydes'); O=(232,172,98); bx(m,(-261,-206,-88),(261,-194,88),'leaf' if 0 else 'cloth',(104,146,98),r=4,n=3,grid_=(9,1,4)); bx(m,(-258,-197,-85),(258,-188,85),'woodx',OAK,r=3,grid_=(8,1,3))
    for a,b in((-254,-117),(103,254)):
        bx(m,(a,-192,-80),(b,-54,84),'woodx',OAK,r=3,grid_=(3,3,3)); [(front(m,a+7,b-7,y,y+60,-80,'woodx',O,inset=9),pull(m,(a+b)/2,y+30,-85,w=20,col=GOLD)) for y in(-186,-122)]
        for x in(a+8,b-8):
            for z in(-72,76): tube(m,[(x,-56,z),(x,0,z)],[7.6,5],'woody',OAKD,n=10,square=.7)
    # the chair
    bx(m,(-42,-136,-104),(78,-122,12),'woodx',OAK,r=6,n=3,grid_=(3,1,3))
    for x in(-28,68): tube(m,curve([(x,-124,-98),(x*1.04,-60,-102),(x*1.1,0,-114)],8),[7,6.6,6.2,6,5.8,5.6,5.4,5.2],'woody',OAK,n=10,square=.5); tube(m,curve([(x,-124,6),(x*1.02,-60,10),(x*1.06,0,18)],8),[7,6.6,6.2,6,5.8,5.6,5.4,5.2],'woody',OAK,n=10,square=.5); tube(m,curve([(x,-126,-98),(x+ (1 if x>0 else -1)*2,-196,-104),(x+(5 if x>0 else -5),-266,-120)],10),6.4,'woody',OAK,n=10,square=.5)
    slab(m,[(-38,-268),(-24,-284),(20,-290),(64,-284),(78,-268),(74,-244),(20,-250),(-34,-244)],-124,-112,'woodx',OAKL,bev=3); [bx(m,(-28,y,z),(68,y+16,z+8),'woodx',OAK,r=3,grid_=(3,1,1)) for y,z in((-222,-114),(-186,-107))]; [tube(m,[(-28,-60,-101),(68,-60,-101)],4,'woodx',OAKD,n=8),tube(m,[(-28,-50,10),(68,-50,10)],4,'woodx',OAKD,n=8)]
    # what lies on it: pencils, papers, a lamp
    lathe(m,[(0,-206),(16,-206),(17,-246),(19,-248),(16,-248),(14,-210),(0,-210)],(-227,0,2),'brass',(130,142,206),n=22); [tube(m,[(-227,-212,2),(-227+x,-272-h,2+z)],3,'gloss',c,n=6) for x,z,h,c in((-12,2,2,(60,70,90)),(10,1,14,(232,190,80)),(2,-8,-6,(206,60,50)))]
    q=random.Random(2); [bx(m,(-206+q.uniform(-5,5),-206-3.6*(i+1),-14+q.uniform(-4,4)),(-96+q.uniform(-5,5),-206-3.6*i,52+q.uniform(-4,4)),'paint',(244,246,250) if i%2 else (222,228,238),r=1.4,n=1,grid_=(2,1,2)) for i in range(13)]
    lathe(m,[(0,-216),(9,-216),(30,-209),(36,-205),(35,-202),(0,-202)],(172,0,44),'gloss',(84,80,100),n=28,sz=.9); tube(m,curve([(176,-212,52),(192,-260,74),(196,-306,70),(180,-334,46)],20),4.4,'brass',GOLD,n=10)
    A=[(62*u,-20*math.cos(a)*1.0,24*math.sin(a)) for u in(-1,1) for a in(0,)]; S=[[(151+58*u,-318-24*math.cos(a),26+34*math.sin(a)) for a in np.linspace(-1.75,1.75,18)] for u in np.linspace(-1,1,5)]; sheet(m,S,'gloss',(84,196,72),out=(0,-1,0)); sheet(m,[[(x,-318+(y+318)*.92,26+(z-26)*.92) for x,y,z in r] for r in S],'glow',(250,246,196),out=(0,1,0)); [sheet(m,[[(151+58*u,-318-24*k*math.cos(a),26+34*k*math.sin(a)) for a in np.linspace(-1.75,1.75,18)] for k in(1,.5,.01)],'gloss',(84,196,72),out=(u,0,0)) for u in(-1,1)]
    return m
