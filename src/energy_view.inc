// JumpIcon: a gamemode's icon that jumps out of its row, turns in 3D and lands in the hexagon (the light it is drawn with: energy.hpp).

namespace energy {
    // A GAMEMODE'S ICON IN 3D. The picture stays flat: a few copies of it stand one behind the other (the ones inside darker), and all of them
    // are squeezed and moved the way a thick icon looks when it turns
    class JumpIcon : public CCNode {
        static constexpr int FACES = 7;
        static constexpr float THICK = 1.25f, FLIGHT = 0.62f, SQUAT = 0.10f;
        std::vector<CCNode*> m_face;
        std::vector<float> m_base;
        CCNode* m_body = nullptr;
        CCPoint m_from, m_to;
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
        // `scale` = its size where it stands in the end
        static JumpIcon* create(int mode, CCPoint const& to, float scale) {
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
            int n = j->m_live ? FACES : 1;
            for (int i = 0; i < n; ++i) {
                auto* icon = synca::modeIconNode(mode);
                if (!icon) return nullptr;
                if (i > 0 && i < n - 1) {
                    if (auto* sp = typeinfo_cast<SimplePlayer*>(icon)) {
                        sp->setColor(dark(gm->colorForIdx(gm->getPlayerColor()), 0.42f));
                        sp->setSecondColor(dark(gm->colorForIdx(gm->getPlayerColor2()), 0.42f));
                        sp->disableGlowOutline();
                    }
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
                // landed: it springs once, then sways a little so its thickness can be seen
                float spring = m_from.equals(m_to) ? 0.f : 0.20f * std::exp(-m_t * 7.f) * std::cos(m_t * 24.f);
                float calm = std::clamp((m_t - 0.25f) / 1.2f, 0.f, 1.f);
                pose(m_to + CCPoint(0.f, 3.f * calm * std::sin(m_t * 1.5f)), 0.42f * calm * std::sin(m_t * 1.05f), 0.16f * calm * std::sin(m_t * 0.8f), 0.f, 1.f + spring, 1.f - spring);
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