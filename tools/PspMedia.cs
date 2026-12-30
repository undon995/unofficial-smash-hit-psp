// Makes the PSP's own menu media. "at3 in.raw out.at3": ATRAC3 132 kbit from raw 16 bit stereo 44100. "pmf in.264 out.pmf": H.264 pictures into a PSP movie. "pbp out sfo icon0 icon1 pic0 pic1 snd0 psp": packs an EBOOT.
using System; using System.Collections.Generic; using System.IO; using System.Text;
static class PspMedia
{
    static readonly double[] Half = {-0.00001461907, -0.00009205479, -0.000056157569, 0.00030117269, 0.0002422519, -0.00085293897, -0.0005205574, 0.0020340169, 0.00078333891, -0.0042153862, -0.00075614988, 0.0078402944, -0.000061169922, -0.01344162, 0.0024626821, 0.021736089, -0.007801671, -0.034090221, 0.01880949, 0.054326009, -0.043596379, -0.099384367, 0.13207909, 0.46424159};
    static readonly int[] Sub = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256, 288, 320, 352, 384, 416, 448, 480, 512, 576, 640, 704, 768, 896, 1024}, Bits = {0, 2, 3, 3, 4, 4, 5, 6}, Top = {0, 1, 2, 3, 4, 7, 15, 31};
    static readonly double[] Q = {0, 1.5, 2.5, 3.5, 4.5, 7.5, 15.5, 31.5};
    static double[] w = new double[48], win = new double[512]; static double[,] cs = new double[256, 512];
    static void Split(double[] x, double[] lo, double[] hi) // x has 46 older samples in front
    {
        for (int j = 0; j < lo.Length; j++) { double a = 0, b = 0; for (int i = 0; i < 24; i++) { a += w[2 * i] * x[47 + 2 * j - 2 * i]; b += w[2 * i + 1] * x[46 + 2 * j - 2 * i]; } lo[j] = a + b; hi[j] = a - b; }
    }
    static double[] Keep(double[] old, double[] add) { var r = new double[46 + add.Length]; if (old != null) Array.Copy(old, old.Length - 46, r, 0, 46); Array.Copy(add, 0, r, 46, add.Length); return r; }
    class Chan { public double[] a, b, c; public double[][] band = {new double[512], new double[512], new double[512], new double[512]}; }
    static void Put(byte[] f, ref int at, int v, int n) { while (n-- > 0) { if ((v >> n & 1) != 0) f[at >> 3] |= (byte)(0x80 >> (at & 7)); at++; } }
    static void Frame(Chan c, double[] pcm, byte[] f, int at0, double gain)
    {
        c.a = Keep(c.a, pcm); var L = new double[512]; var H = new double[512]; Split(c.a, L, H); c.b = Keep(c.b, L); c.c = Keep(c.c, H); var s = new double[4][]; for (int i = 0; i < 4; i++) s[i] = new double[256]; Split(c.b, s[0], s[1]); Split(c.c, s[3], s[2]);
        var X = new double[1024]; for (int q = 0; q < 4; q++) { var t = c.band[q]; Array.Copy(t, 256, t, 0, 256); Array.Copy(s[q], 0, t, 256, 256); for (int k = 0; k < 256; k++) { double v = 0; for (int n = 0; n < 512; n++) v += win[n] * t[n] * cs[k, n]; X[q * 256 + ((q & 1) != 0 ? 255 - k : k)] = v * gain; } }
        int N = 30; var sel = new int[32]; var sf = new int[32]; var e = new double[32]; int used = 31 + 3 * N, room = 1536 - 4;
        for (int b = 0; b < N; b++) { double m = 0; for (int i = Sub[b]; i < Sub[b + 1]; i++) { m = Math.Max(m, Math.Abs(X[i])); e[b] += X[i] * X[i]; } int n = Sub[b + 1] - Sub[b]; e[b] /= n; int z = 0; while (z < 63 && Math.Pow(2, (z - 15) / 3.0) < m) z++; sf[b] = z; }
        var done = new bool[32];
        while (true) // give bits to the part whose error is easiest to hear
        {
            int best = -1; double bw = 0; for (int b = 0; b < N; b++) { if (done[b] || e[b] < 1e-3) continue; double st = Math.Pow(2, (sf[b] - 15) / 3.0), er = sel[b] == 0 ? e[b] : st * st / (Q[sel[b]] * Q[sel[b]] * 12), v = er / Math.Pow(e[b] + 1, .55) / (1 + Sub[b] / 300.0); if (v > bw) { bw = v; best = b; } }
            if (best < 0) break; int cnt = Sub[best + 1] - Sub[best], o = sel[best], nn = o == 2 ? 3 : o + 1; if (o == 7) { done[best] = true; continue; } if (o == 3) nn = 5; // 4 needs as many bits as 5
            int cost = cnt * (Bits[nn] - Bits[o]) + (o == 0 ? 6 : 0); if (used + cost > room) { done[best] = true; continue; } used += cost; sel[best] = nn;
        }
        int at = at0; Put(f, ref at, 0x28, 6); Put(f, ref at, 3, 2); Put(f, ref at, 0, 12); Put(f, ref at, 0, 5); Put(f, ref at, N - 1, 5); Put(f, ref at, 1, 1); for (int b = 0; b < N; b++) Put(f, ref at, sel[b], 3); for (int b = 0; b < N; b++) if (sel[b] > 0) Put(f, ref at, sf[b], 6);
        for (int b = 0; b < N; b++) if (sel[b] > 0) { double st = Math.Pow(2, (sf[b] - 15) / 3.0) / Q[sel[b]]; for (int i = Sub[b]; i < Sub[b + 1]; i++) { int v = (int)Math.Round(X[i] / st); v = Math.Max(-Top[sel[b]], Math.Min(Top[sel[b]], v)); if (sel[b] == 1) Put(f, ref at, v == 0 ? 0 : v > 0 ? 1 : 3, 2); else Put(f, ref at, v & ((1 << Bits[sel[b]]) - 1), Bits[sel[b]]); } }
        if (at - at0 > 1536) throw new Exception("frame too big");
    }
    static void At3(string a, string o, double gain)
    {
        for (int i = 0; i < 24; i++) w[i] = w[47 - i] = Half[i]; for (int i = 0; i < 256; i++) win[i] = win[511 - i] = (Math.Sin(((i + .5) / 256 - .5) * Math.PI) + 1) * .5; for (int k = 0; k < 256; k++) for (int n = 0; n < 512; n++) cs[k, n] = Math.Cos(2 * Math.PI / 512 * (n + .5 + 128) * (k + .5));
        var d = File.ReadAllBytes(a); int len = d.Length / 4, fr = (len + 1023) / 1024 + 2; var body = new byte[fr * 384]; var ch = new[] {new Chan(), new Chan()};
        for (int i = 0; i < fr; i++) for (int c = 0; c < 2; c++) { var p = new double[1024]; for (int k = 0; k < 1024; k++) { int j = (i * 1024 + k) * 4 + c * 2; if (j + 1 < d.Length) p[k] = BitConverter.ToInt16(d, j); } Frame(ch[c], p, body, (i * 384 + c * 192) * 8, gain); }
        using (var f = new BinaryWriter(File.Create(o))) { Action<string> t = s => f.Write(Encoding.ASCII.GetBytes(s)); t("RIFF"); f.Write(4 + 8 + 32 + 8 + 8 + 8 + 60 + 8 + body.Length); t("WAVEfmt "); f.Write(32); f.Write((short)0x270); f.Write((short)2); f.Write(44100); f.Write(16537); f.Write((short)384); f.Write((short)0); f.Write((short)14); f.Write((short)1); f.Write(0x1000); f.Write((short)0); f.Write((short)0); f.Write((short)1); f.Write((short)0);
            t("fact"); f.Write(8); f.Write(len); f.Write(1024); t("smpl"); f.Write(60); foreach (int v in new[] {0, 0, 22676, 60, 0, 0, 0, 1, 24, 0, 0, 1024, 1024 + len - 1, 0, 0}) f.Write(v); t("data"); f.Write(body.Length); f.Write(body); }
        Console.WriteLine("frames " + fr + " bytes " + new FileInfo(o).Length);
    }
    static void B32(byte[] b, int at, uint v) { b[at] = (byte)(v >> 24); b[at + 1] = (byte)(v >> 16); b[at + 2] = (byte)(v >> 8); b[at + 3] = (byte)v; }
    static void Time(List<byte> h, int tag, long t) { h.Add((byte)(tag << 4 | (int)(t >> 30 & 7) << 1 | 1)); h.Add((byte)(t >> 22)); h.Add((byte)((t >> 15 & 127) << 1 | 1)); h.Add((byte)(t >> 7)); h.Add((byte)((t & 127) << 1 | 1)); }
    static void Pmf(string a, string o)
    {
        var d = File.ReadAllBytes(a); var st = new List<int>(); for (int i = 0; i + 4 < d.Length; i++) if (d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1 && (d[i + 3] & 31) == 9) st.Add(i > 0 && d[i - 1] == 0 ? i - 1 : i); st.Add(d.Length); int nf = st.Count - 1; // one access unit per picture, no pictures out of order
        var outp = new List<byte>(); const int rate = 5000; long bytes = 0; const long first = 90000;
        for (int at = 0, p = 0; at < d.Length;) { // packs are filled to the end; each one carries the time of the first picture that starts in it
            var k = new List<byte>(); while (p < nf && st[p] < at) p++; long scr = bytes * 90000 / (rate * 50L), dts = first + Math.Min(p, nf) * 3003L; if (scr > dts - 3003) scr = dts - 3003; bytes += 2048;
            k.AddRange(new byte[] {0, 0, 1, 0xBA, (byte)(0x44 | (int)(scr >> 30 & 7) << 3 | (int)(scr >> 28 & 3)), (byte)(scr >> 20), (byte)(4 | (int)(scr >> 15 & 31) << 3 | (int)(scr >> 13 & 3)), (byte)(scr >> 5), (byte)(4 | (int)(scr & 31) << 3), 1, (byte)(rate >> 14), (byte)(rate >> 6), (byte)((rate & 63) << 2 | 3), 0xF8});
            if (at == 0) k.AddRange(new byte[] {0, 0, 1, 0xBB, 0, 9, 0x80 | (byte)(rate >> 15), (byte)(rate >> 7), (byte)((rate & 127) << 1 | 1), 0, 0x21, 0x7F, 0xE0, 0xE0, 0x80});
            int room = 2048 - k.Count - 9; bool head = p < nf && st[p] < at + room - 8; var x = new List<byte>(); if (head) { Time(x, 2, dts); if (at == 0) x.AddRange(new byte[] {0x1E, 0x60, 0x80}); }
            int space = room - x.Count, n = Math.Min(space, d.Length - at), pad = space - n; if (pad > 0 && pad < 7) { for (int i = 0; i < pad; i++) x.Add(255); pad = 0; }
            int pl = 3 + x.Count + n; k.AddRange(new byte[] {0, 0, 1, 0xE0, (byte)(pl >> 8), (byte)pl, 0x81, (byte)(head ? at == 0 ? 0x81 : 0x80 : 0), (byte)x.Count}); k.AddRange(x); for (int i = 0; i < n; i++) k.Add(d[at + i]); at += n;
            if (pad > 0) { k.AddRange(new byte[] {0, 0, 1, 0xBE, (byte)(pad - 6 >> 8), (byte)(pad - 6)}); while (k.Count < 2048) k.Add(255); } if (k.Count != 2048) throw new Exception("pack " + k.Count); outp.AddRange(k); }
        var h = new byte[2048]; Encoding.ASCII.GetBytes("PSMF0012").CopyTo(h, 0); B32(h, 8, 2048); B32(h, 12, (uint)outp.Count); uint last = (uint)(first + nf * 3003L); B32(h, 0x50, 0x3E); B32(h, 0x56, (uint)first); B32(h, 0x5C, last); B32(h, 0x60, rate); B32(h, 0x64, 90000); h[0x68] = 2; h[0x69] = 1; B32(h, 0x6A, 0x24); B32(h, 0x70, (uint)first); B32(h, 0x76, last); h[0x7B] = 1; B32(h, 0x7C, 0x12); h[0x81] = 1; h[0x82] = 0xE0; h[0x84] = 0x20; h[0x85] = 0x80; h[0x8E] = 9; h[0x8F] = 5;
        using (var f = File.Create(o)) { f.Write(h, 0, 2048); f.Write(outp.ToArray(), 0, outp.Count); } Console.WriteLine("pictures " + nf + " bytes " + (outp.Count + 2048));
    }
    static void Pbp(string[] a) { var p = new List<byte[]>(); for (int i = 2; i < 9; i++) p.Add(a[i] == "-" ? new byte[0] : File.ReadAllBytes(a[i])); p.Add(new byte[0]); using (var f = new BinaryWriter(File.Create(a[1]))) { f.Write(0x50425000); f.Write(0x10000); int at = 40; foreach (var x in p) { f.Write(at); at += x.Length; } foreach (var x in p) f.Write(x); } }
    static int Main(string[] a) { if (a[0] == "at3") At3(a[1], a[2], a.Length > 3 ? double.Parse(a[3], System.Globalization.CultureInfo.InvariantCulture) : 1); else if (a[0] == "pmf") Pmf(a[1], a[2]); else if (a[0] == "pbp") Pbp(a); return 0; }
}
