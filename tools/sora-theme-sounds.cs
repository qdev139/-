// THE SOUNDS AND SONGS OF THE THEMES (v1.0.9): calculated with the synthesizer of sora-synth.cs, no samples of anyone else. C# 5.
//   Pick(name)  a theme is chosen: two to four seconds that sound like the place (a whale, a collapsing star, temple bells ...)
//   Move(name)  the page changes in that theme: about a second, quiet
//   Afterflow() / NightStar()  the menu music of these two themes
using System;

public static class ThemeSounds {
    const int SR = Bus.SR;
    public static readonly string[] Names = { "hex", "ink", "city", "wind", "shrine", "starfall", "forest", "petal", "snow", "firework", "heart", "rain", "plain",
        "night", "aurora", "cyber", "neon", "glass", "space", "dream", "flower", "pastel", "film", "camera", "hole", "galaxy", "whale", "code", "fire", "cube",
        "bells", "choir", "china", "prism", "thunder", "eternity", "memoria", "demon", "flow", "metal", "candy" };

    // ------------------------------------------------------------------------------------------------ more instruments
    // a voice whose pitch follows `hz` (u = 0..1), with overtones that fall off by `soft`
    static void Voice(Bus b, double at, double len, Func<double, double> hz, double vol, double attack, double release, int over, double soft, double pan0, double pan1) {
        int s = (int)(at * SR), n = (int)(len * SR); double ph = 0;
        for (int i = 0; i < n; ++i) {
            double t = (double)i / SR, u = t / len; ph += 2 * Math.PI * hz(u) / SR;
            double e = Math.Min(1, t / attack) * Math.Min(1, (len - t) / release); e = e * e * (3 - 2 * e);
            double v = 0; for (int k = 1; k <= over; ++k) v += Math.Sin(ph * k) / Math.Pow(k, soft);
            b.Put(s + i, v * vol * e, pan0 + (pan1 - pan0) * u);
        }
    }
    static double Mix(double a, double b, double t) { t = Bus.Clamp(t, 0, 1); t = t * t * (3 - 2 * t); return a + (b - a) * t; }
    // a cast bell: partials that do not fit together
    static void Bell(Bus b, double at, double midi, double vol, double ring, double pan) {
        double[] r = { 0.5, 1, 1.19, 1.5, 2, 2.51, 2.66, 3.01, 4.1 }, v = { .55, 1, .75, .35, .8, .3, .28, .22, .15 }, d = { 1.5, 1, .8, .7, .55, .35, .3, .25, .16 };
        double f = Bus.Hz(midi); int s = (int)(at * SR), n = (int)(ring * 4 * SR);
        for (int i = 0; i < n && s + i < b.N; ++i) {
            double t = (double)i / SR, x = 0;
            for (int k = 0; k < r.Length; ++k) x += v[k] * Math.Sin(2 * Math.PI * f * r[k] * t + k) * Math.Exp(-t / (ring * d[k]));
            b.Put(s + i, x * vol * 0.3 * Math.Min(1, t / 0.002), pan + 0.15 * Math.Sin(t * 5));
        }
    }
    // people singing "ah" (saws through three narrow bands)
    static void Choir(Bus b, double at, double len, double midi, double vol, double attack, double release, int seed) {
        var rnd = new Random(seed); int s = (int)(at * SR), n = (int)(len * SR);
        for (int voice = 0; voice < 4; ++voice) {
            var a = new Bus.Filter(); var c = new Bus.Filter(); var d = new Bus.Filter(); var low = new Bus.Filter();
            a.Set(700 + 40 * voice, 6); c.Set(1120 + 50 * voice, 7); d.Set(2650, 8); low.Set(420, 0.7);
            double p = rnd.NextDouble(), off = (voice - 1.5) * 0.07, w = rnd.NextDouble() * 6, pan = (voice - 1.5) * 0.5;
            for (int i = 0; i < n; ++i) {
                double t = (double)i / SR; p += Bus.Hz(midi + off + 0.12 * Math.Sin(2 * Math.PI * (4.6 + 0.3 * voice) * t + w)) / SR; p -= Math.Floor(p);
                double x = 2 * p - 1; a.Run(x); c.Run(x); d.Run(x); low.Run(x);
                double e = Math.Min(1, t / attack) * Math.Min(1, (len - t) / release); e = e * e * (3 - 2 * e);
                b.Put(s + i, (a.Band * 0.5 + c.Band * 0.32 + d.Band * 0.12 + low.Low * 0.35) * vol * e * 0.5, pan);
            }
        }
    }
    // small dry cracks: fire, ice, an old film
    static void Crackle(Bus b, double at, double len, double perSecond, double hz, double vol, int seed) {
        var r = new Random(seed); int k = (int)(len * perSecond);
        for (int i = 0; i < k; ++i) { double h = hz * (0.5 + r.NextDouble()); b.Air(at + r.NextDouble() * len, 0.02, h, h * 0.8, 1.4, vol * Math.Pow(r.NextDouble(), 2) * 1.6, 0.0005, 0.004, r.NextDouble() * 1.6 - 0.8, 0, seed + i); }
    }
    static void Drops(Bus b, double at, double len, int count, double vol, int seed) {
        var r = new Random(seed);
        for (int i = 0; i < count; ++i) { double f = 900 + 1900 * r.NextDouble(); b.Sweep(at + r.NextDouble() * len, 0.06, f, f * 1.7, 0.7, vol * (0.3 + 0.7 * r.NextDouble()), 0.001, 0.014); }
    }
    static void Run(Bus b, double at, double step, int[] notes, double vol, double ring, double hard) {
        for (int i = 0; i < notes.Length; ++i) b.Glass(at + i * step, notes[i], vol, Math.Sin(i * 1.9) * 0.6, ring, hard);
    }
    static Bus Wet(Bus b, double amount, double seconds, double size) { return b.Add(b.Room(seconds, 0.45, size), amount); }
    // broken digital blocks
    static void Bits(Bus b, double at, double len, double vol, int seed) {
        var r = new Random(seed); double t = at;
        while (t < at + len) {
            double l = 0.018 + 0.05 * r.NextDouble(), f = 60 * Math.Pow(2, r.Next(0, 6)) * (1 + r.Next(0, 3) * 0.5); int s = (int)(t * SR), n = (int)(l * SR); double pan = r.NextDouble() * 1.4 - 0.7; bool noise = r.Next(3) == 0;
            double held = 0; for (int i = 0; i < n; ++i) { if (i % 11 == 0) held = noise ? r.NextDouble() * 2 - 1 : (i * f / SR % 1 < 0.5 ? 1 : -1); b.Put(s + i, held * vol, pan); }
            t += l + (r.Next(4) == 0 ? 0.05 * r.NextDouble() : 0);
        }
    }

