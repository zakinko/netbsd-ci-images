# inoblk.py <image> <file with "T inode <number> <name>">: byte range of the inode block of the first d<n> that has none of the others
# (UFS2; fs.h: fs_iblkno 16, fs_bsize 48, fs_fsize 52, fs_ipg 184, fs_fpg 188)
import struct, sys
f = open(sys.argv[1], 'rb'); f.seek(65536); b = f.read(1376); g = lambda o: struct.unpack_from('<i', b, o)[0]
def blk(i):
    cg, k = divmod(i, g(184)); return (cg * g(188) + g(16)) * g(52) + k * 256 // g(48) * g(48)
c = []; other = []
for l in open(sys.argv[2], errors='replace'):
    w = l.split()
    if w[:2] == ['T', 'inode']: (c if '/mnt/d0/' < w[3] < '/mnt/d5/' and not w[3].endswith('F') else other).append(blk(int(w[2])))
o = [x for x in c if x not in other][0]; print(o, o + g(48))
