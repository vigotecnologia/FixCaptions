# Gera res\app.ico (16, 20, 24, 32, 40, 48, 64 e 256 px) com o desenho do FixCaptions:
# uma janela com barra de título e os três botões GNOME (cinza, cinza, vermelho).
# Nos tamanhos pequenos (< 32 px) desenha só as três bolinhas, para ficar legível.
param([string]$Out = (Join-Path $PSScriptRoot "..\res\app.ico"))

Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @"
using System; using System.IO; using System.Drawing; using System.Drawing.Drawing2D; using System.Drawing.Imaging;
using System.Collections.Generic;

public static class IconMaker {
    static readonly Color Gray      = Color.FromArgb(0xC8, 0xC6, 0xC2);
    static readonly Color GrayEdge  = Color.FromArgb(0x9A, 0x99, 0x96);
    static readonly Color Glyph     = Color.FromArgb(0x3D, 0x3D, 0x3D);
    static readonly Color Red       = Color.FromArgb(0xD9, 0x5C, 0x5C);
    static readonly Color RedEdge   = Color.FromArgb(0xB0, 0x45, 0x45);
    static readonly Color Body      = Color.FromArgb(0xFA, 0xFA, 0xFA);
    static readonly Color Header    = Color.FromArgb(0xEB, 0xEA, 0xE8);
    static readonly Color Frame     = Color.FromArgb(0x7A, 0x79, 0x76);

