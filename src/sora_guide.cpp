#include "sora_guide.hpp"
#include "sora_scene.hpp"
#include "synca.hpp"
#include "ui_motion.hpp"

#include <Geode/utils/cocos.hpp>
#include <algorithm>
#include <cmath>

using namespace geode::prelude;

namespace synca::live {

namespace {
    constexpr float BLOCK_W = 500.f;   // the text's width, in menu units

    // the arrow of the drawing (its points there, y down): a loop, then up to the tip
    constexpr float DRAWN[][2] = {
        { 155.f, 350.f }, { 142.f, 362.f }, { 136.f, 382.f }, { 146.f, 400.f }, { 168.f, 407.f }, { 196.f, 404.f }, { 224.f, 393.f }, { 243.f, 379.f },
        { 246.f, 367.f }, { 233.f, 361.f }, { 217.f, 368.f }, { 206.f, 386.f }, { 203.f, 408.f }, { 211.f, 430.f }, { 229.f, 439.f }, { 256.f, 432.f },
        { 288.f, 414.f }, { 320.f, 387.f }, { 350.f, 357.f }
    };

    ccColor4B fade(ccColor3B c, float a) { return { c.r, c.g, c.b, static_cast<GLubyte>(255.f * std::clamp(a, 0.f, 1.f)) }; }

