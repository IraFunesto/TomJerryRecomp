import sys,facel; from inroom import inside
n,k,cl=sys.argv[1],int(sys.argv[2]),sys.argv[3].split(',')
for sec,f,c,tp,p,uv,col in facel.faces(n)[1]:
    if '%04X'%c in cl and inside(k,p): print('%d.%d %04X'%(sec,f,c),' '.join('(%d,%d,%d|%d,%d)'%(*q,u&255,u>>8) for q,u in zip(p.tolist(),uv)))
