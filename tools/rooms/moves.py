"""moves.py : what moves in the pieces that change while one plays (their FRMS, frames.py): MOVE[name](frame) -> its shape in that frame"""
import math,random,numpy as np
from shapes import *
import things; from things import flame,GOLD,disc
S=lambda k,n,a=1,p=0.:math.sin(2*math.pi*(k*a/n+p))
FIRE=((255,122,16),(255,186,40),(255,240,150))
def tongue(m,x,y,z,w,h,sway,lay=(0,1,2),A=None):
    """one tongue of fire standing on (x,y,z): a drop's outline, three colours in front of each other"""
    for i in lay:
        s=(1,.70,.40)[i]; o=Model('t'); L=[];R=[]
        for t in np.linspace(0,1,13):
            r=w*s*(math.sin(math.pi*min(1,t*1.02)**.62)*(1-t)**.35 if t<1 else 0); c=sway*t*t*s+sway*.35*math.sin(t*5)*t*s; L.append((c-r,-h*s*t,-i*1.2)); R.append((c+r,-h*s*t,-i*1.2))
        sheet(o,[L,[((a[0]+b[0])/2,a[1],a[2]-2) for a,b in zip(L,R)],R],'glow',FIRE[i],out=(0,0,-1)); m.put(o,(x,y,z),A)
def hearth(k):
    m=Model('fire'); n=8
    for j,(x,w,h) in enumerate(((-30,13,44),(-14,17,74),(4,19,92),(22,16,66),(35,11,38))):
        g=1+.24*S(k,n,1,j*.37)+.12*S(k,n,3,j*.21); tongue(m,-3+x+2*S(k,n,2,j*.3),-20,18-3*(j%2),w*(1.06-.06*g),h*g,10*S(k,n,1,j*.29+.1))
    for j in range(2):
        t=((k+j*4)%8)/8; y=-104-46*t; tongue(m,-3+(14 if j else -12)+7*math.sin(t*6+j),y,14,5*(1-t*.7),13*(1-t*.6),3,(0,1))
    return m
def hob(k):
    m=Model('hob')
    for j in range(16):
        a=2*math.pi*j/16; h=17+6*S(k,8,1,j*.31)+3*S(k,8,3,j*.17); d=turned((-math.degrees(a)-90,'y')); tongue(m,346+37*math.cos(a),-229,-58+37*math.sin(a),6.4,h,2.5*S(k,8,2,j*.4),(0,1,2),d)
    return m
def pendulum(k):
    m=Model('p'); a=(k-1)*.052; q=np.array((math.sin(a),math.cos(a))); t=np.array((-4.,-410.)); e=t+214*q; f=t+190*q
    tube(m,[(t[0],-402,-26),((t[0]+f[0])/2,(t[1]+f[1])/2,-26),(f[0],f[1],-26)],2.6,'brass',GOLD,n=8); disc(m,(e[0],e[1],-24),[(0,7),(12,6),(20,3.4),(23,0),(21,-3)],'brass',(240,198,92),n=32); return m
def windkey(k):
    m=Model('k'); o=Model('o'); Y=(250,190,40); tube(o,[(0,-36,0),(0,-44,0),(0,-52,0)],2,'brass',GOLD,n=8); [tube(o,[(0,-61+7.6*math.sin(a),s*8+7*math.cos(a)) for a in np.linspace(0,6.283,22)],2.2,'brass',Y,n=8,cap=False) for s in(-1,1)]; ball(o,(0,-55,0),4,'brass',Y,n=10); m.put(o,(0,0,16),turned((60*k,'y'))); return m
def spark(c,r,seed): return lambda k:(lambda m:(flame(m,c,r*(1.,.92)[k],seed+7*k),m)[1])(Model('s'))
MOVE=dict(fire07=hearth,units06=hob,grandclk=pendulum,C048=windkey,C007=spark((-43,-20,0),13,1),C026=spark((-52,-14,0),16,2),C098=spark((8,-94,0),15,5))
LIGHT=dict(grandclk=.62,C048=.85)
def band(n):
    """the board along the floor's front edge, n tiles long: it stops where there is a door, as in the original; z 0 is the edge"""
    m=Model('band'); w=n*43.5; box(m,(-w,-4,-13),(w,4,11),'woodx',(112,70,42),r=2,n=2,grid_=(3*n,1,1)); return m
