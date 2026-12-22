#pragma once

// Split screen: a 360 clip's picture divided into 2 or 4 panes, or one small
// pane over a full-frame one, each the same sphere seen through its own
// camera (ClipItem::reframe for pane 0, ClipItem::panes for the others). The
// one place the pane geometry lives: the viewport, both GPU export paths, the
// CPU export, a transition's other clip and the subject tracker all place
// panes with rects() below, so every pane has the same rectangle and aspect
// -- and so the same field of view -- wherever it's drawn.
//
// Header-only and free of Qt / FFmpeg / Vulkan, like InsetGeometry.h.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace pane {

static constexpr int kMaxPanes = 4;

enum class Layout {
    Single,     // the whole frame, one camera (no split)
    SideBySide, // two panes, left and right
    Stacked,    // two panes, top and bottom
    Grid,       // four panes, 2 x 2: top left, top right, bottom left, bottom right
    Inset,      // two panes: the whole frame, and a small one over it in a corner
};

// The corner an Inset layout's small pane sits in.
enum class Corner {
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight
};

inline int count(Layout l)
{
    switch (l) {
    case Layout::Single:
        break;
    case Layout::SideBySide:
    case Layout::Stacked:
    case Layout::Inset:
        return 2;
    case Layout::Grid:
        return 4;
    }
    return 1;
}

// The project file's name for a layout, and back (an unknown name, from a
// newer build: no split).
inline const char *layoutName(Layout l)
{
    switch (l) {
    case Layout::Single:
        break;
    case Layout::SideBySide:
        return "sideBySide";
    case Layout::Stacked:
        return "stacked";
    case Layout::Grid:
        return "grid";
    case Layout::Inset:
        return "inset";
    }
    return "single";
}
inline Layout layoutFromName(const char *name)
{
    if (!name)
        return Layout::Single;
    for (Layout l : {Layout::SideBySide, Layout::Stacked, Layout::Grid, Layout::Inset})
        if (std::strcmp(name, layoutName(l)) == 0)
            return l;
    return Layout::Single;
}

// The project file's name for a corner, and back (an unknown name: the
// default, bottom right).
inline const char *cornerName(Corner c)
{
    switch (c) {
    case Corner::TopLeft:
        return "topLeft";
    case Corner::TopRight:
        return "topRight";
    case Corner::BottomLeft:
        return "bottomLeft";
    case Corner::BottomRight:
        break;
    }
    return "bottomRight";
}
inline Corner cornerFromName(const char *name)
{
    if (name)
        for (Corner c : {Corner::TopLeft, Corner::TopRight, Corner::BottomLeft})
            if (std::strcmp(name, cornerName(c)) == 0)
                return c;
    return Corner::BottomRight;
}

// A clip's split: the layout, the divider between its panes, and where an
// Inset layout's small pane goes (it has no divider).
struct Split {
    static constexpr float kDefaultGap = 0.004f; // ~4 px at 1080p
    static constexpr float kMaxGap = 0.05f;
    static constexpr float kDefaultInsetSize = 0.3f; // as a new picture in picture's
    static constexpr float kMinInsetSize = 0.1f;
    static constexpr float kMaxInsetSize = 0.5f;

    Layout layout = Layout::Single;
    float gap = kDefaultGap; // divider width, fraction of the output height; 0 = touching
    uint32_t gapRgb = 0x000000;
    // The small pane's width as a share of the frame's; it has the frame's
    // shape, so its height is the same share of the frame's height.
    float insetSize = kDefaultInsetSize;
    Corner insetCorner = Corner::BottomRight;

    int count() const { return pane::count(layout); }
    bool isSplit() const { return layout != Layout::Single; }

    Split clamped() const
    {
        Split s = *this;
        s.gap = std::isfinite(s.gap) ? std::clamp(s.gap, 0.0f, kMaxGap) : kDefaultGap;
        s.gapRgb &= 0xffffff;
        s.insetSize = std::isfinite(s.insetSize)
                          ? std::clamp(s.insetSize, kMinInsetSize, kMaxInsetSize)
                          : kDefaultInsetSize;
        return s;
    }
    bool operator==(const Split &o) const
    {
        return layout == o.layout && gap == o.gap && gapRgb == o.gapRgb &&
               insetSize == o.insetSize && insetCorner == o.insetCorner;
    }
    bool operator!=(const Split &o) const { return !(*this == o); }
};

// A pane's rectangle in output pixels (x, y = top-left).
struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    double aspect() const { return h > 0 ? double(w) / double(h) : 16.0 / 9.0; }
};

namespace detail {
// [0, a) and [b, size) split around the middle with a gap of `gapPx`, both
// edges on multiples of `align` (the frame's own edges stay where they are).
inline void cut(int size, double gapPx, int align, int &a, int &b)
{
    const auto snap = [align](double v) {
        return static_cast<int>(std::lround(v / align)) * align;
    };
    a = snap((size - gapPx) / 2.0);
    b = snap((size + gapPx) / 2.0);
    if (gapPx > 0.0 && b <= a)
        b = a + align; // a gap asked for never vanishes in the rounding
    a = std::clamp(a, align, std::max(align, size - align));
    b = std::clamp(b, a, std::max(a, size - align));
}

// The small pane of an Inset layout: its size and its distance from the
// frame's edges, on rects()' multiples (rounded down, so it stays inside).
inline Rect insetRect(const Split &split, int outW, int outH)
{
    constexpr double kMargin = 0.03; // of the frame's height
    const auto down = [](double v, int align) { return static_cast<int>(v / align) * align; };
    const Split s = split.clamped();
    const int w = std::max(4, down(double(s.insetSize) * outW, 4));
    const int h = std::max(2, down(double(s.insetSize) * outH, 2));
    const int mx = down(kMargin * outH, 4), my = down(kMargin * outH, 2);
    const bool right = s.insetCorner == Corner::TopRight || s.insetCorner == Corner::BottomRight;
    const bool bottom = s.insetCorner == Corner::BottomLeft || s.insetCorner == Corner::BottomRight;
    return {right ? down(outW - mx - w, 4) : mx, bottom ? down(outH - my - h, 2) : my, w, h};
}
} // namespace detail

