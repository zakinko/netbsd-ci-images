# Open each file as the given SMB user with READ_CONTROL, then with
# READ_CONTROL|ACCESS_SYSTEM_SECURITY, and ask for the SACL.
#   sacl.py host share user password file...
import sys
from samba import param, credentials, NTSTATUSError
from samba.samba3 import libsmb_samba_internal as libsmb
host, share, user, pw = sys.argv[1:5]
lp = param.LoadParm()
lp.set("client min protocol", "SMB2")
lp.set("workgroup", "WORKGROUP")
creds = credentials.Credentials()
creds.guess(lp)
creds.set_username(user)
creds.set_password(pw)
creds.set_domain("WORKGROUP")
creds.set_kerberos_state(credentials.DONT_USE_KERBEROS)
c = libsmb.Conn(host, share, lp, creds)
for name in sys.argv[5:]:
    for acc in (0x00020000, 0x01020000):
        try:
            f = c.create(name, DesiredAccess=acc, ShareAccess=7)
        except NTSTATUSError as e:
            print("%s %s access 0x%08x: open 0x%08x %s" % (user, name, acc, e.args[0] & 0xffffffff, e.args[1]))
            continue
        for si in (0x4, 0x8):
            try:
                sd = c.get_sd(f, si)
                print("%s %s access 0x%08x: open ok, get_sd(0x%x) ok %s" % (user, name, acc, si, sd.as_sddl()))
            except NTSTATUSError as e:
                print("%s %s access 0x%08x: open ok, get_sd(0x%x) 0x%08x %s" % (user, name, acc, si, e.args[0] & 0xffffffff, e.args[1]))
        c.close(f)
