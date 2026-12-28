#!/bin/bash
# all.sh [KIND..] : the rooms, four at a time, then one overview picture
cd "$(dirname "$0")"; L=work/log; mkdir -p $L; K=${@:-0 1 2 3 4 5 6 7 8 9 10 11 12 13 14}
echo $K | tr ' ' '\n' | xargs -P 4 -I{} sh -c "OMP_NUM_THREADS=6 python house.py {} > $L/h{}.log 2>&1"
for k in $K; do cat $L/h$k.log | cut -c1-400; done
python - <<'P'
from PIL import Image,ImageDraw
import os
D='work/pecos/h_'; N='hall01 kitchn01 living01 dinroom washrm01 gamerm02 study03 garden04 alley06 basemt06 lnding09 bedrm07 nursery8 bathrm07 attic12 hall13'.split()
o=Image.new('RGB',(1600,8*260))
for i,n in enumerate(N):
    if os.path.exists(D+n+'.png'): im=Image.open(D+n+'.png').resize((800,260),1); ImageDraw.Draw(im).text((4,4),n,fill=(255,255,0)); o.paste(im,(i%2*800,i//2*260))
o.save('work/pecos/hall.png')
P
