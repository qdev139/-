// SORA'S SYNTHESIZER: everything Sora's menu plays is calculated here (oscillators, filters, a reverb), no samples of anyone else are used.
// Used by make-ui-sounds.ps1 (the interface sounds) and make-menu-music.ps1 (the menu tracks). C# 5: it is compiled by Windows PowerShell.
using System;
using System.IO;

public class Bus {
    public const int SR = 44100;
    public readonly int N;
    public readonly float[] L, R;
    public readonly bool Loop;   // true: a sound that runs past the end goes on at the start (a seamless loop)
    public Bus(double seconds, bool loop) { N = (int)Math.Round(seconds * SR); L = new float[N]; R = new float[N]; Loop = loop; }
    public Bus Same() { return new Bus((double)N / SR, Loop); }

    public void Put(int i, double v, double pan) {
        if (i >= N) { if (!Loop) return; i %= N; }
        if (i < 0) return;
        double a = (Clamp(pan, -1, 1) + 1) * Math.PI / 4;
        L[i] += (float)(v * Math.Cos(a) * 1.4142);
        R[i] += (float)(v * Math.Sin(a) * 1.4142);
    }
    public static double Clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
    public static double Hz(double midi) { return 440.0 * Math.Pow(2.0, (midi - 69.0) / 12.0); }

    // ------------------------------------------------------------------------------------------------ building blocks
    static double Blep(double t, double dt) {
        if (t < dt) { t /= dt; return t + t - t * t - 1; }
        if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
        return 0;
    }
    static double Saw(ref double phase, double dt) {
        phase += dt; if (phase >= 1) phase -= 1;
        return 2 * phase - 1 - Blep(phase, dt);
    }
    // a state variable filter
    public struct Filter {
        double s1, s2, g, k, a1, a2, a3;
        public double Low, Band, High;
        public void Set(double hz, double q) {
            g = Math.Tan(Math.PI * Clamp(hz, 15, SR * 0.45) / SR); k = 1 / q;
            a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2;
        }
        public void Run(double x) {
            double v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
            Low = v2; Band = v1; High = x - k * v1 - v2;
        }
    }

