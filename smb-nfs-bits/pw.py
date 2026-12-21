# Answer passwd(1)'s prompts through a pty: pw.py user password
import os, pty, sys, time
user, pw = sys.argv[1], sys.argv[2]
pid, fd = pty.fork()
if pid == 0:
    os.execvp("passwd", ["passwd", user])
buf = b""
while True:
    try:
        d = os.read(fd, 1024)
    except OSError:
        break
    if not d:
        break
    buf += d
    sys.stdout.write(d.decode(errors="replace"))
    if buf.lower().rstrip().endswith(b"password:"):
        time.sleep(0.5)
        os.write(fd, (pw + "\n").encode())
        buf = b""
print("passwd exit", os.waitpid(pid, 0)[1])
