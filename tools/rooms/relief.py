"""relief.py : what each palette of the walls shows, as relief (see shells.py). Places are texels of the game's pages."""
from shells import *; from shapes import *
import random
B=0;E=300
WHITE=(238,238,240); FRAME=(236,232,236)
GRASS=(96,170,64)
def knob(col,r=7,plate=None):
    def f(m):
        if plate: box(m,(-plate[0],-plate[1],-3),(plate[0],plate[1],2),'brass',col,r=2,n=2)
        lathe(m,[(0,-2*r-1),(r*.6,-2*r),(r,-1.45*r),(r*.95,-r),(r*.45,-.6*r),(r*.42,0)],(0,0,0),'brass',col,n=18) if 0 else sheet(m,[[(a*math.cos(t),a*math.sin(t),z) for t in np.arange(18)*math.pi/9] for a,z in((0,-2*r-1),(r*.6,-2*r),(r*.95,-1.5*r),(r,-1.1*r),(r*.8,-.8*r),(r*.42,-.55*r),(r*.4,1))],'brass',col,out=(0,0,-1),wrap=True,crease=70)
    return f
def handle(col):
    def f(m):
        box(m,(-9,-27,-3),(9,27,2),'brass',col,r=2,n=2); ball(m,(0,-6,-17),(10,10,9),'brass',col,n=18); tube(m,[(0,-6,0),(0,-6,-12)],4,'brass',col,n=10,cap=False); lathe_z_(m,(0,15,-3.2),[(0,0),(3,0),(3.4,.6)],'iron',(30,26,26))
    return f
def lathe_z_(m,at,prof,mat,col,n=14): sheet(m,[[(at[0]+r*math.cos(t),at[1]+r*math.sin(t),at[2]+z) for t in np.arange(n)*2*math.pi/n] for r,z in prof],mat,col,out=(0,0,-1),wrap=True)
def pull(col,w=16):
    def f(m): tube(m,curve([(-w,0,1),(-w,0,-8),(0,0,-11),(w,0,-8),(w,0,1)],15),2.6,'brass',col,n=8,cap=False)
    return f
def hinge(m): tube(m,[(0,-9,-2),(0,9,-2)],3.2,'brass',(196,214,120),n=8)
def panels(cu,v0,v1,sunk=-6):                 # sunk fields, their middle a little up again
    o=[]
    for a,b in cu: o+=[(a,v0,b,v1,sunk,1.0),(a+2.6,v0+2.2,b-2.6,v1-2.2,3.2,1.0)]
    return o
