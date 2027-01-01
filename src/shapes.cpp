#include "shapes.hpp"
#include "game_state.hpp"
#include "trigger_plan.hpp"

#include <array>
#include <cmath>
#include <unordered_map>

// THE LEVEL'S SHAPES (v1.0.15): see shapes.hpp

namespace synca::shapes {
    namespace {
        struct Orb {
            CCRect rect;
            GameObjectType type;
            GameObject* obj = nullptr;   // v1.0.12: owned by the PlayLayer (the scan is dropped with the level)
            bool loose = false;          // in a group: a trigger may move it or switch it off, where it is now counts
        };
        std::vector<Orb> g_orbs;           // sorted by min x
        std::vector<int> g_looseOrbs;
        struct Geo {
            CCRect r;
            uint8_t kind = 0;   // 0 hazard, 1 solid block, 2 slope
            bool hangs = false, uphill = true;   // a slope: its solid half is the upper one | its long side rises to the right
            bool poly = false;                 // a turned block or spike: its real oriented box
            std::array<CCPoint, 4> c {};
            GameObject* obj = nullptr;         // owned by the PlayLayer (the scan is dropped with the level)
            float px = 0.f, py = 0.f;          // its position at the scan (a different position now = it was moved)
            float radius = 0.f;                // a ROUND hitbox (saws): the game collides with a circle, not with the square around it
            bool dNearby = false;              // a D block is close: where the icon touches that one, it slides along this block
        };
        std::vector<Geo> g_geo;            // sorted by middle x
        std::unordered_map<GameObject*, int> g_geoIndex;
        std::vector<int> g_movedIds;       // shapes seen away from their scanned place (checked every time, wherever they went)
        std::vector<int> g_serialOf;       // per shape: the look that already placed it
        int g_serial = 0;
        float g_geoHalfW = 0.f;            // the widest half width (the search window)
        std::vector<CCRect> g_dBlocks;     // D blocks (id 1755), sorted by left edge
        float g_dWide = 0.f;
        std::vector<PortalAt> g_portals;   // sorted by left edge
        PlayLayer* g_scannedLayer = nullptr;
        size_t g_scannedCount = 0;

        int portalKind(GameObject* o) {   // -1 = nothing an icon would notice
            switch (o->m_objectType) {
                case GameObjectType::InverseGravityPortal: return P_GRAV_UP;
                case GameObjectType::NormalGravityPortal: return P_GRAV_DOWN;
                case GameObjectType::GravityTogglePortal: return P_GRAV_TOGGLE;
                case GameObjectType::RegularSizePortal: return P_BIG;
                case GameObjectType::MiniSizePortal: return P_MINI;
                case GameObjectType::ShipPortal:
                case GameObjectType::CubePortal:
                case GameObjectType::BallPortal:
                case GameObjectType::UfoPortal:
                case GameObjectType::WavePortal:
                case GameObjectType::RobotPortal:
                case GameObjectType::SpiderPortal:
                case GameObjectType::SwingPortal:
                case GameObjectType::DualPortal:
                case GameObjectType::SoloPortal:
                case GameObjectType::TeleportPortal: return P_END;
                default: break;   // (a mirror portal only turns the picture)
            }
            return speedPortalValue(o->m_objectID) > 0.f ? P_SPEED : -1;
        }

        bool isOrb(GameObjectType t) {
            switch (t) {
                case GameObjectType::YellowJumpRing:
                case GameObjectType::PinkJumpRing:
                case GameObjectType::GravityRing:
                case GameObjectType::RedJumpRing:
                case GameObjectType::DropRing:
                case GameObjectType::GreenRing:
                case GameObjectType::SpiderOrb:
                case GameObjectType::DashRing:
                case GameObjectType::GravityDashRing:
                case GameObjectType::CustomRing:
                case GameObjectType::TeleportOrb:
                    return true;
                default: return false;
            }
        }

        // does a box around this point touch a D block
        bool inDBlock(float x, float y, float halfW, float halfH) {
            auto it = std::lower_bound(g_dBlocks.begin(), g_dBlocks.end(), x - halfW - g_dWide, [](CCRect const& d, float v) { return d.getMinX() < v; });
            for (; it != g_dBlocks.end() && it->getMinX() <= x + halfW; ++it) {
                if (it->getMaxX() >= x - halfW && it->getMinY() <= y + halfH && it->getMaxY() >= y - halfH) return true;
            }
            return false;
        }