    // ------------------------------------------------------------------------------------------------ a theme is chosen
    public static Bus Pick(string name) {
        Bus b;
        switch (name) {
            case "whale": // two long calls under water, the second answers from far away; bubbles, a deep swell
                b = new Bus(4.6, false);
                Voice(b, 0.10, 2.1, delegate(double u) { return u < 0.55 ? Mix(150, 520, u / 0.55) + 9 * Math.Sin(u * 60) : Mix(520, 235, (u - 0.55) / 0.45) + 14 * Math.Sin(u * 74); }, 0.36, 0.35, 0.7, 5, 1.5, -0.5, 0.4);
                Voice(b, 0.12, 2.0, delegate(double u) { return 1.504 * (u < 0.5 ? Mix(150, 500, u / 0.5) : Mix(500, 240, (u - 0.5) / 0.5)); }, 0.07, 0.4, 0.8, 3, 1.6, 0.5, -0.4);
                Voice(b, 2.05, 1.9, delegate(double u) { return u < 0.3 ? Mix(300, 640, u / 0.3) : Mix(640, 190, (u - 0.3) / 0.7) + 10 * Math.Sin(u * 66); }, 0.17, 0.3, 0.8, 4, 1.6, 0.7, 0.2);
                b.Air(0, 4.2, 130, 300, 0.8, 0.9, 1.4, 1.2, -0.4, 0.4, 3); b.Sweep(0, 2.6, 58, 40, 0.8, 0.35, 0.5, 1.2);
                Drops(b, 0.4, 2.6, 16, 0.045, 9);
                b.Tone(delegate { return 1700; }, 0.7, false);
                return Wet(b.Add(b.Echo(0.42, 0.45, 0.3), 0.35), 1.5, 3.2, 1.5);
            case "hole": // everything is drawn in: a rising rush that is cut off, then a blow that goes down and down
                b = new Bus(4.0, false);
                b.Air(0, 1.35, 90, 2600, 1.0, 1.25, 1.30, 0.02, -0.8, 0.8, 4); b.Air(0, 1.35, 300, 7000, 1.5, 0.5, 1.30, 0.02, 0.8, -0.8, 5);
                Voice(b, 0, 1.36, delegate(double u) { return 42 * Math.Pow(5.2, u * u); }, 0.36, 0.7, 0.02, 4, 1.1, 0, 0);
                b.Sweep(1.42, 2.4, 120, 22, 0.28, 1.0, 0.003, 0.95); b.Air(1.42, 2.3, 900, 60, 0.7, 0.9, 0.003, 0.5, 0, 0, 6);
                Voice(b, 1.45, 2.3, delegate(double u) { return Mix(392, 96, u); }, 0.07, 0.05, 1.7, 6, 0.9, 0.6, -0.6); Voice(b, 1.45, 2.3, delegate(double u) { return Mix(370, 98, u); }, 0.07, 0.05, 1.7, 6, 0.9, -0.6, 0.6);
                return Wet(b, 0.9, 3.0, 1.6);
            case "galaxy": // a wide shimmer that turns round you
                b = new Bus(3.8, false);
                foreach (int m in new[] { 49, 56, 61, 68, 75 }) b.Pad(0, 1.9, m, 0.24, 1.0, 1.7, m);
                for (int i = 0; i < 26; ++i) b.Glass(0.15 + i * 0.075, 80 + new[] { 0, 3, 7, 10, 12, 15, 19 }[i * 3 % 7], 0.10 * (1 - i / 34.0), Math.Sin(i * 0.55), 0.22, 0.8);
                b.Air(0, 2.8, 500, 3800, 1.2, 0.35, 1.2, 0.8, -0.9, 0.9, 12);
                return Wet(b, 1.3, 3.0, 1.4);
            case "space": // a satellite far out: three tones, static, a low hum
                b = new Bus(3.6, false);
                foreach (double t in new[] { 0.15, 0.55, 0.95 }) { b.Glass(t, 93, 0.22, 0.4, 0.09, 0.3); }
                b.Glass(1.55, 88, 0.16, -0.4, 0.4, 0.4); b.Pad(0, 2.0, 40, 0.5, 0.6, 1.4, 5); b.Pad(0, 2.0, 47, 0.35, 0.6, 1.4, 6); b.Air(0, 2.6, 2400, 3800, 2.2, 0.16, 0.5, 1.4, -0.7, 0.7, 8); b.Sweep(0, 2.8, 52, 36, 0.6, 0.4, 0.2, 1.2);
                return Wet(b.Add(b.Echo(0.34, 0.5, 0.35), 0.4), 1.0, 3.2, 1.5);
            case "fire": // it catches: a whoosh, a deep roar, crackling
                b = new Bus(3.2, false);
                b.Air(0, 0.9, 160, 1500, 0.8, 1.3, 0.22, 0.25, -0.4, 0.4, 3); b.Air(0.2, 2.7, 210, 130, 0.7, 1.1, 0.4, 1.1, 0.3, -0.3, 4); b.Air(0.25, 2.5, 640, 380, 0.8, 0.40, 0.3, 0.9, -0.5, 0.5, 5);
                Crackle(b, 0.25, 2.6, 34, 3600, 1.1, 40); b.Sweep(0, 0.8, 90, 46, 0.5, 0.6, 0.02, 0.3);
                return Wet(b, 0.35, 0.9, 0.9);
            case "code": // a modem of glass: a stream of short tones that settles on one
                b = new Bus(2.6, false);
                var rc = new Random(4);
                for (int i = 0; i < 46; ++i) b.Glass(i * 0.033, 64 + 12 * rc.Next(0, 3) + new[] { 0, 3, 5, 7, 10 }[rc.Next(5)], 0.16 * (1 - i / 80.0), rc.NextDouble() * 1.4 - 0.7, 0.018, 1.7);
                b.Glass(1.56, 88, 0.42, -0.2, 0.22, 1.1); b.Glass(1.64, 95, 0.32, 0.3, 0.26, 0.9); b.Sweep(0, 1.5, 55, 110, 1.4, 0.3, 0.3, 1.2); b.Air(0, 1.5, 5200, 7600, 2.0, 0.16, 0.9, 0.2, -0.5, 0.5, 2);
                return Wet(b, 0.7, 1.1, 0.9);
            case "cube": // a solid turning through itself: tones that rise and fall at once
                b = new Bus(3.0, false);
                for (int k = 0; k < 5; ++k) { int q = k; Voice(b, 0, 2.7, delegate(double u) { double x = (q / 5.0 + u * 0.6) % 1.0; return 110 * Math.Pow(2, x * 4); }, 0.09, 0.5, 1.3, 3, 1.3, Math.Sin(k * 1.3), -Math.Sin(k * 1.3)); }
                Run(b, 0.1, 0.11, new[] { 68, 75, 80, 87, 92, 99 }, 0.24, 0.16, 1.7); b.Sweep(0, 1.0, 70, 52, 0.5, 0.4, 0.01, 0.4);
                return Wet(b, 0.9, 2.0, 1.2);
            case "bells": // a cathedral: two great bells, the organ under them
                b = new Bus(4.4, false);
                Bell(b, 0.02, 50, 0.85, 1.6, -0.2); Bell(b, 0.75, 57, 0.6, 1.4, 0.3); Bell(b, 1.5, 62, 0.35, 1.1, 0);
                foreach (int m in new[] { 38, 50, 57, 62, 66 }) Voice(b, 0.1, 3.4, delegate { return Bus.Hz(m); }, 0.035, 0.7, 1.7, 6, 0.9, 0, 0);
                return Wet(b, 1.3, 4.2, 1.7);
            case "choir": // heaven opens: voices, a harp upwards
                b = new Bus(4.2, false);
                foreach (int m in new[] { 53, 60, 65, 69, 72, 76 }) Choir(b, 0, 3.2, m, 0.40, 1.0, 1.6, m);
                for (int i = 0; i < 14; ++i) b.Pluck(0.2 + i * 0.07, new[] { 65, 69, 72, 76, 77, 81, 84 }[i % 7] + 12 * (i / 7), 0.22, Math.Sin(i) * 0.6, 2600, 0.35);
                b.Air(0, 3.0, 2600, 5200, 0.8, 0.14, 1.4, 0.9, -0.5, 0.5, 3);
                return Wet(b, 1.2, 3.8, 1.6);
            case "china": // a cup set down, a ruan's two strings
                b = new Bus(2.6, false);
                b.Glass(0, 97, 0.40, 0.2, 0.10, 2.4); b.Glass(0.012, 104, 0.18, 0.3, 0.06, 2.0); b.Glass(0.16, 95, 0.16, 0.1, 0.05, 2.2);
                b.Pluck(0.35, 64, 0.5, -0.3, 3400, 0.30); b.Pluck(0.50, 71, 0.45, -0.1, 3400, 0.32); b.Pluck(0.66, 76, 0.42, 0.2, 3200, 0.5);
                return Wet(b, 0.9, 1.7, 1.1);
            case "glass": case "prism":
                b = new Bus(3.0, false);
                if (name == "glass") { Run(b, 0, 0.05, new[] { 92, 85, 97, 88, 104, 95, 100 }, 0.26, 0.10, 2.6); Crackle(b, 0, 0.35, 60, 6400, 0.7, 8); b.Pad(0.05, 1.0, 61, 0.16, 0.5, 1.2, 3); b.Pad(0.05, 1.0, 68, 0.16, 0.5, 1.2, 4); }
                else { int[] c = { 61, 65, 68, 72, 75, 79, 82, 86 }; for (int i = 0; i < 8; ++i) { int m = c[i]; double at = i * 0.09; Voice(b, at, 2.6 - at, delegate { return Bus.Hz(m); }, 0.07, 0.03, 1.8, 3, 1.4, i / 3.5 - 1, i / 3.5 - 1); b.Glass(at, m + 12, 0.22, i / 3.5 - 1, 0.2, 1.4); } }
                return Wet(b, 1.1, 2.2, 1.2);
            case "rain": // rain on a window, two piano notes
                b = new Bus(3.4, false);
                b.Air(0, 3.2, 5200, 4600, 0.6, 0.40, 0.7, 1.4, -0.3, 0.3, 3); b.Air(0, 3.2, 1500, 1300, 0.6, 0.30, 0.8, 1.4, 0.4, -0.4, 4); Crackle(b, 0, 3.0, 60, 4200, 0.35, 9); Drops(b, 0.1, 2.6, 14, 0.09, 5);
                b.Pluck(0.3, 73, 0.38, -0.2, 1800, 0.55); b.Pluck(0.85, 68, 0.34, 0.2, 1500, 0.7); b.Pluck(0.87, 61, 0.26, 0, 1200, 0.8);
                return Wet(b, 0.8, 2.0, 1.2);
            case "thunder": // rain over neon, thunder that rolls away
                b = new Bus(4.0, false);
                b.Air(0, 3.8, 4600, 4000, 0.6, 0.45, 0.4, 1.7, 0.3, -0.3, 3); Crackle(b, 0, 3.6, 60, 4400, 0.35, 9);
                b.Air(0.25, 0.4, 2600, 500, 0.7, 1.4, 0.004, 0.09, -0.3, 0.2, 7); b.Air(0.27, 3.2, 170, 60, 0.7, 2.0, 0.02, 0.8, -0.4, 0.6, 8); b.Air(0.8, 2.6, 110, 70, 0.8, 1.4, 0.35, 0.7, 0.5, -0.3, 9); b.Sweep(0.26, 2.4, 70, 30, 0.4, 0.7, 0.01, 0.8);
                return Wet(b, 0.7, 2.8, 1.5);
            case "shrine": // a temple bell and four koto notes
                b = new Bus(4.2, false);
                Bell(b, 0, 45, 0.9, 1.7, 0); b.Pluck(0.55, 69, 0.42, -0.3, 4200, 0.30); b.Pluck(0.72, 70, 0.40, -0.1, 4200, 0.30); b.Pluck(0.89, 74, 0.40, 0.1, 4200, 0.32); b.Pluck(1.22, 81, 0.42, 0.3, 4000, 0.55); b.Air(0, 3.0, 500, 380, 0.7, 0.20, 1.0, 1.2, -0.5, 0.5, 3);
                return Wet(b, 1.1, 3.4, 1.5);
            case "wind": // high up: wind, a flute, far birds
                b = new Bus(3.8, false);
                b.Air(0, 3.4, 420, 900, 1.4, 0.8, 1.1, 1.0, -0.8, 0.8, 3); b.Air(0.3, 3.0, 1300, 700, 1.6, 0.3, 1.0, 0.9, 0.7, -0.7, 4);
                int[] fl = { 74, 79, 81, 86 }; for (int i = 0; i < 4; ++i) { int m = fl[i]; Voice(b, 0.35 + i * 0.28, i == 3 ? 1.6 : 0.36, delegate(double u) { return Bus.Hz(m) * (1 + 0.005 * Math.Sin(u * (i == 3 ? 50 : 12))); }, 0.16, 0.06, i == 3 ? 1.0 : 0.12, 3, 2.0, -0.1, 0.1); }
                return Wet(b, 1.1, 2.8, 1.4);
            case "starfall": // a star falls and rings where it lands
                b = new Bus(3.2, false);
                Voice(b, 0.05, 0.75, delegate(double u) { return Mix(3400, 700, u); }, 0.13, 0.05, 0.3, 2, 1.5, 0.9, -0.6); b.Air(0.05, 0.8, 7000, 1400, 1.4, 0.55, 0.2, 0.25, 0.9, -0.6, 3);
                for (int i = 0; i < 12; ++i) b.Glass(0.08 + i * 0.055, 103 - i * 2.2, 0.11, 0.9 - i * 0.12, 0.06, 0.8);
                Run(b, 0.80, 0.055, new[] { 76, 83, 88, 95 }, 0.30, 0.45, 1.0);
                return Wet(b, 1.1, 2.6, 1.3);
            case "forest": // small spirits answer each other: wooden ticks, owl, glimmer
                b = new Bus(3.6, false);
                foreach (double t in new[] { 0.1, 0.22, 0.34, 0.9, 1.02, 1.5 }) { b.Sweep(t, 0.07, 900 + 700 * t, 520 + 300 * t, 0.5, 0.40, 0.001, 0.016); }
                Voice(b, 0.45, 0.35, delegate(double u) { return 410 - 40 * u; }, 0.13, 0.06, 0.15, 2, 2.4, -0.6, -0.6); Voice(b, 0.9, 0.7, delegate(double u) { return 400 - 60 * u; }, 0.13, 0.08, 0.35, 2, 2.4, -0.6, -0.5);
                Run(b, 1.1, 0.13, new[] { 78, 83, 85, 90, 95 }, 0.17, 0.5, 0.6); b.Air(0, 3.2, 600, 420, 0.8, 0.22, 1.0, 1.2, -0.5, 0.5, 3);
                return Wet(b, 1.2, 2.6, 1.4);
            case "petal": // cherry petals: a koto ripple, a breath of wind
                b = new Bus(3.0, false);
                int[] kt = { 73, 78, 80, 85, 87, 90, 97 }; for (int i = 0; i < kt.Length; ++i) b.Pluck(0.05 + i * 0.075, kt[i], 0.34, -0.6 + i * 0.2, 4000, 0.30);
                b.Air(0, 2.2, 900, 2600, 1.1, 0.40, 0.8, 0.5, -0.8, 0.8, 5);
                return Wet(b, 1.0, 2.2, 1.2);
            case "snow": // steps in fresh snow, a music box
                b = new Bus(3.4, false);
                foreach (double t in new[] { 0.0, 0.42 }) { b.Air(t, 0.22, 2600, 1500, 0.9, 0.7, 0.05, 0.05, 0, 0, 7); Crackle(b, t, 0.2, 170, 3200, 0.6, 70); }
                int[] bx = { 88, 92, 95, 100, 99, 95 }; for (int i = 0; i < 6; ++i) b.Glass(0.75 + i * 0.17, bx[i], 0.25, i % 2 == 0 ? -0.3 : 0.3, 0.26, 0.5);
                return Wet(b, 1.0, 2.4, 1.2);
            case "firework": // it whistles up and bursts
                b = new Bus(3.4, false);
                Voice(b, 0, 0.75, delegate(double u) { return Mix(520, 1900, u) + 40 * Math.Sin(u * 90); }, 0.12, 0.05, 0.1, 2, 1.8, -0.3, 0.1); b.Air(0, 0.75, 900, 3200, 1.2, 0.3, 0.6, 0.1, -0.3, 0.1, 3);
                b.Sweep(0.85, 0.9, 130, 38, 0.35, 1.0, 0.002, 0.22); b.Air(0.85, 1.6, 2400, 400, 0.7, 1.3, 0.002, 0.25, 0, 0, 4); Crackle(b, 1.0, 1.5, 70, 5200, 0.9, 20);
                return Wet(b, 0.7, 2.2, 1.4);
            case "heart": // two heartbeats, a warm chord
                b = new Bus(3.0, false);
                foreach (double t in new[] { 0.0, 0.17, 0.85, 1.02 }) b.Sweep(t, 0.22, 88, 46, 0.4, t == 0.0 || t == 0.85 ? 0.9 : 0.6, 0.004, 0.06);
                foreach (int m in new[] { 61, 65, 68, 72, 77 }) b.Pad(0.15, 1.5, m, 0.20, 0.5, 1.2, m); Run(b, 0.3, 0.1, new[] { 77, 80, 84, 89 }, 0.20, 0.4, 0.6);
                return Wet(b, 0.8, 1.8, 1.1);
            case "plain": b = new Bus(1.0, false); b.Sweep(0, 0.09, 300, 170, 0.5, 0.6, 0.001, 0.025); b.Glass(0.05, 76, 0.4, 0, 0.12, 0.3); return Wet(b, 0.5, 0.6, 0.6);
            case "night": // crickets, a slow low note
                b = new Bus(3.4, false);
                for (int k = 0; k < 7; ++k) for (int j = 0; j < 3; ++j) { double t = 0.1 + k * 0.42 + j * 0.045; Voice(b, t, 0.03, delegate { return 4300; }, 0.05, 0.006, 0.012, 2, 2, 0.7, 0.7); }
                b.Pad(0, 1.8, 45, 0.4, 0.8, 1.4, 3); b.Pad(0, 1.8, 52, 0.3, 0.8, 1.4, 4); b.Pad(0, 1.8, 60, 0.2, 0.8, 1.4, 5); b.Glass(0.5, 84, 0.22, -0.3, 0.6, 0.4); b.Glass(1.05, 79, 0.2, 0.2, 0.7, 0.4);
                return Wet(b, 1.0, 2.8, 1.4);
            case "aurora": // light that sings: slow glass, gliding
                b = new Bus(3.8, false);
                for (int k = 0; k < 4; ++k) { int q = k; Voice(b, 0.1 * k, 3.4 - 0.1 * k, delegate(double u) { return Bus.Hz(new[] { 62, 69, 74, 81 }[q] + 0.8 * Math.Sin(u * (5 + q)) + (u > 0.45 ? 3 * Mix(0, 1, (u - 0.45) * 3) : 0)); }, 0.10, 0.9, 1.4, 2, 1.8, Math.Sin(k * 2), -Math.Sin(k * 2)); }
                b.Air(0, 3.2, 3000, 6200, 2.0, 0.30, 1.2, 1.0, -0.8, 0.8, 5);
                return Wet(b, 1.4, 3.6, 1.5);
            case "cyber": // an engine passes over a neon grid
                b = new Bus(2.6, false);
                Voice(b, 0, 2.2, delegate(double u) { return u < 0.4 ? Mix(80, 330, u / 0.4) : Mix(330, 60, (u - 0.4) / 0.6); }, 0.20, 0.2, 0.7, 9, 0.8, -1, 1); b.Air(0, 2.2, 500, 1900, 0.9, 0.5, 0.8, 0.5, -1, 1, 3); foreach (int m in new[] { 45, 52, 57 }) b.Pluck(0.9, m, 0.45, 0, 2600, 0.5);
                return Wet(b, 0.6, 1.5, 1.2);
            case "neon": case "city": // a tube flickers and lights up; the city has a car going by
                b = new Bus(2.8, false);
                foreach (double t in new[] { 0.0, 0.09, 0.24, 0.31 }) { b.Air(t, 0.03, 6200, 4200, 1.2, 0.9, 0.001, 0.007, 0.2, 0.2, 5); Voice(b, t, 0.05, delegate { return 120; }, 0.22, 0.003, 0.02, 9, 0.6, 0.1, 0.1); }
                Voice(b, 0.42, 1.9, delegate { return 120; }, 0.075, 0.02, 1.2, 10, 0.7, 0.1, 0.1); foreach (int m in new[] { 57, 61, 64, 68 }) b.Pad(0.42, 0.9, m, 0.24, 0.04, 1.1, m); b.Glass(0.42, 88, 0.3, 0.2, 0.3, 1.2);
                if (name == "city") { b.Air(0.3, 2.3, 700, 260, 0.8, 0.9, 1.0, 0.35, -1, 1, 8); Voice(b, 0.3, 2.2, delegate(double u) { return Mix(104, 82, (u - 0.4) * 5); }, 0.09, 0.9, 0.9, 7, 0.9, -1, 1); }
                return Wet(b, 0.7, 1.6, 1.1);
            case "dream": case "pastel":
                b = new Bus(3.2, false);
                if (name == "dream") { Run(b, 0, 0.09, new[] { 72, 76, 79, 83, 86, 91, 95, 98 }, 0.22, 0.5, 0.5); foreach (int m in new[] { 60, 67, 71, 76 }) b.Pad(0, 1.4, m, 0.22, 0.7, 1.4, m); }
                else { Drops(b, 0, 0.9, 9, 0.22, 4); Run(b, 0.1, 0.12, new[] { 84, 88, 91, 96 }, 0.28, 0.2, 0.5); }
                return Wet(b.Add(b.Echo(0.25, 0.4, 0.4), 0.35), 1.0, 2.4, 1.3);
            case "flower": // it opens: a soft chord unfolding upwards
                b = new Bus(3.0, false);
                int[] fo = { 61, 65, 68, 73, 77, 80, 85 }; for (int i = 0; i < fo.Length; ++i) { b.Pad(i * 0.07, 0.9, fo[i], 0.17, 0.25, 1.1, i); b.Glass(0.05 + i * 0.09, fo[i] + 12, 0.18, -0.6 + 0.2 * i, 0.3, 0.7); }
                b.Air(0, 1.8, 500, 2200, 0.9, 0.24, 0.7, 0.4, -0.4, 0.4, 3);
                return Wet(b, 0.9, 2.0, 1.2);
            case "film": // an old projector starts, one piano chord
                b = new Bus(3.0, false);
                for (int i = 0; i < 40; ++i) b.Air(0.05 + i * 0.066 + 0.18 * Math.Exp(-i / 5.0), 0.03, 2300, 1500, 1.2, 0.34, 0.001, 0.007, 0.2, 0.2, i); Crackle(b, 0, 2.7, 16, 5200, 0.5, 90);
                foreach (int m in new[] { 45, 57, 60, 64, 71 }) b.Pluck(0.5, m, 0.24, 0, 1500, 0.8);
                return Wet(b, 0.6, 1.3, 1.0);
            case "camera": // the mirror goes up, the shutter, the motor
                b = new Bus(1.4, false);
                b.Air(0, 0.03, 3400, 2000, 1, 1.0, 0.001, 0.006, 0, 0, 3); b.Sweep(0, 0.05, 240, 120, 0.5, 0.5, 0.001, 0.015); b.Air(0.10, 0.04, 5200, 2600, 1, 1.0, 0.001, 0.008, 0, 0, 4); Voice(b, 0.17, 0.34, delegate(double u) { return Mix(420, 760, u); }, 0.05, 0.02, 0.08, 6, 0.8, 0, 0); b.Glass(0.5, 88, 0.3, 0, 0.18, 0.5);
                return Wet(b, 0.5, 0.7, 0.7);
            case "ink": // a brush: one stroke, a drum, a cry of steel
                b = new Bus(2.6, false);
                b.Air(0, 0.42, 1200, 3400, 0.9, 1.0, 0.16, 0.06, -0.7, 0.7, 3); b.Sweep(0.42, 0.9, 110, 40, 0.3, 1.0, 0.002, 0.2); b.Air(0.42, 0.4, 700, 160, 0.8, 1.0, 0.002, 0.08, 0, 0, 4); b.Glass(0.44, 99, 0.20, 0.3, 0.5, 3.2); b.Glass(0.44, 103.6, 0.14, -0.3, 0.45, 3.4);
                return Wet(b, 0.8, 1.9, 1.3);
            case "eternity": // flowers in the wind: a bright piano run and voices far off
                b = new Bus(3.8, false);
                int[] ev = { 66, 73, 78, 80, 82, 85, 90, 92, 97 }; for (int i = 0; i < ev.Length; ++i) { b.Pluck(0.04 + i * 0.085, ev[i], 0.34, -0.5 + i * 0.12, 3000, 0.5); b.Glass(0.05 + i * 0.085, ev[i] + 12, 0.09, 0.5 - i * 0.12, 0.35, 0.5); }
                foreach (int m in new[] { 61, 66, 70, 73 }) Choir(b, 0.2, 2.6, m, 0.22, 0.9, 1.4, m); b.Air(0, 2.6, 900, 3200, 0.9, 0.26, 1.0, 0.6, -0.8, 0.8, 5);
                return Wet(b, 1.0, 2.8, 1.3);
            case "memoria": // an echo in an empty hall: one note comes back again and again
                b = new Bus(4.4, false);
                foreach (int m in new[] { 45, 52, 57 }) b.Pad(0, 2.2, m, 0.28, 1.0, 1.8, m); b.Pluck(0.1, 76, 0.5, 0, 2200, 0.5); b.Glass(0.1, 88, 0.16, 0, 0.6, 0.6); b.Pluck(0.52, 72, 0.4, 0.1, 2000, 0.5); b.Pluck(0.94, 81, 0.36, -0.1, 2200, 0.6);
                b.Air(1.5, 1.3, 5200, 400, 1.2, 0.35, 1.1, 0.1, 0.8, -0.8, 7);
                return Wet(b.Add(b.Echo(0.42, 0.62, 0.4), 0.7), 1.2, 3.8, 1.6);
            case "demon": // the signal breaks, a hard kick, a scream of steel in the distance
                b = new Bus(2.6, false);
                Bits(b, 0, 0.55, 0.30, 6); b.Kick(0.58, 1.0); b.Bass(0.58, 0.9, 29, 0.8, 1800); Voice(b, 0.6, 1.4, delegate(double u) { return 660 * Math.Pow(2, 0.5 * Math.Sin(u * 5)) * (1 + 0.02 * Math.Sin(u * 160)); }, 0.055, 0.05, 0.9, 9, 0.5, -0.7, 0.7); b.Air(0.58, 1.4, 5200, 700, 0.8, 0.7, 0.002, 0.3, 0.5, -0.5, 5); Bits(b, 1.0, 0.22, 0.16, 9);
                b.Drive(1.5); return Wet(b, 0.45, 1.5, 1.2);
            case "flow": // smooth and low: a soft pulse that widens
                b = new Bus(2.8, false);
                Voice(b, 0, 1.6, delegate(double u) { return Mix(55, 82.4, u * 1.6); }, 0.34, 0.12, 0.9, 3, 1.2, 0, 0); foreach (int m in new[] { 52, 59, 62, 66, 71 }) b.Pad(0.12, 0.9, m, 0.24, 0.18, 1.3, m); b.Glass(0.32, 78, 0.24, 0.3, 0.3, 0.4); b.Air(0, 1.4, 300, 2200, 0.8, 0.42, 0.5, 0.3, -0.6, 0.6, 3);
                return Wet(b, 0.8, 2.0, 1.2);
            case "metal": // a heavy star of iron begins to turn
                b = new Bus(4.0, false);
                Bell(b, 0.05, 38, 0.9, 1.5, 0); Bell(b, 0.06, 44.6, 0.4, 1.0, 0.4); Voice(b, 0.2, 3.0, delegate(double u) { return 92 + 9 * Math.Sin(u * 7); }, 0.05, 0.9, 1.4, 12, 0.5, -0.7, 0.7); b.Air(0.1, 3.0, 380, 900, 5, 0.6, 1.2, 0.9, 0.7, -0.7, 4); b.Sweep(0, 2.4, 62, 33, 0.4, 0.8, 0.005, 0.8);
                return Wet(b, 1.1, 3.6, 1.7);
            case "candy": // the wrapper rustles, pop, a toy piano runs up
                b = new Bus(2.8, false);
                Crackle(b, 0, 0.30, 90, 5600, 0.9, 12); b.Sweep(0.30, 0.07, 420, 1250, 0.6, 0.8, 0.001, 0.018);
                Run(b, 0.34, 0.085, new[] { 76, 80, 83, 88, 92, 95, 100 }, 0.30, 0.22, 1.1); foreach (int m in new[] { 64, 68, 71, 76 }) b.Pad(0.34, 0.7, m, 0.18, 0.05, 1.1, m); b.Sweep(0.98, 0.06, 900, 1900, 0.6, 0.45, 0.001, 0.015); b.Sweep(1.14, 0.06, 900, 2100, 0.6, 0.40, 0.001, 0.015);
                return Wet(b.Add(b.Echo(0.17, 0.35, 0.4), 0.30), 0.8, 1.8, 1.1);
            default: // the hexagons lock into each other: three stone clicks, a rising fifth
                b = new Bus(2.6, false);
                foreach (double t in new[] { 0.0, 0.10, 0.20 }) { b.Sweep(t, 0.07, 380 + 500 * t, 150 + 300 * t, 0.5, 0.6, 0.001, 0.02); b.Glass(t, 85 + 30 * t, 0.2, t * 4 - 0.4, 0.05, 2); }
                foreach (int m in new[] { 49, 56, 61, 68 }) b.Pad(0.28, 0.8, m, 0.28, 0.08, 1.2, m); Run(b, 0.30, 0.07, new[] { 73, 80, 85, 92 }, 0.26, 0.35, 1.2); b.Air(0, 0.7, 300, 3800, 1, 0.5, 0.28, 0.12, -0.5, 0.5, 3);
                return Wet(b, 0.9, 1.8, 1.2);
        }
    }