    // triangles with soft edges, drawn in one go
    struct Vert {
        GLfloat x, y;
        ccColor4B c;
    };
    struct Ink {
        std::vector<Vert> v;
        void tri(CCPoint const& a, ccColor4B ca, CCPoint const& b, ccColor4B cb, CCPoint const& c, ccColor4B cc) {
            v.push_back({ a.x, a.y, ca });
            v.push_back({ b.x, b.y, cb });
            v.push_back({ c.x, c.y, cc });
        }
        // a strip between two lines of points: a0-a1 on one side, b0-b1 on the other
        void band(CCPoint const& a0, CCPoint const& a1, ccColor4B ca, CCPoint const& b0, CCPoint const& b1, ccColor4B cb) {
            tri(a0, ca, a1, ca, b0, cb);
            tri(a1, ca, b1, cb, b0, cb);
        }
        void disc(CCPoint const& at, float r, ccColor4B c, int sides = 6, float soft = 0.35f) {
            ccColor4B none = c;
            none.a = 0;
            float in = std::max(0.f, r - soft), out = r + soft;
            for (int i = 0; i < sides; ++i) {
                float t0 = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides), t1 = 6.2831853f * static_cast<float>(i + 1) / static_cast<float>(sides);
                CCPoint d0(std::cos(t0), std::sin(t0)), d1(std::cos(t1), std::sin(t1));
                tri(at, c, at + d0 * in, c, at + d1 * in, c);
                band(at + d0 * in, at + d1 * in, c, at + d0 * out, at + d1 * out, none);
            }
        }
        // a line through the points, its first `part` (0..1), with round ends; `rough` = the pressure of the hand changes along it
        void line(std::vector<CCPoint> pts, float width, float part, ccColor4B c, float rough = 0.f) {
            if (pts.size() < 2 || part <= 0.f || c.a == 0) return;
            float whole = 0.f;
            for (size_t i = 1; i < pts.size(); ++i) whole += ccpDistance(pts[i - 1], pts[i]);
            float left = whole * std::min(1.f, part);
            for (size_t i = 1; i < pts.size(); ++i) {
                float d = ccpDistance(pts[i - 1], pts[i]);
                if (d >= left) {
                    pts[i] = pts[i - 1] + (pts[i] - pts[i - 1]) * (left / std::max(1e-4f, d));
                    pts.resize(i + 1);
                    break;
                }
                left -= d;
            }
            ccColor4B none = c;
            none.a = 0;
            size_t n = pts.size();
            float along = 0.f;
            CCPoint pn, pp;
            float pr = 0.f;
            for (size_t i = 0; i < n; ++i) {
                CCPoint dir = pts[std::min(i + 1, n - 1)] - pts[i ? i - 1 : 0];
                float len = std::max(1e-4f, ccpLength(dir));
                CCPoint nrm(-dir.y / len, dir.x / len);
                if (i) along += ccpDistance(pts[i - 1], pts[i]);
                float r = width * 0.5f * (1.f + rough * (0.6f * std::sin(along * 0.19f) + 0.4f * std::sin(along * 0.47f + 1.3f)));
                if (i) {
                    float s = 0.35f;
                    band(pp + pn * (pr - s), pts[i] + nrm * (r - s), c, pp - pn * (pr - s), pts[i] - nrm * (r - s), c);
                    band(pp + pn * (pr - s), pts[i] + nrm * (r - s), c, pp + pn * (pr + s), pts[i] + nrm * (r + s), none);
                    band(pp - pn * (pr - s), pts[i] - nrm * (r - s), c, pp - pn * (pr + s), pts[i] - nrm * (r + s), none);
                }
                else disc(pts[i], r, c, 12);
                if (i + 1 == n) disc(pts[i], r, c, 12);
                pn = nrm;
                pp = pts[i];
                pr = r;
            }
        }
        void flush(CCNode* node, bool light) {
            if (v.empty()) return;
            node->getShaderProgram()->use();
            node->getShaderProgram()->setUniformsForBuiltins();
            ccGLBlendFunc(GL_SRC_ALPHA, light ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            ccGLEnableVertexAttribs(kCCVertexAttribFlag_Position | kCCVertexAttribFlag_Color);
            glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, sizeof(Vert), &v[0].x);
            glVertexAttribPointer(kCCVertexAttrib_Color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vert), &v[0].c);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(v.size()));
            v.clear();
        }
    };

    // the long hexagon round (0, 0): a box a x b (half sizes) with a point tx at its left and right (and ty above and below), corners rounded
    std::vector<CCPoint> outline(float a, float b, float tx, float ty) {
        CCPoint const V[8] = { CCPoint(a + tx, 0.f), CCPoint(a, b), CCPoint(0.f, b + ty), CCPoint(-a, b), CCPoint(-a - tx, 0.f), CCPoint(-a, -b), CCPoint(0.f, -b - ty), CCPoint(a, -b) };
        std::vector<CCPoint> out;
        for (int i = 0; i < 8; ++i) {
            CCPoint p = V[(i + 7) % 8], q = V[i], n = V[(i + 1) % 8];
            CCPoint d1 = q - p, d2 = n - q;
            float l1 = std::max(1e-3f, ccpLength(d1)), l2 = std::max(1e-3f, ccpLength(d2));
            d1 = d1 * (1.f / l1);
            d2 = d2 * (1.f / l2);
            float turn = std::acos(std::clamp(d1.x * d2.x + d1.y * d2.y, -1.f, 1.f));
            float t = std::min({ 9.f * std::tan(std::min(turn, 2.6f) * 0.5f), l1 * 0.45f, l2 * 0.45f });
            for (int s = 0; s <= 6; ++s) {
                float u = static_cast<float>(s) / 6.f;
                out.push_back((q - d1 * t) * ((1.f - u) * (1.f - u)) + q * (2.f * u * (1.f - u)) + (q + d2 * t) * (u * u));
            }
        }
        return out;
    }

    // the drawn arrow laid from its start to its tip: a smooth line through the points above
    std::vector<CCPoint> arrowLine(CCPoint const& tip, float angle, float len, float side, int steps) {
        constexpr int N = static_cast<int>(sizeof(DRAWN) / sizeof(DRAWN[0]));
        float dx = DRAWN[N - 1][0] - DRAWN[0][0], dy = -(DRAWN[N - 1][1] - DRAWN[0][1]), dd = dx * dx + dy * dy;
        auto at = [&](int i) {
            i = std::clamp(i, 0, N - 1);
            float x = DRAWN[i][0] - DRAWN[0][0], y = -(DRAWN[i][1] - DRAWN[0][1]);
            return CCPoint((x * dx + y * dy) / dd - 1.f, (dx * y - dy * x) / dd * side);   // (the tip is 0, 0, the start -1, 0)
        };
        float c = std::cos(angle) * len, s = std::sin(angle) * len;
        std::vector<CCPoint> out;
        for (int i = 0; i + 1 < N; ++i) {
            CCPoint p0 = at(i - 1), p1 = at(i), p2 = at(i + 1), p3 = at(i + 2);
            for (int k = 0; k < steps; ++k) {
                float t = static_cast<float>(k) / static_cast<float>(steps), t2 = t * t, t3 = t2 * t;
                CCPoint p = (p1 * 2.f + (p2 - p0) * t + (p0 * 2.f - p1 * 5.f + p2 * 4.f - p3) * t2 + (p1 * 3.f - p0 - p2 * 3.f + p3) * t3) * 0.5f;
                out.push_back(CCPoint(tip.x + p.x * c - p.y * s, tip.y + p.x * s + p.y * c));
            }
        }
        out.push_back(tip);
        return out;
    }

    void treeOpacity(CCNode* node, GLubyte to) {
        if (!node) return;
        if (auto* rgba = typeinfo_cast<CCRGBAProtocol*>(node)) rgba->setOpacity(to);
        if (typeinfo_cast<CCLabelBMFont*>(node)) return;   // (its letters follow it)
        if (auto* kids = node->getChildren())
            for (auto* c : CCArrayExt<CCNode*>(kids)) treeOpacity(c, to);
    }

    float gap(CCRect const& a, CCRect const& b) {
        float x = std::max({ 0.f, b.getMinX() - a.getMaxX(), a.getMinX() - b.getMaxX() }), y = std::max({ 0.f, b.getMinY() - a.getMaxY(), a.getMinY() - b.getMaxY() });
        return std::hypot(x, y);
    }
    CCRect grown(CCRect const& r, float by) { return CCRect(r.getMinX() - by, r.getMinY() - by, r.size.width + 2.f * by, r.size.height + 2.f * by); }
    CCRect box(float x, float y, float a, float b) { return CCRect(x - a, y - b, 2.f * a, 2.f * b); }
}