        void scan(PlayLayer* layer) {
            size_t count = layer && layer->m_objects ? layer->m_objects->count() : 0;
            if (layer == g_scannedLayer && count == g_scannedCount) return;
            forget();
            g_scannedLayer = layer;
            g_scannedCount = count;
            if (!layer || !layer->m_objects) return;
            for (auto* o : CCArrayExt<GameObject*>(layer->m_objects)) {
                if (!o || o == layer->m_anticheatSpike) continue;   // (the game's own hidden spike at the start hurts nobody)
                if (o->m_objectID == 1755) {
                    g_dBlocks.push_back(o->getObjectRect());
                    continue;
                }
                auto type = o->m_objectType;
                bool hazard = type == GameObjectType::Hazard || type == GameObjectType::AnimatedHazard;
                bool block = (type == GameObjectType::Solid || type == GameObjectType::Slope) && !o->m_isPassable;
                if (hazard || block) {
                    if (o->m_isNoTouch) continue;
                    auto r = o->getObjectRect();
                    if (r.size.width <= 0.f || r.size.height <= 0.f) continue;
                    Geo g { r, static_cast<uint8_t>(hazard ? 0 : type == GameObjectType::Slope ? 2 : 1) };
                    if (hazard && o->m_objectRadius > 0.f) {
                        float scale = std::max(std::abs(o->getScaleX()), std::abs(o->getScaleY()));
                        g.radius = o->m_objectRadius * (scale > 0.01f ? scale : 1.f);
                    }
                    else if (g.kind == 2) {
                        g.hangs = o->slopeFloorTop();   // ("floor on top": measured in the game, v1.0.14 and before had it the wrong way round)
                        g.uphill = o->m_slopeUphill;
                    }
                    else {
                        float rot = std::fmod(std::abs(o->getObjectRotation()), 90.f);
                        if (rot > 0.5f && rot < 89.5f) {
                            o->updateOrientedBox();
                            if (auto* obb = o->getOrientedBox()) {
                                g.poly = true;
                                g.c = obb->m_corners;
                            }
                        }
                    }
                    g.obj = o;
                    g.px = o->m_positionX;
                    g.py = o->m_positionY;
                    g_geo.push_back(g);
                    continue;
                }
                if (isOrb(type)) {
                    auto r = o->getObjectRect();
                    if (r.size.width > 0.f && r.size.height > 0.f) g_orbs.push_back({ r, type, o, o->m_groupCount > 0 });
                }
                else if (int kind = portalKind(o); kind >= 0) {
                    g_portals.push_back({ o->getObjectRect(), static_cast<uint8_t>(kind), kind == P_SPEED ? unitsPerSecond(speedPortalValue(o->m_objectID)) : 0.f, o });
                }
            }
            std::sort(g_orbs.begin(), g_orbs.end(), [](Orb const& a, Orb const& b) { return a.rect.getMinX() < b.rect.getMinX(); });
            std::sort(g_portals.begin(), g_portals.end(), [](PortalAt const& a, PortalAt const& b) { return a.rect.getMinX() < b.rect.getMinX(); });
            std::sort(g_geo.begin(), g_geo.end(), [](Geo const& a, Geo const& b) { return a.r.getMidX() < b.r.getMidX(); });
            for (size_t i = 0; i < g_orbs.size(); ++i) if (g_orbs[i].loose) g_looseOrbs.push_back(static_cast<int>(i));
            for (auto const& g : g_geo) g_geoHalfW = std::max({ g_geoHalfW, g.r.size.width * 0.5f, g.radius });
            if (!g_dBlocks.empty()) {
                std::sort(g_dBlocks.begin(), g_dBlocks.end(), [](CCRect const& a, CCRect const& b) { return a.getMinX() < b.getMinX(); });
                for (auto const& d : g_dBlocks) g_dWide = std::max(g_dWide, d.size.width);
                for (auto& g : g_geo) if (g.kind == 1) g.dNearby = inDBlock(g.r.getMidX(), g.r.getMidY(), g.r.size.width * 0.5f + 24.f, g.r.size.height * 0.5f + 24.f);
            }            g_geoIndex.reserve(g_geo.size());
            for (size_t i = 0; i < g_geo.size(); ++i) g_geoIndex[g_geo[i].obj] = static_cast<int>(i);
            g_serialOf.assign(g_geo.size(), -1);
        }