def grooves_v(L,w=1.0,d=-3,V=(B,E)): return [(x-w,V[0],x+w,V[1],d,w*.9) for x in L]
def grooves_h(L,w=1.0,d=-3,U=(B,E)): return [(U[0],y-w,U[1],y+w,d,w*.9) for y in L]
LILAC=(216,208,220); GREEN=(146,184,120); TURQ=(112,204,182); LGREEN=(164,186,136)
TEAL=(92,138,146); DOOR=(228,222,230); PINK=(228,214,224); SAGE=(178,206,188); GRAY=(198,196,190)
W={}
# painted boards, wainscots
W[0x053D]=T('paint',LILAC,*grooves_h((51.5,61.5,71.5,81.5)),(179.6,B,E,E,6,1,(232,226,238)))
W[0x0EFE]=T('paint',LILAC,*grooves_h((9.5,19.5,29.5,39.5)),(179.6,B,E,E,6,1,(232,226,238)))
def wains(cu,v0,top,bot,foot,col=GREEN): return T('paint',col,(B,v0-9,E,v0+2.4,9,.8),(B,v0+2.2,E,v0+4,4.5,1),(B,foot,E,E,5,.8),*panels(cu,top,bot))
W[0x053E]=wains([(77.5,95.2),(97.4,113.6)],3,8,27,30)
W[0x08FE]=wains([(129.2,140.4),(142.3,154.6)],231,237,252.4,254)
W[0x097F]=wains([(186,210.4),(212.2,227)],193,198.2,217,220)
W[0x053F]=T('leafy',TURQ,(B,216,E,219.2,6,.6,WHITE,'paint'),(B,B,159.5,E,5,.5,WHITE,'paint')); W[0x08FF]=T('leafy',TURQ)
W[0x113C]=T('paint',LGREEN,*grooves_v((57.6,69.6,81.6,93.6)),(B,200,E,E,6,1))
W[0x13FD]=T('paint',LGREEN,*grooves_h((165.6,177.6,189.6,201.6)),(124.6,B,E,E,6,1))
W[0x13FE]=T('paint',LGREEN,*grooves_v((14.6,26.6)))
# papered walls
W[0x09FE]=T('leafy',SAGE,(142,B,E,54.6,5,1,(230,238,232),'paint'),(B,54.6,E,E,7,.8,(234,238,234),'paint'))
W[0x09FF]=T('leafy',(238,228,230),(B,211.6,E,E,7,.8,(246,240,240),'paint'))
W[0x077C]=T('paper',(226,230,168),(B,211,E,E,7,.8,(228,236,228),'paint'))
W[0x077D]=T('paper',(226,230,168),(B,125,E,E,7,.8,(228,236,228),'paint'))
def stripes(u0): return [(u0+a,B,u0+b,E,0,0,c) for a,b,c in((4,8.2,(164,158,156)),(12.6,17,(158,156,148)),(21.4,25.8,(160,156,150)),(30.2,34.4,(160,152,152)))]
W[0x09FC]=T('leafy',GRAY,*stripes(148),(B,110.6,E,E,8,.8,(222,228,226),'paint'))
W[0x09FD]=T('leafy',GRAY,*[(206+a,B,206+a+4.2,E,0,0,(160,154,152)) for a in(2,11,20,29)])
def trees(cu,v,col=(56,132,92)):
    o=[]
    for c in cu:
        o.append(([(c-.5,v+7),(c+.5,v+7),(c+.5,v+9.6),(c-.5,v+9.6)],.8,(150,112,92),'woody'))
        for a,b,w in((0,3.4,1.5),(2,5.6,2.3),(4.2,8,3.1)): o.append(([(c,v+a),(c+w,v+b),(c-w,v+b)],1.0+a*.22,col,'leaf'))
    return o
W[0x05FC]=T('rough',(228,194,186),poly=trees((27.8,36,44.2),87))
W[0x12BE]=T('rough',(228,194,186),poly=trees((72,80.2,88.2),119.4))
W[0x12BF]=T('rough',(228,194,186))
W[0x05FD]=T('paint',(240,246,214),(B,B,E,69.4,8,.9,(196,206,84)),(B,69.2,E,70.6,3,.8,(224,230,130)),(B,91,E,E,7,.9,(228,234,136)))
# tiles
W[0x05BD]=T('wtiles',(142,216,222),(B,86.6,E,E,6,.8,(108,194,216)))
W[0x057E]=T('wtiles',(142,216,222),(B,B,5,E,6,.8,(108,194,216)))
# doors and what stands round them
def boards_(h,*L): return T('paint',FRAME,(B,B,E,E,h,.01),*[(B,a,E,b,d,c) for a,b,d,c in L])
W[0x057C]=T('paint',FRAME,(54,92.2,E,95.2,3.5,.8),(54,96.8,E,98.8,3,.7),(54,100,E,102.6,3.5,.8),(B,B,54,E,5,.9),fit=(88,103.4))
W[0x057D]=T('paint',FRAME,(187.2,247.6,E,249.6,3.5,.7),(187.2,250.4,E,252,3,.6),(187.2,252.7,E,254.6,3.5,.6),(B,B,187.2,E,5,.9),fit=(245.4,255.6))
def door(u,v,col,hc): return T('paint',col,*panels([(u+5,u+22.6),(u+27.4,u+45)],v-8,v+24),*panels([(u+5,u+45)],v+31,v+58),things=[(u+48,v+29,handle(hc))])
W[0x003F]=door(0,3,TEAL,(206,214,218)); W[0x05BC]=door(104,3,DOOR,(222,188,96))
W[0x003D]=T('paint',(232,234,240))
W[0x013D]=T('bricks',(104,58,40))
# kitchen window's and bathroom's cloth, the games room's
def folds(u0,n,p,h): return [(u0+i*p/8,h*math.cos(i*math.pi/4)+h*.35*math.cos(i*math.pi/2+1)) for i in range(int(n*8)+1)]
W[0x073D]=T('cloth',(166,174,222),pu=folds(160,4,7.5,4),step=22)
W[0x013C]=T('cloth',(104,206,184),pu=folds(180,4,8.6,9),step=24)
# the study
def books(u0,v0):
    """a case of books: its shelves are relief, every book a piece of its own (shells.shelve)"""
    r=random.Random(5); L=[(B,v0-2,E,v0+.7,8,.5,WHITE,'paint')]; K=[]; C=((150,84,62),(172,120,92),(92,52,46),(120,58,48),(196,158,124),(84,88,84),(140,104,76),(70,82,120),(108,112,78))
    for a,b in((.7,14.6),(17,31),(33.4,47)):
        u=u0-1.
        while u<u0+34:
            w=r.uniform(1.9,3.5); t=a+r.uniform(.8,3.4); c=r.choice(C)
            if r.random()>.07: K.append((u,v0+t,u+w,v0+b,r.uniform(9,17),c,r.random()<.6))
            u+=w
        L.append((B,v0+b,E,v0+b+2.4,20,.5,WHITE,'paint'))
    t=T('woodx',(74,44,34),*L); t.books=K; return t