Guide* Guide::create(std::function<void(int)> press) {
    auto* g = new Guide();
    if (!g->init() || !g->build()) {
        delete g;
        return nullptr;
    }
    g->autorelease();
    g->m_press = std::move(press);
    return g;
}

CCMenuItemSpriteExtra* Guide::button(int what, char const* name, float w, float h, int style) {
    auto* body = CCNode::create();
    body->setContentSize({ w, h });
    if (style >= 0) {
        if (auto* back = hexBar(w, h, static_cast<BarStyle>(style))) {
            back->setPosition({ w / 2.f, h / 2.f });
            body->addChild(back);
        }
    }
    CCSprite* light = hexBar(w, h, PILL);
    if (light) {
        light->setBlendFunc({ GL_SRC_ALPHA, GL_ONE });
        light->setPosition({ w / 2.f, h / 2.f });
        light->setScaleX(light->getScaleX());
        body->addChild(light, 1);
    }
    auto* text = synca::trLabel(name, synca::fontDisplay());
    synca::fitLabel(text, w - 30.f, h - 10.f, 0.62f, 0.2f);
    text->setPosition({ w / 2.f, h / 2.f + 1.f });
    body->addChild(text, 2);
    if (what == NEXT) m_nextText = text;
    auto* item = geode::cocos::CCMenuItemExt::createSpriteExtra(body, [this, what](CCMenuItemSpriteExtra*) {
        if (!m_leaving && m_press) m_press(what);
    });
    item->setUserFlag("synca-fx", true);
    item->setTag(what);
    if (light) light->setOpacity(0);
    m_menu->addChild(item);
    m_items[what] = item;
    return item;
}

bool Guide::build() {
    auto win = CCDirector::get()->getWinSize();
    m_k = std::min(win.width / 1180.f, win.height / 680.f);
    this->setShaderProgram(CCShaderCache::sharedShaderCache()->programForKey(kCCShader_PositionColor));
    m_block = CCNode::create();
    m_block->setScale(m_k);
    this->addChild(m_block, 2);
    m_dots = CCNode::create();
    m_block->addChild(m_dots, 1);
    m_status = CCLabelBMFont::create("", synca::fontDisplay());
    m_status->setAnchorPoint({ 0.f, 0.5f });
    m_dots->addChild(m_status);
    m_menu = CCMenu::create();
    m_menu->setPosition({ 0.f, 0.f });
    m_menu->setID("synca-guide-menu");
    m_block->addChild(m_menu, 3);
    button(BACK, "Back", 104.f, 40.f, GLASS);
    button(NEXT, "Next", 128.f, 40.f, PILL);
    button(SKIP, "Skip", 84.f, 40.f, -1);
    m_items[BACK]->setPosition({ 52.f, 0.f });
    m_items[NEXT]->setPosition({ 64.f, 0.f });
    m_items[SKIP]->setPosition({ 180.f, 0.f });
    treeOpacity(m_block, 0);
    this->scheduleUpdate();
    return true;
}

void Guide::fillDots() {
    for (int i = 0; i < m_count; ++i) {
        auto* d = hexLine(13.f, 1.6f);
        if (!d) continue;
        d->setColor({ 170, 160, 180 });
        d->setPosition({ 8.f + 21.f * static_cast<float>(i), 0.f });
        m_dots->addChild(d, 0);
    }
    if ((m_gem = hexGem(19.f))) {
        m_gem->setPosition({ 8.f, 0.f });
        m_dots->addChild(m_gem, 1);
    }
    m_status->setPosition({ 8.f + 21.f * static_cast<float>(m_count) + 6.f, 0.f });
}

