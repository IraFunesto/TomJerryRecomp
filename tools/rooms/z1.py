import look,s3dlib as L
from PIL import Image
o=Image.new('RGB',(2400,1200))
for i,(n,y) in enumerate((('truck',30),('truck',-60),('jackopen',20),('dollshse',30),('dollshse',-120),('bath',20),('bed',160),('drawers',20))):
    V,F,_=L.load(n); o.paste(Image.fromarray(L.render([(V,F,(0,0,0),0)],600,600,yaw=y,pitch=12)),(i%4*600,i//4*600))
o.save('work/pecos/z1b.png')
