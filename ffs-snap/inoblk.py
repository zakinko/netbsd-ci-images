# inoblk.py <image> <inode>: byte range of the block with this inode (UFS2, fs.h: fs_iblkno 16, fs_bsize 48, fs_fsize 52, fs_ipg 184, fs_fpg 188)
import struct, sys
f = open(sys.argv[1], 'rb'); f.seek(65536); b = f.read(1376); g = lambda o: struct.unpack_from('<i', b, o)[0]
i = int(sys.argv[2]); cg, k = divmod(i, g(184)); o = (cg * g(188) + g(16)) * g(52) + k * 256 // g(48) * g(48); print(o, o + g(48))