W[0x137E]=books(1,160)
W[0x137D]=T('paint',PINK,(211,67.4,233.6,91.4,6,.9),(213.4,70,231,89,-2.5,.8),(B,92.6,E,E,5,.8),things=[(230,79.5,knob((240,236,244),7)),(209.6,72,hinge),(209.6,85,hinge)])
W[0x0A3F]=T('paint',PINK,(B,B,E,68.6,7,.8),(B,94,E,E,6,.8),*panels([(51,76.4)],72,91.6))
W[0x137F]=T('paint',PINK,(B,B,E,162.6,7,.8),(B,188,E,E,6,.8),*panels([(195,220.6)],165.8,185.4))
# the laundry's window and the pillar beside it
W[0x13FF]=T('paint',DOOR,(237,B,252.4,166,-6,1),(239.4,B,250,163.6,3,1),(B,B,234,E,3,.6),things=[(233,158,knob((238,226,140),6))])
W[0x143C]=T('glass',(176,186,214),(B,B,E,231,8,.8,FRAME,'paint'),(B,252,E,E,8,.8,FRAME,'paint'),(B,B,115.6,E,8,.8,FRAME,'paint'),(133.6,B,E,E,8,.8,FRAME,'paint'),(123.6,B,125.4,E,6,.5,FRAME,'paint'))
# the living room beyond a big door keeps its picture; the dining room's mirror
W[0x087C]=T('glass',(182,190,210),(B,B,37,E,9,1.4,(206,186,104),'brass'),(67.6,B,E,E,9,1.4,(206,186,104),'brass'),(B,154.6,E,E,9,1.4,(206,186,104),'brass'))
# outside
FEN=(246,236,206); SKY=(166,176,232)
def lumps(u0,u1,top,bot,n,seed,h=5,col=(70,112,58)):
    r=random.Random(seed); o=[]
    for i in range(n):
        u=u0+(u1-u0)*(i+.5)/n; w=(u1-u0)/n*r.uniform(1.1,1.7); y=top+r.uniform(0,(bot-top)*.3); a=[(u+w*math.cos(t)*r.uniform(.8,1.15),(y+bot)/2+(bot-y)/2*math.sin(t)*r.uniform(.85,1.1)) for t in np.arange(11)*2*math.pi/11]; o.append((a,h+r.uniform(0,6),tuple(c*r.uniform(.82,1.2) for c in col),'hedge'))
    return o
