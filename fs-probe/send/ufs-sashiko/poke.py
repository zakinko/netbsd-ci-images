# superblock の fs_cssize を読み書きする
#   get <img>             ncg fsize cssize
#   cssize <img> <n>      fs_cssize を n に
import struct, sys
cmd, img = sys.argv[1:3]
f = open(img, 'r+b')
for sb in (65536, 8192):
    f.seek(sb + 1372)
    if struct.unpack('<I', f.read(4))[0] in (0x19540119, 0x011954):
        break
def u32(o):
    f.seek(sb + o); return struct.unpack('<I', f.read(4))[0]
if cmd == 'get':
    print(u32(44), u32(52), u32(156))
elif cmd == 'cssize':
    f.seek(sb + 156); f.write(struct.pack('<I', int(sys.argv[3])))
f.close()
