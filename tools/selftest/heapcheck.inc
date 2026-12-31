// Only in the self-test build (plan command "heapcheck"): freed memory is filled with 0xDD and kept for a while instead of being given back, so
// the first use of something freed crashes where it happens, and a second free of the same block is written to heap.txt with both places.
namespace heapcheck {
    struct Freed {
        void* p;
        size_t n;
        void* by[14];
        unsigned short depth;
    };
    constexpr size_t SLOTS = 1 << 21, KEEP = size_t(420) << 20, BIG = size_t(1) << 20;
    Freed* g_ring = nullptr;
    size_t g_head = 0, g_tail = 0, g_bytes = 0;
    int g_told = 0;
    SRWLOCK g_lock = SRWLOCK_INIT;
    using FreeFn = void(__cdecl*)(void*);
    FreeFn g_free = nullptr;
    char g_file[1024] = {};

    void print(HANDLE f, char const* title, void* const* by, int n) {
        char line[400];
        DWORD out;
        int len = wsprintfA(line, "%s\r\n", title);
        WriteFile(f, line, len, &out, nullptr);
        for (int i = 0; i < n; ++i) {
            HMODULE m = nullptr;
            char name[260] = "?";
            GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<char const*>(by[i]), &m);
            if (m) GetModuleFileNameA(m, name, sizeof(name));
            char const* tail = strrchr(name, '\\');
            len = wsprintfA(line, "   %s + 0x%x\r\n", tail ? tail + 1 : name, static_cast<unsigned>(static_cast<char*>(by[i]) - reinterpret_cast<char*>(m)));
            WriteFile(f, line, len, &out, nullptr);
        }
    }

    // was something written into a block after it was freed?
    void look(Freed const& s, char const* when) {
        auto* c = static_cast<unsigned char*>(s.p);
        for (size_t i = 0; i < s.n; ++i) {
            if (c[i] == 0xDD) continue;
            if (g_told++ < 14) {
                HANDLE f = CreateFileA(g_file, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
                char title[200];
                unsigned v = 0;
                memcpy(&v, c + (i & ~size_t(3)), std::min<size_t>(4, s.n - (i & ~size_t(3))));
                wsprintfA(title, "WRITTEN AFTER FREE (%s): block of %u bytes, at byte %u there is now 0x%x, freed by", when, static_cast<unsigned>(s.n), static_cast<unsigned>(i), v);
                print(f, title, s.by, s.depth);
                CloseHandle(f);
            }
            memset(s.p, 0xDD, s.n);
            return;
        }
    }
    void sweep(char const* when) {
        if (!g_ring) return;
        AcquireSRWLockExclusive(&g_lock);
        for (size_t i = g_head; i != g_tail; i = (i + 1) % SLOTS) look(g_ring[i], when);
        ReleaseSRWLockExclusive(&g_lock);
    }

    // retain / release of something that is gone already
    using CountFn = void(*)(cocos2d::CCObject*);
    CountFn g_release = nullptr, g_retain = nullptr;
    int g_counts = 0;
    // which member of which player held it (copies of their memory, made before the level closes)
    std::array<std::vector<void*>, 4> g_players;
    char const* const WHO[4] = { "player1", "player2", "ghost1", "ghost2" };
    void remember() {
        auto* l = GameManager::get()->m_playLayer;
        PlayerObject* ps[4] = { l->m_player1, l->m_player2, synca::buf.ghost1, synca::buf.ghost2 };
        for (int i = 0; i < 4; ++i) {
            g_players[i].assign(sizeof(PlayerObject) / 8, nullptr);
            if (ps[i]) memcpy(g_players[i].data(), ps[i], g_players[i].size() * 8);
        }
    }
    void gone(cocos2d::CCObject* o, char const* what) {
        if (o->m_uReference < 0xDDDD0000u || o->m_uReference > 0xDDDEFFFFu || g_counts++ > 8) return;
        HANDLE f = CreateFileA(g_file, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
        void* now[24];
        int d = CaptureStackBackTrace(1, 24, now, nullptr);
        print(f, what, now, d);
        for (int i = 0; i < 4; ++i) for (size_t k = 0; k < g_players[i].size(); ++k) {
            if (g_players[i][k] != o) continue;
            char t[160];
            wsprintfA(t, "   it is in %s at offset 0x%x", WHO[i], static_cast<unsigned>(k * 8));
            print(f, t, nullptr, 0);
        }
        CloseHandle(f);
    }
    void doRelease(cocos2d::CCObject* o) { if (o) gone(o, "RELEASE OF SOMETHING FREED by"); g_release(o); }
    void doRetain(cocos2d::CCObject* o) { if (o) gone(o, "RETAIN OF SOMETHING FREED by"); g_retain(o); }

    void __cdecl hold(void* p) {
        if (!p) return;
        size_t n = _msize(p);
        if (n > BIG || n == 0 || n == static_cast<size_t>(-1)) return g_free(p);
        AcquireSRWLockExclusive(&g_lock);
        auto* c = static_cast<unsigned char*>(p);
        bool again = n >= 8;
        for (size_t i = 0; again && i < std::min<size_t>(n, 64); ++i) again = c[i] == 0xDD;
        if (again) {
            for (size_t i = g_head; i != g_tail && again; i = (i + 1) % SLOTS) {
                if (g_ring[i].p != p) continue;
                if (g_told++ < 12) {
                    HANDLE f = CreateFileA(g_file, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
                    void* now[24];
                    int d = CaptureStackBackTrace(1, 24, now, nullptr);
                    print(f, "FREED TWICE, the second time by", now, d);
                    print(f, "  the first time by", g_ring[i].by, g_ring[i].depth);
                    CloseHandle(f);
                }
                ReleaseSRWLockExclusive(&g_lock);
                return;
            }
        }
        while (g_head != g_tail && (g_bytes + n > KEEP || (g_tail + 1) % SLOTS == g_head)) {
            auto& old = g_ring[g_head];
            g_bytes -= old.n;
            look(old, "seen when it was given back");
            g_free(old.p);
            g_head = (g_head + 1) % SLOTS;
        }
        auto& slot = g_ring[g_tail];
        slot.p = p;
        slot.n = n;
        slot.depth = CaptureStackBackTrace(1, 14, slot.by, nullptr);
        g_tail = (g_tail + 1) % SLOTS;
        g_bytes += n;
        memset(p, 0xDD, n);
        ReleaseSRWLockExclusive(&g_lock);
    }

    int patch(HMODULE m) {
        auto* base = reinterpret_cast<char*>(m);
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
        auto dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!dir.VirtualAddress) return 0;
        int done = 0;
        for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
            if (!d->OriginalFirstThunk) continue;
            auto* names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
            auto* places = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
            for (; names->u1.AddressOfData; ++names, ++places) {
                if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
                char const* name = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
                ULONGLONG with = 0;
                if (strcmp(name, "free") == 0) with = reinterpret_cast<ULONGLONG>(&hold);
                else if (strstr(name, "?release@CCObject@")) g_release = reinterpret_cast<CountFn>(places->u1.Function), with = reinterpret_cast<ULONGLONG>(&doRelease);
                else if (strstr(name, "?retain@CCObject@")) g_retain = reinterpret_cast<CountFn>(places->u1.Function), with = reinterpret_cast<ULONGLONG>(&doRetain);
                if (!with) continue;
                DWORD old;
                if (!VirtualProtect(&places->u1.Function, 8, PAGE_READWRITE, &old)) continue;
                places->u1.Function = with;
                VirtualProtect(&places->u1.Function, 8, old, &old);
                ++done;
            }
        }
        return done;
    }

    void start(std::string const& out) {
        if (g_ring) return;
        g_free = reinterpret_cast<FreeFn>(GetProcAddress(GetModuleHandleA("ucrtbase.dll"), "free"));
        if (!g_free) return lab::note("heapcheck: no free");
        g_ring = static_cast<Freed*>(VirtualAlloc(nullptr, sizeof(Freed) * SLOTS, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        strcpy_s(g_file, (out + "\\heap.txt").c_str());
        DeleteFileA(g_file);
        HMODULE self = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<char const*>(&hold), &self);
        int a = patch(GetModuleHandleA(nullptr)), b = patch(GetModuleHandleA("libcocos2d.dll")), c = patch(self);
        lab::g_before = [] { remember(); };
        lab::g_sweep = [] { sweep("seen after leaving the level"); };
        lab::note("offsets: mainLayer {:x} dashRing {:x} logTop {:x} portal {:x}", offsetof(PlayerObject, m_mainLayer), offsetof(PlayerObject, m_dashRing), offsetof(PlayerObject, m_collisionLogTop), offsetof(PlayerObject, m_lastActivatedPortal));
        lab::note("offsets: ghostTrail {:x} regularTrail {:x} shipStreak {:x} waveTrail {:x} dashSprites {:x} fireTop {:x} | HardStreak {} CCMotionStreak {}", offsetof(PlayerObject, m_ghostTrail), offsetof(PlayerObject, m_regularTrail),
            offsetof(PlayerObject, m_shipStreak), offsetof(PlayerObject, m_waveTrail), offsetof(PlayerObject, m_dashSpritesContainer), offsetof(PlayerObject, m_swingFireTop), sizeof(HardStreak), sizeof(CCMotionStreak));
        lab::note("heapcheck on: game {}, cocos {}, mod {}", a, b, c);
    }
}