    static GraphicsPath Rounded(RectangleF r, float rad) {
        var p = new GraphicsPath(); float d = rad * 2;
        p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
        p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90); p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
        p.CloseFigure(); return p;
    }

    // Bolinha com contorno 3D discreto e o glifo (0 = minimizar, 1 = maximizar, 2 = fechar)
    static void Button(Graphics g, float cx, float cy, float d, int kind, bool glyph) {
        bool close = kind == 2;
        Color fill = close ? Red : Gray, edge = close ? RedEdge : GrayEdge;
        var rc = new RectangleF(cx - d / 2, cy - d / 2, d, d);
        using (var b = new SolidBrush(fill)) g.FillEllipse(b, rc);
        float w = Math.Max(1f, d / 14f);
        using (var lg = new LinearGradientBrush(new PointF(0, rc.Top - 1), new PointF(0, rc.Bottom + 1),
                   Mix(fill, Color.White, 0.45f), edge))
        using (var pen = new Pen(lg, w))
            g.DrawEllipse(pen, rc.X + w / 2, rc.Y + w / 2, rc.Width - w, rc.Height - w);
        if (!glyph) return;
        float u = d / 20f;               // grade de 16 px dentro de um círculo de 20 px (libadwaita)
        float ox = cx - 8 * u, oy = cy - 8 * u;
        using (var br = new SolidBrush(close ? Color.White : Glyph)) {
            if (kind == 0) g.FillRectangle(br, ox + 4 * u, oy + 10 * u, 8 * u, 2 * u);
            else if (kind == 1) {
                var p = new GraphicsPath(FillMode.Alternate);
                p.AddRectangle(new RectangleF(ox + 4 * u, oy + 4 * u, 8 * u, 8 * u));
                p.AddRectangle(new RectangleF(ox + 6 * u, oy + 6 * u, 4 * u, 4 * u));
                g.FillPath(br, p);
            } else {
                using (var pen = new Pen(close ? Color.White : Glyph, 1.6f * u)) {
                    pen.StartCap = pen.EndCap = LineCap.Round;
                    g.DrawLine(pen, ox + 5 * u, oy + 5 * u, ox + 11 * u, oy + 11 * u);
                    g.DrawLine(pen, ox + 11 * u, oy + 5 * u, ox + 5 * u, oy + 11 * u);
                }
            }
        }
    }

    static Color Mix(Color a, Color b, float k) {
        return Color.FromArgb(255, (int)(a.R + (b.R - a.R) * k), (int)(a.G + (b.G - a.G) * k), (int)(a.B + (b.B - a.B) * k));
    }

    public static Bitmap Render(int s) {
        var bmp = new Bitmap(s, s, PixelFormat.Format32bppArgb);
        using (var g = Graphics.FromImage(bmp)) {
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.Clear(Color.Transparent);
            if (s < 32) {
                // Só as três bolinhas, ocupando a largura toda
                float d = s * 0.30f, gap = (s - 3 * d) / 2f;
                float cy = s / 2f;
                for (int i = 0; i < 3; i++)
                    Button(g, d / 2 + i * (d + gap), cy, d, i, false);
            } else {
                // Janela com barra de título e os três botões
                float m = s * 0.06f;
                var win = new RectangleF(m, s * 0.12f, s - 2 * m, s * 0.76f);
                float rad = s * 0.10f;
                using (var p = Rounded(win, rad)) {
                    using (var b = new SolidBrush(Body)) g.FillPath(b, p);
                    var hdr = new RectangleF(win.X, win.Y, win.Width, win.Height * 0.36f);
                    g.SetClip(p);
                    using (var b = new SolidBrush(Header)) g.FillRectangle(b, hdr);
                    using (var pen = new Pen(Color.FromArgb(0xD5, 0xD3, 0xCF), Math.Max(1f, s / 64f)))
                        g.DrawLine(pen, hdr.Left, hdr.Bottom, hdr.Right, hdr.Bottom);
                    g.ResetClip();
                    using (var pen = new Pen(Frame, Math.Max(1f, s / 40f))) g.DrawPath(pen, p);
                    float d = hdr.Height * 0.62f, pitch = d * 1.32f;
                    float cy = hdr.Y + hdr.Height / 2f;
                    float right = win.Right - hdr.Height * 0.30f - d / 2;
                    for (int i = 0; i < 3; i++)
                        Button(g, right - (2 - i) * pitch, cy, d, i, s >= 48);
                    // linhas de "texto" no corpo da janela
                    using (var b = new SolidBrush(Color.FromArgb(0xD8, 0xD6, 0xD2))) {
                        float lx = win.X + win.Width * 0.12f, lw = win.Width * 0.76f, lh = Math.Max(1f, s * 0.045f);
                        float y0 = hdr.Bottom + win.Height * 0.16f;
                        for (int i = 0; i < 3; i++)
                            g.FillRectangle(b, lx, y0 + i * lh * 2.6f, lw * (i == 2 ? 0.6f : 1f), lh);
                    }
                }
            }
        }
        return bmp;
    }

    // Entrada BMP 32 bpp (com máscara AND) para tamanhos até 64; PNG para 256.
    static byte[] Entry(Bitmap b) {
        int s = b.Width;
        if (s >= 256) { using (var ms = new MemoryStream()) { b.Save(ms, ImageFormat.Png); return ms.ToArray(); } }
        using (var ms = new MemoryStream()) using (var w = new BinaryWriter(ms)) {
            int maskStride = ((s + 31) / 32) * 4;
            w.Write(40); w.Write(s); w.Write(s * 2); w.Write((short)1); w.Write((short)32);
            w.Write(0); w.Write(s * s * 4 + maskStride * s); w.Write(0); w.Write(0); w.Write(0); w.Write(0);
            for (int y = s - 1; y >= 0; y--) for (int x = 0; x < s; x++) {
                var c = b.GetPixel(x, y); w.Write(c.B); w.Write(c.G); w.Write(c.R); w.Write(c.A);
            }
            w.Write(new byte[maskStride * s]);
            return ms.ToArray();
        }
    }

    public static void Save(string path, int[] sizes) {
        var data = new List<byte[]>();
        foreach (var s in sizes) using (var b = Render(s)) data.Add(Entry(b));
        using (var fs = File.Create(path)) using (var w = new BinaryWriter(fs)) {
            w.Write((short)0); w.Write((short)1); w.Write((short)sizes.Length);
            int offset = 6 + 16 * sizes.Length;
            for (int i = 0; i < sizes.Length; i++) {
                int s = sizes[i];
                w.Write((byte)(s >= 256 ? 0 : s)); w.Write((byte)(s >= 256 ? 0 : s));
                w.Write((byte)0); w.Write((byte)0); w.Write((short)1); w.Write((short)32);
                w.Write(data[i].Length); w.Write(offset); offset += data[i].Length;
            }
            foreach (var d in data) w.Write(d);
        }
    }

    public static void Preview(string path, int[] sizes) {
        int W = 0; foreach (var s in sizes) W += s + 8;
        using (var bmp = new Bitmap(W, 264)) using (var g = Graphics.FromImage(bmp)) {
            g.Clear(Color.FromArgb(0x20, 0x20, 0x20));
            int x = 4; foreach (var s in sizes) { using (var b = Render(s)) g.DrawImage(b, x, 4, s, s); x += s + 8; }
            bmp.Save(path, ImageFormat.Png);
        }
    }
}
"@

$dir = Split-Path $Out
if (-not (Test-Path $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
$sizes = [int[]](16, 20, 24, 32, 40, 48, 64, 256)
[IconMaker]::Save((Resolve-Path $dir).Path + "\" + (Split-Path $Out -Leaf), $sizes)
"Gerado: $Out"
