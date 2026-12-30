// Turns your own Smash Hit 1.0.0 APK into data files the PSP build can load.
// Builds with the C# compiler that ships with Windows (C# 5), see build.cmd.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

[assembly: System.Runtime.Versioning.TargetFramework(".NETFramework,Version=v4.6.2")]

class Tag { public string Name; public Dictionary<string, string> A = new Dictionary<string, string>(); }

class Converter
{
    readonly Action<int, string> report;
    readonly Dictionary<string, ZipArchiveEntry> files = new Dictionary<string, ZipArchiveEntry>();
    readonly Dictionary<string, Tag> templates = new Dictionary<string, Tag>();
    string root;
    public string PngDir;
    public int Warnings;
    public readonly StringBuilder Log = new StringBuilder();

    public Converter(Action<int, string> r) { report = r; }

    // Textures the PSP build uses: APK path, width and height limits
    static readonly string[] Tex = {
        "gfx/tiles.png:512", "gfx/doors.png:256", "gfx/sprites.png:512", "gfx/ball.png:128",
        "gfx/glassnormal.jpg:128", "gfx/metalnormal.jpg:128",
        "fonts/numbers.png:120", "fonts/numbers_bold_shadow.png:120", "fonts/numbers_bold_shadow.png:256:countdown", "fonts/smashhit.png:512",
        "hud/checkpoint.png:225", "hud/checkpoint_saved.png:125", "hud/crosshair.png:32", "hud/streak.png:250",
        "hud/streak_balls.png:250", "hud/powerup_bg.png:150", "hud/border.png:128",
        "hud/hints.png:480", "hud/progress.png:64", "hud/pause.png:30", "hud/pausemenu.png:175", "hud/pausemenu_select.png:175", "hud/hint_swipe_score.png:42", "fonts/numbers_light.png:144",
        "menu/logo.png:428", "menu/logo_clean.png:428", "menu/start.png:96", "menu/button.png:96", "menu/button_select.png:96",
        "menu/endless.png:96", "menu/gameover.png:352", "menu/logo_ball.png:64", "menu/button_pole.png:64", "menu/optionsbutton.png:87", "menu/gradient_bottom.png:512",
        "menu/gradient_edges.png:512", "menu/scorebutton.png:177", "menu/morebutton.png:66", "menu/helpbutton.png:63", "menu/ranks.png:468", "menu/play_menu.png:175", "menu/play_menu_select.png:175",
        "menu/options.png:201", "menu/options_select.png:201", "menu/toggle_graphics.png:120", "menu/menu_more.png:201", "menu/menu_more_select.png:201", "menu/score/background.png:480", "menu/help.png:480" };

    static float F(string s) { return float.Parse(s, NumberStyles.Float, CultureInfo.InvariantCulture); }
    static float[] Fs(string s) { return s.Split(new[] { ' ', '\t', ',' }, StringSplitOptions.RemoveEmptyEntries).Select(F).ToArray(); }

    byte[] Read(string p)
    {
        ZipArchiveEntry e;
        if (!files.TryGetValue(p, out e)) throw new FileNotFoundException("The APK has no " + p);
        using (var s = e.Open()) using (var m = new MemoryStream()) { s.CopyTo(m); return m.ToArray(); }
    }
    string Text(string p) { return Encoding.UTF8.GetString(Read(p)); }

    static byte[] Zlib(byte[] d, int off, int len)
    {
        using (var z = new DeflateStream(new MemoryStream(d, off + 2, len - 2), CompressionMode.Decompress))
        using (var m = new MemoryStream()) { z.CopyTo(m); return m.ToArray(); }
    }
    static byte[] Gunzip(byte[] d)
    {
        using (var z = new GZipStream(new MemoryStream(d), CompressionMode.Decompress))
        using (var m = new MemoryStream()) { z.CopyTo(m); return m.ToArray(); }
    }

    static List<Tag> Parse(string xml)
    {
        xml = Regex.Replace(xml, "<!--.*?-->", "", RegexOptions.Singleline);
        var r = new List<Tag>();
        foreach (Match m in Regex.Matches(xml, "<(\\w+)((?:\\s+\\w+\\s*=\\s*\"[^\"]*\")*)\\s*/?>"))
        {
            var t = new Tag { Name = m.Groups[1].Value };
            foreach (Match a in Regex.Matches(m.Groups[2].Value, "(\\w+)\\s*=\\s*\"([^\"]*)\"")) t.A[a.Groups[1].Value] = a.Groups[2].Value;
            r.Add(t);
        }
        return r;
    }

