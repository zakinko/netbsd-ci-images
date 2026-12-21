// Measure how NTFS keeps extended attributes and alternate data streams,
// and which access rights guard each.  Builds with the .NET Framework csc (C# 5).
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text;
using Microsoft.Win32.SafeHandles;

class T
{
    const uint FILE_READ_DATA = 0x1, FILE_WRITE_DATA = 0x2, FILE_READ_EA = 0x8, FILE_WRITE_EA = 0x10;
    const uint SYNCHRONIZE = 0x100000, GENERIC_READ = 0x80000000, GENERIC_WRITE = 0x40000000;
    const uint SHARE_ALL = 7, CREATE_ALWAYS = 2, OPEN_EXISTING = 3;

    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern SafeFileHandle CreateFileW(string n, uint acc, uint share, IntPtr sa, uint disp, uint flags, IntPtr t);
    [StructLayout(LayoutKind.Sequential)] struct IOSB { public IntPtr Status; public IntPtr Info; }
    [DllImport("ntdll.dll")] static extern int NtSetEaFile(SafeFileHandle h, out IOSB io, byte[] buf, uint len);
    [DllImport("ntdll.dll")] static extern int NtQueryEaFile(SafeFileHandle h, out IOSB io, byte[] buf, uint len,
        [MarshalAs(UnmanagedType.U1)] bool single, byte[] eaList, uint eaListLen, IntPtr eaIndex,
        [MarshalAs(UnmanagedType.U1)] bool restart);
    [DllImport("ntdll.dll")] static extern int NtQueryInformationFile(SafeFileHandle h, out IOSB io, byte[] buf, uint len, int cls);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool ReadFile(SafeFileHandle h, byte[] b, uint n, out uint r, IntPtr o);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool WriteFile(SafeFileHandle h, byte[] b, uint n, out uint w, IntPtr o);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool GetFileSizeEx(SafeFileHandle h, out long sz);
    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool LogonUserW(string u, string d, string p, int type, int prov, out IntPtr tok);
    [DllImport("advapi32.dll", SetLastError = true)] static extern bool ImpersonateLoggedOnUser(IntPtr t);
    [DllImport("advapi32.dll", SetLastError = true)] static extern bool RevertToSelf();
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct FSD { public long StreamSize; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 296)] public string Name; }
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern IntPtr FindFirstStreamW(string f, int level, out FSD d, uint flags);
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool FindNextStreamW(IntPtr h, out FSD d);
    [DllImport("kernel32.dll")] static extern bool FindClose(IntPtr h);

    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool ConvertStringSecurityDescriptorToSecurityDescriptorW(string s, uint rev, out IntPtr sd, IntPtr len);
    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool ConvertSecurityDescriptorToStringSecurityDescriptorW(byte[] sd, uint rev, uint info, out IntPtr s, IntPtr len);
    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode, EntryPoint = "ConvertSecurityDescriptorToStringSecurityDescriptorW")]
    static extern bool SdToString(IntPtr sd, uint rev, uint info, out IntPtr s, IntPtr len);
    [DllImport("advapi32.dll", SetLastError = true)]
    static extern bool GetSecurityDescriptorDacl(IntPtr sd, out bool present, out IntPtr acl, out bool def);
    [DllImport("advapi32.dll", SetLastError = true)]
    static extern bool GetAce(IntPtr acl, int i, out IntPtr ace);
    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool SetFileSecurityW(string f, uint info, IntPtr sd);
    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool GetFileSecurityW(string f, uint info, byte[] sd, uint len, out uint need);

    // Write a DACL with one extra ACE whose mask carries the given bits, read it back.
    static void Mask(string path, string label)
    {
        string[] masks = { "0x00200001", "0x00400001", "0x00800001", "0x00E00001", "0x01000001" };
        foreach (string m in masks) {
            string sddl = "D:P(A;;FA;;;BA)(A;;FA;;;SY)(A;;" + m + ";;;WD)";
            IntPtr sd;
            if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, 1, out sd, IntPtr.Zero)) {
                Console.WriteLine("MASK\t" + label + "\t" + m + "\tSDDL parse err=" + Marshal.GetLastWin32Error());
                continue;
            }
            // What the descriptor handed to SetFileSecurity carries, before NTFS sees it.
            bool pr, df; IntPtr acl, ace, ps;
            string before = "?";
            if (GetSecurityDescriptorDacl(sd, out pr, out acl, out df) && GetAce(acl, 2, out ace))
                before = "0x" + ((uint)Marshal.ReadInt32(ace, 4)).ToString("X8");
            if (SdToString(sd, 1, 4, out ps, IntPtr.Zero)) before += " " + Marshal.PtrToStringUni(ps);
            Console.WriteLine("MASK\t" + label + "\twrote " + m + "\tbefore set, third ACE mask " + before);
            bool ok = SetFileSecurityW(path, 4, sd);
            string set = ok ? "set OK" : "set err=" + Marshal.GetLastWin32Error();
            byte[] buf = new byte[4096]; uint need; IntPtr str;
            string back = "?";
            if (GetFileSecurityW(path, 4, buf, (uint)buf.Length, out need) &&
                ConvertSecurityDescriptorToStringSecurityDescriptorW(buf, 1, 4, out str, IntPtr.Zero))
                back = Marshal.PtrToStringUni(str);
            if (GetFileSecurityW(path, 4, buf, (uint)buf.Length, out need)) {
                GCHandle g = GCHandle.Alloc(buf, GCHandleType.Pinned);
                IntPtr p0 = g.AddrOfPinnedObject();
                if (GetSecurityDescriptorDacl(p0, out pr, out acl, out df) && GetAce(acl, 2, out ace))
                    back += " third ACE mask 0x" + ((uint)Marshal.ReadInt32(ace, 4)).ToString("X8");
                g.Free();
            }
            else back = "get err=" + Marshal.GetLastWin32Error();
            Console.WriteLine("MASK\t" + label + "\twrote " + m + "\t" + set + "\treadback " + back);
        }
    }

    static string Hex(int s) { return "0x" + ((uint)s).ToString("X8"); }

    static SafeFileHandle Open(string p, uint acc, uint disp, out string err)
    {
        SafeFileHandle h = CreateFileW(p, acc | SYNCHRONIZE, SHARE_ALL, IntPtr.Zero, disp, 0, IntPtr.Zero);
        err = null;
        if (h.IsInvalid) err = "open-fail err=" + Marshal.GetLastWin32Error();
        return h;
    }

    // FILE_FULL_EA_INFORMATION entries, each 4-byte aligned, chained by NextEntryOffset.
    static byte[] BuildEas(List<KeyValuePair<string, byte[]>> eas)
    {
        List<byte> all = new List<byte>();
        for (int i = 0; i < eas.Count; i++) {
            byte[] n = Encoding.ASCII.GetBytes(eas[i].Key);
            byte[] v = eas[i].Value;
            int len = 8 + n.Length + 1 + v.Length;
            int alen = (i == eas.Count - 1) ? len : ((len + 3) & ~3);
            byte[] b = new byte[alen];
            if (i != eas.Count - 1) BitConverter.GetBytes(alen).CopyTo(b, 0);
            b[5] = (byte)n.Length;
            b[6] = (byte)(v.Length & 0xff); b[7] = (byte)(v.Length >> 8);
            Array.Copy(n, 0, b, 8, n.Length);
            Array.Copy(v, 0, b, 9 + n.Length, v.Length);
            all.AddRange(b);
        }
        return all.ToArray();
    }
    static byte[] OneEa(string name, byte[] v)
    {
        List<KeyValuePair<string, byte[]>> l = new List<KeyValuePair<string, byte[]>>();
        l.Add(new KeyValuePair<string, byte[]>(name, v));
        return BuildEas(l);
    }
    static int SetEa(SafeFileHandle h, byte[] buf) { IOSB io; return NtSetEaFile(h, out io, buf, (uint)buf.Length); }

    static List<KeyValuePair<string, byte[]>> ParseEas(byte[] b)
    {
        List<KeyValuePair<string, byte[]>> r = new List<KeyValuePair<string, byte[]>>();
        int off = 0;
        while (true) {
            int next = BitConverter.ToInt32(b, off);
            int nl = b[off + 5];
            int vl = b[off + 6] | (b[off + 7] << 8);
            string n = Encoding.ASCII.GetString(b, off + 8, nl);
            byte[] v = new byte[vl];
            Array.Copy(b, off + 9 + nl, v, 0, vl);
            r.Add(new KeyValuePair<string, byte[]>(n, v));
            if (next == 0) break;
            off += next;
        }
        return r;
    }
    // Query all EAs (eaList null) or one named EA.
    static int QueryEas(SafeFileHandle h, string name, out List<KeyValuePair<string, byte[]>> res)
    {
        return QueryEas(h, name, 256 * 1024, out res);
    }
    static int QueryEas(SafeFileHandle h, string name, int bufLen, out List<KeyValuePair<string, byte[]>> res)
    {
        byte[] buf = new byte[bufLen];
        byte[] list = null;
        if (name != null) {
            byte[] n = Encoding.ASCII.GetBytes(name);
            list = new byte[4 + 1 + n.Length + 1];
            list[4] = (byte)n.Length;
            Array.Copy(n, 0, list, 5, n.Length);
        }
        IOSB io;
        int st = NtQueryEaFile(h, out io, buf, (uint)buf.Length, false, list, list == null ? 0u : (uint)list.Length, IntPtr.Zero, true);
        res = (st >= 0) ? ParseEas(buf) : new List<KeyValuePair<string, byte[]>>();
        return st;
    }
    static long EaSize(SafeFileHandle h)
    {
        byte[] b = new byte[4]; IOSB io;
        int st = NtQueryInformationFile(h, out io, b, 4, 7); // FileEaInformation
        return st == 0 ? (long)BitConverter.ToUInt32(b, 0) : -1L;
    }

    static string ReadAll(SafeFileHandle h, out int err)
    {
        byte[] b = new byte[4096]; uint r;
        err = 0;
        if (!ReadFile(h, b, (uint)b.Length, out r, IntPtr.Zero)) { err = Marshal.GetLastWin32Error(); return null; }
        return Encoding.ASCII.GetString(b, 0, (int)r);
    }
    static int WriteStr(SafeFileHandle h, string s)
    {
        byte[] b = Encoding.ASCII.GetBytes(s); uint w;
        return WriteFile(h, b, (uint)b.Length, out w, IntPtr.Zero) ? 0 : Marshal.GetLastWin32Error();
    }

    static void Streams(string p)
    {
        FSD d;
        IntPtr h = FindFirstStreamW(p, 0, out d, 0);
        if (h == new IntPtr(-1)) { Console.WriteLine("  FindFirstStreamW err=" + Marshal.GetLastWin32Error()); return; }
        do { Console.WriteLine("  stream " + d.Name + " size=" + d.StreamSize); } while (FindNextStreamW(h, out d));
        FindClose(h);
    }
    static void DumpEas(string p)
    {
        string e;
        using (SafeFileHandle h = Open(p, FILE_READ_EA, OPEN_EXISTING, out e)) {
            if (e != null) { Console.WriteLine("  EA open " + e); return; }
            List<KeyValuePair<string, byte[]>> l;
            int st = QueryEas(h, null, out l);
            Console.WriteLine("  NtQueryEaFile(all) st=" + Hex(st) + " EaSize=" + EaSize(h));
            foreach (KeyValuePair<string, byte[]> kv in l)
                Console.WriteLine("  ea name=\"" + kv.Key + "\" value=\"" + Encoding.ASCII.GetString(kv.Value) + "\"");
        }
    }

    static void Prep(string p)
    {
        string e;
        using (SafeFileHandle h = Open(p, GENERIC_WRITE | FILE_WRITE_EA, CREATE_ALWAYS, out e)) {
            if (e != null) { Console.WriteLine("prep " + p + " " + e); return; }
            WriteStr(h, "BODY-CONTENT");
            Console.WriteLine("prep set EA abc st=" + Hex(SetEa(h, OneEa("abc", Encoding.ASCII.GetBytes("EA-CONTENT")))));
        }
        using (SafeFileHandle h = Open(p + ":abc", GENERIC_WRITE, CREATE_ALWAYS, out e)) {
            if (e != null) { Console.WriteLine("prep ADS " + e); return; }
            WriteStr(h, "ADS-CONTENT");
        }
    }

    static void Same(string dir)
    {
        string p = dir + "\\same.txt";
        Prep(p);
        Console.WriteLine("== read back " + p);
        string e; int err;
        using (SafeFileHandle h = Open(p, FILE_READ_DATA, OPEN_EXISTING, out e))
            Console.WriteLine("  body \"" + ReadAll(h, out err) + "\"");
        using (SafeFileHandle h = Open(p + ":abc", FILE_READ_DATA, OPEN_EXISTING, out e))
            Console.WriteLine("  ADS " + p + ":abc \"" + ReadAll(h, out err) + "\"");
        using (SafeFileHandle h = Open(p, FILE_READ_EA, OPEN_EXISTING, out e)) {
            List<KeyValuePair<string, byte[]>> l;
            int st = QueryEas(h, "abc", out l);
            Console.WriteLine("  NtQueryEaFile(\"abc\") st=" + Hex(st));
            foreach (KeyValuePair<string, byte[]> kv in l)
                Console.WriteLine("  ea name=\"" + kv.Key + "\" value=\"" + Encoding.ASCII.GetString(kv.Value) + "\"");
        }
        DumpEas(p);
        Streams(p);
        // Change one, check the other does not move.
        using (SafeFileHandle h = Open(p + ":abc", GENERIC_WRITE, CREATE_ALWAYS, out e)) WriteStr(h, "ADS-CHANGED");
        Console.WriteLine("== after rewriting ADS only");
        DumpEas(p);
        using (SafeFileHandle h = Open(p, FILE_WRITE_EA, OPEN_EXISTING, out e))
            Console.WriteLine("  set EA abc=EA-CHANGED st=" + Hex(SetEa(h, OneEa("abc", Encoding.ASCII.GetBytes("EA-CHANGED")))));
        Console.WriteLine("== after rewriting EA only");
        using (SafeFileHandle h = Open(p + ":abc", FILE_READ_DATA, OPEN_EXISTING, out e))
            Console.WriteLine("  ADS \"" + ReadAll(h, out err) + "\"");
        DumpEas(p);
        // Delete the EA (zero-length value) and see the ADS survive; delete the ADS and see the EA survive.
        using (SafeFileHandle h = Open(p, FILE_WRITE_EA, OPEN_EXISTING, out e))
            Console.WriteLine("  delete EA abc st=" + Hex(SetEa(h, OneEa("abc", new byte[0]))));
        Streams(p);
        DumpEas(p);
    }

    static string Op(string p, string what)
    {
        string e; int err;
        uint acc = 0;
        switch (what) {
        case "EA-read": acc = FILE_READ_EA; break;
        case "EA-write": acc = FILE_WRITE_EA; break;
        case "ADS-read": case "body-read": acc = FILE_READ_DATA; break;
        case "ADS-write": case "body-write": acc = FILE_WRITE_DATA; break;
        case "ADS-GENERIC_READ": case "body-GENERIC_READ": acc = GENERIC_READ; break;
        }
        string path = what.StartsWith("ADS") ? p + ":abc" : p;
        using (SafeFileHandle h = Open(path, acc, OPEN_EXISTING, out e)) {
            if (e != null) return e;
            if (what == "EA-read") {
                List<KeyValuePair<string, byte[]>> l;
                int st = QueryEas(h, "abc", out l);
                if (st != 0) {
                    // Over SMB the 256KB buffer may be refused; try smaller, then without a name list.
                    string why = "query st=" + Hex(st);
                    st = QueryEas(h, "abc", 4096, out l);
                    why += ", 4KB buffer st=" + Hex(st);
                    if (st != 0) { st = QueryEas(h, null, 4096, out l); why += ", 4KB all st=" + Hex(st); }
                    if (st != 0) return why;
                    return "OK \"" + (l.Count > 0 ? Encoding.ASCII.GetString(l[0].Value) : "") + "\" (" + why + ")";
                }
                return "OK \"" + (l.Count > 0 ? Encoding.ASCII.GetString(l[0].Value) : "") + "\"";
            }
            if (what == "EA-write") {
                int st = SetEa(h, OneEa("abc", Encoding.ASCII.GetBytes("EA-BYUSER")));
                return st == 0 ? "OK" : "set st=" + Hex(st);
            }
            if (what.EndsWith("write")) {
                int w = WriteStr(h, "W");
                return w == 0 ? "OK" : "write err=" + w;
            }
            string s = ReadAll(h, out err);
            return s == null ? "read err=" + err : "OK \"" + s + "\"";
        }
    }

    static void Ops(string user, string pass, string p, string label)
    {
        IntPtr tok;
        int[] types = { 2, 8, 3 };
        bool ok = false; int used = 0;
        foreach (int t in types) {
            if (LogonUserW(user, ".", pass, t, 0, out tok)) {
                if (!ImpersonateLoggedOnUser(tok)) { Console.WriteLine("impersonate err=" + Marshal.GetLastWin32Error()); return; }
                ok = true; used = t; break;
            }
            Console.WriteLine("LogonUser type " + t + " err=" + Marshal.GetLastWin32Error());
        }
        if (!ok) return;
        Console.WriteLine("logon type " + used + ", running as " + WindowsIdentity.GetCurrent().Name + " on " + p);
        string[] ops = { "EA-read", "EA-write", "ADS-read", "ADS-write", "body-read", "body-write", "body-GENERIC_READ", "ADS-GENERIC_READ" };
        foreach (string o in ops)
            Console.WriteLine("RESULT\t" + label + "\t" + o + "\t" + Op(p, o));
        RevertToSelf();
    }

    static void Limits(string dir)
    {
        string e;
        // Largest single EA value, by bisection on a fresh file each time.
        int lo = 0, hi = 65535;
        int lastFail = 0;
        while (lo < hi) {
            int mid = (lo + hi + 1) / 2;
            string p = dir + "\\lim1.txt";
            int st;
            using (SafeFileHandle h = Open(p, GENERIC_WRITE | FILE_WRITE_EA, CREATE_ALWAYS, out e))
                st = SetEa(h, OneEa("BIG", new byte[mid]));
            if (st == 0) lo = mid; else { hi = mid - 1; lastFail = st; }
        }
        Console.WriteLine("LIMIT single EA (name \"BIG\") max value length = " + lo + " bytes; one byte more gives " + Hex(lastFail));
        using (SafeFileHandle h = Open(dir + "\\lim1.txt", GENERIC_WRITE | FILE_WRITE_EA, CREATE_ALWAYS, out e)) {
            SetEa(h, OneEa("BIG", new byte[lo]));
        }
        using (SafeFileHandle h = Open(dir + "\\lim1.txt", FILE_READ_EA, OPEN_EXISTING, out e)) {
            List<KeyValuePair<string, byte[]>> l;
            int st = QueryEas(h, null, out l);
            Console.WriteLine("  readback st=" + Hex(st) + " entries=" + l.Count + " len=" + (l.Count > 0 ? l[0].Value.Length : -1) + " EaSize=" + EaSize(h));
        }
        // Whole file: add 1000-byte EAs one at a time until refused.
        string p2 = dir + "\\lim2.txt";
        using (SafeFileHandle h = Open(p2, GENERIC_WRITE | FILE_WRITE_EA | FILE_READ_EA, CREATE_ALWAYS, out e)) {
            int i;
            int st = 0;
            for (i = 0; i < 200; i++) {
                st = SetEa(h, OneEa("E" + i.ToString("D4"), new byte[1000]));
                if (st != 0) break;
            }
            Console.WriteLine("LIMIT whole file: " + i + " EAs of 1000 bytes accepted, next gives " + Hex(st) + "; EaSize=" + EaSize(h));
            // Then fill the remainder with one EA of the largest value that still fits.
            int lo2 = 0, hi2 = 65535;
            while (lo2 < hi2) {
                int mid = (lo2 + hi2 + 1) / 2;
                int s = SetEa(h, OneEa("FILL", new byte[mid]));
                if (s == 0) { lo2 = mid; SetEa(h, OneEa("FILL", new byte[0])); } else hi2 = mid - 1;
            }
            SetEa(h, OneEa("FILL", new byte[lo2]));
            List<KeyValuePair<string, byte[]>> l;
            int qs = QueryEas(h, null, out l);
            long sum = 0;
            foreach (KeyValuePair<string, byte[]> kv in l) sum += kv.Value.Length;
            Console.WriteLine("  then FILL value up to " + lo2 + " bytes; total entries=" + l.Count + " sum of values=" + sum + " EaSize=" + EaSize(h) + " query st=" + Hex(qs));
        }
        // A large ADS.
        string p3 = dir + "\\big.txt";
        long want = 100L * 1024 * 1024;
        using (SafeFileHandle h = Open(p3, GENERIC_WRITE, CREATE_ALWAYS, out e)) WriteStr(h, "x");
        using (SafeFileHandle h = Open(p3 + ":big", GENERIC_WRITE, CREATE_ALWAYS, out e)) {
            byte[] chunk = new byte[1024 * 1024];
            for (int i = 0; i < chunk.Length; i++) chunk[i] = (byte)(i * 7);
            uint w; long tot = 0; int err = 0;
            for (int i = 0; i < 100; i++) {
                if (!WriteFile(h, chunk, (uint)chunk.Length, out w, IntPtr.Zero)) { err = Marshal.GetLastWin32Error(); break; }
                tot += w;
            }
            Console.WriteLine("LIMIT ADS write " + tot + " of " + want + " bytes err=" + err);
        }
        using (SafeFileHandle h = Open(p3 + ":big", GENERIC_READ, OPEN_EXISTING, out e)) {
            long sz; GetFileSizeEx(h, out sz);
            byte[] chunk = new byte[1024 * 1024]; uint r; long tot = 0; long bad = 0;
            while (ReadFile(h, chunk, (uint)chunk.Length, out r, IntPtr.Zero) && r > 0) {
                for (int i = 0; i < r; i++) if (chunk[i] != (byte)(i * 7)) bad++;
                tot += r;
            }
            Console.WriteLine("  ADS size=" + sz + " read back=" + tot + " mismatched bytes=" + bad);
        }
        Streams(p3);
    }

    static int Main(string[] a)
    {
        switch (a[0]) {
        case "same": Same(a[1]); break;
        case "prep": Prep(a[1]); break;
        case "ops": Ops(a[1], a[2], a[3], a[4]); break;
        case "limits": Limits(a[1]); break;
        case "mask": Mask(a[1], a[2]); break;
        }
        return 0;
    }
}
