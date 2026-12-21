# Build a self-relative NTFS security descriptor (MS-DTYP 2.4.6) and write it raw.
# usage: mksd.py out deny_mask   (deny ACE for Everyone, then allow Everyone 0x1f01ff)
import struct, sys
everyone = bytes([1,1,0,0,0,0,0,1]) + struct.pack('<I', 0)          # S-1-1-0
admins = bytes([1,2,0,0,0,0,0,5]) + struct.pack('<II', 32, 544)      # S-1-5-32-544
def ace(t, mask, sid): return struct.pack('<BBHI', t, 0, 8 + len(sid), mask) + sid
deny = int(sys.argv[2], 0)
aces = (ace(1, deny, everyone) if deny else b'') + ace(0, 0x1f01ff, everyone)
acl = struct.pack('<BBHHH', 2, 0, 8 + len(aces), 2 if deny else 1, 0) + aces
o_owner = 20; o_group = o_owner + len(admins); o_dacl = o_group + len(admins)
sd = struct.pack('<BBHIIII', 1, 0, 0x8004, o_owner, o_group, 0, o_dacl) + admins + admins + acl
open(sys.argv[1], 'wb').write(sd)