    // ------------------------------------------------------------------------------------------------ instruments
    // a wide warm chord note: six detuned saws spread over the stereo picture
    public void Pad(double at, double length, double midi, double vol, double attack, double release, int seed) {
        var rnd = new Random(seed);
        double[] ph = new double[6], dt = new double[6], pan = new double[6];
        for (int k = 0; k < 6; ++k) {
            ph[k] = rnd.NextDouble();
            dt[k] = Hz(midi + (k - 2.5) * 0.055 + (rnd.NextDouble() - 0.5) * 0.02) / SR;
            pan[k] = (k - 2.5) / 2.9 * (k % 2 == 0 ? 1 : -1);
        }
        int start = (int)(at * SR), n = (int)((length + release) * SR);
        for (int i = 0; i < n; ++i) {
            double t = (double)i / SR;
            double e = Math.Min(1, t / attack); e = e * e * (3 - 2 * e);
            if (t > length) { double r = 1 - (t - length) / release; e *= r * r; }
            for (int k = 0; k < 6; ++k) Put(start + i, Saw(ref ph[k], dt[k]) * vol * e / 6, pan[k]);
        }
    }
    // a plucked note: two saws through a filter that closes at once
    public void Pluck(double at, double midi, double vol, double pan, double bright, double decay) {
        double p1 = 0.1, p2 = 0.6, d1 = Hz(midi + 0.05) / SR, d2 = Hz(midi - 0.05) / SR;
        var f = new Filter();
        int start = (int)(at * SR), n = (int)(decay * 5 * SR);
        for (int i = 0; i < n; ++i) {
            double t = (double)i / SR;
            if (i % 8 == 0) f.Set(260 + bright * Math.Exp(-t / (decay * 0.38)), 1.5);
            f.Run((Saw(ref p1, d1) + Saw(ref p2, d2)) * 0.5);
            double e = Math.Min(1, t / 0.003) * Math.Exp(-t / decay);
            Put(start + i, f.Low * e * vol, pan);
        }
    }
    // glass: a carrier with a fading modulator (frequency modulation) and a soft octave under it
    public void Glass(double at, double midi, double vol, double pan, double ring, double hard) {
        double f = Hz(midi), pc = 0, pm = 0, ps = 0;
        int start = (int)(at * SR), n = (int)(ring * 6 * SR);
        for (int i = 0; i < n; ++i) {
            double t = (double)i / SR;
            pm += 2 * Math.PI * f * 3.501 / SR; pc += 2 * Math.PI * f / SR; ps += Math.PI * f / SR;
            double index = hard * Math.Exp(-t / (ring * 0.28));
            double s = Math.Sin(pc + Math.Sin(pm) * index) * 0.8 + Math.Sin(ps) * 0.2 * Math.Exp(-t / (ring * 0.6));
            Put(start + i, s * vol * Math.Min(1, t / 0.0025) * Math.Exp(-t / ring), pan + 0.12 * Math.Sin(2 * Math.PI * 1.3 * t));
        }
    }
    public void Bass(double at, double length, double midi, double vol, double bright) {
        double p = 0, ph = 0, f = Hz(midi);
        var filter = new Filter();
        int start = (int)(at * SR), n = (int)((length + 0.09) * SR);
        for (int i = 0; i < n; ++i) {
            double t = (double)i / SR;
            if (i % 8 == 0) filter.Set(110 + bright * Math.Exp(-t / 0.13), 0.9);
            ph += 2 * Math.PI * f / SR;
            filter.Run(Saw(ref p, f / SR));
            double e = Math.Min(1, t / 0.006) * (t > length ? Math.Max(0, 1 - (t - length) / 0.09) : 1);
            Put(start + i, Math.Tanh((Math.Sin(ph) * 0.85 + filter.Low * 0.6) * 1.3) * e * vol, 0);
        }
    }
    // a gliding tone (kick drums, drops, risers): `curve` below 1 falls fast at first
    public void Sweep(double at, double length, double from, double to, double curve, double vol, double attack, double decay) {
        double ph = 0;
        int start = (int)(at * SR), n = (int)(length * SR);
        for (int i = 0; i < n; ++i) {
            double t = (double)i / SR, u = Math.Pow(t / length, curve);
            ph += 2 * Math.PI * from * Math.Pow(to / from, u) / SR;
            double e = Math.Min(1, t / attack) * Math.Exp(-t / decay) * Math.Min(1, (length - t) / 0.008);
            Put(start + i, Math.Sin(ph) * vol * e, 0);
        }
    }
    public void Kick(double at, double vol) {
        Sweep(at, 0.36, 190, 44, 0.32, vol, 0.0012, 0.13);
        Air(at, 0.012, 3000, 3000, 0.8, vol * 0.25, 0.001, 0.004, 0, 0, 5);
    }
    // noise through a band filter whose middle glides; `side` moves it from one side to the other
    public void Air(double at, double length, double from, double to, double q, double vol, double attack, double decay, double panFrom, double panTo, int seed) {
        var rnd = new Random(seed);
        var a = new Filter(); var b = new Filter();
        int start = (int)(at * SR), n = (int)(length * SR);
        for (int i = 0; i < n; ++i) {
            double t = (double)i / SR, u = t / length;
            if (i % 16 == 0) { double hz = from * Math.Pow(to / from, u); a.Set(hz, q); b.Set(hz * 1.07, q); }
            double e = (t < attack ? Math.Pow(t / attack, 1.6) : Math.Exp(-(t - attack) / decay)) * Math.Min(1, (length - t) / Math.Min(0.02, length * 0.3));
            a.Run(rnd.NextDouble() * 2 - 1); b.Run(rnd.NextDouble() * 2 - 1);
            double pan = panFrom + (panTo - panFrom) * u;
            Put(start + i, a.Band * vol * e * 0.7, pan - 0.55);
            Put(start + i, b.Band * vol * e * 0.7, pan + 0.55);
        }
    }

    // ------------------------------------------------------------------------------------------------ effects
    int Turns { get { return Loop ? 2 : 1; } }   // a loop runs twice: the second time the echoes of its end are already there

