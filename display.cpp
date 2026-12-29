// Display tab: brightness, contrast, gamma, digital vibrance and hue for the whole game picture, so you do not have to change the settings
// of your monitor every time you start Geometry Dash. Windows only (the phone has no Display tab).
//
// Where the colours are changed (the switch "Only on my monitor" decides; it is on by default):
//
//   ON  (monitor only)
//     brightness, contrast, gamma  -> the colour table of the monitor itself (SetDeviceGammaRamp, the same thing the NVIDIA / AMD control
//                                     panels and f.lux use). It is applied by the graphics card on the way to the screen, after everything a
//                                     capture can see, so OBS, Discord and any screen share never get it. Checked on this kind of setup:
//                                     a screen grab of a white window stayed pure white while the ramp dimmed the monitor.
//     vibrance, hue                -> a colour effect on the screen (the Windows magnification API). OBS "Game Capture" and window shares
//                                     take the picture from the game itself and miss it; a capture of the whole screen shows it, because the
//                                     effect is part of what Windows puts on the desktop. It only runs while Geometry Dash is the window in
//                                     front and Windows removes it by itself when the game closes.
//   OFF (or when Windows refuses either of the two above)
//     the old way: just before the finished frame is shown, the picture is copied into a texture and drawn back over the whole window through
//     a small shader. Everything that records the game picture (OBS Game Capture too) sees that.
//
// Nothing is done while every slider is at 50% (the game as it is) or the main switch is off. Every piece of OpenGL state that is touched is
// put back afterwards, because the game caches its own. The monitor's colour table is put back when the game closes, when the switch goes
// off, and at the next start if the game crashed in between (a small marker file remembers it).
#ifdef GEODE_IS_WINDOWS
#include <Windows.h>
#endif
#include "engine.hpp"

using namespace synca;

#ifdef GEODE_IS_WINDOWS