void Guide::status(std::string const& text, ccColor3B color) {
    if (!m_status) return;
    m_status->setString((text.empty() ? m_stepText : text).c_str());
    m_status->setColor(text.empty() ? ccColor3B { 210, 200, 220 } : color);
    synca::fitLabel(m_status, BLOCK_W - m_status->getPositionX(), 24.f, 0.42f, 0.2f, false);
}

void Guide::page(std::string const& title, std::string const& text, int index, int count) {
    if (m_old) m_old->removeFromParent();
    m_old = m_page;
    m_dir = index >= m_index ? 1.f : -1.f;
    m_index = index;
    if (m_count != count) {
        m_count = count;
        fillDots();
    }
    m_page = CCNode::create();
    auto* head = synca::trLabel(title, synca::fontTitle());
    synca::fitLabel(head, BLOCK_W - 40.f, 60.f, 1.25f, 0.3f, false);
    head->setAnchorPoint({ 0.f, 0.5f });
    head->setPosition({ 0.f, -24.f });
    m_page->addChild(head);
    auto* body = synca::trLabel(text, synca::fontBody());
    synca::wrapLabel(body, BLOCK_W, 1.8f);
    body->setAnchorPoint({ 0.f, 1.f });
    body->setPosition({ 0.f, -78.f });
    m_page->addChild(body);
    m_block->addChild(m_page, 2);
    float bodyH = body->getContentSize().height * body->getScaleY(), bodyW = body->getContentSize().width * body->getScaleX();
    m_lineTo = head->getContentSize().width * head->getScaleX() + 14.f;
    m_width = std::max({ bodyW, m_lineTo + 24.f, 300.f });
    m_height = 78.f + bodyH + 36.f + 46.f + 20.f;
    if (m_first) m_rowY = -(m_height - 66.f);
    m_pageT = 0.f;
    m_placed = false;
    m_solved = false;
    m_still = 0.f;
    m_stepText = fmt::format("{} / {}", index + 1, count);
    status("", { 255, 255, 255 });
    if (m_nextText) {
        m_nextText->setString(synca::trText(index + 1 >= count ? "Finish" : "Next").c_str());
        synca::fitLabel(m_nextText, 98.f, 30.f, 0.62f, 0.2f);
    }
    m_items[BACK]->setEnabled(index > 0);
    treeOpacity(m_page, 0);
}

CCRect Guide::textRect() const {
    return CCRect(m_atTo.x, m_atTo.y - m_height * m_k, m_width * m_k, m_height * m_k);
}

// the text stands at the top left (as drawn) when it covers nothing there, else at the first free place with room for the arrow
void Guide::placeText() {
    auto win = CCDirector::get()->getWinSize();
    float w = m_width * m_k, h = m_height * m_k, margin = 26.f;
    if (!m_has) {
        m_atTo = CCPoint((win.width - w) / 2.f, (win.height + h) / 2.f);
        return;
    }
    CCRect hex = grown(box(m_want.x, m_want.y, m_want.a + m_want.tx, m_want.b + m_want.ty), 8.f);
    float best = 1e9f;
    int order = 0;
    for (float x : { margin, win.width - margin - w, (win.width - w) / 2.f }) {
        for (float top : { win.height - 24.f, win.height - 78.f, (win.height + h) / 2.f, h + 24.f }) {
            CCRect r(x, top - h, w, h);
            float ox = std::max(0.f, std::min(r.getMaxX(), hex.getMaxX()) - std::max(r.getMinX(), hex.getMinX()));
            float oy = std::max(0.f, std::min(r.getMaxY(), hex.getMaxY()) - std::max(r.getMinY(), hex.getMinY()));
            float room = gap(r, hex);
            float cost = ox * oy * 4.f + std::max(0.f, 58.f - room) * 3.f + std::max(0.f, room - 150.f) * 0.6f + 9.f * static_cast<float>(order++);
            if (cost < best) {
                best = cost;
                m_atTo = CCPoint(x, top);
            }
        }
    }
}