    // the whole bus through a gliding filter: `hz` for every moment (0..1 of the length)
    public Bus Tone(Func<double, double> hz, double q, bool high) {
        var l = new Filter(); var r = new Filter();
        float[] ol = new float[N], or = new float[N];
        for (int turn = 0; turn < Turns; ++turn)
            for (int i = 0; i < N; ++i) {
                if (i % 32 == 0) { double f = hz((double)i / N); l.Set(f, q); r.Set(f, q); }
                l.Run(L[i]); r.Run(R[i]);
                ol[i] = (float)(high ? l.High : l.Low); or[i] = (float)(high ? r.High : r.Low);
            }
        Array.Copy(ol, L, N); Array.Copy(or, R, N);
        return this;
    }
    // the top of the sound, a little louder
    public Bus Shine(double hz, double amount) {
        var top = Same().Add(this, 1).Tone(delegate { return hz; }, 0.7, true);
        return Add(top, amount);
    }
    public Bus Gain(Func<int, double> g) {
        for (int i = 0; i < N; ++i) { double k = g(i); L[i] = (float)(L[i] * k); R[i] = (float)(R[i] * k); }
        return this;
    }
    public Bus Add(Bus other, double k) {
        for (int i = 0; i < Math.Min(N, other.N); ++i) { L[i] += (float)(other.L[i] * k); R[i] += (float)(other.R[i] * k); }
        return this;
    }
    // echoes that jump from side to side
    public Bus Echo(double seconds, double feedback, double damp) {
        var o = Same();
        int d = Math.Max(1, (int)(seconds * SR));
        float[] a = new float[d], b = new float[d];
        double fa = 0, fb = 0; int p = 0;
        for (int turn = 0; turn < Turns; ++turn)
            for (int i = 0; i < N; ++i) {
                double x = a[p], y = b[p];
                fa += (x - fa) * damp; fb += (y - fb) * damp;
                a[p] = (float)((L[i] + R[i]) * 0.5 + fb * feedback); b[p] = (float)(fa * feedback);
                if (++p == d) p = 0;
                o.L[i] = (float)x; o.R[i] = (float)y;
            }
        return o;
    }
    // a room: eight echoes that feed each other
    public Bus Room(double seconds, double damp, double size) {
        int[] len = { 1187, 1433, 1699, 1951, 2269, 2593, 2939, 3301 };
        float[][] line = new float[8][]; int[] at = new int[8]; double[] keep = new double[8], low = new double[8], v = new double[8];
        for (int k = 0; k < 8; ++k) { len[k] = Math.Max(8, (int)(len[k] * size)); line[k] = new float[len[k]]; keep[k] = Math.Pow(10, -3.0 * len[k] / SR / seconds); }
        var o = Same();
        int pre = (int)(0.012 * SR); float[] pl = new float[pre], pr = new float[pre]; int pp = 0;
        for (int turn = 0; turn < Turns; ++turn)
            for (int i = 0; i < N; ++i) {
                double il = pl[pp], ir = pr[pp]; pl[pp] = L[i]; pr[pp] = R[i]; if (++pp == pre) pp = 0;
                double sum = 0;
                for (int k = 0; k < 8; ++k) { v[k] = line[k][at[k]]; low[k] += (v[k] - low[k]) * damp; v[k] = low[k] * keep[k]; sum += v[k]; }
                sum *= 0.25;
                double ol = 0, or = 0;
                for (int k = 0; k < 8; ++k) {
                    line[k][at[k]] = (float)(v[k] - sum + (k % 2 == 0 ? il : ir) * 0.5);
                    if (++at[k] == len[k]) at[k] = 0;
                    if (k % 2 == 0) ol += v[k] * (k % 4 == 0 ? 1 : -1); else or += v[k] * (k % 4 == 1 ? 1 : -1);
                }
                o.L[i] = (float)(ol * 0.6); o.R[i] = (float)(or * 0.6);
            }
        return o;
    }