    string Out(string rel)
    {
        string p = Path.Combine(root, "data", rel.Replace('/', Path.DirectorySeparatorChar));
        Directory.CreateDirectory(Path.GetDirectoryName(p));
        return p;
    }

    public void Run(string apk, string outDir)
    {
        outDir = Path.GetFullPath(outDir); if (!outDir.StartsWith(@"\\")) outDir = @"\\?\" + outDir; // lets Windows accept folders deeper than 260 characters
        root = Path.Combine(outDir, "PSP", "GAME", "SMASHHIT");
        Directory.CreateDirectory(root);
        using (var z = ZipFile.OpenRead(apk))
        {
            foreach (var e in z.Entries)
                if (e.FullName.StartsWith("assets/") && e.FullName.EndsWith(".mp3"))
                    files[e.FullName.Substring(7, e.FullName.Length - 11)] = e;
            if (!files.ContainsKey("templates.xml") || !files.ContainsKey("game.xml"))
                throw new InvalidDataException("This file is not the Smash Hit 1.0.0 APK. Pick the original Android app file.");
            report(1, "Writing the game program");
            WriteEboot();
            LoadTemplates();
            Levels(); Meshes(); Scripts();
            report(6, "Shrinking pictures"); Textures();
            Segments();
            Sounds();
        }
        report(100, "Done");
    }

