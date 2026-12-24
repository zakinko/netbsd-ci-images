# An almost full filesystem: what was changed without an error has to be there
# after a new mount.  near.py <dir|file|gone|cut|check> <dir>
import errno, json, os, sys
what, M = sys.argv[1:3]
D, B = M + '/dd', M + '/big'
S = '/run/near.json'
bs = os.statvfs(M).f_bsize
st = lambda: os.statvfs(M).f_bfree
if what != 'check':
    names = sorted(os.listdir(D)); gone = []; new = []; bytes_ = []; cut = []; err = {}; bad = 0; last = ''
    def note(e): err[errno.errorcode[e.errno]] = err.get(errno.errorcode[e.errno], 0) + 1
    buf = bytes(1 << 20)
    with open(M + '/fill', 'wb', buffering=0) as f:
        for sz in (len(buf), 65536, bs):
            try:
                while True: f.write(buf[:sz])
            except OSError as e: note(e)
        try: os.fsync(f.fileno())
        except OSError as e: note(e)
    print('S filled, free fragments', st()); err.clear()
    d = os.open(D, os.O_RDONLY)
    if what == 'dir':
        for k in range(20, len(names), 90):		# in place of the entry, or without it
            n = names[k]
            try:
                if k % 180 == 20: os.unlink(D + '/' + n); gone.append(n)
                else: os.rename(D + '/' + n, D + '/R' + n[1:]); gone.append(n); new.append('R' + n[1:])
            except OSError as e: note(e)
            try: os.fsync(d)
            except OSError as e: bad += 1; last = str(e)
        print('S directory:', len(gone), 'names removed,', len(new), 'made, fsync failed', bad, 'times', last, '- free', st(), err)
    elif what in ('gone', 'cut'):		# old files, each with its inode in another block
        F = M + '/ff'; small = sorted(os.listdir(F))[::70]
        if what == 'cut': small = small[:8]	# there is space for the copies of these
        for n in small:
            try:
                if what == 'gone': os.unlink(F + '/' + n)
                else: os.truncate(F + '/' + n, 600)
                cut.append(n)
            except OSError as e: note(e)
        if what == 'gone':		# the inode of this directory has no copy yet
            for f, n in ((os.chmod, (D, 0o700)), (os.mkdir, (D + '/new',))):
                try: f(*n); print('S', f.__name__, 'done')
                except OSError as e: print('S', f.__name__, errno.errorcode[e.errno])
        os.sync(); print('S', what, len(cut), 'of', len(small), 'files, free', st(), err)
        if what == 'gone': cut = []
    else:
        # room for some copies and not for all
        os.truncate(M + '/fill', os.path.getsize(M + '/fill') // bs * bs - 40 * 16384); os.sync()
        f = os.open(B, os.O_RDWR); lost = 0
        for o in range(5, os.path.getsize(B), 3 * 16384):
            try: os.pwrite(f, b'\x5a', o)
            except OSError as e: note(e); continue
            try: os.fsync(f)
            except OSError as e: lost += 1
            bytes_.append(o)
        print('S file:', len(bytes_), 'bytes written, fsync failed after', lost, 'of them, free', st(), err)
    json.dump([gone, new, bytes_, cut], open(S, 'w'))
else:
    gone, new, bytes_, cut = json.load(open(S)); names = set(os.listdir(D))
    with open(B, 'rb') as f:
        data = f.read()
    a = sum(n in names for n in gone); b = sum(n not in names for n in new); c = sum(data[o] != 0x5a for o in bytes_)
    print('S after a new mount: removed names that are back', a, '- new names that are gone', b, '- written bytes that are gone', c)
    if cut:			# mounted read-write by near.sh
        old = 0; os.unlink(M + '/fill')
        for n in cut:
            p = M + '/ff/' + n; short = os.path.getsize(p) == 600; os.truncate(p, 900)
            with open(p, 'rb') as f: old += not short or any(f.read()[600:])
        print('S files that do not end in zeros after growing again', old, 'of', len(cut))