    // ------------------------------------------------------------------------------------------------ saving
    public double Rms() { double s = 0; for (int i = 0; i < N; ++i) s += L[i] * L[i] + R[i] * R[i]; return Math.Sqrt(s / (2 * N)); }
    public double Peak() { double s = 1e-6; for (int i = 0; i < N; ++i) s = Math.Max(s, Math.Max(Math.Abs(L[i]), Math.Abs(R[i]))); return s; }
    // louder without breaking: the loud parts are rounded
    public Bus Drive(double k) {
        for (int i = 0; i < N; ++i) { L[i] = (float)Math.Tanh(L[i] * k); R[i] = (float)Math.Tanh(R[i] * k); }
        return this;
    }
    // `before` / `after` seconds of the loop are repeated round it (a compressed file may start late: the loop is cut out inside)
    public void Save(string path, double peak, double before, double after) {
        double k = peak / Peak();
        int b = (int)(before * SR), a = (int)(after * SR), total = b + N + a;
        int fade = Loop ? 0 : Math.Min(N, (int)(0.008 * SR));
        using (var w = new BinaryWriter(File.Create(path))) {
            int bytes = total * 4;
            w.Write(new char[] { 'R', 'I', 'F', 'F' }); w.Write(36 + bytes); w.Write(new char[] { 'W', 'A', 'V', 'E' });
            w.Write(new char[] { 'f', 'm', 't', ' ' }); w.Write(16); w.Write((short)1); w.Write((short)2);
            w.Write(SR); w.Write(SR * 4); w.Write((short)4); w.Write((short)16);
            w.Write(new char[] { 'd', 'a', 't', 'a' }); w.Write(bytes);
            for (int i = 0; i < total; ++i) {
                int j = ((i - b) % N + N) % N;
                double g = k * (fade > 0 && j > N - fade ? (double)(N - j) / fade : 1);
                w.Write((short)Math.Round(Clamp(L[j] * g, -1, 1) * 32767));
                w.Write((short)Math.Round(Clamp(R[j] * g, -1, 1) * 32767));
            }
        }
    }
}

// ================================================================================================ the interface sounds
public static class UiSounds {
    static Bus Wet(Bus b, double amount, double seconds, double size) { return b.Add(b.Room(seconds, 0.55, size), amount); }