    void WriteEboot()
    {
        using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("EBOOT.PBP"))
        {
            if (s == null) { Warn("This build of the converter has no EBOOT.PBP inside"); return; }
            using (var f = File.Create(Path.Combine(root, "EBOOT.PBP"))) s.CopyTo(f);
        }
    }
    void Warn(string s) { Warnings++; Log.AppendLine(s); }

    void LoadTemplates()
    {
        string name = null;
        foreach (var t in Parse(Text("templates.xml")))
        {
            if (t.Name == "template") name = t.A["name"];
            else if (t.Name == "properties" && name != null) templates[name] = t;
        }
    }
    void Apply(Tag t)
    {
        string n; Tag tp;
        if (t.A.TryGetValue("template", out n) && templates.TryGetValue(n, out tp))
            foreach (var kv in tp.A) if (!t.A.ContainsKey(kv.Key)) t.A[kv.Key] = kv.Value;
    }

    void Levels()
    {
        var sb = new StringBuilder();
        foreach (var l in Parse(Text("game.xml")).Where(t => t.Name == "level" && t.A.ContainsKey("name")).Select(t => t.A["name"]).Distinct())
        {
            sb.Append("L ").Append(l).Append('\n');
            foreach (var r in Parse(Text("levels/" + l + ".xml")).Where(t => t.Name == "room"))
            {
                sb.Append("R ").Append(r.A["type"]);
                foreach (var kv in r.A) if (kv.Key != "type") sb.Append(' ').Append(kv.Key).Append('=').Append(kv.Value);
                sb.Append('\n');
            }
        }
        File.WriteAllText(Out("levels.txt"), sb.ToString());
    }

    void Scripts()
    {
        foreach (var f in files.Keys.Where(k => k.EndsWith(".lua") && (k.StartsWith("rooms/") || k.StartsWith("obstacles/"))))
            File.WriteAllText(Out("lua/" + f), Text(f).Replace("\r\n", "\n").Replace('\r', '\n'), new UTF8Encoding(false));
    }

    // Convex point sets become closed polygons once, here, so the PSP does not have to
    void Meshes()
    {
        var sb = new StringBuilder();
        foreach (var f in files.Keys.Where(k => k.StartsWith("meshes/")).OrderBy(k => k))
        {
            var v = Regex.Matches(Text(f), "<v>([^<]*)</v>").Cast<Match>().Select(m => Fs(m.Groups[1].Value)).ToList();
            var faces = new List<List<int>>();
            var seen = new HashSet<string>();
            for (int a = 0; a < v.Count; a++) for (int b = 0; b < v.Count; b++) for (int c = b + 1; c < v.Count; c++)
            {
                if (a == b || a == c) continue;
                double ux = v[b][0] - v[a][0], uy = v[b][1] - v[a][1], uz = v[b][2] - v[a][2], wx = v[c][0] - v[a][0], wy = v[c][1] - v[a][1], wz = v[c][2] - v[a][2];
                double nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx, l = Math.Sqrt(nx * nx + ny * ny + nz * nz);
                if (l < 1e-6) continue;
                nx /= l; ny /= l; nz /= l;
                var d = v.Select(p => (p[0] - v[a][0]) * nx + (p[1] - v[a][1]) * ny + (p[2] - v[a][2]) * nz).ToArray();
                if (d.Max() > 1e-3) { if (d.Min() < -1e-3) continue; nx = -nx; ny = -ny; nz = -nz; }
                var on = Enumerable.Range(0, v.Count).Where(i => Math.Abs(d[i]) < 1e-3).ToList();
                if (!seen.Add(string.Join(",", on))) continue;
                double cx = on.Average(i => v[i][0]), cy = on.Average(i => v[i][1]), cz = on.Average(i => v[i][2]);
                double ex = v[on[0]][0] - cx, ey = v[on[0]][1] - cy, ez = v[on[0]][2] - cz, fx = ny * ez - nz * ey, fy = nz * ex - nx * ez, fz = nx * ey - ny * ex;
                faces.Add(on.OrderBy(i => { double px = v[i][0] - cx, py = v[i][1] - cy, pz = v[i][2] - cz; return Math.Atan2(px * fx + py * fy + pz * fz, px * ex + py * ey + pz * ez); }).ToList());
            }
            sb.AppendFormat(CultureInfo.InvariantCulture, "M {0} {1} {2}\n", Path.GetFileNameWithoutExtension(f), v.Count, faces.Count);
            foreach (var p in v) sb.AppendFormat(CultureInfo.InvariantCulture, "{0} {1} {2}\n", p[0], p[1], p[2]);
            foreach (var p in faces) sb.Append(p.Count).Append(' ').Append(string.Join(" ", p)).Append('\n');
        }
        File.WriteAllText(Out("meshes.txt"), sb.ToString());
    }

    static Bitmap Mtx(byte[] d)
    {
        int type = BitConverter.ToInt32(d, 0);
        if (type == 0) return new Bitmap(new MemoryStream(d, 12, d.Length - 12));
        int jl = BitConverter.ToInt32(d, 24), al = BitConverter.ToInt32(d, 28 + jl);
        using (var rgb = new Bitmap(new MemoryStream(d, 28, jl)))
        {
            int w = rgb.Width, h = rgb.Height;
            var a = Zlib(d, 32 + jl, al);
            if (a.Length < w * h) throw new InvalidDataException("alpha layer is too short");
            var b = new Bitmap(w, h, PixelFormat.Format32bppArgb);
            using (var g = Graphics.FromImage(b)) g.DrawImage(rgb, new Rectangle(0, 0, w, h), 0, 0, w, h, GraphicsUnit.Pixel);
            var px = Lock(b);
            for (int i = 0; i < w * h; i++) px[i * 4 + 3] = a[i];
            Unlock(b, px);
            return b;
        }
    }
    static byte[] Lock(Bitmap b)
    {
        var l = b.LockBits(new Rectangle(0, 0, b.Width, b.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        var r = new byte[b.Width * b.Height * 4]; Marshal.Copy(l.Scan0, r, 0, r.Length); b.UnlockBits(l); return r;
    }
    static void Unlock(Bitmap b, byte[] r)
    {
        var l = b.LockBits(new Rectangle(0, 0, b.Width, b.Height), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
        Marshal.Copy(r, 0, l.Scan0, r.Length); b.UnlockBits(l);
    }

    void Textures()
    {
        if (PngDir != null)
            foreach (var f in files.Keys.Where(k => k.EndsWith(".mtx") && !k.Contains("localize")))
            {
                string p = Path.Combine(PngDir, f.Replace('/', '_') + ".png"); Directory.CreateDirectory(PngDir);
                using (var b = Mtx(Read(f))) b.Save(p, ImageFormat.Png);
            }
        using (var b = GlassRipple()) WriteTex(b, 128, Out("tex/glassripple.tex"));
        using (var b = PspButtons()) WriteTex(b, 96, Out("tex/pspbuttons.tex"));
        foreach (var t in Tex)
        {
            string name = t.Split(':')[0]; int max = int.Parse(t.Split(':')[1]);
            try { using (var b = Mtx(Read(name + ".mtx"))) { if (name == "hud/streak_balls.png") SteelBalls(b); if (name == "gfx/ball.png") ReflectionMap(b); WriteTex(b, max, Out("tex/" + (t.Split(':').Length > 2 ? t.Split(':')[2] : Path.GetFileNameWithoutExtension(name)) + ".tex")); } }
            catch (Exception e) { Warn(name + ": " + e.Message); }
        }
    }

    // The original bends the picture behind glass by gfx/glassnormal.jpg for every pixel. The PSP cannot, so its slopes become a light and dark pattern
    Bitmap GlassRipple()
    {
        using (var n = Mtx(Read("gfx/glassnormal.jpg.mtx")))
        {
            var b = new Bitmap(n.Width, n.Height, PixelFormat.Format32bppArgb);
            for (int y = 0; y < n.Height; y++) for (int x = 0; x < n.Width; x++) { var c = n.GetPixel(x, y); float d = ((c.G - 128) - (c.R - 128)) / 128f; int a = (int)Math.Min(255, Math.Abs(d) * 420); b.SetPixel(x, y, d > 0 ? Color.FromArgb(a, 255, 255, 255) : Color.FromArgb(a, 0, 0, 0)); }
            return b;
        }
    }

    // The PSP's own buttons for the menu: triangle, square, cross, circle and SELECT. Drawn eight times too big so the edges come out smooth
    static Bitmap PspButtons()
    {
        var b = new Bitmap(768, 128, PixelFormat.Format32bppArgb);
        using (var g = Graphics.FromImage(b))
        {
            g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias; g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit; g.Clear(Color.FromArgb(0, 30, 34, 40));
            var c = new[] { Color.FromArgb(70, 225, 170), Color.FromArgb(245, 150, 200), Color.FromArgb(140, 185, 255), Color.FromArgb(255, 110, 110) };
            using (var back = new SolidBrush(Color.FromArgb(255, 30, 34, 40)))
            {
                for (int k = 0; k < 4; k++) using (var pen = new Pen(c[k], 13))
                {
                    int x = k * 128; pen.LineJoin = System.Drawing.Drawing2D.LineJoin.Miter; g.FillEllipse(back, x + 3, 3, 122, 122);
                    if (k == 0) g.DrawPolygon(pen, new[] { new Point(x + 64, 28), new Point(x + 97, 85), new Point(x + 31, 85) });
                    if (k == 1) g.DrawRectangle(pen, x + 36, 36, 56, 56);
                    if (k == 2) { g.DrawLine(pen, x + 36, 36, x + 92, 92); g.DrawLine(pen, x + 92, 36, x + 36, 92); }
                    if (k == 3) g.DrawEllipse(pen, x + 33, 33, 62, 62);
                }
                g.FillEllipse(back, 515, 11, 106, 106); g.FillEllipse(back, 659, 11, 106, 106); g.FillRectangle(back, 568, 11, 144, 106);
                using (var f = new Font("Arial", 74, FontStyle.Bold, GraphicsUnit.Pixel)) using (var sf = new StringFormat { Alignment = StringAlignment.Center, LineAlignment = StringAlignment.Center }) g.DrawString("SEL", f, Brushes.White, new RectangleF(512, 6, 256, 122), sf);
            }
        }
        return b;
    }

    // The ball logo: every ball in it is drawn with the game's own steel ball, the first picture of its sprite sheet, over a soft shadow
    void SteelBalls(Bitmap b)
    {
        int w = b.Width, h = b.Height; var s = Lock(b); var seen = new bool[w * h]; var balls = new List<float[]>();
        for (int i = 0; i < w * h; i++) if (!seen[i] && s[i * 4 + 3] > 127)
        {
            double sx = 0, sy = 0; int n = 0; var q = new Stack<int>(); q.Push(i); seen[i] = true;
            while (q.Count > 0) { int c = q.Pop(), x = c % w, y = c / w; sx += x + .5; sy += y + .5; n++; foreach (int d in new[] { x > 0 ? c - 1 : c, x < w - 1 ? c + 1 : c, y > 0 ? c - w : c, y < h - 1 ? c + w : c }) if (!seen[d] && s[d * 4 + 3] > 127) { seen[d] = true; q.Push(d); } }
            if (n > 20) balls.Add(new[] { (float)(sx / n), (float)(sy / n), (float)Math.Sqrt(n / Math.PI) });
        }
        using (var sheet = Mtx(Read("gfx/sprites.png.mtx"))) using (var g = Graphics.FromImage(b))
        {
            g.Clear(Color.Transparent); g.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic; g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias; float u = sheet.Width / 1024f;
            foreach (var o in balls)
            {
                for (int k = 6; k >= 1; k--) { float r = o[2] * (1 + k * .07f); using (var br = new SolidBrush(Color.FromArgb(18, 0, 0, 0))) g.FillEllipse(br, o[0] - r, o[1] - r + o[2] * .1f, r * 2, r * 2); }
                g.DrawImage(sheet, new RectangleF(o[0] - o[2] * 1.04f, o[1] - o[2] * 1.04f, o[2] * 2.08f, o[2] * 2.08f), new RectangleF(7 * u, 6 * u, 110 * u, 112 * u), GraphicsUnit.Pixel);
            }
        }
    }
    // The original ball shader is: reflection * red + green. As a blend that is: colour = green, and alpha = how much of the reflection to take away.
    static void ReflectionMap(Bitmap b)
    {
        var s = Lock(b); for (int i = 0; i < s.Length; i += 4) { int gr = s[i + 1], r = s[i + 2], a = s[i + 3]; s[i] = s[i + 1] = s[i + 2] = (byte)(gr * a / 255); s[i + 3] = (byte)((255 - r) * a / 255); } Unlock(b, s);
    }

    // Exact area-average shrink that weights colour by alpha, then 256 colours with full transparency levels (or 24-bit when that is not enough),
    // stored in the PSP's swizzled order. On-screen art is shrunk to the very size it is shown at, so the PSP never has to resample it.
    static void WriteTex(Bitmap b, int max, string path)
    {
        int sw = b.Width, sh = b.Height; var s = Lock(b);
        float k = Math.Min(1f, max / (float)Math.Max(sw, sh));
        int w = Math.Max(1, (int)Math.Round(sw * k)), h = Math.Max(1, (int)Math.Round(sh * k)), pw = 16, ph = 8;
        while (pw < w) pw *= 2; while (ph < h) ph *= 2;
        bool alpha = false; for (int i = 3; i < s.Length; i += 4) if (s[i] < 250) { alpha = true; break; }
        var px = new byte[pw * ph * 4]; double kx = sw / (double)w, ky = sh / (double)h;
        for (int y = 0; y < ph; y++) for (int x = 0; x < pw; x++)
        {
            int cx = Math.Min(x, w - 1), cy = Math.Min(y, h - 1); double x0 = cx * kx, x1 = Math.Min(sw, x0 + kx), y0 = cy * ky, y1 = Math.Min(sh, y0 + ky);
            double r = 0, g = 0, bl = 0, a = 0, r2 = 0, g2 = 0, b2 = 0, n = 0;
            for (int yy = (int)y0; yy < y1 - 1e-6; yy++) for (int xx = (int)x0; xx < x1 - 1e-6; xx++)
            {
                double q = (Math.Min(y1, yy + 1) - Math.Max(y0, yy)) * (Math.Min(x1, xx + 1) - Math.Max(x0, xx)); if (q <= 0) continue;
                int i = (yy * sw + xx) * 4; double al = s[i + 3] * q;
                bl += s[i] * al; g += s[i + 1] * al; r += s[i + 2] * al; a += al; b2 += s[i] * q; g2 += s[i + 1] * q; r2 += s[i + 2] * q; n += q;
            }
            if (a > 0) { r /= a; g /= a; bl /= a; } else { r = r2 / n; g = g2 / n; bl = b2 / n; }
            a /= n; if (alpha && (x >= w || y >= h)) a = 0;
            int o = (y * pw + x) * 4; px[o] = Byte8(r); px[o + 1] = Byte8(g); px[o + 2] = Byte8(bl); px[o + 3] = alpha ? Byte8(a) : (byte)255;
        }
        byte[] pal, idx; double err = Quantize(px, out pal, out idx); bool full = err > 2.0; int bpp = full ? 4 : 1; var src = full ? px : idx; var outp = new byte[pw * ph * bpp]; int row = pw * bpp;
        for (int y = 0; y < ph; y++) for (int x = 0; x < row; x++) outp[(y / 8) * row * 8 + (x / 16) * 128 + (y % 8) * 16 + x % 16] = src[y * row + x];
        using (var f = new BinaryWriter(File.Create(path)))
        {
            f.Write(Encoding.ASCII.GetBytes("TEX2"));
            foreach (int v in new[] { pw, ph, w, h, full ? 3 : 5, alpha ? 3 : 1 }) f.Write((ushort)v);
            f.Write(outp); if (!full) f.Write(pal);
        }
    }
    static byte Byte8(double v) { return (byte)Math.Max(0, Math.Min(255, (int)Math.Round(v))); }

    // Splits the picture's colours into 256 groups, always cutting the group with the largest visible error. Returns the average visible error.
    static double Quantize(byte[] px, out byte[] pal, out byte[] idx)
    {
        int n = px.Length / 4; var map = new Dictionary<uint, int>(); var cols = new List<uint>(); var cnt = new List<int>(); var at = new int[n];
        for (int i = 0; i < n; i++) { uint c = BitConverter.ToUInt32(px, i * 4); int t; if (!map.TryGetValue(c, out t)) { t = cols.Count; map[c] = t; cols.Add(c); cnt.Add(0); } cnt[t]++; at[i] = t; }
        int m = cols.Count; var p = new float[4][]; for (int d = 0; d < 4; d++) p[d] = new float[m];
        for (int i = 0; i < m; i++) { float a = cols[i] >> 24; p[3][i] = a; for (int d = 0; d < 3; d++) p[d][i] = (cols[i] >> (8 * d) & 255) * a / 255; }
        var ord = new int[m]; for (int i = 0; i < m; i++) ord[i] = i;
        var st = new List<int> { 0 }; var en = new List<int> { m }; var ax = new List<int>(); var er = new List<double>(); Action<int, int, int> stat = (g, a, b) => {
            double best = -1, tot = 0; int bd = 0; for (int d = 0; d < 4; d++) { double s = 0, q = 0, w = 0; for (int i = a; i < b; i++) { int o = ord[i]; double v = p[d][o]; s += v * cnt[o]; q += v * v * cnt[o]; w += cnt[o]; } double e = q - s * s / w; tot += e; if (e > best) { best = e; bd = d; } }
            if (b - a < 2) tot = 0; if (g == ax.Count) { ax.Add(bd); er.Add(tot); } else { ax[g] = bd; er[g] = tot; } };
        stat(0, 0, m);
        while (st.Count < 256)
        {
            int g = 0; for (int i = 1; i < er.Count; i++) if (er[i] > er[g]) g = i; if (er[g] <= 1e-3) break;
            int a = st[g], b = en[g]; var v = p[ax[g]]; double s = 0, w = 0; for (int i = a; i < b; i++) { s += v[ord[i]] * (double)cnt[ord[i]]; w += cnt[ord[i]]; } double mean = s / w;
            int l = a; for (int i = a; i < b; i++) if (v[ord[i]] < mean) { int t = ord[i]; ord[i] = ord[l]; ord[l++] = t; }
            if (l == a || l == b) { er[g] = 0; continue; }
            en[g] = l; st.Add(l); en.Add(b); stat(g, a, l); stat(st.Count - 1, l, b);
        }
        pal = new byte[1024]; var box = new byte[m]; double sum = 0; foreach (var e in er) sum += e;
        for (int g = 0; g < st.Count; g++) { double w = 0, wa = 0; var c = new double[4]; for (int i = st[g]; i < en[g]; i++) { int o = ord[i]; box[o] = (byte)g; double a = (cols[o] >> 24), q = cnt[o] * (a + .01); for (int d = 0; d < 3; d++) c[d] += (cols[o] >> (8 * d) & 255) * q; c[3] += a * cnt[o]; w += q; wa += cnt[o]; } for (int d = 0; d < 3; d++) pal[g * 4 + d] = Byte8(c[d] / w); pal[g * 4 + 3] = Byte8(c[3] / wa); }
        idx = new byte[n]; for (int i = 0; i < n; i++) idx[i] = box[at[i]]; return Math.Sqrt(sum / n / 4);
    }

    static float[] V3(Tag t, string k) { string s; return t.A.TryGetValue(k, out s) ? Pad(Fs(s), 3, 0) : new float[3]; }
    static float[] Pad(float[] f, int n, float v) { var r = Enumerable.Repeat(v, n).ToArray(); Array.Copy(f, r, Math.Min(n, f.Length)); return r; }

    void Segments()
    {
        var list = files.Keys.Where(k => k.StartsWith("segments/") && k.EndsWith(".xml.gz")).OrderBy(k => k).ToList();
        var index = new StringBuilder();
        for (int i = 0; i < list.Count; i++)
        {
            string name = list[i].Substring(9, list[i].Length - 16);
            if (i % 5 == 0) report(12 + i * 68 / list.Count, "Converting levels (" + i + " of " + list.Count + ")");
            try { Segment(name); index.AppendFormat(CultureInfo.InvariantCulture, "{0} {1} {2}\n", name, new FileInfo(Out("seg/" + name + ".seg")).Length, segLen); } catch (Exception e) { Warn("Level part " + name + ": " + e.Message); }
        }
        File.WriteAllText(Out("segs.txt"), index.ToString());
    }

    float segLen;
    void Segment(string name)
    {
        var tags = Parse(Encoding.UTF8.GetString(Gunzip(Read("segments/" + name + ".xml.gz"))));
        foreach (var t in tags) Apply(t);
        var size = Pad(Fs(tags.First(t => t.Name == "segment").A["size"]), 3, 0);
        segLen = size[2];
        var raw = Read("segments/" + name + ".mesh"); var m = Zlib(raw, 0, raw.Length);
        int nv = BitConverter.ToInt32(m, 0), nt = BitConverter.ToInt32(m, 4 + nv * 24), io = 8 + nv * 24;
        if (nv > 65535) throw new InvalidDataException("too many points");
        var boxes = tags.Where(t => t.Name == "box").ToList();
        var obs = tags.Where(t => t.Name == "obstacle").OrderByDescending(t => V3(t, "pos")[2] + (t.A["type"].StartsWith("elevator") ? 3 : 0)).ToList(); // towers come before the crystals standing on them
        var decals = tags.Where(t => t.Name == "decal").ToList();
        var pows = tags.Where(t => t.Name == "powerup").ToList();
        var strings = new MemoryStream();
        Action<string> str = s => { var b = Encoding.UTF8.GetBytes(s); strings.Write(b, 0, b.Length); strings.WriteByte(0); };

        // Order triangles front to back in 4 unit slices so the PSP can skip the ones behind the camera or in the fog
        const int slices = 16; float slice = Math.Max(4f, size[2] / slices);
        var bucket = new List<int>[slices]; for (int i = 0; i < slices; i++) bucket[i] = new List<int>();
        for (int i = 0; i < nt; i++)
        {
            float zmax = -1e9f;
            for (int k = 0; k < 3; k++) zmax = Math.Max(zmax, BitConverter.ToSingle(m, 4 + BitConverter.ToInt32(m, io + i * 12 + k * 4) * 24 + 8));
            bucket[Math.Max(0, Math.Min(slices - 1, (int)(-zmax / slice)))].Add(i);
        }
        using (var f = new BinaryWriter(File.Create(Out("seg/" + name + ".seg"))))
        {
            f.Write(Encoding.ASCII.GetBytes("SEG1"));
            foreach (var v in size) f.Write(v);
            f.Write(slice);
            f.Write(nv); f.Write(nt * 3); f.Write(boxes.Count); f.Write(obs.Count); f.Write(decals.Count); f.Write(pows.Count);
            long strAt = f.BaseStream.Position; f.Write(0); f.Write(0); // string size, padding
            f.Write(new byte[16]);                                        // 64 byte header, keeps vertices aligned
            for (int i = 0; i < nv; i++)
            {
                int p = 4 + i * 24;
                f.Write(U16(BitConverter.ToSingle(m, p + 12))); f.Write(U16(BitConverter.ToSingle(m, p + 16)));
                int a = m[p + 23]; for (int k = 0; k < 3; k++) f.Write((byte)(m[p + 20 + k] * a / 255)); f.Write((byte)255);
                for (int k = 0; k < 3; k++) f.Write((short)Math.Max(-32768, Math.Min(32767, Math.Round(BitConverter.ToSingle(m, p + k * 4) * 512))));
                f.Write((short)0);
            }
            foreach (var b in bucket) f.Write((uint)(b.Count * 3));
            foreach (var b in bucket) foreach (int i in b) for (int k = 0; k < 3; k++) f.Write((ushort)BitConverter.ToInt32(m, io + i * 12 + k * 4));
            if ((nt * 3) % 2 == 1) f.Write((ushort)0);
            foreach (var t in boxes) { foreach (var v in V3(t, "pos")) f.Write(v); foreach (var v in V3(t, "size")) f.Write(v); }
            foreach (var t in obs)
            {
                foreach (var v in V3(t, "pos")) f.Write(v); foreach (var v in V3(t, "rot")) f.Write(v);
                f.Write((uint)strings.Position);
                var ps = t.A.Where(kv => kv.Key.StartsWith("param") && kv.Value.Contains("=")).ToList();
                f.Write((uint)ps.Count);
                str(t.A["type"]);
                foreach (var kv in ps) { int e = kv.Value.IndexOf('='); str(kv.Value.Substring(0, e).Trim()); str(kv.Value.Substring(e + 1).Trim()); }
            }
            foreach (var t in decals)
            {
                foreach (var v in V3(t, "pos")) f.Write(v); foreach (var v in V3(t, "rot")) f.Write(v);
                foreach (var v in t.A.ContainsKey("size") ? Pad(Fs(t.A["size"]), 2, 1) : new[] { 1f, 1f }) f.Write(v);
                foreach (var v in t.A.ContainsKey("color") ? Pad(Fs(t.A["color"]), 4, 1) : new[] { 1f, 1f, 1f, 1f }) f.Write(v);
                f.Write(t.A.ContainsKey("tile") ? (int)F(t.A["tile"]) : 0);
                f.Write(t.A.ContainsKey("blend") ? F(t.A["blend"]) : 1f);
            }
            string[] kinds = { "ballfrenzy", "nitroballs", "slowmotion", "multiball", "balls" };
            foreach (var t in pows) { foreach (var v in V3(t, "pos")) f.Write(v); f.Write(Math.Max(0, Array.IndexOf(kinds, t.A["type"]))); }
            f.Write(strings.ToArray());
            f.BaseStream.Position = strAt; f.Write((int)strings.Length);
        }
    }
    static ushort U16(float v) { return (ushort)Math.Max(0, Math.Min(65535, Math.Round(v * 32768))); }

    void Sounds()
    {
        var list = files.Keys.Where(k => k.EndsWith(".ogg")).ToList();
        for (int i = 0; i < list.Count; i++)
        {
            if (i % 4 == 0) report(80 + i * 19 / list.Count, "Copying music and sounds");
            string rel = list[i].StartsWith("music/") || list[i].StartsWith("snd/") ? list[i] : "snd/" + list[i];
            File.WriteAllBytes(Out(rel), Read(list[i]));
        }
    }
}

class Window : Form
{
    readonly TextBox apk = new TextBox(), dir = new TextBox();
    readonly Button go = new Button();
    readonly ProgressBar bar = new ProgressBar();
    readonly Label status = new Label();

    public Window()
    {
        Text = "Smash Hit to PSP"; ClientSize = new Size(540, 268); Font = new Font("Segoe UI", 10);
        FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen; AllowDrop = true;
        AutoScaleMode = AutoScaleMode.Dpi;
        Row("Your Smash Hit 1.0.0 APK", apk, 14, delegate
        {
            using (var d = new OpenFileDialog { Filter = "Android app (*.apk)|*.apk" }) if (d.ShowDialog() == DialogResult.OK) apk.Text = d.FileName;
        });
        Row("Where to put the PSP folder (a memory stick drive or any folder)", dir, 80, delegate
        {
            using (var d = new FolderBrowserDialog()) if (d.ShowDialog() == DialogResult.OK) dir.Text = d.SelectedPath;
        });
        dir.Text = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "SmashHitPSP");
        go.Text = "Convert"; go.SetBounds(14, 150, 512, 36); go.Click += delegate { Start(); };
        bar.SetBounds(14, 196, 512, 16); status.SetBounds(14, 220, 512, 42);
        status.Text = "Pick your APK, then press Convert.";
        Controls.AddRange(new Control[] { go, bar, status });
        DragEnter += (s, e) => { if (e.Data.GetDataPresent(DataFormats.FileDrop)) e.Effect = DragDropEffects.Copy; };
        DragDrop += (s, e) => { apk.Text = ((string[])e.Data.GetData(DataFormats.FileDrop))[0]; };
    }
    void Row(string text, TextBox box, int y, EventHandler browse)
    {
        var l = new Label { Text = text }; l.SetBounds(14, y, 512, 22);
        box.SetBounds(14, y + 24, 414, 26);
        var b = new Button { Text = "Browse" }; b.SetBounds(436, y + 23, 90, 28); b.Click += browse;
        Controls.AddRange(new Control[] { l, box, b });
    }
    void Start()
    {
        if (!File.Exists(apk.Text)) { status.Text = "That APK file doesn't exist. Press Browse and pick it."; return; }
        if (dir.Text.Trim() == "") { status.Text = "Choose where to put the PSP folder."; return; }
        go.Enabled = false; string a = apk.Text, d = dir.Text;
        new Thread(() =>
        {
            string end; int pct = 0;
            try
            {
                var c = new Converter((p, s) => BeginInvoke((Action)(() => { bar.Value = p; status.Text = s; })));
                c.Run(a, d); pct = 100;
                end = "Done. Copy the PSP folder onto your memory stick." + (c.Warnings > 0 ? " " + c.Warnings + " items were skipped: " + c.Log.ToString().Split('\n')[0].Trim() : "");
            }
            catch (Exception e) { end = "Stopped: " + e.Message; }
            BeginInvoke((Action)(() => { bar.Value = pct; status.Text = end; go.Enabled = true; }));
        }) { IsBackground = true }.Start();
    }
}

static class Program
{
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();

    [STAThread]
    static int Main(string[] a)
    {
        if (a.Length >= 2) // SmashHitPSP.exe game.apk outputFolder [folder for PNG copies]
        {
            var log = new StringBuilder(); int code = 0;
            try
            {
                var c = new Converter((p, s) => { }); if (a.Length > 2) c.PngDir = a[2];
                c.Run(a[0], a[1]); log.AppendLine("Done, " + c.Warnings + " skipped").Append(c.Log);
            }
            catch (Exception e) { log.AppendLine(e.ToString()); code = 1; }
            Directory.CreateDirectory(a[1]); File.WriteAllText(Path.Combine(a[1], "convert-log.txt"), log.ToString());
            return code;
        }
        SetProcessDPIAware(); Application.EnableVisualStyles();
        Application.Run(new Window());
        return 0;
    }
}