    // ------------------------------------------------------------------------------------------------ the page changes: `long` as the picture
    public static Bus Move(string name) {
        Bus b;
        switch (name) {
            case "whale": b = new Bus(1.7, false); b.Air(0, 1.2, 260, 1900, 0.7, 1.2, 0.42, 0.24, -1, 1, 3); b.Air(0.15, 1.2, 3600, 5200, 0.7, 0.40, 0.4, 0.26, -1, 1, 4); Drops(b, 0.35, 0.8, 12, 0.07, 6); b.Sweep(0, 1.0, 70, 46, 0.7, 0.5, 0.3, 0.4); return Wet(b, 0.5, 1.2, 1.1);
            case "hole": b = new Bus(2.0, false); b.Air(0, 0.55, 140, 3000, 1.0, 1.2, 0.52, 0.02, 0.8, -0.8, 3); Voice(b, 0, 0.56, delegate(double u) { return 50 * Math.Pow(4.5, u * u); }, 0.34, 0.3, 0.02, 4, 1.1, 0, 0); b.Sweep(0.56, 1.2, 130, 26, 0.3, 0.95, 0.003, 0.35); b.Air(0.56, 0.8, 800, 80, 0.7, 0.7, 0.003, 0.18, 0, 0, 5); return Wet(b, 0.6, 1.6, 1.3);
            case "galaxy": case "space": b = new Bus(1.6, false); b.Air(0, 1.1, 500, 3600, 1.1, 0.8, 0.45, 0.2, -1, 1, 3); for (int i = 0; i < 12; ++i) b.Glass(i * 0.055, 78 + new[] { 0, 3, 7, 10, 14 }[i * 2 % 5], 0.12, Math.Sin(i * 0.8), 0.12, 0.8); return Wet(b, 1.0, 1.6, 1.2);
            case "code": b = new Bus(1.0, false); var r = new Random(3); for (int i = 0; i < 24; ++i) b.Glass(i * 0.026, 70 + 12 * r.Next(0, 3) + new[] { 0, 3, 7 }[r.Next(3)], 0.17, r.NextDouble() * 1.6 - 0.8, 0.014, 1.8); b.Air(0, 0.7, 4200, 6800, 1.6, 0.3, 0.3, 0.12, -0.5, 0.5, 2); return Wet(b, 0.4, 0.5, 0.6);
            case "fire": b = new Bus(1.4, false); b.Air(0, 1.0, 200, 1500, 0.7, 1.4, 0.35, 0.22, -0.5, 0.5, 3); b.Air(0, 1.0, 160, 110, 0.7, 1.0, 0.2, 0.3, 0, 0, 4); Crackle(b, 0.1, 1.0, 44, 3800, 1.0, 11); return Wet(b, 0.25, 0.6, 0.8);
            case "cube": case "cyber": b = new Bus(1.2, false); for (int i = 0; i < 9; ++i) { b.Sweep(i * 0.06, 0.05, 260 + 60 * i, 140 + 40 * i, 0.5, 0.45, 0.001, 0.014); b.Glass(i * 0.06, 68 + new[] { 0, 7, 12, 14, 19 }[i % 5] + (i / 5) * 5, 0.13, Math.Sin(i * 1.4), 0.06, 1.8); } b.Air(0, 0.8, 300, 2400, 1, 0.45, 0.35, 0.12, -0.6, 0.6, 3); return Wet(b, 0.5, 0.8, 0.9);
            case "bells": case "shrine": b = new Bus(2.2, false); b.Air(0, 0.5, 150, 420, 0.9, 1.1, 0.34, 0.06, 0, 0, 3); Voice(b, 0, 0.45, delegate(double u) { return 70 + 30 * u + 8 * Math.Sin(u * 90); }, 0.08, 0.1, 0.1, 9, 0.6, 0, 0); b.Sweep(0.44, 0.5, 110, 45, 0.35, 1.0, 0.002, 0.12); b.Air(0.44, 0.2, 900, 300, 0.8, 0.8, 0.002, 0.04, 0, 0, 4); Bell(b, 0.46, name == "bells" ? 57 : 50, 0.32, 0.6, 0); return Wet(b, 0.9, 2.4, 1.5);
            case "wind": case "choir": b = new Bus(1.7, false); b.Air(0, 1.3, 500, 2000, 1.0, 1.0, 0.5, 0.25, -0.9, 0.9, 3); if (name == "choir") foreach (int m in new[] { 65, 69, 72 }) Choir(b, 0, 1.2, m, 0.32, 0.4, 0.6, m); else b.Air(0.1, 1.2, 1800, 900, 1.6, 0.3, 0.5, 0.25, 0.9, -0.9, 4); return Wet(b, 0.8, 1.8, 1.3);
            case "china": case "glass": b = new Bus(1.3, false); Run(b, 0, 0.045, new[] { 97, 90, 102, 93, 99, 88, 105 }, 0.20, 0.06, 2.4); Crackle(b, 0, 0.6, 50, 6000, 0.6, 8); b.Air(0, 0.7, 1200, 4200, 1.1, 0.4, 0.3, 0.12, -0.5, 0.5, 3); return Wet(b, 0.7, 0.9, 0.9);
            case "prism": b = new Bus(1.4, false); for (int i = 0; i < 8; ++i) b.Glass(i * 0.05, new[] { 73, 77, 80, 84, 87, 91, 94, 98 }[i], 0.2, i / 3.5 - 1, 0.16, 1.2); b.Air(0, 0.8, 1400, 6200, 1.3, 0.4, 0.4, 0.12, -1, 1, 3); return Wet(b, 0.8, 1.2, 1.1);
            case "rain": case "thunder": b = new Bus(1.5, false); b.Air(0, 1.1, 5200, 3000, 0.6, 0.8, 0.35, 0.3, 0, 0, 3); Crackle(b, 0, 1.0, 90, 4200, 0.4, 7); Drops(b, 0.1, 0.9, 14, 0.12, 4); if (name == "thunder") b.Air(0.1, 1.3, 140, 60, 0.7, 1.6, 0.05, 0.4, -0.4, 0.4, 8); return Wet(b, 0.5, 1.1, 1.0);
            case "petal": case "flower": case "eternity": b = new Bus(1.5, false); b.Air(0, 1.1, 800, 3000, 0.9, 0.95, 0.42, 0.2, -1, 1, 3); int[] k = name == "petal" ? new[] { 85, 87, 90, 97 } : name == "flower" ? new[] { 73, 77, 80, 85 } : new[] { 78, 82, 85, 90, 97 }; for (int i = 0; i < k.Length; ++i) b.Pluck(0.12 + i * 0.075, k[i], 0.24, -0.5 + i * 0.25, 3600, 0.22); return Wet(b, 0.8, 1.4, 1.1);
            case "snow": b = new Bus(1.5, false); b.Air(0, 1.1, 2400, 5600, 0.8, 0.7, 0.45, 0.2, -0.5, 0.5, 3); Crackle(b, 0, 0.9, 80, 5200, 0.7, 5); Run(b, 0.2, 0.09, new[] { 95, 100, 92, 104 }, 0.16, 0.16, 0.5); return Wet(b, 0.9, 1.4, 1.1);
            case "firework": b = new Bus(1.5, false); foreach (double t in new[] { 0.02, 0.16, 0.30 }) { b.Sweep(t, 0.4, 150, 50, 0.35, 0.6, 0.002, 0.09); b.Air(t, 0.5, 2600, 700, 0.7, 0.8, 0.002, 0.09, t * 4 - 0.6, 0, 4); } Crackle(b, 0.2, 0.9, 90, 5600, 0.7, 9); return Wet(b, 0.5, 1.2, 1.1);
            case "heart": b = new Bus(1.1, false); foreach (double t in new[] { 0.06, 0.24 }) b.Sweep(t, 0.24, 92, 46, 0.4, 0.9, 0.004, 0.06); b.Air(0, 0.7, 600, 1800, 0.9, 0.4, 0.3, 0.12, -0.4, 0.4, 3); b.Glass(0.4, 85, 0.22, 0, 0.2, 0.5); return Wet(b, 0.6, 0.9, 0.9);
            case "ink": b = new Bus(1.2, false); b.Air(0, 0.5, 900, 3200, 0.8, 1.1, 0.24, 0.07, -0.8, 0.8, 3); b.Sweep(0.36, 0.5, 110, 45, 0.35, 0.8, 0.002, 0.11); b.Air(0.36, 0.5, 600, 200, 0.8, 0.6, 0.002, 0.1, 0, 0, 4); return Wet(b, 0.5, 0.9, 1.0);
            case "memoria": b = new Bus(1.9, false); b.Air(0, 0.62, 400, 4200, 1.1, 0.8, 0.58, 0.03, 0.8, -0.8, 3); b.Pluck(0.50, 76, 0.34, 0, 2000, 0.3); b.Air(0.5, 0.8, 1500, 300, 0.8, 0.6, 0.01, 0.2, 0, 0, 4); return Wet(b.Add(b.Echo(0.21, 0.5, 0.4), 0.5), 0.9, 1.8, 1.4);
            case "demon": b = new Bus(0.9, false); Bits(b, 0, 0.5, 0.26, 21); b.Kick(0.30, 0.9); b.Air(0.30, 0.4, 4200, 900, 0.8, 0.6, 0.002, 0.08, 0.5, -0.5, 5); b.Drive(1.3); return Wet(b, 0.3, 0.6, 0.9);
            case "flow": case "night": b = new Bus(1.2, false); b.Air(0, 0.8, 240, 1700, 0.8, 0.95, 0.30, 0.15, -0.8, 0.8, 3); Voice(b, 0, 0.8, delegate(double u) { return Mix(62, 92, u); }, 0.28, 0.2, 0.4, 2, 1.4, 0, 0); b.Glass(0.32, name == "flow" ? 71 : 76, 0.18, 0.2, 0.2, 0.3); return Wet(b, 0.6, 1.0, 1.0);
            case "neon": case "city": b = new Bus(1.0, false); foreach (double t in new[] { 0.0, 0.07, 0.15, 0.26, 0.37 }) { b.Air(t, 0.03, 6200, 4200, 1.2, 0.6, 0.001, 0.007, t * 4 - 0.8, 0, 5); Voice(b, t, 0.09, delegate { return 120; }, 0.12, 0.003, 0.04, 9, 0.6, t * 4 - 0.8, 0); } b.Air(0, 0.7, 500, 2600, 0.9, 0.4, 0.3, 0.12, -0.6, 0.6, 3); return Wet(b, 0.5, 0.8, 0.9);
            case "starfall": b = new Bus(1.5, false); foreach (double t in new[] { 0.0, 0.13, 0.27 }) { double q = t; Voice(b, t, 0.5, delegate(double u) { return Mix(3000 - 1500 * q, 800, u); }, 0.07, 0.03, 0.2, 2, 1.6, 0.9, -0.7); } b.Air(0, 0.9, 5600, 1500, 1.1, 0.6, 0.3, 0.17, 0.9, -0.9, 3); return Wet(b, 0.9, 1.4, 1.2);
            case "aurora": b = new Bus(1.7, false); b.Air(0, 1.3, 2400, 5600, 1.8, 0.7, 0.5, 0.24, -0.9, 0.9, 3); foreach (int m in new[] { 74, 81 }) Voice(b, 0, 1.4, delegate(double u) { return Bus.Hz(m + 3 * Mix(0, 1, u)); }, 0.09, 0.4, 0.6, 2, 1.8, -0.5, 0.5); return Wet(b, 1.1, 2.0, 1.4);
            case "forest": case "dream": case "pastel": b = new Bus(1.4, false); Drops(b, 0, 0.8, name == "pastel" ? 14 : 9, 0.16, 5); Run(b, 0.05, 0.08, new[] { 83, 78, 90, 85, 95 }, 0.15, 0.2, 0.5); b.Air(0, 0.9, 500, 1900, 1.0, 0.45, 0.4, 0.16, -0.6, 0.6, 3); return Wet(b, 0.9, 1.4, 1.2);
            case "film": case "plain": b = new Bus(0.7, false); b.Air(0, 0.45, 1500, 2600, 1.0, 0.5, 0.18, 0.06, -0.3, 0.3, 3); b.Sweep(0.24, 0.06, 280, 150, 0.5, 0.5, 0.001, 0.016); if (name == "film") for (int i = 0; i < 9; ++i) b.Air(i * 0.05, 0.02, 2300, 1500, 1.2, 0.4, 0.001, 0.005, 0, 0, i); return Wet(b, 0.3, 0.4, 0.6);
            case "camera": b = new Bus(0.8, false); foreach (double t in new[] { 0.05, 0.36 }) { b.Air(t, 0.04, 4600, 2200, 1, 0.9, 0.001, 0.007, 0, 0, 3); b.Sweep(t, 0.04, 260, 130, 0.5, 0.45, 0.001, 0.012); } b.Air(0, 0.45, 900, 2200, 1.2, 0.35, 0.2, 0.08, 0, 0, 4); return Wet(b, 0.3, 0.4, 0.6);
            case "metal": b = new Bus(2.0, false); b.Air(0, 0.5, 300, 900, 4, 0.9, 0.4, 0.06, -0.7, 0.7, 3); Bell(b, 0.44, 45, 0.5, 0.6, 0); b.Sweep(0.44, 0.7, 90, 38, 0.35, 0.9, 0.002, 0.18); b.Air(0.44, 0.4, 2600, 700, 0.8, 0.5, 0.002, 0.07, 0, 0, 4); return Wet(b, 0.8, 2.0, 1.4);
            case "candy": b = new Bus(1.5, false); Crackle(b, 0, 0.42, 70, 5600, 0.8, 9); b.Air(0, 0.8, 900, 3600, 1.0, 0.45, 0.35, 0.14, -0.6, 0.6, 3); Run(b, 0.05, 0.055, new[] { 80, 83, 88, 92, 95, 100 }, 0.18, 0.12, 1.1); foreach (double t in new[] { 0.36, 0.50 }) b.Sweep(t, 0.06, 700 + 900 * (t - 0.36), 1700 + 900 * (t - 0.36), 0.6, 0.6, 0.001, 0.016); return Wet(b, 0.6, 1.0, 0.9);
            default: b = new Bus(1.25, false); b.Air(0, 0.7, 180, 2600, 0.9, 1.1, 0.30, 0.10, -0.75, 0.75, 31); b.Sweep(0, 0.34, 84, 190, 1.4, 0.24, 0.22, 0.6); b.Sweep(0.30, 0.36, 190, 72, 0.5, 0.40, 0.004, 0.10); Run(b, 0.05, 0.045, new[] { 73, 76, 80, 83, 85, 88 }, 0.14, 0.07, 0.9); return Wet(b, 0.8, 0.9, 0.9);
        }
    }