    // THE GAMEMODE PICKER (v1.0.29): the icon crouches, shoots up and turns twice in the air (the sound is as long as its flight, 0.72 s) ...
    public static void Jump(string dir) {
        Bus b = new Bus(1.0, false);
        b.Sweep(0, 0.10, 330, 190, 0.8, 0.30, 0.006, 0.05); b.Sweep(0.09, 0.26, 210, 920, 0.55, 0.52, 0.004, 0.085); b.Sweep(0.09, 0.22, 420, 1840, 0.55, 0.12, 0.004, 0.06);
        b.Air(0.09, 0.62, 700, 4600, 1.2, 0.75, 0.16, 0.15, -0.5, 0.5, 41);
        int[] up = { 80, 85, 88, 92 };
        for (int i = 0; i < 4; ++i) b.Glass(0.17 + i * 0.115, up[i], 0.17 + i * 0.02, i % 2 == 0 ? -0.45 : 0.45, 0.055, 1.1);
        Wet(b, 0.55, 0.45, 0.5).Save(dir + "synca-ui-jump.wav", 0.40, 0, 0);
        // ... and lands in the big hexagon: a soft thump, its light bursts
        b = new Bus(1.3, false);
        b.Sweep(0, 0.30, 230, 58, 0.36, 0.85, 0.0015, 0.09); b.Air(0, 0.05, 2600, 900, 0.9, 0.45, 0.001, 0.014, 0, 0, 42); b.Air(0.02, 0.5, 5600, 900, 1.1, 0.40, 0.01, 0.12, 0.3, -0.3, 43);
        int[] chord = { 73, 80, 85, 92 };
        for (int i = 0; i < 4; ++i) b.Glass(0.012 + i * 0.022, chord[i], 0.30 - i * 0.03, -0.45 + i * 0.3, 0.16, 1.3);
        Wet(b, 0.9, 0.9, 0.8).Save(dir + "synca-ui-land.wav", 0.46, 0, 0);
    }
    public static void All(string dir) {
        Jump(dir);
        Bus b;
        // a hover, a step of a number: one tiny drop of glass
        b = new Bus(0.14, false); b.Glass(0, 93, 0.5, 0, 0.016, 1.2); b.Glass(0.004, 100, 0.15, 0.2, 0.012, 0.6);
        b.Save(dir + "synca-ui-tick.wav", 0.22, 0, 0);
        // a press: a soft knock and a glassy top
        b = new Bus(0.26, false); b.Sweep(0, 0.07, 420, 130, 0.5, 0.7, 0.001, 0.022); b.Glass(0.002, 85, 0.34, 0, 0.034, 1.6); b.Air(0, 0.03, 5200, 2600, 1, 0.35, 0.001, 0.006, 0, 0, 3);
        Wet(b, 0.5, 0.25, 0.35).Save(dir + "synca-ui-click.wav", 0.42, 0, 0);
        // a switch: two notes up, two notes down
        b = new Bus(0.55, false); b.Glass(0, 81, 0.5, -0.25, 0.06, 1.5); b.Glass(0.065, 88, 0.6, 0.25, 0.09, 1.3); b.Glass(0.065, 100, 0.12, 0.3, 0.05, 0.5);
        Wet(b, 0.9, 0.5, 0.5).Save(dir + "synca-ui-on.wav", 0.42, 0, 0);
        b = new Bus(0.5, false); b.Glass(0, 81, 0.5, 0.25, 0.05, 1.1); b.Glass(0.065, 74, 0.6, -0.25, 0.075, 0.9);
        Wet(b, 0.8, 0.45, 0.5).Save(dir + "synca-ui-off.wav", 0.38, 0, 0);
        // done well: a chord that opens
        b = new Bus(1.4, false);
        double[] chord = { 73, 76, 80, 85, 88 };
        for (int i = 0; i < chord.Length; ++i) b.Glass(i * 0.062, chord[i], 0.42, -0.5 + i * 0.25, 0.17, 1.3);
        Wet(b, 1.2, 1.1, 0.9).Save(dir + "synca-ui-good.wav", 0.5, 0, 0);
        // something slides past
        b = new Bus(0.55, false); b.Air(0, 0.5, 420, 3600, 1.4, 1, 0.2, 0.09, -0.6, 0.6, 11);
        Wet(b, 0.35, 0.5, 0.6).Save(dir + "synca-ui-whoosh.wav", 0.36, 0, 0);
        // the menu opens: a low push, air that rises, three glass notes over it
        b = new Bus(1.7, false); b.Sweep(0, 0.42, 92, 150, 0.7, 0.42, 0.05, 0.14); b.Air(0, 0.62, 260, 5200, 1.1, 0.9, 0.34, 0.09, -0.4, 0.4, 21);
        b.Glass(0.10, 73, 0.30, -0.4, 0.2, 1.1); b.Glass(0.19, 80, 0.32, 0.1, 0.22, 1.1); b.Glass(0.29, 85, 0.36, 0.45, 0.28, 1.3); b.Glass(0.30, 97, 0.07, 0.5, 0.2, 0.4);
        Wet(b, 1.1, 1.4, 1).Save(dir + "synca-ui-open.wav", 0.5, 0, 0);
        // and closes: the same thing folding in
        b = new Bus(1.0, false); b.Air(0, 0.4, 4200, 240, 1.1, 0.9, 0.05, 0.15, 0.4, -0.4, 22); b.Sweep(0.02, 0.34, 190, 78, 0.6, 0.42, 0.02, 0.10);
        b.Glass(0, 85, 0.28, 0.4, 0.09, 1.1); b.Glass(0.07, 80, 0.28, 0, 0.1, 1.0); b.Glass(0.14, 73, 0.3, -0.4, 0.13, 0.9);
        Wet(b, 0.8, 0.8, 0.8).Save(dir + "synca-ui-close.wav", 0.44, 0, 0);
        // the hexagon tunnel between two pages: it rushes in, turns at 0.31 s and lets go
        b = new Bus(1.25, false); b.Air(0, 0.7, 180, 2600, 0.9, 1.1, 0.30, 0.10, -0.75, 0.75, 31); b.Air(0.27, 0.36, 7200, 1800, 1.3, 0.42, 0.03, 0.10, 0.6, -0.6, 32);
        b.Sweep(0, 0.34, 84, 190, 1.4, 0.24, 0.22, 0.6); b.Sweep(0.30, 0.36, 190, 72, 0.5, 0.40, 0.004, 0.10);
        for (int i = 0; i < 6; ++i) b.Glass(0.05 + i * 0.045, 73 + new int[] { 0, 3, 7, 10, 12, 15 }[i], 0.10 + i * 0.012, i % 2 == 0 ? -0.6 : 0.6, 0.07, 0.9);
        Wet(b, 0.8, 0.9, 0.9).Save(dir + "synca-ui-tunnel.wav", 0.44, 0, 0);
    }
}