// the arrow comes from the text and ends at the hexagon: every place round it, both ways round and four sizes are tried, the one that
// crosses nothing and starts nearest to the text wins
void Guide::placeArrow() {
    auto win = CCDirector::get()->getWinSize();
    CCRect text = grown(textRect(), 5.f), screen = CCRect(5.f, 5.f, win.width - 10.f, win.height - 10.f);
    auto edge = outline(m_want.a, m_want.b, m_want.tx, m_want.ty);
    float best = 1e9f;
    CCPoint mid(m_want.x, m_want.y);
    for (size_t i = 0; i < edge.size(); i += 2) {
        CCPoint side = edge[(i + 1) % edge.size()] - edge[(i + edge.size() - 1) % edge.size()];
        float l = ccpLength(side);
        if (l < 1e-3f) continue;
        CCPoint outward(side.y / l, -side.x / l);
        CCPoint tip = edge[i] + outward * 7.f;
        for (int a = 0; a < 24; ++a) {
            float angle = 6.2831853f * static_cast<float>(a) / 24.f;
            for (float len : { 58.f, 74.f, 92.f, 112.f }) {
                for (float way : { 1.f, -1.f }) {
                    auto pts = arrowLine(mid + tip, angle, len, way, 1);
                    float cost = std::abs(len - 84.f) * 0.2f;
                    for (auto const& p : pts) {
                        if (text.containsPoint(p)) cost += 30.f;
                        if (!screen.containsPoint(p)) cost += 40.f;
                        CCPoint q = p - mid;
                        if (std::abs(q.x) < m_want.a + m_want.tx && std::abs(q.y) < m_want.b + m_want.ty) cost += 30.f;
                        if (cost >= best) break;
                    }
                    if (cost >= best) continue;
                    CCPoint dir = pts.back() - pts[pts.size() - 2];
                    float dl = std::max(1e-3f, ccpLength(dir));
                    cost += 26.f * (1.f + (dir.x * outward.x + dir.y * outward.y) / dl);
                    CCPoint s = pts.front();
                    cost += 0.35f * std::max(0.f, gap(CCRect(s.x, s.y, 0.f, 0.f), text) - 6.f);
                    if (cost < best) {
                        best = cost;
                        m_arrowTo = { tip.x, tip.y, angle, len, way };
                    }
                }
            }
        }
    }
    m_arrowOn = best < 70.f;
}

void Guide::aim(bool has, CCRect const& r) {
    if (m_leaving) return;
    auto win = CCDirector::get()->getWinSize();
    Shape s;
    if (has) {
        s = { r.getMidX(), r.getMidY(), r.size.width / 2.f + 3.f, r.size.height / 2.f + 4.f, 0.f, 0.f };
        if (r.size.width >= r.size.height * 0.9f) s.tx = std::clamp(s.b * 0.62f, 7.f, 22.f);
        else s.ty = std::clamp(s.a * 0.62f, 7.f, 22.f);
        float x0 = std::max(3.f, s.x - s.a - s.tx), x1 = std::min(win.width - 3.f, s.x + s.a + s.tx);
        float y0 = std::max(3.f, s.y - s.b - s.ty), y1 = std::min(win.height - 3.f, s.y + s.b + s.ty);
        s.x = (x0 + x1) / 2.f;
        s.y = (y0 + y1) / 2.f;
        s.a = std::max(4.f, (x1 - x0) / 2.f - s.tx);
        s.b = std::max(4.f, (y1 - y0) / 2.f - s.ty);
    }
    if (has != m_has) {
        m_has = has;
        m_placed = m_solved = false;
        m_still = 0.f;
    }
    if (has) {
        float moved = std::abs(s.x - m_want.x) + std::abs(s.y - m_want.y) + std::abs(s.a - m_want.a) + std::abs(s.b - m_want.b);
        if (moved > 0.6f) m_still = 0.f;
        if (moved > 24.f && m_solved) m_placed = m_solved = false;   // (it went somewhere else)
        m_want = s;
    }
    if (!m_placed) {
        placeText();
        if (!has) {   // the text itself stands in the hexagon
            CCRect t = textRect();
            m_want = { t.getMidX(), t.getMidY(), t.size.width / 2.f + 16.f, t.size.height / 2.f + 15.f, 38.f, 0.f };
        }
        m_placed = !has || m_still > 0.12f;
    }
}

bool Guide::press(CCPoint const& world) {
    for (int i = 0; i < 3; ++i) {
        auto* item = m_items[i];
        if (!item || !item->isEnabled()) continue;
        auto p = item->convertToNodeSpace(world);
        auto s = item->getContentSize();
        if (p.x < 0.f || p.y < 0.f || p.x > s.width || p.y > s.height) continue;
        item->activate();
        return true;
    }
    return false;
}