#include <Geode/modify/CCEGLView.hpp>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

    // ================= the shader (the picture itself; also the fallback) =================

    char const* const VERTEX_SHADER =
        "attribute vec2 a_pos;\n"
        "varying vec2 v_uv;\n"
        "void main() {\n"
        "    v_uv = a_pos * 0.5 + 0.5;\n"
        "    gl_Position = vec4(a_pos, 0.0, 1.0);\n"
        "}\n";

    char const* const FRAGMENT_SHADER =
        "varying vec2 v_uv;\n"
        "uniform sampler2D u_tex;\n"
        "uniform mat3 u_color;\n"
        "uniform float u_bright;\n"
        "uniform float u_contrast;\n"
        "uniform float u_gamma;\n"
        "void main() {\n"
        "    vec3 c = texture2D(u_tex, v_uv).rgb;\n"
        "    c = u_color * c;\n"
        "    c = (c - 0.5) * u_contrast + 0.5 + u_bright;\n"
        "    c = pow(clamp(c, 0.0, 1.0), vec3(u_gamma));\n"
        "    gl_FragColor = vec4(c, 1.0);\n"
        "}\n";

    GLuint s_program = 0;
    GLuint s_texture = 0;
    GLint s_width = 0;
    GLint s_height = 0;
    GLint s_uTex = -1, s_uColor = -1, s_uBright = -1, s_uContrast = -1, s_uGamma = -1;
    bool s_failed = false;

    GLuint compileShader(GLenum type, char const* source) {
        GLuint shader = glCreateShader(type);
        if (!shader) return 0;
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            glDeleteShader(shader);
            return 0;
        }
        return shader;
    }

    bool ensureProgram() {
        if (s_program) return true;
        GLuint vertex = compileShader(GL_VERTEX_SHADER, VERTEX_SHADER);
        GLuint fragment = compileShader(GL_FRAGMENT_SHADER, FRAGMENT_SHADER);
        if (!vertex || !fragment) {
            if (vertex) glDeleteShader(vertex);
            if (fragment) glDeleteShader(fragment);
            return false;
        }
        GLuint program = glCreateProgram();
        glAttachShader(program, vertex);
        glAttachShader(program, fragment);
        glBindAttribLocation(program, 0, "a_pos");
        glLinkProgram(program);
        glDeleteShader(vertex);
        glDeleteShader(fragment);
        GLint ok = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok) {
            glDeleteProgram(program);
            return false;
        }
        s_program = program;
        s_uTex = glGetUniformLocation(program, "u_tex");
        s_uColor = glGetUniformLocation(program, "u_color");
        s_uBright = glGetUniformLocation(program, "u_bright");
        s_uContrast = glGetUniformLocation(program, "u_contrast");
        s_uGamma = glGetUniformLocation(program, "u_gamma");
        return true;
    }

    // ================= the numbers behind the sliders (one set of maths for the shader, the ramp and the screen effect) =================

    // brightness (an offset), contrast (a slope around the middle) and gamma (an exponent): out = pow(clamp((in - 0.5) * contrast + 0.5 + bright), 1 / gamma)
    struct Tone {
        float bright = 0.f;
        float contrast = 1.f;
        float gamma = 1.f;
    };

    Tone toneFromSliders() {
        Tone tone;
        tone.bright = (static_cast<float>(display.brightness) - 50.f) / 50.f * 0.35f;
        float contrastValue = static_cast<float>(display.contrast);
        tone.contrast = contrastValue <= 50.f ? 0.4f + 0.6f * (contrastValue / 50.f) : 1.f + (contrastValue - 50.f) / 50.f;
        float gammaValue = static_cast<float>(display.gamma);
        tone.gamma = gammaValue <= 50.f ? 0.5f + 0.5f * (gammaValue / 50.f) : 1.f + (gammaValue - 50.f) / 50.f;
        return tone;
    }

    float toneCurve(Tone const& tone, float v) {
        float c = std::clamp((v - 0.5f) * tone.contrast + 0.5f + tone.bright, 0.f, 1.f);
        return std::pow(c, 1.f / tone.gamma);
    }

    // saturation (digital vibrance) and hue as one 3x3 colour matrix: out = m * in
    void colorMatrixRows(float m[3][3]) {
        float vib = static_cast<float>(display.vibrance);
        float saturation = vib <= 50.f ? vib / 50.f : 1.f + (vib - 50.f) / 50.f;
        float angle = (static_cast<float>(display.hue) - 50.f) / 50.f * 3.14159265f;
        float c = std::cos(angle), s = std::sin(angle);
        float hue[3][3] = {
            { 0.299f + 0.701f * c + 0.168f * s, 0.587f - 0.587f * c + 0.330f * s, 0.114f - 0.114f * c - 0.497f * s },
            { 0.299f - 0.299f * c - 0.328f * s, 0.587f + 0.413f * c + 0.035f * s, 0.114f - 0.114f * c + 0.292f * s },
            { 0.299f - 0.300f * c + 1.250f * s, 0.587f - 0.588f * c - 1.050f * s, 0.114f + 0.886f * c - 0.203f * s },
        };
        float lr = 0.299f, lg = 0.587f, lb = 0.114f;
        float sat[3][3] = {
            { lr * (1.f - saturation) + saturation, lg * (1.f - saturation), lb * (1.f - saturation) },
            { lr * (1.f - saturation), lg * (1.f - saturation) + saturation, lb * (1.f - saturation) },
            { lr * (1.f - saturation), lg * (1.f - saturation), lb * (1.f - saturation) + saturation },
        };
        for (int r = 0; r < 3; ++r) {
            for (int k = 0; k < 3; ++k) {
                m[r][k] = sat[r][0] * hue[0][k] + sat[r][1] * hue[1][k] + sat[r][2] * hue[2][k];
            }
        }
    }

    // ================= the shader path =================

    // what the shader has to do: the part of the sliders nothing else is taking care of (the others are left at "unchanged")
    void drawShader(bool withTone, bool withColor) {
        if (s_failed || (!withTone && !withColor)) return;
        GLint viewport[4];
        glGetIntegerv(GL_VIEWPORT, viewport);
        if (viewport[2] <= 0 || viewport[3] <= 0) return;
        if (!ensureProgram()) {
            s_failed = true;
            return;
        }

        // remember what the game had set
        GLint prevProgram = 0, prevTexture = 0, prevActive = 0, prevArrayBuffer = 0, prevAttrib0 = 0;
        glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActive);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevArrayBuffer);
        glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &prevAttrib0);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTexture);
        GLboolean blend = glIsEnabled(GL_BLEND);
        GLboolean depth = glIsEnabled(GL_DEPTH_TEST);
        GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
        GLboolean cull = glIsEnabled(GL_CULL_FACE);
        GLboolean mask[4];
        glGetBooleanv(GL_COLOR_WRITEMASK, mask);

        // copy the finished frame
        if (!s_texture) glGenTextures(1, &s_texture);
        glBindTexture(GL_TEXTURE_2D, s_texture);
        if (s_width != viewport[2] || s_height != viewport[3]) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, viewport[2], viewport[3], 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            s_width = viewport[2];
            s_height = viewport[3];
        }
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, viewport[0], viewport[1], viewport[2], viewport[3]);

        // draw it back through the shader
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_CULL_FACE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUseProgram(s_program);

        float matrixRows[3][3] = { { 1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f }, { 0.f, 0.f, 1.f } };
        if (withColor) colorMatrixRows(matrixRows);
        float matrix[9];   // uploaded column by column
        for (int col = 0; col < 3; ++col) {
            for (int row = 0; row < 3; ++row) matrix[col * 3 + row] = matrixRows[row][col];
        }
        Tone tone;
        if (withTone) tone = toneFromSliders();
        glUniform1i(s_uTex, 0);
        glUniformMatrix3fv(s_uColor, 1, GL_FALSE, matrix);
        glUniform1f(s_uBright, tone.bright);
        glUniform1f(s_uContrast, tone.contrast);
        glUniform1f(s_uGamma, 1.f / tone.gamma);
        static float const QUAD[8] = { -1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f };
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, QUAD);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        // put everything back
        if (!prevAttrib0) glDisableVertexAttribArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(prevArrayBuffer));
        glUseProgram(static_cast<GLuint>(prevProgram));
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTexture));
        glActiveTexture(static_cast<GLenum>(prevActive));
        glColorMask(mask[0], mask[1], mask[2], mask[3]);
        if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        if (scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
        if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    }

    // ================= the monitor's colour table (brightness, contrast, gamma) =================

    using Ramp = std::array<WORD, 768>;   // 256 entries each for red, green and blue: the layout SetDeviceGammaRamp wants

    // the table Windows starts with: entry i is i * 256 (so "white" is 65280, not 65535)
    constexpr float RAMP_TOP = 65280.f;

    struct RampState {
        std::wstring device;     // the monitor the game is on, like "\\.\DISPLAY1"
        Ramp original {};        // what that monitor had before we touched it
        bool applied = false;    // our table is on the monitor right now
        Tone shown;              // the settings that table was built from
        float strength = 1.f;    // 1 = as asked; lower when Windows refused the table and a milder one was taken
    } s_ramp;

    bool s_rampFailed = false;   // Windows (or the driver) will not take a table on this setup: the shader does the work instead

    // asked once while the game runs, so putting things back when the game closes never has to look anything up
    std::filesystem::path const& markerPath() {
        static std::filesystem::path const path = synca::compat::saveDir() / "display-ramp-dirty";
        return path;
    }

    HDC openMonitorDC(std::wstring const& device) {
        return CreateDCW(L"DISPLAY", device.c_str(), nullptr, nullptr);
    }

    bool readRamp(std::wstring const& device, Ramp& out) {
        HDC dc = openMonitorDC(device);
        if (!dc) return false;
        bool ok = GetDeviceGammaRamp(dc, out.data()) != FALSE;
        DeleteDC(dc);
        return ok;
    }

    bool writeRamp(std::wstring const& device, Ramp const& ramp) {
        HDC dc = openMonitorDC(device);
        if (!dc) return false;
        bool ok = SetDeviceGammaRamp(dc, const_cast<WORD*>(ramp.data())) != FALSE;
        DeleteDC(dc);
        return ok;
    }

    Ramp identityRamp() {
        Ramp ramp {};
        for (int i = 0; i < 256; ++i) {
            WORD value = static_cast<WORD>(i * 256);
            ramp[i] = value;
            ramp[256 + i] = value;
            ramp[512 + i] = value;
        }
        return ramp;
    }

    // the table for these settings; `strength` pulls it back toward "unchanged" (Windows refuses tables that stray too far from it)
    Ramp buildRamp(Tone const& tone, float strength) {
        Ramp ramp {};
        for (int i = 0; i < 256; ++i) {
            float v = static_cast<float>(i) / 255.f;
            float out = v + (toneCurve(tone, v) - v) * strength;
            WORD value = static_cast<WORD>(std::lround(std::clamp(out, 0.f, 1.f) * RAMP_TOP));
            ramp[i] = value;
            ramp[256 + i] = value;
            ramp[512 + i] = value;
        }
        // the table must never run backwards
        for (int channel = 0; channel < 3; ++channel) {
            for (int i = 1; i < 256; ++i) ramp[channel * 256 + i] = std::max(ramp[channel * 256 + i], ramp[channel * 256 + i - 1]);
        }
        return ramp;
    }

    void writeMarker(std::wstring const& device) {
        std::error_code ignored;
        std::filesystem::create_directories(markerPath().parent_path(), ignored);
        std::ofstream file(markerPath(), std::ios::binary | std::ios::trunc);
        if (file) {
            std::string narrow(device.begin(), device.end());
            file << narrow;
        }
    }

    void clearMarker() {
        std::error_code ignored;
        std::filesystem::remove(markerPath(), ignored);
    }

    // put the monitor's own table back
    void restoreRamp() {
        if (!s_ramp.applied) return;
        if (!writeRamp(s_ramp.device, s_ramp.original)) writeRamp(s_ramp.device, identityRamp());
        s_ramp.applied = false;
        clearMarker();
    }

    // make the monitor show the tone. Returns false when Windows refuses every table (then the shader takes over).
    bool applyRamp(std::wstring const& device, Tone const& tone) {
        if (s_ramp.applied && s_ramp.device != device) restoreRamp();
        if (!s_ramp.applied) {
            Ramp current {};
            if (!readRamp(device, current)) return false;
            s_ramp.original = current;
            s_ramp.device = device;
            writeMarker(device);
        }
        else if (std::abs(s_ramp.shown.bright - tone.bright) < 1e-4f && std::abs(s_ramp.shown.contrast - tone.contrast) < 1e-4f
                 && std::abs(s_ramp.shown.gamma - tone.gamma) < 1e-4f) {
            return true;   // already showing exactly this
        }
        static constexpr float STRENGTHS[5] = { 1.f, 0.8f, 0.6f, 0.4f, 0.2f };
        for (float strength : STRENGTHS) {
            if (writeRamp(device, buildRamp(tone, strength))) {
                s_ramp.applied = true;
                s_ramp.shown = tone;
                s_ramp.strength = strength;
                return true;
            }
        }
        // nothing was accepted: leave the monitor as it was (whatever table of ours was on it comes off, so the shader is not stacked on top)
        restoreRamp();
        clearMarker();
        return false;
    }

    // ================= the screen effect (vibrance, hue): Windows' magnification API, loaded only when needed =================

    struct MagEffect {
        float transform[5][5];
    };
    using MagInitializeFn = BOOL(WINAPI*)();
    using MagUninitializeFn = BOOL(WINAPI*)();
    using MagSetEffectFn = BOOL(WINAPI*)(MagEffect*);

    struct MagState {
        HMODULE module = nullptr;
        MagInitializeFn init = nullptr;
        MagUninitializeFn uninit = nullptr;
        MagSetEffectFn setEffect = nullptr;
        bool ready = false;      // MagInitialize worked
        bool active = false;     // our effect is on the screen right now
        std::array<float, 9> shown {};
    } s_mag;

    bool s_magFailed = false;

    bool ensureMag() {
        if (s_mag.ready) return true;
        if (s_magFailed) return false;
        s_mag.module = LoadLibraryW(L"Magnification.dll");
        if (!s_mag.module) {
            s_magFailed = true;
            return false;
        }
        s_mag.init = reinterpret_cast<MagInitializeFn>(GetProcAddress(s_mag.module, "MagInitialize"));
        s_mag.uninit = reinterpret_cast<MagUninitializeFn>(GetProcAddress(s_mag.module, "MagUninitialize"));
        s_mag.setEffect = reinterpret_cast<MagSetEffectFn>(GetProcAddress(s_mag.module, "MagSetFullscreenColorEffect"));
        if (!s_mag.init || !s_mag.uninit || !s_mag.setEffect || !s_mag.init()) {
            s_magFailed = true;
            return false;
        }
        s_mag.ready = true;
        return true;
    }

    bool setMagMatrix(float const m[3][3]) {
        MagEffect effect {};
        // the effect is [r g b a 1] x matrix, so the 3x3 colour matrix goes in transposed; the fifth row would add a constant
        for (int in = 0; in < 3; ++in) {
            for (int out = 0; out < 3; ++out) effect.transform[in][out] = m[out][in];
        }
        effect.transform[3][3] = 1.f;
        effect.transform[4][4] = 1.f;
        return s_mag.setEffect(&effect) != FALSE;
    }

    void clearMag() {
        if (!s_mag.ready || !s_mag.active) return;
        float identity[3][3] = { { 1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f }, { 0.f, 0.f, 1.f } };
        setMagMatrix(identity);
        s_mag.active = false;
    }

    // the game is closing (Geode's exit event runs while every library is still loaded): put the monitor and the screen back
    void restoreEverything() {
        restoreRamp();
        clearMag();
        if (s_mag.ready && s_mag.uninit) {
            s_mag.uninit();
            s_mag.ready = false;
        }
    }

    // switch the effect on for these sliders. Returns false when Windows will not do it (then the shader takes over).
    bool applyMag() {
        if (!ensureMag()) return false;
        float m[3][3];
        colorMatrixRows(m);
        std::array<float, 9> flat {};
        for (int r = 0; r < 3; ++r) {
            for (int k = 0; k < 3; ++k) flat[r * 3 + k] = m[r][k];
        }
        if (s_mag.active && flat == s_mag.shown) return true;
        if (!setMagMatrix(m)) {
            s_magFailed = true;
            s_mag.active = false;
            return false;
        }
        s_mag.active = true;
        s_mag.shown = flat;
        return true;
    }

    // ================= deciding what goes where =================

    HWND gameWindow() {
        static DWORD const thread = GetCurrentThreadId();
        struct Finder {
            HWND best = nullptr;
            long area = 0;
        } finder;
        EnumThreadWindows(thread, [](HWND window, LPARAM param) -> BOOL {
            auto* f = reinterpret_cast<Finder*>(param);
            if (!IsWindowVisible(window)) return TRUE;
            RECT rect {};
            if (!GetWindowRect(window, &rect)) return TRUE;
            long area = (rect.right - rect.left) * (rect.bottom - rect.top);
            if (area > f->area) {
                f->area = area;
                f->best = window;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&finder));
        return finder.best;
    }

    bool monitorOf(HWND window, std::wstring& device) {
        HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW info {};
        info.cbSize = sizeof(info);
        if (!monitor || !GetMonitorInfoW(monitor, &info)) return false;
        device = info.szDevice;
        return true;
    }

    // runs every frame (it is cheap: nothing is called unless something changed). Decides, per group of sliders, who does the work.
    void updateRoutes() {
        static bool lastMonitorMode = display.monitor;
        if (lastMonitorMode != display.monitor) {
            // the switch was flipped: give Windows another chance
            lastMonitorMode = display.monitor;
            s_rampFailed = false;
            s_magFailed = false;
        }
        bool wantTone = display.on && !displayToneNeutral();
        bool wantColor = display.on && !displayColorNeutral();
        displayRoute.tone = 0;
        displayRoute.color = 0;
        displayRoute.softened = false;
        if (!wantTone && !wantColor) {
            // nothing to show: make sure nothing of ours is left on the monitor or the screen
            restoreRamp();
            clearMag();
            return;
        }

        if (!display.monitor) {
            restoreRamp();
            clearMag();
            if (wantTone) displayRoute.tone = 2;
            if (wantColor) displayRoute.color = 2;
            return;
        }

        // brightness / contrast / gamma: the monitor's table, for as long as the game's window is up (not minimised)
        HWND window = gameWindow();
        bool visible = window && IsWindowVisible(window) && !IsIconic(window);
        if (wantTone) {
            bool done = false;
            if (!s_rampFailed) {
                std::wstring device;
                if (visible && monitorOf(window, device)) {
                    if (applyRamp(device, toneFromSliders())) done = true;
                    else s_rampFailed = true;
                }
                else {
                    restoreRamp();   // minimised: the monitor goes back to normal until the window is up again
                    done = true;
                }
            }
            displayRoute.tone = done ? 1 : 2;
            displayRoute.softened = done && s_ramp.applied && s_ramp.strength < 0.99f;
        }
        else {
            restoreRamp();
        }

        // vibrance / hue: the screen effect, only while the game is the window in front (it colours the whole screen)
        if (wantColor) {
            bool done = false;
            if (!s_magFailed) {
                bool front = window && GetForegroundWindow() == window;
                if (front) {
                    if (applyMag()) done = true;
                }
                else {
                    clearMag();
                    done = !s_magFailed;
                }
            }
            displayRoute.color = done ? 3 : 2;
        }
        else {
            clearMag();
        }
    }

    void drawDisplay() {
        updateRoutes();
        bool tone = displayRoute.tone == 2;
        bool color = displayRoute.color == 2;
        if (!tone && !color) return;
        drawShader(tone, color);
        if (s_failed) {
            // the shader cannot run on this graphics card either: nothing is being changed, and the Display tab says so
            if (tone) displayRoute.tone = 0;
            if (color) displayRoute.color = 0;
        }
    }

}

namespace synca {

    // at start: a game that crashed while the monitor's table was ours left the monitor tinted. The marker file says which monitor.
    void displayRecover() {
        std::error_code ignored;
        if (!std::filesystem::exists(markerPath(), ignored)) return;
        std::string narrow;
        {
            std::ifstream file(markerPath(), std::ios::binary);
            if (file) std::getline(file, narrow);
        }
        if (!narrow.empty()) {
            std::wstring device(narrow.begin(), narrow.end());
            writeRamp(device, identityRamp());
        }
        clearMarker();
    }

}

class $modify(SyncaDisplayView, CCEGLView) {
    void swapBuffers() {
        drawDisplay();
        CCEGLView::swapBuffers();
    }
};

$on_game(Exiting) {
    restoreEverything();
}

#endif

$on_mod(Loaded) {
    synca::displayLoad();
#ifdef GEODE_IS_WINDOWS
    synca::displayRecover();
#endif
}
