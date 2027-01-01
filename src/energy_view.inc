// JumpIcon: a gamemode's icon that jumps out of its row, turns in 3D and lands in the hexagon (the light it is drawn with: energy.hpp).

namespace energy {
    // where the cursor is from `at` (a point in the node), -1..1 both ways; `now` follows it softly
    inline void lookAt(CCNode* node, CCPoint const& at, CCPoint& now, float dt) {
        CCPoint want(0.f, 0.f);
#ifdef GEODE_IS_WINDOWS
        auto win = CCDirector::get()->getWinSize();
        CCPoint d = geode::cocos::getMousePos() - node->convertToWorldSpace(at);
        want = CCPoint(std::clamp(d.x / (win.width * 0.3f), -1.f, 1.f), std::clamp(d.y / (win.height * 0.35f), -1.f, 1.f));
#endif
        now = now + (want - now) * (1.f - std::exp(-dt * 8.f));
    }

    // THE HEXAGONS BEHIND THE ICON on Home: two thick frames that turn in 3D, each its own way, and lean to the cursor
    class HexFrames : public CCNode {
        struct V3 { float x, y, z; };
        struct Face { float z; CCPoint p[4]; float lit, shine; };
        static constexpr int PARTS = 3;   // (a side in pieces: the two frames go through each other, and the pieces are painted from the back)
        float m_r = 100.f, m_t = 0.7f;
        CCPoint m_look { 0.f, 0.f };
        std::vector<Face> m_faces;
        Mesh m_mesh;

        void build() {
            m_faces.clear();
            for (int f = 0; f < 2; ++f) {
                float yaw = m_t * (f ? -0.52f : 0.38f) + (f ? 1.1f : 0.f) + 0.5f * m_look.x, pitch = 0.42f * std::sin(m_t * (f ? 0.31f : 0.43f) + f) - 0.4f * m_look.y, roll = m_t * (f ? 0.17f : -0.23f);
                float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch), size = m_r * (f ? 0.82f : 1.f), deep = m_r * 0.075f;
                float ring[4] = { size, size, size * 0.84f, size * 0.84f }, side[4] = { deep, -deep, -deep, deep };
                auto at = [&](int k, float u, float r, float z) {
                    float a = roll + 1.0471976f * static_cast<float>(k), b = a + 1.0471976f;
                    float x = (std::cos(a) * (1.f - u) + std::cos(b) * u) * r, y = (std::sin(a) * (1.f - u) + std::sin(b) * u) * r;
                    float x2 = x * cy + z * sy, z2 = z * cy - x * sy;
                    return V3 { x2, y * cp - z2 * sp, y * sp + z2 * cp };
                };
                for (int k = 0; k < 6; ++k) for (int j = 0; j < PARTS; ++j) {
                    float u0 = static_cast<float>(j) / PARTS, u1 = static_cast<float>(j + 1) / PARTS;
                    V3 mid = at(k, (u0 + u1) / 2.f, size * 0.92f, 0.f);
                    for (int c = 0; c < 4; ++c) {
                        int d = (c + 1) % 4;
                        V3 q[4] = { at(k, u0, ring[c], side[c]), at(k, u1, ring[c], side[c]), at(k, u1, ring[d], side[d]), at(k, u0, ring[d], side[d]) };
                        V3 a { q[1].x - q[0].x, q[1].y - q[0].y, q[1].z - q[0].z }, b { q[3].x - q[0].x, q[3].y - q[0].y, q[3].z - q[0].z };
                        V3 n { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
                        V3 o { (q[0].x + q[2].x) / 2.f, (q[0].y + q[2].y) / 2.f, (q[0].z + q[2].z) / 2.f };
                        float l = std::max(1e-3f, std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z));
                        if (n.x * (o.x - mid.x) + n.y * (o.y - mid.y) + n.z * (o.z - mid.z) < 0.f) l = -l;   // (it points out of the bar)
                        n = { n.x / l, n.y / l, n.z / l };
                        float eye = m_r * 5.f;
                        if (n.z * (eye - o.z) - n.x * o.x - n.y * o.y <= 0.f) continue;
                        Face face;
                        face.z = o.z;
                        for (int i = 0; i < 4; ++i) face.p[i] = CCPoint(q[i].x, q[i].y) * (eye / (eye - q[i].z));
                        face.lit = std::clamp(0.16f + 0.84f * std::max(0.f, -0.38f * n.x + 0.66f * n.y + 0.65f * n.z), 0.f, 1.f);
                        face.shine = std::pow(0.5f + 0.5f * std::sin((static_cast<float>(k) + u0) * 1.0471976f - m_t * 1.9f), 6.f);
                        m_faces.push_back(face);
                    }
                }
            }
            std::sort(m_faces.begin(), m_faces.end(), [](Face const& a, Face const& b) { return a.z < b.z; });
            auto tone = themeColor({ 176, 96, 255 }), hot = themeColor({ 255, 206, 240 });
            m_mesh.v.clear();
            static std::vector<float> const ends { 0.f, 1.f };
            for (auto const& f : m_faces) {
                auto fill = col(mix({ 12, 6, 20 }, mix(tone, hot, 0.5f * f.shine), f.lit * (0.55f + 0.35f * f.shine)), 0.94f);
                m_mesh.quad(f.p[0], f.p[1], fill, fill, f.p[3], f.p[2], fill, fill);
                for (int e = 0; e < 2; ++e) {   // the long edges catch the light
                    CCPoint a = f.p[e ? 3 : 0], b = f.p[e ? 2 : 1], d = b - a;
                    float l = std::max(1e-3f, ccpLength(d));
                    CCPoint n(-d.y / l, d.x / l);
                    m_mesh.band(ends, [&](float t, float off) { return a + d * t + n * off; }, [](float) { return 0.5f; }, [&](float) { return col(mix(tone, hot, 0.6f), 0.25f + 0.55f * f.lit, 0.4f); });
                }
            }
        }

