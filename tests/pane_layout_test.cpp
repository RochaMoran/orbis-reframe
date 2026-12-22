// PaneLayout.h: the split screen's pane rectangles (aligned for the GPU
// export, the gap, each pane's aspect), hit testing and Fill panes' angles.
// The exit code is the failure count.

#include "support/ModelTest.h"

#include "PaneLayout.h"

namespace {

bool aligned(const pane::Rect &r)
{
    return r.x % 4 == 0 && r.w % 4 == 0 && r.y % 2 == 0 && r.h % 2 == 0;
}

void testSingle()
{
    const std::vector<pane::Rect> r = pane::rects(pane::Split{}, 1920, 1080);
    CHECK(r.size() == 1 && r[0].x == 0 && r[0].y == 0 && r[0].w == 1920 && r[0].h == 1080);
    CHECK(pane::rects(pane::Split{}, 0, 1080).empty());
}

void testLayouts()
{
    for (const auto &[w, h] : {std::pair{1920, 1080},
                               {3840, 2160},
                               {1080, 1920},
                               {1080, 1080},
                               {1280, 720},
                               {2704, 1520}}) {
        for (pane::Layout l :
             {pane::Layout::SideBySide, pane::Layout::Stacked, pane::Layout::Grid}) {
            for (float gap : {0.0f, pane::Split::kDefaultGap, 0.02f}) {
                pane::Split s;
                s.layout = l;
                s.gap = gap;
                const std::vector<pane::Rect> r = pane::rects(s, w, h);
                CHECK(static_cast<int>(r.size()) == pane::count(l));
                int area = 0;
                for (const pane::Rect &p : r) {
                    CHECK(aligned(p));
                    CHECK(p.x >= 0 && p.y >= 0 && p.x + p.w <= w && p.y + p.h <= h);
                    CHECK(p.w > 0 && p.h > 0);
                    area += p.w * p.h;
                }
                // The panes reach the frame's edges.
                CHECK(r.front().x == 0 && r.front().y == 0);
                CHECK(r.back().x + r.back().w == w && r.back().y + r.back().h == h);
                if (gap == 0.0f)
                    CHECK(area == w * h); // touching: they tile the frame
                else
                    CHECK(area < w * h);
                // Halves within one snap step of each other.
                CHECK(std::abs(r.front().w - r.back().w) <= 4);
                CHECK(std::abs(r.front().h - r.back().h) <= 2);
            }
        }
    }
    pane::Split side;
    side.layout = pane::Layout::SideBySide;
    side.gap = 0.0f;
    const std::vector<pane::Rect> r = pane::rects(side, 1920, 1080);
    CHECK(r[0].w == 960 && r[1].x == 960 && r[1].w == 960);
    CHECK(std::abs(r[0].aspect() - 960.0 / 1080.0) < 1e-12);
    // A default gap at 1080p: ~4 px, between the two.
    side.gap = pane::Split::kDefaultGap;
    const std::vector<pane::Rect> g = pane::rects(side, 1920, 1080);
    CHECK(g[1].x - g[0].w >= 4 && g[1].x - g[0].w <= 8);
}

// Large + small: the small pane inside the frame in each corner, with the
// frame's shape, over a large one that is the whole frame.
void testInset()
{
    for (const auto &[w, h] : {std::pair{1920, 1080}, {1080, 1920}, {1080, 1080}, {2704, 1520}})
        for (float size : {pane::Split::kMinInsetSize, 0.3f, pane::Split::kMaxInsetSize})
            for (pane::Corner c : {pane::Corner::TopLeft, pane::Corner::TopRight,
                                   pane::Corner::BottomLeft, pane::Corner::BottomRight}) {
                pane::Split s;
                s.layout = pane::Layout::Inset;
                s.insetSize = size;
                s.insetCorner = c;
                const std::vector<pane::Rect> r = pane::rects(s, w, h);
                CHECK(r.size() == 2);
                if (r.size() != 2)
                    continue;
                CHECK(r[0].x == 0 && r[0].y == 0 && r[0].w == w && r[0].h == h);
                const pane::Rect &p = r[1];
                CHECK(aligned(p));
                CHECK(p.x > 0 && p.y > 0 && p.x + p.w < w && p.y + p.h < h);
                CHECK(std::abs(p.w - size * w) <= 4 && std::abs(p.h - size * h) <= 2);
                CHECK(std::abs(p.aspect() / r[0].aspect() - 1.0) < 0.04);
                const bool right = c == pane::Corner::TopRight || c == pane::Corner::BottomRight;
                const bool bottom = c == pane::Corner::BottomLeft || c == pane::Corner::BottomRight;
                CHECK((p.x + p.w / 2 > w / 2) == right);
                CHECK((p.y + p.h / 2 > h / 2) == bottom);

                // The small pane is hit where it covers the large one.
                CHECK(pane::at(r, p.x, p.y) == 1);
                CHECK(pane::at(r, p.x + p.w - 1, p.y + p.h - 1) == 1);
                CHECK(pane::at(r, p.x - 1, p.y) == 0);
                CHECK(pane::at(r, w / 2.0, 1) == 0);

                // What shows of the large one: all but the small one, once.
                const std::vector<pane::Rect> shown = pane::visible(r, 0);
                int area = 0;
                for (size_t i = 0; i < shown.size(); ++i) {
                    CHECK(!pane::overlap(shown[i], p));
                    for (size_t k = i + 1; k < shown.size(); ++k)
                        CHECK(!pane::overlap(shown[i], shown[k]));
                    area += shown[i].w * shown[i].h;
                }
                CHECK(area == w * h - p.w * p.h);
                CHECK(pane::visible(r, 1).size() == 1);
            }
    // Panes that don't overlap show whole.
    pane::Split grid;
    grid.layout = pane::Layout::Grid;
    const std::vector<pane::Rect> g = pane::rects(grid, 1920, 1080);
    for (size_t i = 0; i < g.size(); ++i) {
        const std::vector<pane::Rect> v = pane::visible(g, i);
        CHECK(v.size() == 1 && v[0].w == g[i].w && v[0].h == g[i].h);
    }
    pane::Split wild;
    wild.insetSize = 7.0f;
    CHECK(wild.clamped().insetSize == pane::Split::kMaxInsetSize);
    wild.insetSize = std::nanf("");
    CHECK(wild.clamped().insetSize == pane::Split::kDefaultInsetSize);
}

void testHitAndFill()
{
    pane::Split grid;
    grid.layout = pane::Layout::Grid;
    grid.gap = 0.02f;
    const std::vector<pane::Rect> r = pane::rects(grid, 1920, 1080);
    CHECK(pane::at(r, 10, 10) == 0);
    CHECK(pane::at(r, 1900, 10) == 1);
    CHECK(pane::at(r, 10, 1070) == 2);
    CHECK(pane::at(r, 1900, 1070) == 3);
    CHECK(pane::at(r, 960, 540) == -1); // the gap
    CHECK(pane::at(r, -1, 10) == -1);

    // Grid: front, right, left, back -- opposite views diagonal.
    constexpr float pi = 3.14159265f;
    CHECK(pane::fillYawOffset(pane::Layout::Grid, 0) == 0.0f);
    CHECK(std::abs(pane::fillYawOffset(pane::Layout::Grid, 3) - pi) < 1e-6f);
    CHECK(std::abs(pane::fillYawOffset(pane::Layout::Grid, 1) +
                   pane::fillYawOffset(pane::Layout::Grid, 2)) < 1e-6f);
    CHECK(std::abs(pane::fillYawOffset(pane::Layout::Stacked, 1) - pi) < 1e-6f);
    // 90 degrees across a square pane is 2 atan(sqrt 2) corner to corner;
    // a 16:9 one, as wide, has nearer corners.
    CHECK(std::abs(pane::fovFor(pi / 2, 1.0) - 2.0 * std::atan(std::sqrt(2.0))) < 1e-6);
    CHECK(pane::fovFor(pi / 2, 16.0 / 9.0) < pane::fovFor(pi / 2, 1.0));
    CHECK(pane::fovFor(pi / 2, 16.0 / 9.0) > pi / 2);
}

void testNames()
{
    for (pane::Layout l : {pane::Layout::Single, pane::Layout::SideBySide, pane::Layout::Stacked,
                           pane::Layout::Grid, pane::Layout::Inset})
        CHECK(pane::layoutFromName(pane::layoutName(l)) == l);
    CHECK(pane::layoutFromName("hexagon") == pane::Layout::Single);
    CHECK(pane::layoutFromName(nullptr) == pane::Layout::Single);
    for (pane::Corner c : {pane::Corner::TopLeft, pane::Corner::TopRight, pane::Corner::BottomLeft,
                           pane::Corner::BottomRight})
        CHECK(pane::cornerFromName(pane::cornerName(c)) == c);
    CHECK(pane::cornerFromName("middle") == pane::Corner::BottomRight);
}

} // namespace

int main()
{
    testSingle();
    testLayouts();
    testInset();
    testHitAndFill();
    testNames();
    return modeltest::finish("pane_layout_test");
}
