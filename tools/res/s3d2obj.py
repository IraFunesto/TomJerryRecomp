"""Tom and Jerry in House Trap: .S3D model -> Wavefront .obj (geometry only).

S3D layout: '.S3D', 7 u32 chunk offsets, then chunks, each an 8-byte header
(4-char tag, u16 count, 0xEEEE):
  VERT  count x {s16 x, y, z, pad}
  FRMS  frames (1 for the static models)
  FT3   flat textured triangles, 16 bytes: u16 vertex byte offsets a,b,c,
        uv2, uv0, u16 clut, uv1, u16 tpage
  FT4   flat textured quads, 20 bytes: u16 a,b,c,d, uv0, uv1, clut, uv2, tpage, uv3
  GT3 / GT4   Gouraud variants (empty in the models seen)
  EXTS  bounding box
PSX y points down: the .obj flips y so models stand upright.
usage: s3d2obj.py FILE.S3D [...] OUTDIR
"""
import os, struct, sys

def chunks(d):
    if d[:4] != b'.S3D': raise ValueError('not S3D')
    offs = struct.unpack_from('<7I', d, 4)
    out = {}
    for o in offs:
        if o + 8 <= len(d):
            tag = d[o:o+4].decode('latin1').strip()
            out[tag] = (o + 8, struct.unpack_from('<H', d, o + 4)[0])
    return out

def convert(d):
    c = chunks(d)
    o, n = c['VERT']
    verts = [struct.unpack_from('<3h', d, o + 8 * i) for i in range(n)]
    faces = []
    for tag, size, k in (('FT3', 16, 3), ('FT4', 20, 4)):
        if tag not in c: continue
        o, n = c[tag]
        for i in range(n):
            idx = [x // 8 for x in struct.unpack_from('<%dH' % k, d, o + size * i)]
            if any(x >= len(verts) for x in idx): continue
            faces.append(idx if k == 3 else [idx[0], idx[1], idx[3], idx[2]])
    return verts, faces

def main(argv):
    outdir = argv[-1]
    os.makedirs(outdir, exist_ok=True)
    for f in argv[:-1]:
        try:
            verts, faces = convert(open(f, 'rb').read())
        except Exception as e:
            print('skip', f, e); continue
        name = os.path.splitext(os.path.basename(f))[0]
        with open(os.path.join(outdir, name + '.obj'), 'w') as o:
            o.write('# %s: %d vertices, %d faces\n' % (os.path.basename(f), len(verts), len(faces)))
            for x, y, z in verts: o.write('v %d %d %d\n' % (x, -y, z))
            for fc in faces: o.write('f ' + ' '.join(str(i + 1) for i in fc) + '\n')
        print(name, len(verts), len(faces))

if __name__ == '__main__':
    main(sys.argv[1:])