        // the heights a shape blocks for an icon at `leg`, the shape moved by (ox, oy) and grown (a scale trigger); spin = it turns now, so the
        // square its corners sweep counts. false = the icon is not over or under it
        bool spanOf(Geo const& g, float ox, float oy, bool spin, Leg const& leg, float& lo, float& hi, float grow = 1.f) {
            float xa = leg.x - leg.halfW, xb = leg.x + leg.halfW;
            float cx = g.r.getMidX() + ox, cy = g.r.getMidY() + oy;
            if (g.radius > 0.f) {
                // the game measures from middle to middle: the icon counts as a circle here, not as its square (its corners reach nothing)
                float rad = g.radius * grow + leg.halfW, dx = std::abs(leg.x - cx);
                if (dx >= rad) return false;
                float half = std::sqrt(rad * rad - dx * dx) - leg.halfH;
                lo = cy - half;
                hi = cy + half;
                return true;
            }
            if (spin || std::abs(grow - 1.f) > 1e-3f) {
                float hw = g.r.size.width * 0.5f * grow, hh = g.r.size.height * 0.5f * grow;
                if (spin || g.poly || g.kind == 2) hw = hh = std::hypot(hw, hh);
                if (cx + hw < xa || cx - hw > xb) return false;
                lo = cy - hh;
                hi = cy + hh;
                return true;
            }
            if (g.r.getMaxX() + ox < xa || g.r.getMinX() + ox > xb) return false;
            lo = g.r.getMinY() + oy;
            hi = g.r.getMaxY() + oy;
            if (g.poly) {
                // the turned box, cut by the icon's strip: its lowest and highest point in there
                float ylo = 1e9f, yhi = -1e9f;
                for (int k = 0; k < 4; ++k) {
                    CCPoint p = g.c[static_cast<size_t>(k)], q = g.c[static_cast<size_t>((k + 1) % 4)];
                    p.x += ox;
                    p.y += oy;
                    q.x += ox;
                    q.y += oy;
                    if (p.x >= xa && p.x <= xb) {
                        ylo = std::min(ylo, p.y);
                        yhi = std::max(yhi, p.y);
                    }
                    for (float sx : { xa, xb }) {
                        if ((p.x - sx) * (q.x - sx) < 0.f) {
                            float y = p.y + (sx - p.x) / (q.x - p.x) * (q.y - p.y);
                            ylo = std::min(ylo, y);
                            yhi = std::max(yhi, y);
                        }
                    }
                }
                if (ylo > yhi) return false;
                lo = ylo;
                hi = yhi;
            }
            else if (g.kind == 2) {
                // a slope: only the triangle under (or over) its long side is solid
                float w = std::max(1.f, g.r.size.width), h = g.r.size.height;
                float minX = g.r.getMinX() + ox, minY = lo, maxY = hi;
                auto surface = [&](float xs) {
                    float f = std::clamp((xs - minX) / w, 0.f, 1.f);
                    return g.uphill ? minY + f * h : maxY - f * h;
                };
                float a = surface(xa), b = surface(xb);
                if (g.hangs) lo = std::min(a, b);
                else hi = std::max(a, b);
            }
            return true;
        }


        void put(Ahead& out, int t, Geo const& g, int id, float ox, float oy, bool spin, Leg const& leg, float grow = 1.f) {
            float lo, hi;
            if (!spanOf(g, ox, oy, spin, leg, lo, hi, grow)) return;
            lo -= leg.halfH;
            hi += leg.halfH;
            // a D block lets the wave slide along this block, but only while the icon itself touches the D block (a slope is a wall for the wave)
            uint8_t kind = g.kind != 1 ? 0 : g.dNearby && (inDBlock(leg.x, lo, leg.halfW, leg.halfH) || inDBlock(leg.x, hi, leg.halfW, leg.halfH)) ? 3 : 1;
            out.at[static_cast<size_t>(t)].push_back({ lo, hi, id, kind });
        }

