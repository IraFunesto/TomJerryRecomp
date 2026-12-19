"""Collect what Tom and Jerry in House Trap has on its disc but never uses.

Reads the extracted disc folder (tj_data, written by the game on first start)
and writes tools/res/out/unused/:
  textures/  PNG of the images no screen loads (mock-up screenshots, logos,
             copyright screen)
  models/    .obj of the models no level places (piano, an older fireplace,
             a hearth), plus every model of the game in models/all/
  levels/    ALLROOMS.txt, the pre-release test level with all 15 rooms
             (older format: objects have no sixth field), as text
See docs/HIDDEN_CONTENT.md.  usage: python tools/res/export_unused.py [tj_data]
"""
import glob, os, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import s3d2obj, wec
from tim2png import tim_images

TEXTURES = ['MOCKUP1', 'MOCKUP2', 'TJLOGO16', 'TJLOGO24', 'COPYRITE']
MODELS = ['PIANO', 'FIRE01', 'HEARTH']

def find(root, name):
    hits = [p for p in glob.glob(os.path.join(root, '**', '*'), recursive=True)
            if os.path.basename(p).upper() == name.upper()]
    return hits[0] if hits else None

def main():
    root = os.path.join(sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, '..', '..', 'tj_data'), 'RESOURCE')
    out = os.path.join(here, 'out', 'unused')
    for sub in ('textures', 'models', 'models/all', 'levels'):
        os.makedirs(os.path.join(out, sub), exist_ok=True)
    for n in TEXTURES:
        p = find(root, n + '.TIM')
        if not p: print('missing', n); continue
        for name, im in tim_images(open(p, 'rb').read()):
            im.save(os.path.join(out, 'textures', n + '.png'))
            break
    s3d2obj.main([p for n in MODELS for p in [find(root, n + '.S3D')] if p] + [os.path.join(out, 'models')])
    s3d2obj.main(glob.glob(os.path.join(root, '**', '*.S3D'), recursive=True) + [os.path.join(out, 'models', 'all')])
    p = find(root, 'ALLROOMS.WEC')
    if p:
        text = wec.totext(wec.decode(open(p, 'rb').read(), True), 'ALLROOMS (LEVELS\\ALLROOMS.WEC, unused, older format)')
        open(os.path.join(out, 'levels', 'ALLROOMS.txt'), 'w').write(text)
    print('written to', out)

if __name__ == '__main__':
    main()