// The panes of `split` in an outW x outH frame, in pane order. Inner edges
// lie on multiples of 4 horizontally and of 2 vertically: the GPU export
// writes 4 pixels per invocation and NV12 / P010 chroma per 2 x 2 block, so
// a pane renders straight into its part of the frame. (Export sizes are
// multiples of 4 x 2, so every pane's width and height are too.) The gap's
// rounding absorbs the snap, so two panes may differ by a few pixels; each
// pane's aspect is its own rectangle's. A frame too small to split has one
// pane. Panes are drawn in this order, a later one over an earlier: only an
// Inset layout's overlap.
inline std::vector<Rect> rects(const Split &split, int outW, int outH)
{
    if (outW <= 0 || outH <= 0)
        return {};
    const int n = split.count();
    if (n == 1 || outW < 16 || outH < 8)
        return {Rect{0, 0, outW, outH}};
    if (split.layout == Layout::Inset)
        return {Rect{0, 0, outW, outH}, detail::insetRect(split, outW, outH)};
    const double gapPx = double(split.clamped().gap) * outH;
    int ax = outW, bx = 0, ay = outH, by = 0; // left / right, top / bottom edges
    if (split.layout != Layout::Stacked)
        detail::cut(outW, gapPx, 4, ax, bx);
    if (split.layout != Layout::SideBySide)
        detail::cut(outH, gapPx, 2, ay, by);
    switch (split.layout) {
    case Layout::SideBySide:
        return {Rect{0, 0, ax, outH}, Rect{bx, 0, outW - bx, outH}};
    case Layout::Stacked:
        return {Rect{0, 0, outW, ay}, Rect{0, by, outW, outH - by}};
    default:
        return {Rect{0, 0, ax, ay}, Rect{bx, 0, outW - bx, ay}, Rect{0, by, ax, outH - by},
                Rect{bx, by, outW - bx, outH - by}};
    }
}

// The pane shown at output pixel (px, py) -- the topmost there -- or -1 (in
// a gap or outside).
inline int at(const std::vector<Rect> &panes, double px, double py)
{
    for (size_t i = panes.size(); i-- > 0;) {
        const Rect &r = panes[i];
        if (px >= r.x && px < r.x + r.w && py >= r.y && py < r.y + r.h)
            return static_cast<int>(i);
    }
    return -1;
}

inline bool overlap(const Rect &a, const Rect &b)
{
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

// What shows of pane `index`: its rectangle less the panes drawn over it, as
// rectangles that don't overlap. For what is drawn on one pane after all of
// them (the viewport's region outlines and guides).
inline std::vector<Rect> visible(const std::vector<Rect> &panes, size_t index)
{
    std::vector<Rect> shown{panes[index]};
    for (size_t k = index + 1; k < panes.size(); ++k) {
        const Rect &o = panes[k];
        std::vector<Rect> left;
        for (const Rect &r : shown) {
            if (!overlap(r, o)) {
                left.push_back(r);
                continue;
            }
            // Above and below it across the whole width, then either side.
            const int top = std::max(r.y, o.y), bottom = std::min(r.y + r.h, o.y + o.h);
            for (const Rect &p :
                 {Rect{r.x, r.y, r.w, top - r.y}, Rect{r.x, bottom, r.w, r.y + r.h - bottom},
                  Rect{r.x, top, o.x - r.x, bottom - top},
                  Rect{o.x + o.w, top, r.x + r.w - (o.x + o.w), bottom - top}})
                if (p.w > 0 && p.h > 0)
                    left.push_back(p);
        }
        shown = std::move(left);
    }
    return shown;
}

// "Fill panes": the yaw offset of pane `index` from pane 0's, so the panes
// show front / back (two) or front / right / back / left (the grid, in its
// reading order: top left front, top right right, bottom left left, bottom
// right back -- opposite views diagonal).
inline float fillYawOffset(Layout l, int index)
{
    constexpr float kPi = 3.14159265358979f;
    if (count(l) == 2)
        return index == 1 ? kPi : 0.0f;
    if (l == Layout::Grid) {
        static constexpr float kOffsets[4] = {0.0f, kPi / 2.0f, -kPi / 2.0f, kPi};
        return kOffsets[std::clamp(index, 0, 3)];
    }
    return 0.0f;
}

// The diagonal field of view (radians, view::Pose::fov) of a rectilinear
// pane of `aspect` (width / height) that spans `hfov` across.
inline double fovFor(double hfov, double aspect)
{
    if (!(aspect > 0.0))
        aspect = 16.0 / 9.0;
    return 2.0 * std::atan(std::tan(hfov / 2.0) * std::sqrt(1.0 + 1.0 / (aspect * aspect)));
}

} // namespace pane