        // a shape that stands still (maybe moved away from its scanned place)
        void putStill(Ahead& out, std::vector<Leg> const& way, int id, float ox, float oy) {
            auto const& g = g_geo[static_cast<size_t>(id)];
            if (g.obj->m_isGroupDisabled) return;   // (switched off by a trigger)
            float hw = std::max(g.r.size.width * 0.5f, g.radius) + 1.f, mid = g.r.getMidX() + ox;
            bool right = way.back().x >= way.front().x;
            float wide = std::max({ way.front().halfW, way.back().halfW, 10.f }) + 2.f, from = mid - hw - wide, to = mid + hw + wide;
            auto first = std::partition_point(way.begin(), way.end(), [&](Leg const& l) { return right ? l.x < from : l.x > to; });
            for (auto it = first; it != way.end() && (right ? it->x <= to : it->x >= from); ++it) put(out, static_cast<int>(it - way.begin()), g, id, ox, oy, false, *it);
        }

        void noteMoved(int id) {
            if (std::find(g_movedIds.begin(), g_movedIds.end(), id) != g_movedIds.end()) return;
            if (g_movedIds.size() > 2048) g_movedIds.erase(g_movedIds.begin());
            g_movedIds.push_back(id);
        }

        // what the level's triggers will move follows its plan tick by tick; what is seen moving with no trigger behind it goes on in a straight
        // line; what moved earlier and stands still now is where it is now
        void addMovers(PlayLayer* layer, std::vector<Leg> const& way, Ahead& out) {
            int n = static_cast<int>(way.size());
            float stripLo = std::min(way.front().x, way.back().x) - 420.f, stripHi = std::max(way.front().x, way.back().x) + 420.f;
            auto* p1 = layer ? layer->m_player1 : nullptr;
            if (p1 && tp::ready()) {
                auto const& plans = tp::plansNear(shapes::placeOf(p1).x, shapes::placeOf(p1).y, buf.tickDx, static_cast<double>(st(240)), static_cast<long long>(tickCount));
                for (auto const& plan : plans) {
                    auto found = g_geoIndex.find(plan.object);
                    if (found == g_geoIndex.end()) continue;   // (nothing that collides)
                    int id = found->second;
                    if (g_serialOf[static_cast<size_t>(id)] == g_serial) continue;
                    g_serialOf[static_cast<size_t>(id)] = g_serial;
                    noteMoved(id);
                    ++out.planned;
                    auto const& g = g_geo[static_cast<size_t>(id)];
                    float mid = g.r.getMidX() - g.px, now = g.obj->m_positionX + mid;
                    double lastX = plan.x0;
                    for (int t = 0; t < n; ++t) {
                        Leg const& leg = way[static_cast<size_t>(t)];
                        if (t % 6 == 0) {   // (a coarse look first: only where the shape can be close is it worked out exactly)
                            double ry, rr;
                            bool off;
                            tp::evaluate(plan, std::min(n, t + 6), lastX, ry, rr, off);
                        }
                        float reach = 0.5f * std::hypot(g.r.size.width, g.r.size.height) + leg.halfW + 240.f;
                        if (std::abs(static_cast<float>(lastX) + mid - leg.x) > reach && std::abs(now - leg.x) > reach) continue;
                        double x, y, rot, sx, sy;
                        bool off = false;
                        tp::evaluateFull(plan, t + 1, x, y, rot, sx, sy, off);
                        if (off) continue;
                        float grow = 1.f;
                        if (plan.scales) {
                            double gx = std::abs(plan.sx0) > 1e-4 ? std::abs(sx / plan.sx0) : 1.0, gy = std::abs(plan.sy0) > 1e-4 ? std::abs(sy / plan.sy0) : 1.0;
                            grow = static_cast<float>(std::max(gx, gy));
                        }
                        put(out, t, g, id, static_cast<float>(x) - g.px, static_cast<float>(y) - g.py, std::abs(std::remainder(rot - plan.rot0, 360.0)) > 0.5, leg, grow);
                    }
                }
            }
            for (auto* object : movingNow) {
                auto w = watched.find(object);   // (first, so an object of a level you left is never read)
                if (w == watched.end() || tickCount - w->second.movedTick > 1) continue;
                auto found = g_geoIndex.find(object);
                if (found == g_geoIndex.end()) continue;
                int id = found->second;
                if (g_serialOf[static_cast<size_t>(id)] == g_serial || object->m_positionX < stripLo || object->m_positionX > stripHi) continue;
                g_serialOf[static_cast<size_t>(id)] = g_serial;
                noteMoved(id);
                ++out.guessed;
                auto const& g = g_geo[static_cast<size_t>(id)];
                float ox = object->m_positionX - g.px, oy = object->m_positionY - g.py;
                bool spin = std::abs(w->second.vrot) > 0.01;
                int done = 0;
                auto const* known = moverMidway(object, done);
                int hold = st(60);   // (past a quarter of a second such a guess is worth nothing: the shape stays where it ended)
                for (int t = 0; t < n; ++t) {
                    if (known) {
                        auto const& at = known->disp[std::min(static_cast<size_t>(done + t), known->disp.size() - 1)];
                        put(out, t, g, id, static_cast<float>(known->baseX) + at.first - g.px, static_cast<float>(known->baseY) + at.second - g.py, spin, way[static_cast<size_t>(t)]);
                        continue;
                    }
                    double dx, dy;
                    moverGuess(w->second, std::min(t + 1, hold), dx, dy);
                    put(out, t, g, id, ox + static_cast<float>(dx), oy + static_cast<float>(dy), spin, way[static_cast<size_t>(t)]);
                }
            }
            // v1.0.25: what still stands but started to move when you were at a certain x, on at least two tries (the ghost knew these, the map did not)
            if (p1 && liveMoves && buf.learnMovers) {
                float px = p1->getPosition().x;
                for (auto const& entry : moverTapes) {
                    auto const& phase = entry.second.ref;
                    if (phase.confirmations < 2 || phase.disp.empty() || entry.second.recording) continue;
                    double ahead = phase.startX - px;
                    if (ahead < -2.0 || ahead > 480.0) continue;
                    auto found = g_geoIndex.find(entry.first);
                    if (found == g_geoIndex.end()) continue;
                    auto* object = entry.first;
                    if (std::abs(object->m_positionX - phase.baseX) > 1.5 || std::abs(object->m_positionY - phase.baseY) > 1.5) continue;
                    int id = found->second;
                    if (g_serialOf[static_cast<size_t>(id)] == g_serial || object->m_positionX < stripLo || object->m_positionX > stripHi) continue;
                    g_serialOf[static_cast<size_t>(id)] = g_serial;
                    noteMoved(id);
                    ++out.guessed;
                    auto const& g = g_geo[static_cast<size_t>(id)];
                    int wait = static_cast<int>(std::lround(std::max(0.0, ahead) / std::max(0.2, static_cast<double>(std::abs(buf.tickDx)))));
                    for (int t = 0; t < n; ++t) {
                        int tau = t + 1 - wait;
                        float ox = object->m_positionX - g.px, oy = object->m_positionY - g.py;
                        if (tau > 0) {
                            auto const& at = phase.disp[std::min(static_cast<size_t>(tau) - 1, phase.disp.size() - 1)];
                            ox = static_cast<float>(phase.baseX) + at.first - g.px;
                            oy = static_cast<float>(phase.baseY) + at.second - g.py;
                        }
                        put(out, t, g, id, ox, oy, false, way[static_cast<size_t>(t)]);
                    }
                }
            }
            for (int id : g_movedIds) {
                if (g_serialOf[static_cast<size_t>(id)] == g_serial) continue;
                auto const& g = g_geo[static_cast<size_t>(id)];
                if (g.obj->m_positionX < stripLo || g.obj->m_positionX > stripHi) continue;
                g_serialOf[static_cast<size_t>(id)] = g_serial;
                ++out.moved;
                putStill(out, way, id, g.obj->m_positionX - g.px, g.obj->m_positionY - g.py);
            }
        }
    }