// ================================================================================================ the menu tracks
public class Song {
    double beat;
    double T(double bar, double step) { return (bar * 16 + step) * beat / 4; }   // step = sixteenths

    // HEX NIGHTS: neon, moving, 108 beats a minute, 32 bars
    public static Bus HexNights() {
        var s = new Song { beat = 60.0 / 108 };
        double seconds = 32 * 4 * s.beat;
        Bus pad = new Bus(seconds, true), arp = pad.Same(), bass = pad.Same(), bell = pad.Same(), drum = pad.Same(), clap = pad.Same(), air = pad.Same();
        int[][] chords = {
            new[] { 50, 57, 61, 64, 66 }, new[] { 52, 59, 61, 64, 68 }, new[] { 49, 56, 59, 64, 68 }, new[] { 54, 57, 61, 64, 68 },
            new[] { 47, 54, 57, 61, 66 }, new[] { 52, 57, 59, 62, 66 }, new[] { 45, 52, 56, 59, 61 }, new[] { 49, 56, 59, 65, 68 } };
        int[] root = { 38, 40, 37, 30, 35, 40, 33, 37 };
        int[] walk = { 0, 2, 3, 4, 3, 2, 4, 3, 1, 3, 4, 2, 3, 4, 2, 3 };
        // the tune: bar, step in eighths, note
        int[] tune = { 0,0,81, 0,3,80, 0,6,78, 1,0,80, 1,3,76, 1,6,71, 2,0,76, 2,3,73, 2,6,76, 3,0,73, 3,4,69, 3,6,71, 3,7,73,
                       4,0,74, 4,3,78, 4,6,81, 5,0,83, 5,3,80, 5,6,76, 6,0,85, 6,3,83, 6,4,81, 6,6,80, 7,0,77, 7,4,80, 7,6,83 };
        double barLen = s.T(1, 0);
        double[] kicks = new double[256]; int kickCount = 0;
        for (int bar = 0; bar < 32; ++bar) {
            int part = bar / 8, c = bar % 8;
            var chord = chords[c];
            for (int k = 0; k < 5; ++k) pad.Pad(s.T(bar, 0), barLen * 0.96, chord[k] + (k == 0 ? 0 : 0), k == 0 ? 0.30 : 0.36, 0.18, 0.7, bar * 7 + k);
            if (part == 2) for (int k = 2; k < 5; ++k) pad.Pad(s.T(bar, 0), barLen * 0.96, chord[k] + 12, 0.13, 0.3, 0.7, bar * 7 + k + 500);
            // the running notes; they swing a little
            for (int st = 0; st < 16; ++st) {
                if (part == 0 && bar < 4 && st % 2 == 1) continue;
                if (part == 3 && st % 4 == 3) continue;
                double accent = st % 4 == 0 ? 1 : st % 2 == 0 ? 0.74 : 0.52;
                double glow = part == 0 ? 900 + 260 * bar : part == 3 ? 3000 - 280 * (bar - 24) : 3000 + 500 * Math.Sin(bar * 0.8 + st * 0.4);
                arp.Pluck(s.T(bar, st + (st % 2 == 1 ? 0.14 : 0)), chord[walk[st]] + 12, 0.42 * accent, Math.Sin(st * 0.9 + bar) * 0.6, glow, 0.13);
            }
            // the bass: long at first, then it dances round the kick
            if (part == 0 || part == 3) bass.Bass(s.T(bar, 0), barLen * 0.92, root[c], part == 0 && bar < 4 ? 0.34 : 0.42, 160);
            else {
                double[] at = { 0, 3, 7, 10, 14 }, len = { 2.6, 2.4, 1.7, 2.6, 1.5 };
                for (int k = 0; k < 5; ++k) bass.Bass(s.T(bar, at[k]), len[k] * s.beat / 4, root[c] + (k == 2 || k == 4 ? 12 : 0), k == 0 ? 0.52 : 0.44, 700);
            }
            // the drums
            if (part == 1 || part == 2) {
                double[] at = bar % 4 == 3 ? new double[] { 0, 7, 10, 13 } : new double[] { 0, 7, 10 };
                foreach (double k in at) { drum.Kick(s.T(bar, k), k == 7 ? 0.62 : 0.85); kicks[kickCount++] = s.T(bar, k); }
                foreach (double k in new double[] { 4, 12 }) {
                    clap.Air(s.T(bar, k), 0.26, 1900, 1500, 0.8, 0.95, 0.001, 0.055, 0, 0, bar * 3 + (int)k);
                    clap.Sweep(s.T(bar, k), 0.12, 260, 165, 0.6, 0.34, 0.001, 0.035);
                }
                if (bar % 8 == 7) for (int k = 0; k < 4; ++k) clap.Air(s.T(bar, 12 + k), 0.12, 2200, 1700, 0.8, 0.25 + 0.13 * k, 0.001, 0.03, -0.3 + 0.2 * k, 0, k + 90);
            }
            if (bar >= 4 && part != 3) for (int st = 0; st < 16; ++st) {
                double v = st % 4 == 2 ? 0.95 : st % 2 == 1 ? 0.34 : 0.46;
                if (part == 0) v *= 0.45;
                drum.Air(s.T(bar, st + (st % 2 == 1 ? 0.14 : 0)), 0.09, 9400, 9400, 0.9, v, 0.001, st % 4 == 2 ? 0.030 : 0.011, 0.25, 0.25, st + bar * 16);
            }
            // the tune: in full in the third part, low and far away in the last one
            if (part >= 2) for (int k = 0; k < tune.Length; k += 3) if (tune[k] == c)
                bell.Glass(s.T(bar, tune[k + 1] * 2), tune[k + 2] - (part == 3 ? 12 : 0), part == 3 ? 0.30 : 0.44, (k % 2 == 0 ? -0.25 : 0.25), part == 3 ? 0.55 : 0.42, part == 3 ? 0.8 : 1.35);
            else { }
            if (part == 1 && bar % 2 == 1) { bell.Glass(s.T(bar, 14), chord[4] + 24, 0.13, 0.6, 0.3, 0.8); bell.Glass(s.T(bar, 15), chord[3] + 24, 0.10, -0.6, 0.3, 0.8); }
        }
        // air that rises into every new part, and the push it lands on
        foreach (int bar in new[] { 8, 16, 24, 32 }) {
            air.Air(s.T(bar - 2, 0), barLen * 2, 300, 6500, 1.2, 0.34, barLen * 1.95, 0.02, -0.5, 0.5, bar);
            air.Sweep(s.T(bar % 32, 0), 1.6, 90, 34, 0.4, 0.55, 0.004, 0.45);
            air.Air(s.T(bar % 32, 0), 2.2, 6000, 1400, 0.7, 0.30, 0.002, 0.55, 0.4, -0.4, bar + 1);
        }
        // everything steps back when the kick hits
        double[] duck = new double[pad.N];
        for (int i = 0; i < duck.Length; ++i) duck[i] = 1;
        for (int k = 0; k < kickCount; ++k) {
            int at = (int)(kicks[k] * Bus.SR);
            for (int i = 0; i < Bus.SR * 0.42; ++i) { int j = (at + i) % duck.Length; duck[j] = Math.Min(duck[j], 0.34 + 0.66 * Math.Min(1, i / (Bus.SR * 0.34))); }
        }
        pad.Tone(delegate(double u) { double p = u * 32; return 1300 + (p < 8 ? 110 * p : p < 24 ? 1700 : 1700 - 150 * (p - 24)) + 520 * Math.Sin(2 * Math.PI * u * 8); }, 0.8, false);
        pad.Tone(delegate { return 130; }, 0.7, true);
        pad.Gain(delegate(int i) { return duck[i]; });
        arp.Gain(delegate(int i) { return 0.45 + 0.55 * duck[i]; });
        bass.Gain(delegate(int i) { return 0.25 + 0.75 * duck[i]; });
        Bus arpEcho = arp.Echo(s.beat * 0.75, 0.46, 0.35), bellEcho = bell.Echo(s.beat * 0.75, 0.42, 0.4);
        Bus send = pad.Same();
        send.Add(pad, 0.32).Add(arp, 0.24).Add(arpEcho, 0.2).Add(bell, 0.5).Add(bellEcho, 0.3).Add(clap, 0.22).Add(air, 0.4);
        Bus room = send.Room(2.6, 0.42, 1.15).Tone(delegate { return 210; }, 0.7, true);
        Bus mix = pad.Same();
        mix.Add(pad, 0.80).Add(arp, 0.86).Add(arpEcho, 0.44).Add(bass, 0.47).Add(bell, 0.66).Add(bellEcho, 0.28).Add(drum, 0.62).Add(clap, 0.74).Add(air, 0.5).Add(room, 0.9);
        return mix.Shine(2600, 0.75).Drive(1.0);
    }