    public:
        static HexFrames* create(float radius) {
            auto* h = new HexFrames();
            if (!h->init()) {
                delete h;
                return nullptr;
            }
            h->autorelease();
            h->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
            h->m_r = radius;
            h->build();
            if (on()) h->scheduleUpdate();
            return h;
        }
        void update(float dt) override {
            if (!geode::cocos::nodeIsVisible(this)) return;
            dt = std::min(dt, 0.05f);
            m_t += dt;
            lookAt(this, { 0.f, 0.f }, m_look, dt);
            build();
        }
        void draw() override { m_mesh.draw(this); }
    };

    // A GAMEMODE'S ICON IN 3D. The picture stays flat: a few copies of it stand one behind the other (the ones inside darker), and all of them
    // are squeezed and moved the way a thick icon looks when it turns
    class JumpIcon : public CCNode {
        static constexpr int FACES = 7;
        static constexpr float THICK = 1.25f, FLIGHT = 0.62f, SQUAT = 0.10f;
        std::vector<CCNode*> m_face;
        std::vector<float> m_base;
        CCNode* m_body = nullptr;
        CCPoint m_from, m_to, m_look { 0.f, 0.f };
        float m_scale = 1.f, m_fromScale = 1.f, m_t = 0.f, m_time = 0.f, m_out = -1.f;
        bool m_flying = false, m_live = false, m_front = true, m_ordered = false;
        struct Mark {
            CCPoint at;
            float t;
        };
        std::vector<Mark> m_way;
        Mesh m_mesh;

        // yaw turns it round its height, pitch over its width, roll flat; `s` = its size
        void pose(CCPoint const& at, float yaw, float pitch, float roll, float sx, float sy) {
            m_body->setPosition(at);
            m_body->setRotation(roll);
            m_body->setScaleX(m_scale * sx);
            m_body->setScaleY(m_scale * sy);
            float cy = std::cos(yaw), cp = std::cos(pitch), wide = std::copysign(std::max(std::abs(cy), 0.07f), cy);
            bool front = cy * cp >= 0.f;
            for (size_t i = 0; i < m_face.size(); ++i) {
                float d = (static_cast<float>(i) - static_cast<float>(m_face.size() - 1) * 0.5f) * THICK;
                m_face[i]->setPosition({ d * std::sin(yaw), -d * std::sin(pitch) * cy });
                m_face[i]->setScaleX(m_base[i] * wide);
                m_face[i]->setScaleY(m_base[i] * std::copysign(std::max(std::abs(cp), 0.07f), cp));
            }
            if (front != m_front || !m_ordered) {
                m_front = front;
                m_ordered = true;
                for (size_t i = 0; i < m_face.size(); ++i) m_body->reorderChild(m_face[i], static_cast<int>(front ? i : m_face.size() - 1 - i));
            }
        }

    public:
        // `scale` = its size where it stands in the end; mode -1 = the dash orb
        static JumpIcon* create(int mode, CCPoint const& to, float scale, int faces = FACES) {
            auto* j = new JumpIcon();
            if (!j->init()) {
                delete j;
                return nullptr;
            }
            j->autorelease();
            j->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
            j->m_to = j->m_from = to;
            j->m_scale = scale;
            j->m_live = on();
            j->m_body = CCNode::create();
            j->addChild(j->m_body, 1);
            auto* gm = GameManager::get();
            auto dark = [](ccColor3B c, float k) { return ccColor3B { static_cast<GLubyte>(c.r * k), static_cast<GLubyte>(c.g * k), static_cast<GLubyte>(c.b * k) }; };
            int n = j->m_live ? faces : 1;
            for (int i = 0; i < n; ++i) {
                CCNode* icon = mode < 0 ? CCSprite::createWithSpriteFrameName("dashRing_01_001.png") : synca::modeIconNode(mode);
                if (!icon) return nullptr;
                if (mode < 0) icon->setScale(29.f / std::max(1.f, icon->getContentSize().width));
                if (i > 0 && i < n - 1) {
                    if (auto* sp = typeinfo_cast<SimplePlayer*>(icon)) {
                        sp->setColor(dark(gm->colorForIdx(gm->getPlayerColor()), 0.42f));
                        sp->setSecondColor(dark(gm->colorForIdx(gm->getPlayerColor2()), 0.42f));
                        sp->disableGlowOutline();
                    }
                    else if (auto* ring = typeinfo_cast<CCSprite*>(icon)) ring->setColor({ 107, 107, 107 });
                }
                j->m_face.push_back(icon);
                j->m_base.push_back(icon->getScale());
                j->m_body->addChild(icon, i);
            }
            j->pose(to, 0.f, 0.f, 0.f, 1.f, 1.f);
            j->scheduleUpdate();
            return j;
        }

        // out of its place in the row (its size there: `size` of the final one)
        void jumpFrom(CCPoint const& from, float size) {
            if (!m_live) {
                playUiSound("synca-ui-on.wav");
                return;
            }
            m_from = from;
            m_fromScale = size;
            m_flying = true;
            m_t = 0.f;
            playUiSound("synca-ui-jump.wav");
            update(0.f);
        }
        static float landsAfter() { return SQUAT + FLIGHT; }
        // it makes room for the next one
        void leave() {
            if (!m_live) {
                this->removeFromParent();
                return;
            }
            if (m_out < 0.f) m_out = 0.f;
        }

        void update(float dt) override {
            if (!m_live) return;
            dt = std::min(dt, 0.05f);
            m_t += dt;
            m_time += dt;
            if (m_out >= 0.f) {
                m_out += dt / 0.24f;
                if (m_out >= 1.f) {
                    this->removeFromParent();
                    return;
                }
                float s = 1.f - m_out * m_out;
                pose(m_body->getPosition() + CCPoint(0.f, 140.f * dt), m_out * 4.2f, 0.f, 0.f, s, s);
                m_mesh.v.clear();
                return;
            }
            if (m_flying) {
                if (m_t < SQUAT) {   // it crouches first
                    float q = std::sin(m_t / SQUAT * 3.14159f);
                    pose(m_from + CCPoint(0.f, -3.f * q), 0.f, 0.f, 0.f, m_fromScale * (1.f + 0.16f * q), m_fromScale * (1.f - 0.24f * q));
                    return;
                }
                float u = std::clamp((m_t - SQUAT) / FLIGHT, 0.f, 1.f), go = u * u * (3.f - 2.f * u) * 0.35f + u * 0.65f;
                float rise = std::clamp(150.f - 0.35f * std::max(0.f, m_to.y - m_from.y), 60.f, 150.f);
                CCPoint at = m_from + (m_to - m_from) * go + CCPoint(0.f, rise * 4.f * u * (1.f - u) * (1.f - 0.35f * u));
                float turn = 1.f - (1.f - u) * (1.f - u);   // quick at the start, calm when it lands
                float side = m_to.x >= m_from.x ? 1.f : -1.f;
                float s = m_fromScale + (1.f - m_fromScale) * u * u * (3.f - 2.f * u) + 0.22f * std::sin(u * 3.14159f);
                pose(at, side * turn * 12.566371f, 0.75f * std::sin(u * 6.2831853f), side * 16.f * std::sin(u * 3.14159f), s, s);
                m_way.push_back({ at, m_time });
                if (u >= 1.f) {
                    m_flying = false;
                    m_t = 0.f;
                    playUiSound("synca-ui-land.wav");
                    if (auto* parent = this->getParent()) {
                        live::burst(parent, m_to, 128.f);
                        parent->reorderChild(this, 5);
                    }
                }
            }
            else {
                // landed: it springs once, then looks at the cursor
                float spring = m_from.equals(m_to) ? 0.f : 0.20f * std::exp(-m_t * 7.f) * std::cos(m_t * 24.f);
                float calm = std::clamp((m_t - 0.25f) / 1.2f, 0.f, 1.f);
                lookAt(this, m_to, m_look, dt);
#ifdef GEODE_IS_WINDOWS
                float sway = 0.07f;
#else
                float sway = 0.42f;
#endif
                bool big = m_face.size() == static_cast<size_t>(FACES);
                pose(m_to + CCPoint(0.f, big ? 3.f * calm * std::sin(m_t * 1.5f) : 0.f), calm * (0.78f * m_look.x + sway * std::sin(m_t * 1.05f)), calm * (-0.55f * m_look.y + 0.4f * sway * std::sin(m_t * 0.8f)), 0.f, 1.f + spring, 1.f - spring);
            }
            // the light it leaves behind
            while (!m_way.empty() && m_time - m_way.front().t > 0.30f) m_way.erase(m_way.begin());
            m_mesh.v.clear();
            if (m_way.size() < 3) return;
            std::vector<float> ts;
            size_t each = std::max<size_t>(1, m_way.size() / 40);
            for (size_t i = 0; i < m_way.size(); i += each) ts.push_back(static_cast<float>(i));
            size_t last = m_way.size() - 1;
            auto age = [&](float t) { return 1.f - std::clamp((m_time - m_way[static_cast<size_t>(t)].t) / 0.30f, 0.f, 1.f); };
            auto wave = [&](float t, float side) {
                size_t i = static_cast<size_t>(t);
                CCPoint d = m_way[std::min(last, i + each)].at - m_way[i > each ? i - each : 0].at;
                float l = std::max(1e-3f, ccpLength(d));
                return m_way[i].at + CCPoint(-d.y / l, d.x / l) * side;
            };
            auto pink = themeColor({ 255, 74, 178 }), hot = themeColor({ 255, 206, 240 }), violet = themeColor({ 176, 96, 255 });
            m_mesh.band(ts, wave, [&](float t) { return 10.f * age(t); }, [&](float t) { return col(pink, 0.55f * age(t), 1.f); }, 16.f);
            m_mesh.band(ts, wave, [&](float t) { return 3.6f * age(t); }, [&](float t) { return col(hot, 0.85f * age(t), 0.5f); });
            for (int k = 0; k < 2; ++k) {   // two strands wind round it here too
                m_mesh.band(ts, [&](float t, float side) { return wave(t, side + (k ? -1.f : 1.f) * 15.f * std::sin(m_way[static_cast<size_t>(t)].t * 34.f)); },
                    [&](float t) { return 1.2f * age(t) + 0.3f; }, [&](float t) { return col(k ? violet : hot, 0.8f * age(t), 0.4f); });
            }
        }

        void draw() override { m_mesh.draw(this); }
    };
}