    float unitsPerSecond(float playerSpeed) {
        return playerSpeed < 0.8f ? 251.16f : playerSpeed < 1.f ? 311.58f : playerSpeed < 1.2f ? 387.42f : playerSpeed < 1.45f ? 468.f : 576.f;
    }

    void forget() {
        g_scannedLayer = nullptr;
        g_scannedCount = 0;
        g_geo.clear();
        g_geoIndex.clear();
        g_movedIds.clear();
        g_serialOf.clear();
        g_orbs.clear();
        g_looseOrbs.clear();
        g_portals.clear();
        g_dBlocks.clear();
        g_dWide = 0.f;
        g_geoHalfW = 0.f;
    }

    size_t count() { return g_geo.size(); }

    GameObject* objectOf(int id) { return id >= 0 && id < static_cast<int>(g_geo.size()) ? g_geo[static_cast<size_t>(id)].obj : nullptr; }

    int movingBetween(float from, float to) {
        int n = 0;
        for (auto* object : movingNow) {
            auto w = watched.find(object);   // (first, so an object of a level you left is never read)
            if (w == watched.end() || w->second.x < from || w->second.x > to || tickCount - w->second.movedTick > 1) continue;
            if (g_geoIndex.contains(object)) ++n;
        }
        return n;
    }