    // ------------------------------------------------------------------------------------------------ the songs
    static double[] Duck(int n, double[] kicks, double deep, double back) {
        double[] d = new double[n]; for (int i = 0; i < n; ++i) d[i] = 1;
        foreach (double k in kicks) { int at = (int)(k * SR); for (int i = 0; i < SR * back; ++i) { int j = (at + i) % n; d[j] = Math.Min(d[j], deep + (1 - deep) * i / (SR * back)); } }
        return d;
    }

    // AFTERFLOW: after midnight, 124 beats a minute, 32 bars: a round bass, brushed drums, chords that breathe with the kick
    public static Bus Afterflow() {
        double beat = 60.0 / 124, bar = beat * 4, sx = beat / 4;
        Bus pad = new Bus(32 * bar, true), bass = pad.Same(), drum = pad.Same(), key = pad.Same(), top = pad.Same();
        int[][] ch = { new[] { 52, 59, 62, 66, 69 }, new[] { 48, 55, 59, 64, 66 }, new[] { 50, 57, 61, 64, 69 }, new[] { 47, 54, 57, 62, 66 } };
        int[] root = { 28, 36, 38, 35 };
        var kicks = new System.Collections.Generic.List<double>();
        for (int b = 0; b < 32; ++b) {
            int c = b / 2 % 4, part = b / 8; double t0 = b * bar;
            if (b % 2 == 0) for (int k = 0; k < 5; ++k) { pad.Pad(t0, bar * 1.9, ch[c][k], 0.30, 0.25, 0.8, b * 9 + k); if (part >= 2 && k > 1) pad.Pad(t0, bar * 1.9, ch[c][k] + 12, 0.09, 0.5, 0.8, b * 9 + k + 70); }
            if (part > 0 || b >= 4) for (int q = 0; q < 4; ++q) { double t = t0 + q * beat; if (part == 3 && b >= 28) continue; drum.Kick(t, 0.80); kicks.Add(t); }
            double[] bs = { 2, 6, 10, 13 }; if (b >= 4) foreach (double s in bs) bass.Bass(t0 + s * sx, sx * (s == 13 ? 2.4 : 1.7), root[c] + (s == 13 ? 12 : 0), 0.55, 420); else bass.Bass(t0, bar * 0.9, root[c], 0.4, 60);
            for (int s = 0; s < 16; ++s) {
                double sw = s % 2 == 1 ? 0.16 * sx : 0;
                if (b >= 8) top.Air(t0 + s * sx + sw, 0.06, 8600, 8600, 0.9, s % 4 == 2 ? 0.62 : 0.20, 0.001, s % 4 == 2 ? 0.03 : 0.010, 0.2, 0.2, s + b * 16);
                if (b >= 8 && (s == 4 || s == 12)) { top.Air(t0 + s * sx, 0.2, 1900, 1400, 0.8, 0.62, 0.001, 0.045, 0, 0, s + b); }
                if (part >= 1 && (s == 3 || s == 9 || s == 11)) key.Pluck(t0 + s * sx + sw, ch[c][s % 5] + 12, 0.26, s == 9 ? 0.5 : -0.4, 1500 + 700 * part, 0.16);
            }
            if (part >= 2) { int[] mel = { 78, 76, 73, 74, 71, 74, 69, 66 }; key.Glass(t0 + (b % 2 == 0 ? 6 : 2) * sx, mel[b % 8], 0.26, 0.25, 0.5, 0.45); if (b % 2 == 1) key.Glass(t0 + 10 * sx, mel[(b + 3) % 8], 0.18, -0.35, 0.45, 0.45); }
        }
        foreach (int b in new[] { 8, 16, 24, 32 }) top.Air((b - 1) * bar, bar, 500, 6000, 1.1, 0.30, bar * 0.97, 0.02, -0.5, 0.5, b);
        double[] d = Duck(pad.N, kicks.ToArray(), 0.30, 0.30);
        pad.Tone(delegate(double u) { return 700 + 1500 * (0.5 - 0.5 * Math.Cos(2 * Math.PI * u)) + 260 * Math.Sin(2 * Math.PI * u * 16); }, 0.9, false).Tone(delegate { return 150; }, 0.7, true);
        pad.Gain(delegate(int i) { return d[i]; }); bass.Gain(delegate(int i) { return 0.2 + 0.8 * d[i]; });
        Bus echo = key.Echo(beat * 0.75, 0.5, 0.35), send = pad.Same().Add(pad, 0.4).Add(key, 0.5).Add(echo, 0.3).Add(top, 0.14);
        Bus room = send.Room(2.8, 0.4, 1.2).Tone(delegate { return 230; }, 0.7, true);
        return pad.Same().Add(pad, 0.95).Add(bass, 0.56).Add(drum, 0.60).Add(key, 0.80).Add(echo, 0.42).Add(top, 0.55).Add(room, 0.85).Shine(3000, 0.6).Drive(1.0);
    }

