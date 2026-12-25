# changed.py <image before the replay> <after>: 8 KB blocks that were full of U before the replay and are not after it
import sys
a = open(sys.argv[1], 'rb'); b = open(sys.argv[2], 'rb'); n = 0; bad = []
while True:
    x = a.read(8192); y = b.read(8192)
    if not x: break
    if x == b'U' * 8192:
        n += 1
        if x != y: bad.append((a.tell() // 8192 - 1, y[:16].hex()))
print('blocks of the file on the disk:', n, ' changed by the replay:', len(bad), bad[:4])