    std::vector<PortalAt> const& portals(PlayLayer* layer) {
        scan(layer);
        return g_portals;
    }

    void blockedAhead(PlayLayer* layer, std::vector<Leg> const& way, Ahead& out) {
        scan(layer);
        if (out.at.size() < way.size()) out.at.resize(way.size());
        for (auto& list : out.at) list.clear();
        out.planned = out.guessed = out.moved = 0;
        if (g_geo.empty() || way.empty()) return;
        ++g_serial;
        addMovers(layer, way, out);
        float xa = std::min(way.front().x, way.back().x), xb = std::max(way.front().x, way.back().x), reach = g_geoHalfW + std::max({ way.front().halfW, way.back().halfW, 10.f }) + 4.f;
        auto it = std::lower_bound(g_geo.begin(), g_geo.end(), xa - reach, [](Geo const& g, float x) { return g.r.getMidX() < x; });
        for (; it != g_geo.end() && it->r.getMidX() < xb + reach; ++it) {
            int id = static_cast<int>(it - g_geo.begin());
            if (g_serialOf[static_cast<size_t>(id)] == g_serial) continue;   // (placed as a moving one already)
            float ox = it->obj->m_positionX - it->px, oy = it->obj->m_positionY - it->py;
            if (std::abs(ox) > 0.01f || std::abs(oy) > 0.01f) {   // (moved by a trigger before anybody could see it)
                noteMoved(id);
                ++out.moved;
            }
            else ox = oy = 0.f;
            putStill(out, way, id, ox, oy);
        }
    }

    bool freeAround(PlayLayer* layer, PlayerObject* p, int ticks, std::vector<std::pair<float, float>>& out, std::vector<Turn>& turns) {
        out.clear();
        turns.clear();
        auto box = p->getObjectRect();
        static std::vector<Leg> way;
        static Ahead ahead;
        way.clear();
        float x0 = shapes::placeOf(p).x, vx = buf.tickDx, end = 1e9f;
        Turn now { p->m_isUpsideDown, p->m_vehicleSize < 1.f };
        float x = x0, hw = std::max(1.f, box.size.width * 0.5f), hh = std::max(1.f, box.size.height * 0.5f), units = unitsPerSecond(p->m_playerSpeed);
        auto inside = [&](CCRect const& r) { return x + hw > r.getMinX() && x - hw < r.getMaxX(); };
        static std::vector<PortalAt const*> coming;
        coming.clear();
        for (auto const& portal : portals(layer)) {
            float at = portal.rect.getMidX();
            if (!pastPortals) {
                if (vx > 0.f ? at > x0 + 2.f : at < x0 - 2.f) end = std::min(end, std::abs(at - x0));
            }
            else if (!portal.obj->m_isGroupDisabled && !inside(portal.rect) && std::abs(at - x0) < 400.f && (vx > 0.f ? at > x0 : at < x0)) coming.push_back(&portal);   // (one you are in did what it does)
        }
        for (int t = 0; t < ticks; ++t) {
            x += vx;
            if (t > 0 && std::abs(x - x0) > end) break;
            way.push_back({ x, hw, hh });
            turns.push_back(now);
            bool stop = false;
            for (auto& portal : coming) {
                if (!portal || !inside(portal->rect)) continue;
                auto const q = *portal;
                portal = nullptr;
                float reach = hh + 2.f * static_cast<float>(t + 1), y0 = shapes::placeOf(p).y;
                if (q.rect.getMinY() > y0 + reach || q.rect.getMaxY() < y0 - reach) continue;
                switch (q.what) {
                    case P_GRAV_UP: now.upside = true; break;
                    case P_GRAV_DOWN: now.upside = false; break;
                    case P_GRAV_TOGGLE: now.upside = !now.upside; break;
                    case P_MINI: if (!now.mini) hw *= 0.6f, hh *= 0.6f; now.mini = true; break;
                    case P_BIG: if (now.mini) hw /= 0.6f, hh /= 0.6f; now.mini = false; break;
                    case P_SPEED: vx *= q.speed / units; units = q.speed; break;
                    default: stop = q.obj->m_objectType != GameObjectType::ShipPortal; break;
                }
            }
            if (stop) break;
        }
        blockedAhead(layer, way, ahead);
        float at = shapes::placeOf(p).y;
        for (size_t t = 0; t < way.size(); ++t) {
            auto const& walls = ahead.at[t];
            // the gap goes on somewhere else (a step): the nearest free height
            for (int pass = 0; pass < 6; ++pass) {
                bool moved = false;
                for (auto const& iv : walls) {
                    if (at <= iv.lo || at >= iv.hi) continue;
                    at = at - iv.lo < iv.hi - at ? iv.lo - 0.01f : iv.hi + 0.01f;
                    moved = true;
                }
                if (!moved) break;
            }
            float lo = -1e9f, hi = 1e9f;
            for (auto const& iv : walls) {
                if (iv.hi <= at) lo = std::max(lo, iv.hi);
                else if (iv.lo >= at) hi = std::min(hi, iv.lo);
            }
            out.emplace_back(lo, hi);
            if (lo > -1e8f && hi < 1e8f) at = (lo + hi) * 0.5f;
        }
        return !out.empty();
    }