G_=(204,214.4,225.2,235.4,246.2,257)
def caps(): return [([(115,a+.4)]+[(115+3.4*math.sin(t),(a+b)/2-(b-a-.8)/2*math.cos(t)) for t in np.linspace(0,math.pi,9)]+[(115,b-.4)],0,FEN,'woody') for a,b in zip(G_,G_[1:])]
W[0x007F]=T('woody',FEN,*grooves_h(G_,.45,-6),rails=[(77.6,B,83,E,7,.8),(99.6,B,104.6,E,7,.8)],holes=[(115.2,B,E,E)],poly=caps(),back=False)
W[0x00BC]=None
W[0x007C]=T('paint',(248,238,208),(B,B,E,196.4,8,.8),(162.4,199,169.2,228,-4,1))
W[0x00FC]=T('paint',(248,248,240),(B,80,E,E,-3,.3,(150,146,142),'rough'),pv=[(y+a,h) for y in(44.6,51.8,59,66,73) for a,h in((.0,0),(6.7,7),(7.1,0))]+[(E,0)])
W[0x00BD]=T('rough',(238,224,208),(B,B,E,58.6,9,.5,(208,112,74),'bricks'),(B,82.4,E,E,7,.6,(208,112,74),'bricks'),holes=[(B,B,E,53.2)],back=False)
W[0x00BE]=T('rough',(238,224,208),(B,B,E,14.8,9,.5,(208,112,74),'bricks'),(B,37.6,E,E,7,.6,(208,112,74),'bricks'),holes=[(B,B,E,9)],back=False)
W[0x00BF]=T('rough',(238,224,208))
W[0x013F]=T('paint',(246,206,138),(B,B,E,141,4,.6),*[(161+3.6*i,B,163.9+3.6*i,E,3.4,.9,(240,180,104)) for i in range(7)])
W[0x017C]=T('paint',(246,206,138)); W[0x003E]=T('paint',(248,232,204))
W[0x013E]=T('paint',(250,226,186),(147,113.6,158.6,133,-5,.6),(161.4,113.6,177,133,-5,.6),holes=[(147,B,158.6,113.8),(147,116.2,158.6,133),(161.4,B,176.4,113.8),(161.4,116.2,176.4,133)],back=False)
# the cellar
PLA=(224,196,180)
W[0x033D]=T('rough',PLA,(B,196,E,E,7,.6,(188,100,72),'bricks'))
W[0x033F]=T('bricks',(204,114,78),poly=[([(121,B),(E,B),(E,60),(119,60),(121,46),(123,36),(126,28),(121,22),(125,15),(128,8),(127,0)],4,PLA,'rough')])
W[0x033E]=T('rough',PLA,(210.6,B,232,98,7,1,(120,96,84),'woody'),holes=[(214.6,B,228,95.2)],poly=[([(235,B),(251,72),(246,80),(240,87),(235,90)],-.4+1.2,(204,114,78),'bricks')],back=False)
# the attic: boards; the rafters stand out
def planks(L,col): return T('woodx',col,*grooves_h(L,.7,-4))
W[0x00FF]=planks((14.2,29.8,46.8),(208,164,108)); W[0x02BC]=planks((65,82,98.6),(150,118,74))
W[0x027F]=T('woodx',(232,198,150),*grooves_h((14.2,29.8,46.8),.7,-3))
W[0x027C]=T('woodx',(178,140,92)); 
W[0x027D]=T('woody',(214,172,118),(8,B,E,E,5,1,(176,166,142)),(11,B,E,E,-3,.8)); W[0x027E]=T('woodx',(214,172,118),(23.4,B,E,E,5,1,(176,166,142)),(26.4,B,E,E,-3,.8))
W[0x00BC]=T('woody',FEN,*grooves_v((14,25,36,47,58,69),.45,-6),holes=[(B,B,E,229.5)],poly=lumps(11,72,214,247,9,3)+lumps(26,60,218,244,5,8,10),back=False)
W[0x0D3F]=T('paint',(232,226,242),(88,236,121.6,E,4,.8,(170,162,234),'cloth'),(81.6,236.2,126.4,241,8,.9,(190,182,242),'cloth'))
W[0x0D7C]=T('paint',(188,192,212)); W[0x04BD]=T('paint',(104,176,212)); W[0x077F]=T('carpet',(236,150,180))
ALWAYS={0:(0x0D3F,0x0D7C),5:(0x013C,)}        # palettes of a room's own that stand out past its box
OWN={(12,0x097C):T('paint',(140,178,126)),(7,0x00FE):T('rough',(214,198,178)),(8,0x00FE):T('rough',(214,198,178))}
