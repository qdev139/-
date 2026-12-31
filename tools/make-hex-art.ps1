# Paints the hexagon controls of the menu (switches, sliders, handles, row backs, the play hexagon) into resources\.
# Everything is computed pixel by pixel from distances to the shapes: no picture of anyone else is used.
#   powershell -ExecutionPolicy Bypass -File tools\make-hex-art.ps1
param([string]$To = (Join-Path $PSScriptRoot "..\resources"))

Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public struct Px {
    public double r, g, b, a;   // premultiplied
    public Px(double R, double G, double B, double A) { r = R / 255.0 * A; g = G / 255.0 * A; b = B / 255.0 * A; a = A; }
}

public class HexArt {
    readonly int W, H;
    readonly Px[] px;
    public HexArt(int w, int h) { W = w; H = h; px = new Px[w * h]; }

    static double Clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
    static double Smooth(double a, double b, double x) { double t = Clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
    static Px Mix(Px a, Px b, double t) {
        Px o = new Px();
        o.r = a.r + (b.r - a.r) * t; o.g = a.g + (b.g - a.g) * t; o.b = a.b + (b.b - a.b) * t; o.a = a.a + (b.a - a.a) * t;
        return o;
    }
    static Px Times(Px a, double k) { a.r *= k; a.g *= k; a.b *= k; a.a *= k; return a; }
    static Px Over(Px under, Px top) {
        double k = 1 - top.a;
        top.r += under.r * k; top.g += under.g * k; top.b += under.b * k; top.a += under.a * k;
        return top;
    }

    // the distance to a polygon (below 0 inside)
    static double Dist(double x, double y, double[] p) {
        int n = p.Length / 2;
        double best = 1e18; bool inside = false;
        for (int i = 0, j = n - 1; i < n; j = i++) {
            double ax = p[j * 2], ay = p[j * 2 + 1], bx = p[i * 2], by = p[i * 2 + 1];
            double ex = bx - ax, ey = by - ay, wx = x - ax, wy = y - ay;
            double t = Clamp((wx * ex + wy * ey) / (ex * ex + ey * ey), 0, 1);
            double dx = wx - ex * t, dy = wy - ey * t;
            best = Math.Min(best, dx * dx + dy * dy);
            if ((ay > y) != (by > y) && x < (bx - ax) * (y - ay) / (by - ay) + ax) inside = !inside;
        }
        return inside ? -Math.Sqrt(best) : Math.Sqrt(best);
    }

    // a hexagon with a point at the top; `apothem` = the middle to a flat side
    static double[] Hex(double cx, double cy, double apothem, bool sideways) {
        double[] p = new double[12];
        double r = apothem / Math.Cos(Math.PI / 6);
        for (int i = 0; i < 6; ++i) {
            double a = Math.PI / 3 * i + (sideways ? 0 : Math.PI / 6);
            p[i * 2] = cx + Math.Cos(a) * r; p[i * 2 + 1] = cy + Math.Sin(a) * r;
        }
        return p;
    }
    // a bar w x h whose two ends come to a point
    static double[] Bar(double cx, double cy, double w, double h) {
        double tip = h * 0.5 / Math.Tan(Math.PI / 3);
        return new double[] { cx - w / 2, cy, cx - w / 2 + tip, cy - h / 2, cx + w / 2 - tip, cy - h / 2, cx + w / 2, cy, cx + w / 2 - tip, cy + h / 2, cx - w / 2 + tip, cy + h / 2 };
    }

    delegate Px Shade(double x, double y, double d);
    void Fill(double[] shape, double round, Shade shade) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                double d = Dist(x + 0.5, y + 0.5, shape) - round;
                double cover = Clamp(0.5 - d, 0, 1);
                if (cover <= 0) continue;
                px[y * W + x] = Over(px[y * W + x], Times(shade(x + 0.5, y + 0.5, d), cover));
            }
    }
    void Glow(double[] shape, double round, Px color, double reach, double strength) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                double d = Math.Max(0, Dist(x + 0.5, y + 0.5, shape) - round);
                double edge = Math.Min(Math.Min(x + 0.5, W - x - 0.5), Math.Min(y + 0.5, H - y - 0.5));
                double k = Math.Exp(-d / reach) * strength * Smooth(0, 6, edge);
                if (k > 0.003) px[y * W + x] = Over(px[y * W + x], Times(color, k));
            }
    }
    // the outline: `line` pixels wide, just inside the shape
    static Px Edge(Px body, Px color, double d, double line) {
        return Over(body, Times(color, 1 - Smooth(line - 0.6, line + 0.8, Math.Abs(d + line * 0.4))));
    }

    static readonly Px MAGENTA = new Px(255, 48, 178, 1), PURPLE = new Px(122, 44, 255, 1), PINK = new Px(255, 176, 234, 1), WHITE = new Px(255, 255, 255, 1);

    // the hexagon knob with the small hexagon in it
    void Knob(double cx, double cy, double apothem, bool sideways, Px top, Px bottom, Px mark, double shadow) {
        double[] h = Hex(cx, cy, apothem - 2, sideways);
        Glow(Hex(cx, cy + 1.5, apothem - 2, sideways), 2, new Px(20, 0, 30, 1), 3.0, shadow);
        Fill(h, 2, delegate(double x, double y, double d) { return Mix(top, bottom, Smooth(cy - apothem, cy + apothem, y)); });
        double[] ring = Hex(cx, cy, apothem * 0.42, sideways);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                double d = Math.Abs(Dist(x + 0.5, y + 0.5, ring)) - 1.1;
                double k = Clamp(0.5 - d, 0, 1);
                if (k > 0) px[y * W + x] = Over(px[y * W + x], Times(mark, k));
            }
    }

    public static HexArt Toggle(bool on) {
        HexArt c = new HexArt(128, 64);
        double[] bar = Bar(64, 32, 88 - 4, 42 - 4);
        if (on) c.Glow(bar, 2, new Px(255, 58, 190, 1), 6.5, 0.62);
        else c.Glow(bar, 2, new Px(0, 0, 0, 1), 4, 0.30);
        c.Fill(bar, 2, delegate(double x, double y, double d) {
            if (on) {
                Px body = Mix(PURPLE, MAGENTA, Smooth(20, 88, x));
                body = Over(body, Times(WHITE, 0.26 * (1 - Smooth(11, 27, y))));
                return Edge(body, PINK, d, 2.0);
            }
            Px glass = Mix(new Px(44, 24, 64, 0.94), new Px(22, 10, 34, 0.94), Smooth(11, 53, y));
            return Edge(glass, new Px(150, 104, 190, 0.85), d, 1.8);
        });
        double at = 64 + (on ? 1 : -1) * 21.5;
        if (on) c.Knob(at, 32, 15.5, true, WHITE, new Px(255, 214, 242, 1), new Px(255, 70, 190, 1), 0.35);
        else c.Knob(at, 32, 15.5, true, new Px(190, 164, 216, 1), new Px(142, 114, 172, 1), new Px(70, 44, 96, 1), 0.35);
        return c;
    }

    public static HexArt Track() {
        HexArt c = new HexArt(96, 32);
        c.Fill(Bar(48, 16, 88, 8), 0.5, delegate(double x, double y, double d) {
            return Edge(new Px(48, 26, 70, 0.92), new Px(158, 108, 196, 0.6), d, 1.0);
        });
        return c;
    }
    public static HexArt Bar() {
        HexArt c = new HexArt(96, 32);
        double[] bar = Bar(48, 16, 88, 8);
        c.Glow(bar, 0.5, new Px(255, 58, 190, 1), 3.6, 0.42);
        c.Fill(bar, 0.5, delegate(double x, double y, double d) {
            Px body = Mix(PURPLE, MAGENTA, Smooth(14, 82, x));
            return Over(body, Times(WHITE, 0.45 * (1 - Smooth(12, 16.5, y))));
        });
        return c;
    }
    public static HexArt Handle() {
        HexArt c = new HexArt(96, 96);
        c.Glow(Hex(48, 48, 23, false), 0, new Px(255, 58, 190, 1), 8, 0.62);
        c.Knob(48, 48, 23, false, WHITE, new Px(255, 218, 243, 1), new Px(255, 70, 190, 1), 0.2);
        return c;
    }
    public static HexArt Row() {
        HexArt c = new HexArt(96, 96);
        double[] p = { 15, 1.5, 94.5, 1.5, 94.5, 81, 81, 94.5, 1.5, 94.5, 1.5, 15 };
        c.Fill(p, 0.5, delegate(double x, double y, double d) { return new Px(14, 4, 22, 1); });
        return c;
    }
    public static HexArt Play() {
        HexArt c = new HexArt(192, 192);
        double[] hex = Hex(96, 96, 60, false);
        c.Glow(hex, 4, new Px(255, 58, 190, 1), 9, 0.6);
        c.Fill(hex, 4, delegate(double x, double y, double d) {
            Px body = Mix(MAGENTA, PURPLE, Smooth(34, 170, y * 0.8 + x * 0.2));
            body = Over(body, Times(WHITE, 0.30 * (1 - Smooth(24, 96, y))));
            return Edge(body, new Px(255, 206, 243, 1), d, 3.2);
        });
        double[] inner = Hex(96, 96, 49, false);
        for (int y = 0; y < 192; ++y)
            for (int x = 0; x < 192; ++x) {
                double k = Clamp(0.5 - (Math.Abs(Dist(x + 0.5, y + 0.5, inner)) - 0.8), 0, 1) * 0.45;
                if (k > 0) c.px[y * 192 + x] = Over(c.px[y * 192 + x], Times(WHITE, k));
            }
        double[] tri = { 78, 66, 78, 126, 128, 96 };
        c.Glow(tri, 5, new Px(70, 0, 90, 1), 5, 0.4);
        c.Fill(tri, 5, delegate(double x, double y, double d) { return Mix(WHITE, new Px(255, 214, 242, 1), Smooth(60, 132, y)); });
        return c;
    }

    public void Save(string path) {
        byte[] raw = new byte[W * H * 4];
        for (int i = 0; i < px.Length; ++i) {
            double a = Clamp(px[i].a, 0, 1), k = a > 1e-5 ? 255 / a : 0;
            raw[i * 4] = (byte)Clamp(px[i].b * k + 0.5, 0, 255);
            raw[i * 4 + 1] = (byte)Clamp(px[i].g * k + 0.5, 0, 255);
            raw[i * 4 + 2] = (byte)Clamp(px[i].r * k + 0.5, 0, 255);
            raw[i * 4 + 3] = (byte)(a * 255 + 0.5);
        }
        using (Bitmap b = new Bitmap(W, H, PixelFormat.Format32bppArgb)) {
            BitmapData data = b.LockBits(new Rectangle(0, 0, W, H), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
            Marshal.Copy(raw, 0, data.Scan0, raw.Length);
            b.UnlockBits(data);
            b.Save(path, ImageFormat.Png);
        }
    }
}
'@

$to = (Resolve-Path $To).Path
[HexArt]::Toggle($true).Save("$to\fxart-toggle-on.png")
[HexArt]::Toggle($false).Save("$to\fxart-toggle-off.png")
[HexArt]::Track().Save("$to\fxart-slider-track.png")
[HexArt]::Bar().Save("$to\fxart-slider-fill.png")
[HexArt]::Handle().Save("$to\fxart-slider-knob.png")
[HexArt]::Row().Save("$to\fxart-row-back.png")
[HexArt]::Play().Save("$to\fxart-play-disc.png")
"painted 7 pictures into $to"