void Guide::leave(std::function<void()> done) {
    if (m_leaving) return;
    m_leaving = true;
    m_done = std::move(done);
    m_t = 0.f;
    auto win = CCDirector::get()->getWinSize();
    m_want = { win.width / 2.f, win.height / 2.f, win.width * 0.9f, win.height * 0.9f, 120.f, 0.f };
    m_has = true;
}

void Guide::update(float dt) {
    dt = std::min(dt, 0.05f);
    m_t += dt;
    m_pageT += dt;
    m_still += dt;
    bool anim = motion::settings.quality > 0 && !motion::settings.reduced;
    auto ease = [&](float& v, float to, float speed) { v = anim ? v + (to - v) * (1.f - std::exp(-dt * speed)) : to; };

    ease(m_dim, m_leaving ? 0.f : m_dimTo, m_leaving ? 9.f : 6.f);
    ease(m_open, m_has ? 1.f : 0.f, 7.f);
    ease(m_show, m_leaving ? 0.f : 1.f, m_leaving ? 14.f : 7.f);

    // the hexagon
    if (m_first && (m_want.a > 0.f)) {
        m_now = m_want;
        if (anim) m_now.a = m_now.b = m_now.tx = 0.f;
        m_at = m_atTo;
    }
    float speed = m_leaving ? 5.f : 7.f;
    ease(m_now.x, m_want.x, speed);
    ease(m_now.y, m_want.y, speed);
    ease(m_now.a, m_want.a, speed);
    ease(m_now.b, m_want.b, speed);
    ease(m_now.tx, m_want.tx, speed);
    ease(m_now.ty, m_want.ty, speed);

    // the text block: its place, the old text out and the new one in, the row under it
    ease(m_at.x, m_atTo.x, 7.f);
    ease(m_at.y, m_atTo.y, 7.f);
    m_block->setPosition(m_at);
    float out = std::clamp(m_pageT / 0.18f, 0.f, 1.f), in = std::clamp((m_pageT - 0.1f) / 0.3f, 0.f, 1.f);
    if (!anim) out = in = 1.f;
    if (m_old) {
        treeOpacity(m_old, static_cast<GLubyte>(255.f * (1.f - out) * m_show));
        m_old->setPositionX(-46.f * m_dir * out * out);
        if (out >= 1.f) {
            m_old->removeFromParent();
            m_old = nullptr;
        }
    }
    if (m_page) {
        treeOpacity(m_page, static_cast<GLubyte>(255.f * in * m_show));
        m_page->setPositionX(46.f * m_dir * (1.f - in) * (1.f - in) * (1.f - in));
    }
    ease(m_line, m_lineTo, 9.f);
    if (m_pageT > 0.12f || m_leaving) m_lineDraw = std::min(1.f, m_lineDraw + dt / 0.5f);
    ease(m_rowY, -(m_height - 66.f), 9.f);
    m_dots->setPosition({ 0.f, m_rowY });
    m_menu->setPositionY(m_rowY - 46.f);
    GLubyte all = static_cast<GLubyte>(255.f * m_show);
    treeOpacity(m_dots, all);
    if (m_gem) {
        float x = m_gem->getPositionX(), to = 8.f + 21.f * static_cast<float>(m_index);
        float was = x;
        ease(x, to, 9.f);
        m_gem->setPositionX(x);
        m_gem->setRotation(m_gem->getRotation() + (x - was) * 5.7f);   // (it rolls)
    }
    ease(m_backShow, m_index > 0 ? 1.f : 0.f, 10.f);
    m_items[NEXT]->setPositionX(64.f + 114.f * m_backShow);
    m_items[SKIP]->setPositionX(64.f + 114.f * m_backShow + 64.f + 50.f);
    for (int i = 0; i < 3; ++i) {
        auto* item = m_items[i];
        float a = m_show * (i == BACK ? m_backShow : 1.f);
        auto* body = item->getNormalImage();
        if (!body || !body->getChildren()) continue;
        bool over = item->isEnabled() && motion::mouseOver(item);
        for (auto* c : CCArrayExt<CCNode*>(body->getChildren())) {
            auto* rgba = typeinfo_cast<CCRGBAProtocol*>(c);
            if (!rgba) continue;
            if (c->getZOrder() == 1) {   // the light under the mouse
                float now = static_cast<float>(rgba->getOpacity()) / 255.f;
                ease(now, over ? 0.5f * a : 0.f, 12.f);
                rgba->setOpacity(static_cast<GLubyte>(255.f * now));
            }
            else rgba->setOpacity(static_cast<GLubyte>(255.f * a));
        }
    }

    // the arrow: placed once the thing it points at stands still
    if (m_has && !m_leaving && !m_solved && m_placed && m_still > 0.12f) {
        bool was = m_arrowOn && m_arrowDraw > 0.4f;
        placeArrow();
        m_solved = true;
        if (!was) {
            m_arrow = m_arrowTo;
            m_arrowDraw = 0.f;
        }
    }
    bool show = m_has && !m_leaving && m_arrowOn;
    if (show && m_solved) m_arrowDraw = std::min(1.f, m_arrowDraw + dt / 0.75f);
    else if (!show) m_arrowDraw = std::max(0.f, m_arrowDraw - dt / 0.3f);
    if (!anim) m_arrowDraw = show ? 1.f : 0.f;
    ease(m_arrow.x, m_arrowTo.x, 6.5f);
    ease(m_arrow.y, m_arrowTo.y, 6.5f);
    ease(m_arrow.len, m_arrowTo.len, 6.5f);
    ease(m_arrow.side, m_arrowTo.side, 6.5f);
    float turn = std::remainder(m_arrowTo.angle - m_arrow.angle, 6.2831853f);
    m_arrow.angle += anim ? turn * (1.f - std::exp(-dt * 6.5f)) : turn;

    m_first = false;
    if (m_leaving && (m_t > 0.45f || !anim)) {
        this->unscheduleUpdate();
        this->setVisible(false);
        if (auto fn = std::exchange(m_done, nullptr)) fn();   // (may remove this node: nothing after it)
    }
}