    // ================================================================ orbs
    namespace {
        // every orb ahead of the player inside the x reach of `ticks` ticks (and not too far up or down): f(orb, ticks until you are there).
        // v1.0.12: orbs in a group count where they are now (they were looked for where they stood when the level began)
        template <class F>
        void orbsAhead(PlayerObject* p, int ticks, F&& f) {
            if (!p || g_orbs.empty()) return;
            float vx = std::abs(buf.tickDx) > 0.05f ? buf.tickDx : 5.2f;
            float x = shapes::placeOf(p).x, y = shapes::placeOf(p).y;
            float reach = std::abs(vx) * (ticks + 2) + 30.f;
            float high = 260.f + 3.f * std::max(0, ticks - 60);   // (in a long fall you get further down)
            auto look = [&](Orb const& o, CCRect const& r, float slack) {
                float from = vx > 0.f ? x - 30.f : x - reach - slack, to = vx > 0.f ? x + reach + slack : x + 30.f;
                if (r.getMaxX() < from || r.getMinX() >= to || std::abs(r.getMidY() - y) > high + slack) return;
                f(o, std::max(0.f, (r.getMidX() - x) / vx));
            };
            float xa = vx > 0.f ? x - 30.f : x - reach, xb = vx > 0.f ? x + reach : x + 30.f;
            auto it = std::lower_bound(g_orbs.begin(), g_orbs.end(), xa - 80.f, [](Orb const& o, float v) { return o.rect.getMinX() < v; });
            for (; it != g_orbs.end() && it->rect.getMinX() < xb; ++it) if (!it->loose) look(*it, it->rect, 0.f);
            for (int i : g_looseOrbs) {
                auto const& o = g_orbs[static_cast<size_t>(i)];
                if (!o.obj->m_isGroupDisabled) look(o, o.obj->getObjectRect(), 90.f);   // (it may still move on the way)
            }
            // ... and where the level's triggers take them until you are there
            if (g_looseOrbs.empty() || !buf.predictMovers || !tp::ready()) return;
            for (auto const& plan : tp::plansNear(x, y, buf.tickDx, static_cast<double>(st(240)), static_cast<long long>(tickCount))) {
                if (!plan.object || !isOrb(plan.object->m_objectType)) continue;
                for (int i : g_looseOrbs) {
                    auto const& o = g_orbs[static_cast<size_t>(i)];
                    if (o.obj != plan.object) continue;
                    double nx, ny, rot;
                    bool off = false;
                    tp::evaluate(plan, std::clamp(static_cast<int>((plan.x0 - x) / vx), 1, std::max(1, ticks)), nx, ny, rot, off);
                    auto rect = o.obj->getObjectRect();
                    rect.origin.x += static_cast<float>(nx - plan.x0);
                    rect.origin.y += static_cast<float>(ny - plan.y0);
                    if (!off) look(o, rect, 90.f);
                    break;
                }
            }
        }
        // the first of them
        Orb const* orbAhead(PlayerObject* p, int ticks, float* atTicks = nullptr) {
            Orb const* best = nullptr;
            float bestAt = 0.f;
            orbsAhead(p, ticks, [&](Orb const& o, float at) {
                if (best && at >= bestAt) return;
                best = &o;
                bestAt = at;
            });
            if (best && atTicks) *atTicks = bestAt;
            return best;
        }
        // another orb close before or behind it
        bool inChain(Orb const& o) {
            auto here = o.loose ? o.obj->getObjectRect() : o.rect;
            float mid = here.getMidX();
            auto close = [&](Orb const& other, CCRect const& r) {
                return &other != &o && std::abs(r.getMidX() - mid) < 150.f && std::abs(r.getMidY() - here.getMidY()) < 260.f;
            };
            auto it = std::lower_bound(g_orbs.begin(), g_orbs.end(), mid - 300.f, [](Orb const& a, float v) { return a.rect.getMinX() < v; });
            for (; it != g_orbs.end() && it->rect.getMinX() < mid + 150.f; ++it) if (!it->loose && close(*it, it->rect)) return true;
            for (int i : g_looseOrbs) {
                auto const& other = g_orbs[static_cast<size_t>(i)];
                if (!other.obj->m_isGroupDisabled && close(other, other.obj->getObjectRect())) return true;
            }
            return false;
        }
        bool lastOfChain(Orb const* o) {
            if (!o || g_orbs.empty() || o < g_orbs.data() || o >= g_orbs.data() + g_orbs.size()) return false;
            // v1.76.0: from the orb onward only (the list is sorted by left edge; it used to walk every orb of the level per question)
            float mid = o->rect.getMidX();
            for (size_t i = static_cast<size_t>(o - g_orbs.data()) + 1; i < g_orbs.size(); ++i) {
                auto const& other = g_orbs[i];
                if (other.rect.getMinX() > mid + 150.f) break;
                float dx = other.rect.getMidX() - mid;
                if (dx > 0.f && dx < 150.f && std::abs(other.rect.getMidY() - o->rect.getMidY()) < 260.f) return false;
            }
            // orbs that start left of this one but are wide enough to reach past its middle (rare): the few just before it
            for (size_t i = static_cast<size_t>(o - g_orbs.data()); i-- > 0;) {
                auto const& other = g_orbs[i];
                if (other.rect.getMinX() < mid - 300.f) break;
                float dx = other.rect.getMidX() - mid;
                if (dx > 0.f && dx < 150.f && std::abs(other.rect.getMidY() - o->rect.getMidY()) < 260.f) return false;
            }
            return true;
        }
    }

