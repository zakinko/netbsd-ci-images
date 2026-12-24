# ubuntu で走る: poke.py <image> <what>: 落ちた image の控えや log を壊す。
# offset は sys/ufs/ffs/fs.h と sys/sys/wapbl_replay.h から出した。
import struct, sys
f = open(sys.argv[1], 'r+b'); w = sys.argv[2]
for sb in (65536, 8192):
    f.seek(sb + 1372)
    if struct.unpack('<I', f.read(4))[0] in (0x19540119, 0x19012038, 0x011954):
        break
def put(o, b): f.seek(o); f.write(b)
f.seek(sb + 872); addr, count, blk = struct.unpack('<QQQ', f.read(24)); log = addr * blk
print(w, 'sb', sb, 'log at', log, 'block', blk)
if w == 'ot': put(sb + 32, b'\x01\x02')       # fs_old_time
if w == 'jt': put(sb + 1296, b'\xff' * 8)      # fs_journal_time
if w == 'jc': put(sb + 1292, b'\xff' * 4)      # fs_journal_clean
if w == 'j0': put(sb + 1292, b'\0' * 12)
if w == 'ti': put(sb + 1072, b'\x01\x02')      # fs_time
if w == 'cl': put(sb + 209, b'\0')             # fs_clean
if w == 'fl':                                  # wc_flags
    for h in (0, blk): put(log + h + 80, b'\xff' * 8)
if w == 'lg':                                  # wc_type
    for h in (0, blk): put(log + h, b'\xde\xad\xbe\xef')
