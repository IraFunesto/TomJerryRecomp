import sys; from cluts import *
want=sys.argv[2:]; T={}
for k in SH:
    for n in SH[k].split():
        for sec,f,cl,tp,p,uv,c in facel.faces(n)[1]:
            if '%04X'%cl in want: T.setdefault((cl,tp),[]).append(np.array(uv))
cells=[]
for w in want:
    for (cl,tp),q in sorted(T.items()):
        if '%04X'%cl==w: cells.append((cl,tp,np.concatenate(q)))
W=6; S=330; o=Image.new('RGB',(W*S,-(-len(cells)//W)*S),(60,0,60)); d=ImageDraw.Draw(o)
for i,(cl,tp,uv) in enumerate(cells):
    t=Image.fromarray(tex(cl,tp,uv)); u0,v0=(uv&255).min(),(uv>>8).min(); z=min(296//t.width,290//t.height,12) or 1; x,y=i%W*S+26,i//W*S+26; o.paste(t.resize((t.width*z,t.height*z),0),(x,y)); d.text((x-24,y-26),'%04X t%X u%d+%d v%d+%d'%(cl,tp&31,u0,t.width,v0,t.height),fill=(255,255,0))
    for a in range(0,t.width,8): d.line((x+a*z,y-6,x+a*z,y),fill=(255,255,255)); d.text((x+a*z,y-15),str(a),fill=(200,255,200)) if a%16==0 or z>3 else 0
    for a in range(0,t.height,8): d.line((x-6,y+a*z,x,y+a*z),fill=(255,255,255)); d.text((x-22,y+a*z-5),str(a),fill=(200,255,200))
o.save(sys.argv[1])