    void orbTouches(PlayerObject* p, std::vector<Leg> const& way, std::vector<std::vector<OrbTouch>>& out) {
        if (out.size() < way.size()) out.resize(way.size());
        for (auto& list : out) list.clear();
        orbsAhead(p, static_cast<int>(way.size()), [&](Orb const& o, float) {
            auto r = o.loose ? o.obj->getObjectRect() : o.rect;
            for (size_t t = 0; t < way.size(); ++t) {
                auto const& l = way[t];
                if (l.x + l.halfW <= r.getMinX() || l.x - l.halfW >= r.getMaxX()) continue;
                out[t].push_back({ r.getMinY() - l.halfH, r.getMaxY() + l.halfH, static_cast<int>(&o - g_orbs.data()), o.type == GameObjectType::GravityRing });
            }
        });
    }

    bool orbInReach(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int ticks) {
        scan(layer);
        return orbAhead(p1, ticks) || (p2 && orbAhead(p2, ticks));
    }

    int orbExtraLook(PlayLayer* layer, PlayerObject* p1, int ticks) {
        scan(layer);
        auto const* o = orbAhead(p1, ticks);
        if (!o || !lastOfChain(o)) return 0;
        return st(50);
    }

    bool orbSpamAllowed(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int ticks, bool idlePress) {
        scan(layer);
        // a run of orbs (a chain) right ahead: a quick double click there is the orb spam, not a double jump of yours
        auto const* o = orbAhead(p1, ticks);
        if (!o && p2) o = orbAhead(p2, ticks);
        if (!o) return false;
        return idlePress || (nextOff ? !lastOfChain(o) || g_orbs.size() > 1 : inChain(*o));
    }

    int orbCount(PlayLayer* layer, PlayerObject* p1, PlayerObject* p2, int ticks) {
        scan(layer);
        int n = 0, n2 = 0;
        orbsAhead(p1, ticks, [&](Orb const&, float) { ++n; });
        if (p2) orbsAhead(p2, ticks, [&](Orb const&, float) { ++n2; });
        return std::max(n, n2);
    }
}
