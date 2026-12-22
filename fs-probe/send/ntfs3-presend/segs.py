#!/usr/bin/env python3
# Look at, and move, the $DATA segments of files on a small NTFS image.
#   segs.py <image> segs <name>...     every $DATA segment of the files
#   segs.py <image> movevcn <name> <n> start the only $DATA segment at vcn n
import os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'ntfs3-sashiko'))
from ntfspoke import Vol, attrs, fname, build

def records(v):
	"""Every record in use, found by its signature: $MFT itself may have
	grown into more segments than Vol follows."""
	v.f.seek(0)
	img = v.f.read()
	for off in range(0, len(img) - v.rs + 1, 512):
		if img[off:off + 4] != b'FILE':
			continue
		b = bytearray(img[off:off + v.rs])
		uo, uc = struct.unpack_from('<HH', b, 4)
		if uo + 2 * uc > v.rs or uc != v.rs // v.bps + 1:
			continue
		for i in range(1, uc):
			e = i * v.bps - 2
			b[e:e + 2] = b[uo + 2 * i:uo + 2 * i + 2]
		n = struct.unpack_from('<I', b, 0x2c)[0]
		if n >= 16 and (b[0x16] & 1):
			yield n, b

def cmd_segs(v, *names):
	recs = dict(records(v))
	base = {}
	for n, b in recs.items():
		# ntfs-3g moves $FILE_NAME out of a full base record too.
		ref = struct.unpack_from('<Q', b, 0x20)[0] & 0xffffffffffff
		for a in attrs(b):
			if a['type'] == 0x30 and not a['nonres'] and fname(a)[0] in names:
				base[fname(a)[0]] = ref or n
	for name in names:
		if name not in base:
			print('%s: no record' % name)
			continue
		bn = base[name]
		segs = []
		has_list = any(a['type'] == 0x20 for a in attrs(recs[bn]))
		for n, b in sorted(recs.items()):
			if n != bn and struct.unpack_from('<Q', b, 0x20)[0] & 0xffffffffffff != bn:
				continue
			for a in attrs(b):
				if a['type'] != 0x80 or a['raw'][9]:
					continue
				r = a['raw']
				if not a['nonres']:
					segs.append((0, '  record %d resident' % n))
					continue
				svcn, evcn, roff = struct.unpack_from('<QQH', r, 0x10)
				segs.append((svcn, '  record %d%s flags %#x c_unit %d svcn %d evcn %d run_off %#x size %#x' % (
					n, '' if n == bn else ' (extension)',
					struct.unpack_from('<H', r, 0x0c)[0], r[0x22], svcn, evcn, roff, a['size'])))
		print('%s: base record %d, attribute list %s, %d $DATA segments' % (
			name, bn, 'yes' if has_list else 'no', len(segs)))
		for _, s in sorted(segs):
			print(s)

def cmd_movevcn(v, name, delta):
	delta = int(delta)
	recs = dict(records(v))
	for n, b in recs.items():
		al = list(attrs(b))
		if not any(a['type'] == 0x30 and fname(a)[0] == name for a in al):
			continue
		if any(a['type'] == 0x20 for a in al):
			raise SystemExit('%s has an attribute list' % name)
		out = []
		for a in al:
			r = bytearray(a['raw'])
			if a['type'] == 0x80 and a['nonres']:
				svcn, evcn = struct.unpack_from('<QQ', r, 0x10)
				struct.pack_into('<QQ', r, 0x10, svcn + delta, evcn + delta)
				print('%s: record %d $DATA flags %#x c_unit %d svcn %d->%d evcn %d->%d' % (
					name, n, struct.unpack_from('<H', r, 0x0c)[0], r[0x22],
					svcn, svcn + delta, evcn, evcn + delta))
			out.append(bytes(r))
		v.put(n, build(b, out))
		return
	raise SystemExit('no record named %s' % name)

if __name__ == '__main__':
	v = Vol(sys.argv[1])
	globals()['cmd_' + sys.argv[2]](v, *sys.argv[3:])