    // NIGHT STAR: iron and dust, 60 beats a minute, 16 bars: a low drone, bells far away, voices
    public static Bus NightStar() {
        double beat = 1.0, bar = 4.0;
        Bus low = new Bus(16 * bar, true), bell = low.Same(), voice = low.Same(), air = low.Same(), hit = low.Same();
        int[][] ch = { new[] { 50, 57, 60, 65 }, new[] { 46, 53, 58, 65 }, new[] { 43, 55, 58, 62 }, new[] { 45, 52, 57, 64 } };
        int[] root = { 26, 34, 31, 33 };
        for (int b = 0; b < 16; b += 2) {
            int c = b / 2 % 4; double t = b * bar;
            for (int k = 0; k < 4; ++k) { low.Pad(t, bar * 1.9, ch[c][k], 0.30, 1.6, 2.2, b * 5 + k); }
            low.Bass(t, bar * 1.8, root[c], 0.36, 40); hit.Sweep(t, 1.6, 74, 32, 0.35, 0.9, 0.004, 0.4); hit.Air(t, 2.2, 700, 120, 0.7, 0.35, 0.004, 0.5, -0.3, 0.3, b);
            Bell(bell, t + 2 * beat, ch[c][3] + 12, 0.30, 1.6, -0.4); Bell(bell, t + 5 * beat, ch[c][2] + 12, 0.22, 1.5, 0.4); Bell(bell, t + 6.5 * beat, ch[c][1] + 24, 0.13, 1.2, 0.1);
            if (b >= 4) for (int k = 1; k < 4; ++k) Choir(voice, t, bar * 2, ch[c][k] + (b >= 8 && k == 3 ? 12 : 0), 0.26, 2.0, 2.4, b * 3 + k);
            for (int s = 0; s < 16; ++s) if (b >= 8) bell.Pluck(t + s * beat / 2, ch[c][(s * 3) % 4] + 12, 0.10, Math.Sin(s * 0.9) * 0.7, 900, 0.3);
            air.Air(t, bar * 2, 380, 760, 2.4, 0.26, bar, bar * 0.7, -0.7, 0.7, b + 3);
        }
        low.Tone(delegate(double u) { return 620 + 380 * Math.Sin(2 * Math.PI * u * 2); }, 0.8, false);
        Bus echo = bell.Echo(beat * 0.75, 0.55, 0.35), send = low.Same().Add(low, 0.3).Add(bell, 0.8).Add(echo, 0.4).Add(voice, 0.7).Add(hit, 0.3).Add(air, 0.4);
        Bus room = send.Room(5.5, 0.35, 1.6).Tone(delegate { return 160; }, 0.7, true);
        return low.Same().Add(low, 1.0).Add(bell, 0.7).Add(echo, 0.35).Add(voice, 0.6).Add(hit, 0.6).Add(air, 0.6).Add(room, 1.1).Shine(2400, 0.7).Drive(0.95);
    }
}
