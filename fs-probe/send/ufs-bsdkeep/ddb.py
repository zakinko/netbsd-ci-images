# Talk to ddb on the serial console of bsdvm.sh, after a break or a panic.
import re, socket, time
s = socket.create_connection(('127.0.0.1', 7000)); s.settimeout(3)
def say(c, n=3):
    s.send((c + '\r').encode()); out = ''
    for _ in range(n):
        time.sleep(1)
        try: out += s.recv(65536).decode('latin1')
        except OSError: break
        if '--db_more--' in out[-40:]: s.send(b' ')
    return out
o = say('')
if not re.search(r'db\{?\d*\}?>', o): print('no ddb:', o[-300:])
else:
    print(say('set $maxoff=0'), say('bt')); p = say('ps', 12); print(p)
    for l in p.splitlines():
        m = re.match(r'\s*(\d+)\s+.*\b(mount|mount_ffs|fsck_ffs|sync|umount|ioflush)\b', l)
        if m: print('--', l); print(say('bt/t 0t' + m.group(1)))
