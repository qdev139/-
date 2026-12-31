#pragma once
#include "synca.hpp"
#include <random>
#include <vector>

// Effects that make the mod look like the Synca website: the flowing lines, the hexagon that draws itself, and real lightning.
// Everything here only draws into a CCDrawNode, so it costs nothing while it is not on screen.
namespace synca {

    // A polyline with a real width: every segment is a quad that shares its edge with the next one, so a faint, wide glow layer has no
    // beads where the segments meet (a capsule per segment doubles the alpha at every joint).
    void drawThickPolyline(CCDrawNode* draw, std::vector<CCPoint> const& pts, float halfWidth, ccColor4F color);

    // LIGHTNING: a jagged main channel (midpoint displacement sideways, rough at first and finer later) with forks that leave it at an
    // angle, each fork thinner than its parent and with forks of its own.
    struct BoltTree {
        std::vector<CCPoint> pts;
        float width = 3.f;
        size_t root = 0;   // the index on the parent's channel where this fork leaves it
        std::vector<BoltTree> branches;
    };
    BoltTree makeBoltTree(CCPoint from, CCPoint to, float width, int forkDepth, std::mt19937& rng);
    // growth 0..1 is how much of the main channel has been drawn (a bolt grows from the cloud to the ground in a few frames),
    // bright 0..1 the flicker. Draw it into a node whose blend function is (GL_SRC_ALPHA, GL_ONE): the layers add up like real light.
    void drawBoltTree(CCDrawNode* draw, BoltTree const& bolt, float growth, float bright);
    // how bright a bolt is this long after it struck: a fast flicker that dies away
    float boltBrightness(float age);

    // THE FLOWING LINES of the website's hero: six curves that draw themselves from left to right and then float slowly.
    // retract 0..1 plays the drawing backwards (the last curve goes first, each one shrinks back to its left end).
    void drawSwooshes(CCDrawNode* draw, float width, float height, float time, float alpha, float retract = 0.f);

    // THE HEXAGON of the logo drawing itself (outer ring, inner ring, then the wave), as on the website's intro.
    // size is the side of the square the logo fills; time is seconds since the intro started; alpha fades it out.
    void drawHexStrokes(CCDrawNode* draw, CCPoint center, float size, float time, float alpha);

    // a ring that grows and fades (the burst when the logo lands)
    void drawRing(CCDrawNode* draw, CCPoint center, float radius, float halfWidth, float alpha);
}

namespace synca {
    // the website's page background: magenta at the top, fading down to almost black (drawn as thin bands so it can fade smoothly)
    void drawSiteGradient(CCDrawNode* draw, float width, float height, float alpha, float topShade = 1.f);
}