    // DRIFT: slow and wide, no drums, 72 beats a minute, 20 bars
    public static Bus Drift() {
        var s = new Song { beat = 60.0 / 72 };
        double seconds = 20 * 4 * s.beat, barLen = 4 * s.beat;
        Bus pad = new Bus(seconds, true), bell = pad.Same(), bass = pad.Same(), air = pad.Same(), arp = pad.Same();
        int[][] chords = { new[] { 54, 61, 65, 68, 70 }, new[] { 51, 58, 61, 66, 70 }, new[] { 58, 61, 65, 68, 72 }, new[] { 56, 61, 63, 68, 70 }, new[] { 49, 56, 60, 63, 65 } };
        int[] root = { 30, 27, 34, 32, 37 };
        int[] tune = { 0,0,77, 0,6,80, 0,10,82, 1,4,78, 1,12,77, 2,0,73, 2,6,77, 2,12,80, 3,2,82, 3,8,80, 4,0,77, 4,8,72, 4,12,75,
                       5,0,85, 5,6,82, 5,12,80, 6,4,78, 6,10,82, 7,0,80, 7,8,77, 8,2,75, 8,8,73, 8,14,75, 9,0,77, 9,10,68 };
        for (int bar = 0; bar < 20; bar += 2) {
            int c = bar / 2 % 5;
            for (int k = 0; k < 5; ++k) pad.Pad(s.T(bar, 0), barLen * 1.9, chords[c][k], 0.36, 1.5, 2.4, bar * 5 + k);
            for (int k = 2; k < 5; ++k) pad.Pad(s.T(bar, 4), barLen * 1.5, chords[c][k] + 12, 0.12, 2.2, 2.0, bar * 5 + k + 300);
            bass.Bass(s.T(bar, 0), barLen * 1.8, root[c] + 12, 0.30, 60);
            for (int st = 0; st < 32; st += 2) arp.Pluck(s.T(bar, st), chords[c][(st / 2 * 3) % 5] + 24, 0.16 * (0.6 + 0.4 * Math.Sin(st * 0.7 + bar)), Math.Sin(st * 0.5) * 0.8, 1400, 0.16);
        }
        for (int turn = 0; turn < 2; ++turn)
            for (int k = 0; k < tune.Length; k += 3)
                bell.Glass(s.T(turn * 10 + tune[k], tune[k + 1]), tune[k + 2] - (turn == 1 && k % 4 == 0 ? 12 : 0), 0.34, Math.Sin(k * 1.7) * 0.5, 0.8, 0.75);
        for (int k = 0; k < 5; ++k) air.Air(s.T(k * 4, 0), barLen * 4, 500 + 130 * k, 900 - 60 * k, 0.6, 0.13, barLen * 2, barLen, k % 2 == 0 ? -0.6 : 0.6, k % 2 == 0 ? 0.6 : -0.6, k + 60);
        pad.Tone(delegate(double u) { return 1700 + 700 * Math.Sin(2 * Math.PI * u * 4); }, 0.7, false);
        pad.Tone(delegate { return 120; }, 0.7, true);
        Bus echo = bell.Echo(s.beat * 0.75, 0.55, 0.35), run = arp.Echo(s.beat * 0.75, 0.5, 0.3);
        Bus send = pad.Same();
        send.Add(pad, 0.4).Add(bell, 0.6).Add(echo, 0.4).Add(arp, 0.5).Add(run, 0.4).Add(air, 0.3);
        Bus room = send.Room(4.4, 0.35, 1.3).Tone(delegate { return 190; }, 0.7, true);
        Bus mix = pad.Same();
        mix.Add(pad, 0.90).Add(bell, 0.62).Add(echo, 0.36).Add(arp, 0.62).Add(run, 0.42).Add(bass, 0.34).Add(air, 0.75).Add(room, 1.0);
        return mix.Shine(2200, 0.9).Drive(0.95);
    }
}