void Guide::draw() {
    if (m_first) return;
    Ink ink;
    ccColor3B pink = themeColor({ 255, 102, 196 });
    ccColor3B dark { 10, 5, 14 };
    CCPoint mid(m_now.x, m_now.y);
    auto edge = outline(std::max(0.5f, m_now.a), std::max(0.5f, m_now.b), m_now.tx, m_now.ty);
    size_t n = edge.size();

    // the dark: from the hexagon out to beyond the screen, and inside it as long as nothing is shown there
    ccColor4B shade = fade(dark, m_dim), none = fade(dark, 0.f);
    ccColor4B inside = fade(dark, m_dim * (1.f - m_open));
    for (size_t i = 0; i < n; ++i) {
        CCPoint a = edge[i], b = edge[(i + 1) % n];
        float la = std::max(1e-3f, ccpLength(a)), lb = std::max(1e-3f, ccpLength(b));
        CCPoint a1 = a * (std::max(0.f, la - 0.5f) / la), b1 = b * (std::max(0.f, lb - 0.5f) / lb);
        ink.band(mid + a, mid + b, shade, mid + a * (2400.f / la), mid + b * (2400.f / lb), shade);
        ink.band(mid + a1, mid + b1, inside, mid + a, mid + b, shade);
        if (inside.a) ink.tri(mid, inside, mid + a1, inside, mid + b1, inside);
    }
    // a dark cloud under the text: the page never shows through the words (a step where you work under it is hardly dimmed: a denser one)
    float cloud = std::clamp(0.9f - 0.3f * m_dim / 0.8f, 0.6f, 0.86f) * m_show * (m_leaving ? 0.f : 1.f);
    if (cloud > 0.02f) {
        float w = m_width * m_k, h = m_height * m_k;
        CCPoint c(m_at.x + w / 2.f, m_at.y - h / 2.f);
        auto round = outline(w / 2.f + 4.f, h / 2.f + 2.f, 16.f, 0.f);
        for (size_t i = 0; i < round.size(); ++i) {
            CCPoint a = round[i], b = round[(i + 1) % round.size()];
            ink.tri(c, fade(dark, cloud), c + a, fade(dark, cloud), c + b, fade(dark, cloud));
            ink.band(c + a, c + b, fade(dark, cloud), c + a * 1.12f, c + b * 1.12f, none);
        }
    }
    ink.flush(this, false);

    // the light round the hexagon (as wide everywhere: along the border's own normals)
    std::vector<CCPoint> away(n);
    for (size_t i = 0; i < n; ++i) {
        CCPoint side = edge[(i + 1) % n] - edge[(i + n - 1) % n];
        float l = std::max(1e-3f, ccpLength(side));
        away[i] = CCPoint(side.y / l, -side.x / l);
    }
    float seen = m_show * (m_leaving ? 0.6f : 1.f), beat = 0.75f + 0.25f * std::sin(m_t * 3.f);
    for (size_t i = 0; i < n; ++i) {
        CCPoint a = edge[i], b = edge[(i + 1) % n];
        CCPoint na = away[i], nb = away[(i + 1) % n];
        float in = std::min(6.f, m_now.b * 0.6f);
        ink.band(mid + a, mid + b, fade(pink, 0.30f * seen * beat), mid + a + na * 13.f, mid + b + nb * 13.f, fade(pink, 0.f));
        ink.band(mid + a, mid + b, fade(pink, 0.18f * seen * beat), mid + a - na * in, mid + b - nb * in, fade(pink, 0.f));
    }
    ink.flush(this, true);

    // its dotted border, running round slowly
    float whole = 0.f;
    for (size_t i = 0; i < n; ++i) whole += ccpDistance(edge[i], edge[(i + 1) % n]);
    int dots = std::clamp(static_cast<int>(whole / 3.6f), 12, 240);
    float step = whole / static_cast<float>(dots), r = std::clamp(step * 0.31f, 0.8f, 1.7f);
    float at = std::fmod(m_t * 7.f, step), run = 0.f;
    int made = 0;
    for (size_t i = 0; i < n && made < dots; ++i) {
        CCPoint a = edge[i], b = edge[(i + 1) % n];
        float d = ccpDistance(a, b);
        while (d > 1e-4f && at <= run + d && made < dots) {
            ink.disc(mid + a + (b - a) * ((at - run) / d), r, fade(pink, seen), 6);
            at += step;
            ++made;
        }
        run += d;
    }

    // the arrow: the line first, then the two strokes of its head
    if (m_arrowDraw > 0.f) {
        float size = m_arrow.len / 90.f, nudge = 2.6f * std::sin(m_t * 3.4f);
        CCPoint tip = mid + CCPoint(m_arrow.x, m_arrow.y);
        auto pts = arrowLine(tip, m_arrow.angle, m_arrow.len, m_arrow.side, 6);
        CCPoint dir = pts.back() - pts[pts.size() - 7];
        float l = std::max(1e-3f, ccpLength(dir));
        dir = dir * (1.f / l);
        for (auto& p : pts) p = p + dir * nudge;   // (it taps at the thing it shows)
        tip = pts.back();
        float part = 1.f - (1.f - m_arrowDraw) * (1.f - m_arrowDraw);
        float w = 3.3f * std::clamp(size, 0.75f, 1.25f);
        ccColor4B c = fade(pink, m_show);
        ink.line(pts, w, part / 0.84f, c, 0.16f);
        float head = std::clamp((part - 0.84f) / 0.16f, 0.f, 1.f);
        for (float s : { 1.f, -1.f }) {
            float a = (s > 0.f ? 0.42f : 0.5f) * s + 3.1415927f, len = (s > 0.f ? 24.f : 21.f) * size;
            CCPoint d(dir.x * std::cos(a) - dir.y * std::sin(a), dir.x * std::sin(a) + dir.y * std::cos(a));
            CCPoint bend(-d.y * s, d.x * s);
            ink.line({ tip, tip + d * (len * 0.5f) + bend * (1.2f * size), tip + d * len }, w, head, c, 0.12f);
        }
    }

    // the line under the title, with its hook
    {
        float x0 = m_at.x - 8.f * m_k, x1 = m_at.x + m_line * m_k, y = m_at.y - 56.f * m_k, s = 0.7f;
        float part = 1.f - (1.f - m_lineDraw) * (1.f - m_lineDraw);
        ccColor4B c = fade({ 255, 255, 255 }, m_show);
        ink.line({ CCPoint(x0, y), CCPoint((x0 + x1) / 2.f, y - 0.3f), CCPoint(x1, y - 0.5f) }, 1.1f, part / 0.7f, c);
        static constexpr float HOOK[][2] = { { 0.f, -8.f }, { 0.2f, -3.f }, { 1.6f, 3.f }, { 5.f, 7.2f }, { 10.f, 9.4f }, { 14.6f, 11.6f }, { 17.4f, 16.f }, { 18.4f, 24.f } };
        std::vector<CCPoint> hook;
        for (auto const& p : HOOK) hook.push_back(CCPoint(x1 + p[0] * s, y - 0.5f + p[1] * s));
        ink.line(hook, 1.1f, (part - 0.7f) / 0.3f, c);
    }
    ink.flush(this, false);
}

}
