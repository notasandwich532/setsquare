#include "Trace.h"

#include "Editor.h"

#include <core/Curves.h>

#include <potrace/potracelib.h>

#include <QByteArray>
#include <QFileInfo>
#include <QObject>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <numbers>
#include <optional>
#include <tuple>

namespace trace
{
using core::Vec2;

namespace
{
// --- small vector helpers -------------------------------------------------------------------

Vec2 add(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
Vec2 sub(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
Vec2 mul(Vec2 a, double k) { return {a.x * k, a.y * k}; }
double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
double len(Vec2 a) { return std::hypot(a.x, a.y); }
double dist(Vec2 a, Vec2 b) { return len(sub(a, b)); }

// Distance from p to the segment a-b.
double toSegment(Vec2 p, Vec2 a, Vec2 b)
{
    const Vec2 d = sub(b, a);
    const double l2 = dot(d, d);
    const double t = l2 > 0 ? std::clamp(dot(sub(p, a), d) / l2, 0.0, 1.0) : 0.0;
    return dist(p, add(a, mul(d, t)));
}

// --- the picture's pixels -------------------------------------------------------------------

// The area's pixels as RGB (0..255; transparent ones onto white), smoothed if asked.
struct Pixels
{
    int w = 0, h = 0;
    std::vector<float> rgb;  // w * h * 3
    float* at(int x, int y) { return &rgb[(static_cast<size_t>(y) * w + x) * 3]; }
    const float* at(int x, int y) const { return &rgb[(static_cast<size_t>(y) * w + x) * 3]; }
};

Pixels pixelsOf(const QImage& picture, QRect area)
{
    Pixels p;
    p.w = area.width();
    p.h = area.height();
    p.rgb.resize(static_cast<size_t>(p.w) * p.h * 3);
    for (int y = 0; y < p.h; ++y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(picture.constScanLine(area.top() + y)) + area.left();
        for (int x = 0; x < p.w; ++x) {
            const QRgb c = line[x];
            const float a = qAlpha(c) / 255.0f;
            float* o = p.at(x, y);
            o[0] = qRed(c) * a + 255.0f * (1 - a);
            o[1] = qGreen(c) * a + 255.0f * (1 - a);
            o[2] = qBlue(c) * a + 255.0f * (1 - a);
        }
    }
    return p;
}

// A box blur along one direction (three of them, both ways: close to a Gaussian).
void boxBlur(Pixels& p, int r, bool across)
{
    const int n = across ? p.w : p.h, lines = across ? p.h : p.w;
    std::vector<float> run(static_cast<size_t>(n) * 3);
    for (int l = 0; l < lines; ++l) {
        auto px = [&](int i) { return across ? p.at(i, l) : p.at(l, i); };
        double sum[3] = {0, 0, 0};
        int count = 0;
        for (int i = 0; i <= std::min(r, n - 1); ++i) {
            for (int c = 0; c < 3; ++c) {
                sum[c] += px(i)[c];
            }
            ++count;
        }
        for (int i = 0; i < n; ++i) {
            for (int c = 0; c < 3; ++c) {
                run[static_cast<size_t>(i) * 3 + c] = static_cast<float>(sum[c] / count);
            }
            const int out = i - r, in = i + r + 1;
            if (out >= 0) {
                for (int c = 0; c < 3; ++c) {
                    sum[c] -= px(out)[c];
                }
                --count;
            }
            if (in < n) {
                for (int c = 0; c < 3; ++c) {
                    sum[c] += px(in)[c];
                }
                ++count;
            }
        }
        for (int i = 0; i < n; ++i) {
            for (int c = 0; c < 3; ++c) {
                px(i)[c] = run[static_cast<size_t>(i) * 3 + c];
            }
        }
    }
}

void blur(Pixels& p, double radius)
{
    const int r = static_cast<int>(std::lround(radius));
    if (r < 1) {
        return;
    }
    for (int pass = 0; pass < 3; ++pass) {
        boxBlur(p, r, true);
        boxBlur(p, r, false);
    }
}

double brightness(const float* c)
{
    return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2];
}

// sRGB (0..255) to CIE L*a*b* (D65): distances in it are about how different colours look.
std::array<double, 3> toLab(double r, double g, double b)
{
    auto linear = [](double v) {
        v /= 255.0;
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    const double R = linear(r), G = linear(g), B = linear(b);
    const double X = (0.4124 * R + 0.3576 * G + 0.1805 * B) / 0.95047;
    const double Y = 0.2126 * R + 0.7152 * G + 0.0722 * B;
    const double Z = (0.0193 * R + 0.1192 * G + 0.9505 * B) / 1.08883;
    auto f = [](double t) { return t > 216.0 / 24389 ? std::cbrt(t) : (24389.0 / 27 * t + 16) / 116; };
    return {116 * f(Y) - 16, 500 * (f(X) - f(Y)), 200 * (f(Y) - f(Z))};
}

// The brightness that best splits the area's pixels in two (Otsu's method: the most variance
// between the two sides).
int otsu(const Pixels& p)
{
    std::array<double, 256> hist{};
    for (int y = 0; y < p.h; ++y) {
        for (int x = 0; x < p.w; ++x) {
            hist[std::clamp(static_cast<int>(brightness(p.at(x, y))), 0, 255)] += 1;
        }
    }
    const double total = static_cast<double>(p.w) * p.h;
    double sumAll = 0;
    for (int i = 0; i < 256; ++i) {
        sumAll += i * hist[i];
    }
    double below = 0, sumBelow = 0, best = -1;
    int at = 128;
    for (int t = 1; t < 256; ++t) {  // (split: below t, and t up)
        below += hist[t - 1];
        sumBelow += (t - 1) * hist[t - 1];
        const double above = total - below;
        if (below == 0 || above == 0) {
            continue;
        }
        const double m0 = sumBelow / below, m1 = (sumAll - sumBelow) / above;
        const double between = below * above * (m0 - m1) * (m0 - m1);
        if (between > best) {
            best = between;
            at = t;
        }
    }
    return at;
}

// How far each pixel is from being picked: below 0 it is; the traced edge is where it's 0. (A
// smooth measure, not just yes or no, so the edge can be found between pixels.)
struct Field
{
    int w = 0, h = 0;
    std::vector<float> f;
    bool picked(int x, int y) const { return f[static_cast<size_t>(y) * w + x] < 0; }
    // At a place in the area (its pixels' corners at whole numbers): between pixels' centres.
    double at(double x, double y) const
    {
        const double u = std::clamp(x - 0.5, 0.0, w - 1.0), v = std::clamp(y - 0.5, 0.0, h - 1.0);
        const int i = std::min(static_cast<int>(u), w - 2 < 0 ? 0 : w - 2), j = std::min(static_cast<int>(v), h - 2 < 0 ? 0 : h - 2);
        const int i1 = std::min(i + 1, w - 1), j1 = std::min(j + 1, h - 1);
        const double fu = u - i, fv = v - j;
        auto F = [&](int a, int b) { return static_cast<double>(f[static_cast<size_t>(b) * w + a]); };
        return (F(i, j) * (1 - fu) + F(i1, j) * fu) * (1 - fv) + (F(i, j1) * (1 - fu) + F(i1, j1) * fu) * fv;
    }
};

Field fieldOf(const Pixels& p, const Options& o, int threshold)
{
    Field field;
    field.w = p.w;
    field.h = p.h;
    field.f.resize(static_cast<size_t>(p.w) * p.h);
    const std::array<double, 3> target = toLab(o.colour.red(), o.colour.green(), o.colour.blue());
    for (int y = 0; y < p.h; ++y) {
        for (int x = 0; x < p.w; ++x) {
            const float* c = p.at(x, y);
            double v = 0;
            if (o.pick == Pick::Colour) {
                const std::array<double, 3> lab = toLab(c[0], c[1], c[2]);
                v = std::hypot(lab[0] - target[0], lab[1] - target[1], lab[2] - target[2]) - o.closeness - 1e-3;
            }
            else if (o.pick == Pick::Dark) {
                v = brightness(c) - threshold;
            }
            else {
                v = threshold - brightness(c) - 1e-3;  // (at the threshold: light)
            }
            field.f[static_cast<size_t>(y) * p.w + x] = static_cast<float>(v);
        }
    }
    return field;
}

// The picked pixels, gaps narrower than about twice `close` closed (grown by it, then shrunk).
std::vector<std::uint8_t> maskOf(const Field& field, int close)
{
    const int w = field.w, h = field.h;
    std::vector<std::uint8_t> m(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            m[static_cast<size_t>(y) * w + x] = field.picked(x, y) ? 1 : 0;
        }
    }
    if (close <= 0) {
        return m;
    }
    // Grown (any picked within `close`, across then down), then shrunk (all picked within it).
    auto pass = [&](bool grow, bool across) {
        std::vector<std::uint8_t> out(m.size());
        const int n = across ? w : h, lines = across ? h : w;
        for (int l = 0; l < lines; ++l) {
            int count = 0;  // (picked in the window)
            auto at = [&](int i) { return m[across ? static_cast<size_t>(l) * w + i : static_cast<size_t>(i) * w + l]; };
            for (int i = 0; i < std::min(close, n); ++i) {
                count += at(i);
            }
            for (int i = 0; i < n; ++i) {
                if (i + close < n) {
                    count += at(i + close);
                }
                if (i - close - 1 >= 0) {
                    count -= at(i - close - 1);
                }
                const int span = std::min(n - 1, i + close) - std::max(0, i - close) + 1;
                out[across ? static_cast<size_t>(l) * w + i : static_cast<size_t>(i) * w + l] = grow ? count > 0 : count == span;
            }
        }
        m = std::move(out);
    };
    pass(true, true);
    pass(true, false);
    pass(false, true);
    pass(false, false);
    return m;
}

QRect clipped(const QImage& picture, QRect area)
{
    return area.isEmpty() ? picture.rect() : area.intersected(picture.rect());
}

// --- outlines from Potrace ------------------------------------------------------------------

// A piece of Potrace's outline, in the picture's pixels (y down): a straight line (p0 to p3) or a
// cubic Bezier curve.
struct Seg
{
    bool curve = false;
    Vec2 p0, p1, p2, p3;
    bool cornerStart = false;  // (p0 is one of Potrace's corners)
    Vec2 at(double t) const
    {
        if (!curve) {
            return add(p0, mul(sub(p3, p0), t));
        }
        const double u = 1 - t;
        return add(add(mul(p0, u * u * u), mul(p1, 3 * u * u * t)), add(mul(p2, 3 * u * t * t), mul(p3, t * t * t)));
    }
};

std::vector<Vec2> samples(const std::vector<Seg>& segs, size_t from, size_t to, int each = 8)
{
    std::vector<Vec2> out;
    for (size_t i = from; i < to; ++i) {
        const Seg& s = segs[i % segs.size()];
        for (int k = (i == from ? 0 : 1); k <= each; ++k) {
            out.push_back(s.at(static_cast<double>(k) / each));
        }
    }
    return out;
}

// A circle through points, least squares (Kasa); false if they're (nearly) in line.
bool fitCircle(const std::vector<Vec2>& pts, Vec2& c, double& r)
{
    const double n = static_cast<double>(pts.size());
    if (pts.size() < 3) {
        return false;
    }
    Vec2 m;
    for (Vec2 p : pts) {
        m = add(m, p);
    }
    m = mul(m, 1 / n);
    double suu = 0, svv = 0, suv = 0, suuu = 0, svvv = 0, suvv = 0, svuu = 0;
    for (Vec2 p : pts) {
        const double u = p.x - m.x, v = p.y - m.y;
        suu += u * u;
        svv += v * v;
        suv += u * v;
        suuu += u * u * u;
        svvv += v * v * v;
        suvv += u * v * v;
        svuu += v * u * u;
    }
    const double det = suu * svv - suv * suv;
    if (std::abs(det) < 1e-12 * std::max(1.0, suu * svv)) {
        return false;
    }
    const double bx = -(suuu + suvv), by = -(svvv + svuu);
    const double d = (bx * svv - by * suv) / det, e = (suu * by - suv * bx) / det;
    const double f = -(suu + svv) / n;
    c = {m.x - d / 2, m.y - e / 2};
    const double r2 = d * d / 4 + e * e / 4 - f;
    if (!(r2 > 0)) {
        return false;
    }
    r = std::sqrt(r2);
    return true;
}

// How far round the points go about c (signed: the way they turn), and whether always the same way.
double sweepAbout(const std::vector<Vec2>& pts, Vec2 c, bool& oneWay)
{
    double total = 0;
    int sign = 0;
    oneWay = true;
    for (size_t i = 1; i < pts.size(); ++i) {
        const double a0 = std::atan2(pts[i - 1].y - c.y, pts[i - 1].x - c.x);
        const double a1 = std::atan2(pts[i].y - c.y, pts[i].x - c.x);
        const double d = std::remainder(a1 - a0, 2 * std::numbers::pi);
        if (std::abs(d) > 0.01) {  // (a hair back, where an edge point was moved: not turning back)
            const int s = d > 0 ? 1 : -1;
            if (sign != 0 && s != sign) {
                oneWay = false;
            }
            sign = s;
        }
        total += d;
    }
    return total;
}

// The least squares fit above (Kasa's) is a fast guess, but it comes out small on a short arc.
// These refine one to the points' real distances from it (Gauss-Newton), robustly: a point the
// further it strays the less it counts (soft L1, beyond `scale`), so a few bad ones don't bend it.

// A circle: its centre and radius.
void refineCircle(const std::vector<Vec2>& pts, Vec2& c, double& r, double scale)
{
    for (int it = 0; it < 10; ++it) {
        double A[3][3] = {}, b[3] = {};
        for (Vec2 p : pts) {
            const double d = dist(p, c);
            if (d < 1e-12) {
                continue;
            }
            const double res = d - r;
            const double J[3] = {-(p.x - c.x) / d, -(p.y - c.y) / d, -1.0};
            const double w = 1 / std::sqrt(1 + (res / scale) * (res / scale));
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    A[i][j] += w * J[i] * J[j];
                }
                b[i] += w * J[i] * res;
            }
        }
        // (A x = b, by Cramer's rule; the step is -x.)
        auto det3 = [](const double m[3][3]) {
            return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
        };
        const double D = det3(A);
        if (std::abs(D) < 1e-18) {
            return;
        }
        double x[3];
        for (int k = 0; k < 3; ++k) {
            double M[3][3];
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    M[i][j] = j == k ? b[i] : A[i][j];
                }
            }
            x[k] = det3(M) / D;
        }
        c = {c.x - x[0], c.y - x[1]};
        r -= x[2];
        if (std::abs(x[0]) + std::abs(x[1]) + std::abs(x[2]) < 1e-9) {
            return;
        }
    }
}

// An arc whose ends are s and e: its centre stays on their perpendicular bisector (so both are on
// it exactly), moved along it.
void refineOnBisector(const std::vector<Vec2>& pts, Vec2 s, Vec2 e, Vec2& c, double& r, double scale)
{
    const Vec2 mid = mul(add(s, e), 0.5);
    Vec2 n{-(e.y - s.y), e.x - s.x};
    n = mul(n, 1 / len(n));
    double t = dot(sub(c, mid), n);
    const double startT = t;
    for (int it = 0; it < 10; ++it) {
        const Vec2 cc = add(mid, mul(n, t));
        const double rr = dist(s, cc);
        double num = 0, den = 0;
        for (Vec2 p : pts) {
            const double dp = dist(p, cc);
            if (dp < 1e-12 || rr < 1e-12) {
                continue;
            }
            const double res = dp - rr;
            const double J = -dot(sub(p, cc), n) / dp + dot(sub(s, cc), n) / rr;
            const double w = 1 / std::sqrt(1 + (res / scale) * (res / scale));
            num += w * J * res;
            den += w * J * J;
        }
        if (den < 1e-18) {
            break;
        }
        const double step = num / den;
        t -= step;
        if (std::abs(step) < 1e-9) {
            break;
        }
    }
    // (Points nearly in line give it nothing to hold on to: it can run off to a vast circle. Then
    // where it started, which is nearer.)
    const double chord = dist(s, e);
    if (!std::isfinite(t) || std::abs(t) > 50 * chord + std::abs(startT)) {
        t = startT;
    }
    c = add(mid, mul(n, t));
    r = dist(s, c);
}

// An arc through the first and last of pts (exactly) following them all within `tol`.
struct ArcFit
{
    bool ok = false;
    Vec2 center;
    double radius = 0;
    double sweep = 0;
};

ArcFit fitArc(const std::vector<Vec2>& pts, double tol, double maxRadius)
{
    ArcFit a;
    Vec2 c;
    double r = 0;
    if (pts.size() < 3 || !fitCircle(pts, c, r) || r > maxRadius) {
        return a;
    }
    // The centre moved onto the ends' perpendicular bisector: then both ends are on it exactly.
    const Vec2 s = pts.front(), e = pts.back();
    if (dist(s, e) > 1e-9) {
        const Vec2 mid = mul(add(s, e), 0.5);
        Vec2 n{-(e.y - s.y), e.x - s.x};
        n = mul(n, 1 / len(n));
        c = add(mid, mul(n, dot(sub(c, mid), n)));
        refineOnBisector(pts, s, e, c, r, 0.5 * tol);  // (then to the points' real distances)
        // (Nor one smaller than a couple of pixels: a curl of the picture's noise, not a shape.)
        if (!(r <= maxRadius) || r < std::max(2.0, 2 * tol)) {
            return a;
        }
    }
    double worst = 0;
    for (Vec2 p : pts) {
        worst = std::max(worst, std::abs(dist(p, c) - r));
        if (worst > tol) {
            return a;
        }
    }
    bool oneWay = true;
    const double sweep = sweepAbout(pts, c, oneWay);
    if (!oneWay || std::abs(sweep) > 2 * std::numbers::pi + 1e-6) {
        return a;
    }
    a.ok = true;
    a.center = c;
    a.radius = r;
    a.sweep = sweep;
    return a;
}

// A piece being made, in the picture's pixels: the outline's points it covers, in order.
struct Draft
{
    Piece::Kind kind = Piece::Kind::Line;
    std::vector<Vec2> pts;
    Vec2 center;
    double radius = 0;
    std::vector<Vec2> through;  // a spline's points (its ends included; closed: not repeated)
    bool closed = false;
    bool control = false;  // (a spline: its points pull it, not on it; made so to meet lines tangent)
};

// An outline as points close together (curves sampled, long lines too), and which of them are
// Potrace's corners (sharp: nothing smooth runs through them).
struct Ring
{
    std::vector<Vec2> pts;
    std::vector<bool> corner;
};

Ring ringOf(const std::vector<Seg>& segs)
{
    Ring ring;
    for (const Seg& s : segs) {
        ring.pts.push_back(s.p0);
        ring.corner.push_back(s.cornerStart);
        const int n = s.curve ? 12 : std::clamp(static_cast<int>(dist(s.p0, s.p3)), 1, 64);
        for (int k = 1; k < n; ++k) {
            ring.pts.push_back(s.at(static_cast<double>(k) / n));
            ring.corner.push_back(false);
        }
    }
    return ring;
}

bool lineFits(const std::vector<Vec2>& p, size_t i, size_t j, double tol)
{
    if (dist(p[i], p[j]) < 1e-9) {
        return false;
    }
    for (size_t k = i + 1; k < j; ++k) {
        if (toSegment(p[k], p[i], p[j]) > tol) {
            return false;
        }
    }
    return true;
}

// The last j (from i on) that `fits(i, j)` still holds for: doubling, then halving back.
template <typename F>
size_t longest(size_t i, size_t last, size_t first, F&& fits)
{
    if (first > last) {
        return i;
    }
    // (Not fitting at first needn't mean never: an arc can't be fitted through its first few
    // points when they're in line, as where Potrace put a corner on a curve's start. Further on.)
    size_t good = first;
    while (!fits(i, good)) {
        if (good == last || good - i >= 64) {
            return i;
        }
        good = std::min(last, i + (good - i) * 2);
    }
    size_t step = 1;
    while (good + step <= last && fits(i, good + step)) {
        good += step;
        step *= 2;
    }
    for (step /= 2; step > 0; step /= 2) {
        if (good + step <= last && fits(i, good + step)) {
            good += step;
        }
    }
    return good;
}

// How far points are from the fit spline through `through`: the furthest (stopping once past
// `stop`), and the sum of their squares.
double splineError(const std::vector<Vec2>& pts, const std::vector<Vec2>& through, bool closed, double stop = 1e300,
                   double* sumSq = nullptr, core::SplineKind kind = core::SplineKind::Fit)
{
    std::vector<Vec2> along;
    for (const auto& b : core::curve::splineBeziers(through, kind, closed)) {
        for (int k = 0; k <= 16; ++k) {
            along.push_back(b.at(k / 16.0));
        }
    }
    double worst = 0;
    for (Vec2 p : pts) {
        double best = 1e300;
        for (size_t i = 0; i + 1 < along.size(); ++i) {
            best = std::min(best, toSegment(p, along[i], along[i + 1]));
        }
        if (along.size() == 1) {
            best = dist(p, along[0]);
        }
        worst = std::max(worst, best);
        if (sumSq) {
            *sumSq += best * best;
        }
        if (worst > stop) {
            break;
        }
    }
    return worst;
}

// The points a fit spline needs to follow pts within tol (every k-th of them, as few as do).
std::vector<Vec2> splineThrough(const std::vector<Vec2>& pts, double tol, bool closed)
{
    const size_t n = pts.size();
    std::vector<Vec2> through;
    for (size_t stride : {12u, 8u, 6u, 4u, 3u, 2u, 1u}) {
        through.clear();
        for (size_t k = 0; k < n; k += stride) {
            through.push_back(pts[k]);
        }
        if (!closed && dist(through.back(), pts.back()) > 1e-12) {
            through.push_back(pts.back());
        }
        if (through.size() < (closed ? 3u : 2u)) {
            continue;
        }
        if (splineError(pts, through, closed, tol) <= tol) {
            break;
        }
    }
    return through;
}

// How well a line or arc follows points: the sum of the squared distances (infinite if it strays
// past tol); an arc's shape in `arc`.
double misfit(const std::vector<Vec2>& pts, Piece::Kind kind, double tol, double maxRadius, ArcFit* arc = nullptr)
{
    double sum = 0;
    if (kind == Piece::Kind::Line) {
        if (dist(pts.front(), pts.back()) < 1e-9) {
            return 1e300;
        }
        for (Vec2 p : pts) {
            const double d = toSegment(p, pts.front(), pts.back());
            if (d > tol) {
                return 1e300;
            }
            sum += d * d;
        }
        return sum;
    }
    const ArcFit f = fitArc(pts, tol, maxRadius);
    if (!f.ok) {
        return 1e300;
    }
    for (Vec2 p : pts) {
        const double d = dist(p, f.center) - f.radius;
        sum += d * d;
    }
    if (arc) {
        *arc = f;
    }
    return sum;
}

// Each joint between a line and an arc (or two arcs) moved to where the two follow the points
// best together: greedy, a line runs on into a curve as far as the tolerance lets it, leaving
// the arc short (and the wrong size); the best joint is where it meets the curve.
void refine(std::vector<Draft>& pieces, double tol, double maxRadius)
{
    for (size_t k = 0; k + 1 < pieces.size(); ++k) {
        Draft& a = pieces[k];
        Draft& b = pieces[k + 1];
        if (a.kind == Piece::Kind::Spline || b.kind == Piece::Kind::Spline || (a.kind == Piece::Kind::Line && b.kind == Piece::Kind::Line)) {
            continue;
        }
        std::vector<Vec2> all = a.pts;
        all.insert(all.end(), b.pts.begin() + 1, b.pts.end());
        const size_t now = a.pts.size() - 1;
        const size_t lo = now > a.pts.size() / 2 ? std::max<size_t>(2, now - a.pts.size() / 2) : 2;
        const size_t hi = std::min(all.size() - 3, now + (b.pts.size() - 1) / 2);
        double best = misfit(a.pts, a.kind, tol, maxRadius) + misfit(b.pts, b.kind, tol, maxRadius);
        size_t at = now;
        for (size_t j = lo; j <= hi; ++j) {
            const std::vector<Vec2> first(all.begin(), all.begin() + j + 1), second(all.begin() + j, all.end());
            const double m = misfit(first, a.kind, tol, maxRadius) + misfit(second, b.kind, tol, maxRadius);
            if (m < best) {
                best = m;
                at = j;
            }
        }
        if (at != now) {
            a.pts.assign(all.begin(), all.begin() + at + 1);
            b.pts.assign(all.begin() + at, all.end());
        }
        for (Draft* d : {&a, &b}) {
            ArcFit f;
            if (d->kind == Piece::Kind::Arc && misfit(d->pts, d->kind, tol, maxRadius, &f) < 1e300) {
                d->center = f.center;
                d->radius = f.radius;
            }
        }
    }
}

// Short lines and arcs taken in by the piece beside them, where that can follow them too: what a
// greedy line left of a curve it ran into (a stub before the arc that is the rest of it).
void absorb(std::vector<Draft>& pieces, double tol, double maxRadius)
{
    const double stub = std::max(10.0 * tol, 6.0);
    bool changed = true;
    while (changed && pieces.size() > 1) {
        changed = false;
        for (size_t k = 0; k < pieces.size(); ++k) {
            Draft& d = pieces[k];
            if (dist(d.pts.front(), d.pts.back()) >= stub) {
                continue;  // (a spline's too: a short one, a bit no line or arc took, is a stub)
            }
            for (const bool next : {true, false}) {
                if ((next && k + 1 >= pieces.size()) || (!next && k == 0)) {
                    continue;
                }
                Draft& o = pieces[next ? k + 1 : k - 1];
                if (o.kind == Piece::Kind::Spline) {
                    continue;
                }
                std::vector<Vec2> both = next ? d.pts : o.pts;
                const std::vector<Vec2>& after = next ? o.pts : d.pts;
                both.insert(both.end(), after.begin() + 1, after.end());
                ArcFit f;
                if (misfit(both, o.kind, tol, maxRadius, &f) < 1e300) {
                    o.pts = std::move(both);
                    if (o.kind == Piece::Kind::Arc) {
                        o.center = f.center;
                        o.radius = f.radius;
                    }
                    pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(k));
                    changed = true;
                    break;
                }
            }
            if (changed) {
                break;
            }
        }
    }
}

// An open run of points (between corners): lines and arcs, each as long as it'll go, splines
// where neither goes far.
std::vector<Draft> segment(const std::vector<Vec2>& p, double tol, double maxRadius)
{
    std::vector<Draft> out;
    const size_t last = p.size() - 1;
    std::vector<double> along(p.size(), 0.0);
    for (size_t k = 1; k < p.size(); ++k) {
        along[k] = along[k - 1] + dist(p[k - 1], p[k]);
    }
    const double shortest = std::max(3.0 * tol, 3.0);  // (shorter: a spline's)
    auto range = [&](size_t a, size_t b) { return std::vector<Vec2>(p.begin() + a, p.begin() + b + 1); };
    size_t loose = SIZE_MAX;  // (where points no line or arc took begin)
    auto flush = [&](size_t upto) {
        if (loose != SIZE_MAX && upto > loose) {
            Draft d;
            d.kind = Piece::Kind::Spline;
            d.pts = range(loose, upto);
            d.through = splineThrough(d.pts, tol, false);
            out.push_back(std::move(d));
        }
        loose = SIZE_MAX;
    };
    size_t i = 0;
    while (i < last) {
        const size_t jl = longest(i, last, i + 1, [&](size_t a, size_t b) { return lineFits(p, a, b, tol); });
        ArcFit arc;
        const size_t ja = longest(i, last, i + 3, [&](size_t a, size_t b) {
            const ArcFit f = fitArc(range(a, b), tol, maxRadius);
            if (f.ok) {
                arc = f;  // (the last that fit is the longest: kept below)
            }
            return f.ok;
        });
        if (ja > i) {
            arc = fitArc(range(i, ja), tol, maxRadius);
        }
        const double lineLength = along[jl] - along[i];
        const double arcLength = ja > i && arc.ok && std::abs(arc.sweep) >= 0.15 ? along[ja] - along[i] : 0.0;
        const bool useArc = arcLength > 1.15 * lineLength;  // (a line when about as long: simpler)
        const double length = useArc ? arcLength : lineLength;
        if (length < shortest && !(i == 0 && (useArc ? ja : jl) == last)) {
            if (loose == SIZE_MAX) {
                loose = i;
            }
            ++i;
            continue;
        }
        flush(i);
        Draft d;
        if (useArc) {
            d.kind = Piece::Kind::Arc;
            d.pts = range(i, ja);
            d.center = arc.center;
            d.radius = arc.radius;
            i = ja;
        }
        else {
            d.kind = Piece::Kind::Line;
            d.pts = range(i, jl);
            i = jl;
        }
        out.push_back(std::move(d));
    }
    flush(last);
    absorb(out, tol, maxRadius);
    refine(out, tol, maxRadius);
    return out;
}

// The line through points that's nearest them all (total least squares): a point on it, its way.
void fitLine(const std::vector<Vec2>& pts, Vec2& at, Vec2& way)
{
    Vec2 m;
    for (Vec2 p : pts) {
        m = add(m, p);
    }
    m = mul(m, 1.0 / static_cast<double>(pts.size()));
    double sxx = 0, syy = 0, sxy = 0;
    for (Vec2 p : pts) {
        sxx += (p.x - m.x) * (p.x - m.x);
        syy += (p.y - m.y) * (p.y - m.y);
        sxy += (p.x - m.x) * (p.y - m.y);
    }
    const double angle = 0.5 * std::atan2(2 * sxy, sxx - syy);
    at = m;
    way = {std::cos(angle), std::sin(angle)};
}

// Where the joints between an outline's pieces go, from the shapes the pieces are (not where the
// greedy fitting happened to stop): an arc's circle fitted to its middle (surely on it); a joint
// between a line and an arc it (nearly) touches, where it touches; else where the two cross; two
// lines, where they meet. Then each arc fitted through its ends again. (Joints move only a little:
// within ten tolerances.)
void settleJoints(std::vector<Draft>& pieces, double tol, double maxRadius)
{
    const size_t n = pieces.size();
    if (n < 2) {
        return;
    }
    struct Shape
    {
        bool round = false;
        Vec2 c;          // round: the centre
        double r = 0;    // round: the radius
        Vec2 at, way;    // straight: a point, its way
        bool known = false;
    };
    std::vector<Shape> shapes(n);
    for (size_t k = 0; k < n; ++k) {
        const Draft& d = pieces[k];
        Shape& s = shapes[k];
        if (d.kind == Piece::Kind::Arc) {
            const size_t m = d.pts.size();
            const size_t skip = m / 5;  // (the middle three fifths)
            std::vector<Vec2> middle(d.pts.begin() + static_cast<std::ptrdiff_t>(skip), d.pts.end() - static_cast<std::ptrdiff_t>(skip));
            Vec2 c;
            double r = 0;
            if (middle.size() >= 5 && fitCircle(middle, c, r) && r <= maxRadius) {
                refineCircle(middle, c, r, 0.5 * tol);
                s = {true, c, r, {}, {}, true};
            }
        }
        else if (d.kind == Piece::Kind::Line && d.pts.size() >= 2) {
            Vec2 at, way;
            fitLine(d.pts, at, way);
            s = {false, {}, 0, at, way, true};
        }
    }
    std::vector<Vec2> firstWas(n);  // (each piece's start, as it was: to put back)
    for (size_t k = 0; k < n; ++k) {
        firstWas[k] = pieces[k].pts.front();
    }
    auto onLine = [](const Shape& l, Vec2 p) { return add(l.at, mul(l.way, dot(sub(p, l.at), l.way))); };
    for (size_t k = 0; k < n; ++k) {
        Draft& a = pieces[k];
        Draft& b = pieces[(k + 1) % n];
        const Shape& A = shapes[k];
        const Shape& B = shapes[(k + 1) % n];
        if (!A.known || !B.known) {
            continue;
        }
        const Vec2 old = a.pts.back();
        std::optional<Vec2> joint;
        if (!A.round && !B.round) {
            const double den = cross(A.way, B.way);
            if (std::abs(den) > 0.05) {  // (not about parallel)
                const double t = cross(sub(B.at, A.at), B.way) / den;
                joint = add(A.at, mul(A.way, t));
            }
        }
        else if (A.round != B.round) {
            const Shape& circle = A.round ? A : B;
            const Shape& line = A.round ? B : A;
            const Vec2 foot = onLine(line, circle.c);
            const double d = dist(foot, circle.c);
            if (std::abs(d - circle.r) <= tol) {
                joint = foot;  // (touching: where)
            }
            else if (d < circle.r) {
                const double h = std::sqrt(circle.r * circle.r - d * d);
                const Vec2 p1 = add(foot, mul(line.way, h)), p2 = sub(foot, mul(line.way, h));
                joint = dist(p1, old) < dist(p2, old) ? p1 : p2;
            }
        }
        else {
            const double d = dist(A.c, B.c);
            if (d > 1e-9) {
                const Vec2 u = mul(sub(B.c, A.c), 1 / d);
                if (std::abs(d - (A.r + B.r)) <= tol || std::abs(d - std::abs(A.r - B.r)) <= tol) {
                    // (Touching, outside or in: on the line through their centres.)
                    const bool inside = std::abs(d - std::abs(A.r - B.r)) <= tol;
                    joint = add(A.c, mul(u, inside && A.r < B.r ? -A.r : A.r));
                }
                else if (d < A.r + B.r && d > std::abs(A.r - B.r)) {
                    const double x = (d * d + A.r * A.r - B.r * B.r) / (2 * d), h = std::sqrt(std::max(0.0, A.r * A.r - x * x));
                    const Vec2 m = add(A.c, mul(u, x)), v{-u.y, u.x};
                    const Vec2 p1 = add(m, mul(v, h)), p2 = sub(m, mul(v, h));
                    joint = dist(p1, old) < dist(p2, old) ? p1 : p2;
                }
            }
        }
        // (Only onto the traced edge: on a noisy one, the shapes can meet somewhere off it.)
        auto onEdge = [&](Vec2 p) {  // (to the edge through the points: they can be a few pixels apart)
            double nearest = 1e300;
            for (const Draft* d : {&a, &b}) {
                for (size_t i = 0; i + 1 < d->pts.size(); ++i) {
                    nearest = std::min(nearest, toSegment(p, d->pts[i], d->pts[i + 1]));
                }
            }
            return nearest <= 1.5 * tol;
        };
        if (joint && dist(*joint, old) <= 10 * tol + 2.0 && onEdge(*joint)) {
            a.pts.back() = *joint;
            b.pts.front() = *joint;
            if (a.kind == Piece::Kind::Spline && !a.through.empty()) {
                a.through.back() = *joint;
            }
            if (b.kind == Piece::Kind::Spline && !b.through.empty()) {
                b.through.front() = *joint;
            }
        }
    }
    // A line or arc that no longer follows its points between its (moved) ends (on a noisy edge,
    // its neighbour's shape can move one sideways): its ends as they were. (Points past its new ends
    // are its neighbour's now: not counted.)
    auto follows = [&](const Draft& d, const Shape& s, Vec2 frontWas, Vec2 backWas) {
        const Vec2 front = d.pts.front(), back = d.pts.back();
        const double l = dist(front, back);
        // (Its joints moved past each other: turned round, it'd cross its neighbours.)
        if (d.kind != Piece::Kind::Spline && (l < 1e-9 || dot(sub(back, front), sub(backWas, frontWas)) <= 0)) {
            return dist(front, frontWas) < 1e-12 && dist(back, backWas) < 1e-12;
        }
        if (l < 1e-9) {
            return true;
        }
        if (d.kind == Piece::Kind::Line) {
            const Vec2 u = mul(sub(back, front), 1 / l);
            for (Vec2 p : d.pts) {
                const double t = dot(sub(p, front), u);
                if (t >= 0 && t <= l && std::abs(cross(u, sub(p, front))) > 2 * tol) {
                    return false;
                }
            }
            return true;
        }
        if (d.kind != Piece::Kind::Arc || !s.known) {
            return true;
        }
        const Vec2 mid = mul(add(front, back), 0.5);
        Vec2 nrm{-(back.y - front.y), back.x - front.x};
        nrm = mul(nrm, 1 / len(nrm));
        const Vec2 c = add(mid, mul(nrm, dot(sub(s.c, mid), nrm)));
        const double r = dist(front, c);
        bool oneWay = true;
        const double way = sweepAbout(d.pts, c, oneWay) >= 0 ? 1.0 : -1.0;
        const double twoPi = 2 * std::numbers::pi;
        auto from = [&](Vec2 p) {  // (how far round from its start, its way)
            const double a = way * (std::atan2(p.y - c.y, p.x - c.x) - std::atan2(front.y - c.y, front.x - c.x));
            return std::fmod(std::fmod(a, twoPi) + twoPi, twoPi);
        };
        const double span = from(back);
        for (Vec2 p : d.pts) {
            if (from(p) <= span && std::abs(dist(p, c) - r) > 2 * tol) {
                return false;
            }
        }
        return true;
    };
    for (int pass = 0; pass < 3; ++pass) {
        bool reverted = false;
        for (size_t k = 0; k < n; ++k) {
            Draft& d = pieces[k];
            if (follows(d, shapes[k], firstWas[k], firstWas[(k + 1) % n])) {
                continue;
            }
            Draft& before = pieces[(k + n - 1) % n];
            Draft& after = pieces[(k + 1) % n];
            for (auto [mine, theirs, was] : {std::tuple{&d.pts.front(), &before.pts.back(), firstWas[k]},
                                             std::tuple{&d.pts.back(), &after.pts.front(), firstWas[(k + 1) % n]}}) {
                if (dist(*mine, was) > 1e-12) {
                    *mine = was;
                    *theirs = was;
                    reverted = true;
                }
            }
        }
        if (!reverted) {
            break;
        }
    }
    // The edge's points past a piece's (moved) ends handed to the piece beside it, which covers them
    // now (they're measured against it).
    {
        auto side = [&](const Draft& d, const Shape& s, Vec2 p) {  // (-1 before its start, 1 past its end, 0 on it)
            const Vec2 front = d.pts.front(), back = d.pts.back();
            const double l = dist(front, back);
            if (l < 1e-9) {
                return 0;
            }
            if (d.kind == Piece::Kind::Line) {
                const double t = dot(sub(p, front), mul(sub(back, front), 1 / l));
                return t < -1e-9 ? -1 : t > l + 1e-9 ? 1 : 0;
            }
            if (d.kind != Piece::Kind::Arc || !s.known) {
                return 0;  // (splines: kept as they are)
            }
            // How far round from its start (its way): past its end, nearer its end or its start.
            const Vec2 mid = mul(add(front, back), 0.5);
            Vec2 nrm{-(back.y - front.y), back.x - front.x};
            nrm = mul(nrm, 1 / len(nrm));
            const Vec2 c = add(mid, mul(nrm, dot(sub(s.c, mid), nrm)));
            bool oneWay = true;
            const double way = sweepAbout(d.pts, c, oneWay) >= 0 ? 1.0 : -1.0;
            const double twoPi = 2 * std::numbers::pi;
            auto from = [&](Vec2 q) {
                const double a = way * (std::atan2(q.y - c.y, q.x - c.x) - std::atan2(front.y - c.y, front.x - c.x));
                return std::fmod(std::fmod(a, twoPi) + twoPi, twoPi);
            };
            const double span = from(back), at = from(p);
            if (at <= span + 1e-9) {
                return 0;
            }
            return at - span < twoPi - at ? 1 : -1;
        };
        std::vector<std::vector<Vec2>> kept(n), toNext(n), toPrev(n);
        for (size_t k = 0; k < n; ++k) {
            const Draft& d = pieces[k];
            for (size_t i = 0; i < d.pts.size(); ++i) {
                const int where = (i == 0 || i + 1 == d.pts.size()) ? 0 : side(d, shapes[k], d.pts[i]);
                (where < 0 ? toPrev[k] : where > 0 ? toNext[k] : kept[k]).push_back(d.pts[i]);
            }
        }
        for (size_t k = 0; k < n; ++k) {
            const std::vector<Vec2>& fromPrev = toNext[(k + n - 1) % n];  // (go just after its start)
            const std::vector<Vec2>& fromNext = toPrev[(k + 1) % n];      // (just before its end)
            std::vector<Vec2> pts;
            pts.push_back(kept[k].front());
            pts.insert(pts.end(), fromPrev.begin(), fromPrev.end());
            pts.insert(pts.end(), kept[k].begin() + 1, kept[k].end() - 1);
            pts.insert(pts.end(), fromNext.begin(), fromNext.end());
            pts.push_back(kept[k].back());
            if (kept[k].size() == 1) {
                pts.pop_back();
            }
            pieces[k].pts = std::move(pts);
        }
    }
    for (Draft& d : pieces) {  // (splines' through points end where they do)
        if (d.kind == Piece::Kind::Spline && !d.through.empty()) {
            d.through.front() = d.pts.front();
            d.through.back() = d.pts.back();
        }
    }
    // Each arc through its (perhaps moved) ends: its centre where its circle's was, or where it was
    // fitted (whichever then follows its points better), moved onto their perpendicular bisector,
    // and fitted to them from there.
    for (size_t k = 0; k < n; ++k) {
        Draft& d = pieces[k];
        if (d.kind != Piece::Kind::Arc || !shapes[k].known) {
            continue;
        }
        const Vec2 s = d.pts.front(), e = d.pts.back();
        if (dist(s, e) < 1e-9) {
            continue;
        }
        const Vec2 mid = mul(add(s, e), 0.5);
        Vec2 nrm{-(e.y - s.y), e.x - s.x};
        nrm = mul(nrm, 1 / len(nrm));
        double best = 1e300;
        Vec2 bestCentre = d.center;
        for (Vec2 guess : {shapes[k].c, d.center}) {
            Vec2 c = add(mid, mul(nrm, dot(sub(guess, mid), nrm)));
            double r = dist(s, c);
            refineOnBisector(d.pts, s, e, c, r, 0.5 * tol);
            if (!(r <= maxRadius)) {
                continue;
            }
            double worst = 0;
            for (Vec2 p : d.pts) {
                worst = std::max(worst, std::abs(dist(p, c) - r));
            }
            if (worst < best) {
                best = worst;
                bestCentre = c;
            }
        }
        d.center = bestCentre;
        d.radius = dist(s, d.center);
    }
}

// A control spline (a clamped cubic B-spline, as a sketch's control spline is) from pts' first to
// their last following them, leaving the first along `from` and coming into the last along `to`
// where they're given (so it's tangent there to what it meets): its second control point on the
// line through the first along `from`, its last but one so too. Fitted by least squares, with as
// few control points as follow pts within tol. Empty if none does (or one would turn back).
std::optional<std::vector<Vec2>> tangentSpline(const std::vector<Vec2>& edge, std::optional<Vec2> from, std::optional<Vec2> to,
                                               double tol)
{
    if (edge.size() < 2) {
        return std::nullopt;
    }
    // (A short curve can come with only a few edge points, too few to fit to: more, between them,
    // along the edge: they're close, so it's straight enough between.)
    std::vector<Vec2> pts{edge.front()};
    const size_t want = 24;
    for (size_t i = 1; i < edge.size(); ++i) {
        const size_t split = edge.size() >= want ? 1 : (want + edge.size() - 2) / (edge.size() - 1);
        for (size_t k = 1; k <= split; ++k) {
            pts.push_back(add(edge[i - 1], mul(sub(edge[i], edge[i - 1]), static_cast<double>(k) / split)));
        }
    }
    const size_t q = pts.size();
    const Vec2 a = pts.front(), b = pts.back();
    std::vector<double> along(q, 0.0);  // (how far along, 0 to 1: where each is, to start with)
    for (size_t j = 1; j < q; ++j) {
        along[j] = along[j - 1] + dist(pts[j - 1], pts[j]);
    }
    if (along.back() < 1e-9) {
        return std::nullopt;
    }
    for (double& t : along) {
        t /= along.back();
    }
    auto evaluate = [](const std::vector<core::curve::Bezier>& pieces, double u) {
        const double k = std::clamp(std::floor(u), 0.0, static_cast<double>(pieces.size() - 1));
        return pieces[static_cast<size_t>(k)].at(u - k);
    };
    // (No more control points than one a few pixels along it: more and it can wriggle, following the
    // edge's noise as closely as its shape.)
    double length = 0;
    for (size_t j = 1; j < edge.size(); ++j) {
        length += dist(edge[j - 1], edge[j]);
    }
    const size_t most = std::min<size_t>({24, 4 + q / 3, 4 + static_cast<size_t>(length / 6)});
    for (size_t n = 4; n <= most; ++n) {
        const double m = static_cast<double>(n - 3);  // (its parameter runs 0 to m: one a piece)
        std::vector<double> u(q);
        for (size_t j = 0; j < q; ++j) {
            u[j] = along[j] * m;
        }
        // Its control points: P0 = a, P(n-1) = b; P1 = a + s0 from (if tangent), P(n-2) = b - s1 to;
        // the rest free. The unknowns: s0, s1 and the free points' x and y.
        struct Var
        {
            int index = -1;        // (the first unknown it uses)
            bool along = false;    // (one unknown, along `way`)
            Vec2 base, way;
        };
        std::vector<Var> vars(n);
        int unknowns = 0;
        for (size_t i = 1; i + 1 < n; ++i) {
            if (i == 1 && from) {
                vars[i] = {unknowns++, true, a, *from};
            }
            else if (i == n - 2 && to) {
                vars[i] = {unknowns++, true, b, mul(*to, -1.0)};
            }
            else {
                vars[i] = {unknowns, false, {}, {}};
                unknowns += 2;
            }
        }
        std::vector<Vec2> ctrl;
        bool ok = false;
        for (int round = 0; round < 4; ++round) {
            // Each control point's weight at each u (the curve with it 1, the others 0).
            std::vector<std::vector<double>> N(n, std::vector<double>(q));
            for (size_t i = 0; i < n; ++i) {
                std::vector<Vec2> unit(n);
                unit[i] = {1, 0};
                const auto pieces = core::curve::splineBeziers(unit, core::SplineKind::Control, false);
                for (size_t j = 0; j < q; ++j) {
                    N[i][j] = evaluate(pieces, u[j]).x;
                }
            }
            // Least squares: the normal equations (with a whisker of damping), by elimination.
            const int k = unknowns;
            std::vector<double> A(static_cast<size_t>(k) * k, 0.0), rhs(k, 0.0);
            for (size_t j = 0; j < q; ++j) {
                for (int axis = 0; axis < 2; ++axis) {
                    std::vector<std::pair<int, double>> row;
                    double fixed = (axis == 0 ? a.x : a.y) * N[0][j] + (axis == 0 ? b.x : b.y) * N[n - 1][j];
                    for (size_t i = 1; i + 1 < n; ++i) {
                        const Var& v = vars[i];
                        if (v.along) {
                            fixed += (axis == 0 ? v.base.x : v.base.y) * N[i][j];
                            row.push_back({v.index, (axis == 0 ? v.way.x : v.way.y) * N[i][j]});
                        }
                        else {
                            row.push_back({v.index + axis, N[i][j]});
                        }
                    }
                    const double target = (axis == 0 ? pts[j].x : pts[j].y) - fixed;
                    for (auto [r, cr] : row) {
                        rhs[r] += cr * target;
                        for (auto [c, cc] : row) {
                            A[static_cast<size_t>(r) * k + c] += cr * cc;
                        }
                    }
                }
            }
            for (int i = 0; i < k; ++i) {
                A[static_cast<size_t>(i) * k + i] += 1e-9;
            }
            std::vector<double> x = rhs;
            bool solved = true;
            for (int col = 0; col < k && solved; ++col) {
                int pivot = col;
                for (int r = col + 1; r < k; ++r) {
                    if (std::abs(A[static_cast<size_t>(r) * k + col]) > std::abs(A[static_cast<size_t>(pivot) * k + col])) {
                        pivot = r;
                    }
                }
                if (std::abs(A[static_cast<size_t>(pivot) * k + col]) < 1e-14) {
                    solved = false;
                    break;
                }
                if (pivot != col) {
                    for (int c = 0; c < k; ++c) {
                        std::swap(A[static_cast<size_t>(pivot) * k + c], A[static_cast<size_t>(col) * k + c]);
                    }
                    std::swap(x[pivot], x[col]);
                }
                for (int r = 0; r < k; ++r) {
                    if (r == col) {
                        continue;
                    }
                    const double f = A[static_cast<size_t>(r) * k + col] / A[static_cast<size_t>(col) * k + col];
                    for (int c = col; c < k; ++c) {
                        A[static_cast<size_t>(r) * k + c] -= f * A[static_cast<size_t>(col) * k + c];
                    }
                    x[r] -= f * x[col];
                }
            }
            if (!solved) {
                break;
            }
            for (int i = 0; i < k; ++i) {
                x[i] /= A[static_cast<size_t>(i) * k + i];
            }
            ctrl.assign(n, {});
            ctrl.front() = a;
            ctrl.back() = b;
            ok = true;
            for (size_t i = 1; i + 1 < n; ++i) {
                const Var& v = vars[i];
                if (v.along) {
                    const double s = x[v.index];
                    if (!(s > 0)) {
                        ok = false;  // (it'd leave the wrong way: not tangent, turned back)
                    }
                    ctrl[i] = add(v.base, mul(v.way, s));
                }
                else {
                    ctrl[i] = {x[v.index], x[v.index + 1]};
                }
            }
            if (!ok) {
                break;
            }
            // Each point then at the place on the curve nearest it (and again).
            const auto pieces = core::curve::splineBeziers(ctrl, core::SplineKind::Control, false);
            for (size_t j = 1; j + 1 < q; ++j) {
                double best = u[j], bestD = 1e300;
                for (int step = -10; step <= 10; ++step) {
                    const double t = std::clamp(u[j] + step * 0.05, 0.0, m);
                    const double d = dist(evaluate(pieces, t), pts[j]);
                    if (d < bestD) {
                        bestD = d;
                        best = t;
                    }
                }
                u[j] = best;
            }
            std::ranges::sort(u);  // (in order along it)
        }
        if (ok && splineError(pts, ctrl, false, tol, nullptr, core::SplineKind::Control) <= tol) {
            return ctrl;
        }
    }
    return std::nullopt;
}

// Splines that meet a line or an arc smoothly (about the way it goes) made to meet it tangent:
// control splines leaving along it (see tangentSpline), as you'd draw them by hand. At a real
// corner (well off its way) it's left as it is.
void smoothSplines(std::vector<Draft>& pieces, double tol)
{
    const size_t n = pieces.size();
    if (n < 2) {
        return;
    }
    // The way a piece goes at its start or its end (the way along the outline).
    auto way = [](const Draft& d, bool atEnd) -> std::optional<Vec2> {
        const Vec2 front = d.pts.front(), back = d.pts.back();
        if (d.kind == Piece::Kind::Line) {
            const double l = dist(front, back);
            return l > 1e-9 ? std::optional<Vec2>(mul(sub(back, front), 1 / l)) : std::nullopt;
        }
        if (d.kind == Piece::Kind::Arc) {
            bool oneWay = true;
            const double turn = sweepAbout(d.pts, d.center, oneWay) >= 0 ? 1.0 : -1.0;
            const Vec2 r = sub(atEnd ? back : front, d.center);
            const double l = len(r);
            return l > 1e-9 ? std::optional<Vec2>(mul(Vec2{-r.y, r.x}, turn / l)) : std::nullopt;
        }
        return std::nullopt;
    };
    // The way a run of edge points heads off, from its first (a few pixels along, or an eighth of
    // the way along a short one: a tight curve, a slot's end, has turned well round in 3 pixels,
    // and a semicircle 45 degrees a quarter of the way round).
    auto heading = [](const std::vector<Vec2>& pts, bool fromEnd) -> std::optional<Vec2> {
        const size_t q = pts.size();
        double total = 0;
        for (size_t k = 1; k < q; ++k) {
            total += dist(pts[k - 1], pts[k]);
        }
        const double reach = std::min(3.0, total / 8);
        // (From the first edge point after the joint, not the joint: put onto a squared-up line, it
        // can be a fraction of a pixel off the edge, which over a pixel or two skews the way.)
        const size_t first = q > 2 ? 1 : 0;
        const Vec2 start = fromEnd ? pts[q - 1 - first] : pts[first];
        for (size_t k = first + 1; k < q; ++k) {
            const Vec2 p = fromEnd ? pts[q - 1 - k] : pts[k];
            const double l = dist(p, start);
            if (l >= reach && l > 1e-9) {
                const Vec2 w = mul(sub(p, start), 1 / l);
                return fromEnd ? mul(w, -1.0) : w;
            }
        }
        return std::nullopt;
    };

    // A joint `back` pixels further back along a line (towards its other end): the line's end
    // there, the edge's points it gives up handed to the spline.
    auto backUp = [](Draft& line, Draft& spline, bool lineBefore, double back) {
        const Vec2 far = lineBefore ? line.pts.front() : line.pts.back();
        const Vec2 joint = lineBefore ? line.pts.back() : line.pts.front();
        const double l = dist(far, joint);
        if (back <= 0 || l <= 2 * back) {
            return back <= 0;
        }
        const Vec2 moved = add(joint, mul(sub(far, joint), back / l));
        std::vector<Vec2> given;  // (the edge's points past the new joint, the way the spline runs)
        std::vector<Vec2> kept;
        for (Vec2 p : line.pts) {
            const double along = dot(sub(p, joint), mul(sub(far, joint), 1 / l));
            (along < back ? given : kept).push_back(p);
        }
        if (lineBefore) {
            kept.push_back(moved);
            std::vector<Vec2> pts{moved};
            pts.insert(pts.end(), given.begin(), given.end());
            pts.insert(pts.end(), spline.pts.begin() + 1, spline.pts.end());
            line.pts = std::move(kept);
            spline.pts = std::move(pts);
        }
        else {
            kept.insert(kept.begin(), moved);
            std::vector<Vec2> pts(spline.pts.begin(), spline.pts.end() - 1);
            pts.insert(pts.end(), given.begin(), given.end());
            pts.push_back(moved);
            line.pts = std::move(kept);
            spline.pts = std::move(pts);
        }
        return true;
    };
    for (size_t k = 0; k < n; ++k) {
        if (pieces[k].kind != Piece::Kind::Spline || pieces[k].closed || pieces[k].pts.size() < 2) {
            continue;
        }
        const size_t before = (k + n - 1) % n, after = (k + 1) % n;
        // Which ends could be tangent: beside a line or an arc, not at a plain corner (turned over
        // 60 degrees from it). Whether they are is for the fit to say: tangent at both if a spline
        // like that follows the edge, with the joints further back up the lines if need be (a line
        // can run on past where the curve begins, as far as the tolerance lets it); else at one;
        // else neither (it's left as it was).
        const double corner = std::cos(60 * std::numbers::pi / 180);
        auto candidate = [&](double back, bool atStart, bool atEnd) -> bool {
            Draft d = pieces[k], prev = pieces[before], next = pieces[after];
            const bool lineBefore = prev.kind == Piece::Kind::Line, lineAfter = next.kind == Piece::Kind::Line && after != before;
            if ((atStart && lineBefore && !backUp(prev, d, true, back)) || (atEnd && lineAfter && !backUp(next, d, false, back))) {
                return false;  // (the lines too short to give up so much)
            }
            std::optional<Vec2> from = atStart ? way(prev, true) : std::nullopt;
            std::optional<Vec2> to = atEnd && after != before ? way(next, false) : std::nullopt;
            const std::optional<Vec2> leaves = heading(d.pts, false), arrives = heading(d.pts, true);
            if ((atStart && (!from || !leaves || dot(*from, *leaves) < corner)) || (atEnd && (!to || !arrives || dot(*to, *arrives) < corner))) {
                return false;
            }
            // (Within the tolerance; failing that, a little past it: tangent's what it's for.)
            std::optional<std::vector<Vec2>> ctrl = tangentSpline(d.pts, from, to, tol);
            if (!ctrl) {
                ctrl = tangentSpline(d.pts, from, to, 1.5 * tol);
            }
            if (!ctrl) {
                return false;
            }
            d.through = *ctrl;
            d.control = true;
            pieces[k] = std::move(d);
            pieces[before] = std::move(prev);
            if (after != before) {
                pieces[after] = std::move(next);
            }
            return true;
        };
        bool made = false;
        for (auto [atStart, atEnd] : {std::pair{true, true}, std::pair{true, false}, std::pair{false, true}}) {
            for (double back : {0.0, 1.0, 2.0, 3.0, 4.0, 6.0}) {
                if (candidate(back, atStart, atEnd)) {
                    made = true;
                    break;
                }
            }
            if (made) {
                break;
            }
        }
    }
}

// Each run of curves (arcs, splines) between lines made one spline (made tangent to the lines by
// smoothSplines after): how you'd draw a fingertip between its sides. With no lines at all, one
// closed spline (a circle stays a circle).
void curvesAsSplines(std::vector<Draft>& pieces, double tol)
{
    const size_t n = pieces.size();
    if (n == 0 || (n == 1 && pieces[0].kind == Piece::Kind::Circle)) {
        return;
    }
    const auto line = std::ranges::find_if(pieces, [](const Draft& d) { return d.kind == Piece::Kind::Line; });
    if (line == pieces.end()) {
        Draft d;
        d.kind = Piece::Kind::Spline;
        d.closed = true;
        for (const Draft& p : pieces) {
            d.pts.insert(d.pts.end(), p.pts.begin(), p.pts.end() - 1);  // (each piece's end is the next's start)
        }
        d.through = splineThrough(d.pts, tol, true);
        pieces = {std::move(d)};
        return;
    }
    std::rotate(pieces.begin(), line, pieces.end());  // (a line first: no run goes round past the start)
    std::vector<Draft> out;
    for (size_t k = 0; k < n;) {
        if (pieces[k].kind == Piece::Kind::Line) {
            out.push_back(std::move(pieces[k]));
            ++k;
            continue;
        }
        Draft d;
        d.kind = Piece::Kind::Spline;
        d.pts = pieces[k].pts;
        for (++k; k < n && pieces[k].kind != Piece::Kind::Line; ++k) {
            d.pts.insert(d.pts.end(), pieces[k].pts.begin() + 1, pieces[k].pts.end());
        }
        d.through = splineThrough(d.pts, tol, false);
        out.push_back(std::move(d));
    }
    pieces = std::move(out);
}

// Lines within `level` degrees of the drawing's level or upright (`axes`: its x and y ways, in the
// picture's pixels) made exactly so, through the middle of their points: before the splines beside
// them are fitted (so they're tangent to the lines as they end up, not as they were). The joints
// moved to suit: two levelled lines meet where they cross; anything else meets one where the joint
// was, put onto it; an arc beside a moved joint goes through it again.
void levelLines(std::vector<Draft>& pieces, double level, const std::array<Vec2, 2>& axes)
{
    const size_t n = pieces.size();
    if (level <= 0 || n == 0) {
        return;
    }
    const double within = std::cos(level * std::numbers::pi / 180);
    struct Level
    {
        bool done = false;
        Vec2 at, way;  // (a point on it, its way)
    };
    std::vector<Level> levels(n);
    for (size_t k = 0; k < n; ++k) {
        const Draft& d = pieces[k];
        const double l = dist(d.pts.front(), d.pts.back());
        if (d.kind != Piece::Kind::Line || l < 1e-9) {
            continue;
        }
        const Vec2 u = mul(sub(d.pts.back(), d.pts.front()), 1 / l);
        for (Vec2 axis : axes) {
            const double c = dot(u, axis);
            if (std::abs(c) >= within) {
                Vec2 m;
                for (Vec2 p : d.pts) {
                    m = add(m, p);
                }
                levels[k] = {true, mul(m, 1.0 / static_cast<double>(d.pts.size())), mul(axis, c > 0 ? 1.0 : -1.0)};
                break;
            }
        }
    }
    // Lines side by side squared the same way (a side traced in two, a little apart): one line,
    // through all their points (else the joint between them, put onto one, leaves the other askew).
    for (bool merged = true; merged && pieces.size() > 1;) {
        merged = false;
        for (size_t k = 0; k < pieces.size() && pieces.size() > 1; ++k) {
            const size_t j = (k + 1) % pieces.size();
            if (!levels[k].done || !levels[j].done || std::abs(cross(levels[k].way, levels[j].way)) > 1e-9
                || dot(levels[k].way, levels[j].way) < 0) {
                continue;
            }
            Draft& a = pieces[k];
            a.pts.insert(a.pts.end(), pieces[j].pts.begin() + 1, pieces[j].pts.end());
            Vec2 m;
            for (Vec2 p : a.pts) {
                m = add(m, p);
            }
            levels[k].at = mul(m, 1.0 / static_cast<double>(a.pts.size()));
            pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(j));
            levels.erase(levels.begin() + static_cast<std::ptrdiff_t>(j));
            merged = true;
            break;
        }
    }
    const size_t m = pieces.size();
    auto onto = [](const Level& l, Vec2 p) { return add(l.at, mul(l.way, dot(sub(p, l.at), l.way))); };
    if (m == 1) {
        if (levels[0].done) {
            pieces[0].pts.front() = onto(levels[0], pieces[0].pts.front());
            pieces[0].pts.back() = onto(levels[0], pieces[0].pts.back());
        }
        return;
    }
    for (size_t k = 0; k < m; ++k) {  // (the joint between k and the next)
        Draft& a = pieces[k];
        Draft& b = pieces[(k + 1) % m];
        const Level& A = levels[k];
        const Level& B = levels[(k + 1) % m];
        if (!A.done && !B.done) {
            continue;
        }
        Vec2 joint = a.pts.back();
        if (A.done && B.done) {
            const double den = cross(A.way, B.way);
            joint = std::abs(den) > 1e-9 ? add(A.at, mul(A.way, cross(sub(B.at, A.at), B.way) / den)) : onto(A, joint);
        }
        else {
            joint = onto(A.done ? A : B, joint);
        }
        a.pts.back() = joint;
        b.pts.front() = joint;
    }
    for (size_t k = 0; k < m; ++k) {
        Draft& d = pieces[k];
        if (d.kind == Piece::Kind::Spline && !d.through.empty() && !d.closed) {
            d.through.front() = d.pts.front();
            d.through.back() = d.pts.back();
        }
        else if (d.kind == Piece::Kind::Arc && dist(d.pts.front(), d.pts.back()) > 1e-9) {
            const Vec2 s = d.pts.front(), e = d.pts.back(), mid = mul(add(s, e), 0.5);
            Vec2 nrm{-(e.y - s.y), e.x - s.x};
            nrm = mul(nrm, 1 / len(nrm));
            d.center = add(mid, mul(nrm, dot(sub(d.center, mid), nrm)));
            d.radius = dist(s, d.center);
        }
    }
}

// Moves a point along a direction to where the picture's edge is (its nearest, within reach).
using EdgeFinder = std::function<Vec2(Vec2 at, Vec2 normal)>;

// An outline's pieces, from Potrace's segments (its points moved onto the edge by `edge`, if given:
// Potrace's are on the pixels' corners, a staircase that biases what's fitted to it).
std::vector<Draft> fit(const std::vector<Seg>& segs, const Options& o, double maxRadius, const EdgeFinder& edge,
                       const std::array<Vec2, 2>& axes)
{
    const double tol = std::max(0.05, o.tolerance);
    std::vector<Draft> out;
    Ring ring = ringOf(segs);
    const size_t n = ring.pts.size();
    if (n < 3) {
        return out;
    }
    if (edge) {
        // Each across the outline, from where its neighbours put it (a corner: across its middle,
        // which on a picture's rounded-off corner is where its edge is nearest the corner).
        const std::vector<Vec2> was = ring.pts;
        for (size_t k = 0; k < n; ++k) {
            const Vec2 along = sub(was[(k + 1) % n], was[(k + n - 1) % n]);
            const double l = len(along);
            if (l > 1e-9) {
                ring.pts[k] = edge(was[k], {-along.y / l, along.x / l});
            }
        }
    }
    std::vector<size_t> corners;
    for (size_t k = 0; k < n; ++k) {
        if (ring.corner[k]) {
            corners.push_back(k);
        }
    }
    auto run = [&](size_t from, size_t count) {  // (count + 1 points from `from`, round the ring)
        std::vector<Vec2> pts;
        for (size_t k = 0; k <= count; ++k) {
            pts.push_back(ring.pts[(from + k) % n]);
        }
        return pts;
    };
    auto closedSpline = [&] {
        Draft d;
        d.kind = Piece::Kind::Spline;
        d.closed = true;
        d.pts = ring.pts;
        d.through = splineThrough(ring.pts, tol, true);
        return d;
    };

    if (!o.simple) {
        // Lines where Potrace made corners (straight between them); the rest splines.
        if (corners.empty()) {
            out.push_back(closedSpline());
            return out;
        }
        for (size_t c = 0; c < corners.size(); ++c) {
            const size_t from = corners[c], to = corners[(c + 1) % corners.size()];
            const size_t count = (to + n - from - 1) % n + 1;
            Draft d;
            d.pts = run(from, count);
            if (lineFits(d.pts, 0, d.pts.size() - 1, 0.01)) {
                d.kind = Piece::Kind::Line;
            }
            else {
                d.kind = Piece::Kind::Spline;
                d.through = splineThrough(d.pts, tol, false);
            }
            out.push_back(std::move(d));
        }
        return out;
    }

    if (corners.empty()) {
        // Round all the way: a circle, if one follows it.
        Vec2 c;
        double r = 0;
        if (fitCircle(ring.pts, c, r) && r <= maxRadius) {
            refineCircle(ring.pts, c, r, 0.5 * tol);
            double worst = 0;
            for (Vec2 p : ring.pts) {
                worst = std::max(worst, std::abs(dist(p, c) - r));
            }
            // (And once round it, one way: a thin sliver along a curved edge, up one side and back
            // down the other, can be near a big circle all along without going round it.)
            bool oneWay = true;
            const double turn = std::abs(sweepAbout(ring.pts, c, oneWay));
            if (worst <= tol && oneWay && turn > 2 * std::numbers::pi - 0.3) {
                Draft d;
                d.kind = Piece::Kind::Circle;
                d.center = c;
                d.radius = r;
                d.pts = ring.pts;
                out.push_back(std::move(d));
                return out;
            }
        }
        // Else round from where a first go found a joint (so none is cut across the start).
        std::vector<Draft> first = segment(run(0, n), tol, maxRadius);
        if (first.size() == 1 && first[0].kind == Piece::Kind::Spline) {
            out.push_back(closedSpline());
            return out;
        }
        // (The first piece may be one cut by the start; the joint after the second is a real one.)
        size_t start = 0;
        const Vec2 end = first[first.size() >= 3 ? 1 : 0].pts.back();
        for (size_t k = 0; k < n; ++k) {
            if (dist(ring.pts[k], end) < 1e-12) {
                start = k;
                break;
            }
        }
        out = segment(run(start, n), tol, maxRadius);
        // The last piece and the first, if one line or arc follows both: one (round the start).
        if (out.size() > 2 && out.front().kind == out.back().kind && out.front().kind != Piece::Kind::Spline) {
            std::vector<Vec2> both = out.back().pts;
            both.insert(both.end(), out.front().pts.begin() + 1, out.front().pts.end());
            ArcFit f;
            if (misfit(both, out.front().kind, tol, maxRadius, &f) < 1e300) {
                out.front().pts = std::move(both);
                if (out.front().kind == Piece::Kind::Arc) {
                    out.front().center = f.center;
                    out.front().radius = f.radius;
                }
                out.pop_back();
            }
        }
        settleJoints(out, tol, maxRadius);
        levelLines(out, o.level, axes);
        if (o.splineCurves) {
            curvesAsSplines(out, tol);
        }
        smoothSplines(out, tol);
        return out;
    }
    for (size_t c = 0; c < corners.size(); ++c) {
        const size_t from = corners[c], to = corners[(c + 1) % corners.size()];
        const size_t count = (to + n - from - 1) % n + 1;
        for (Draft& d : segment(run(from, count), tol, maxRadius)) {
            out.push_back(std::move(d));
        }
    }
    // Potrace's corners aren't all real (a pixel's step on a straight edge can make one): stubs
    // beside one taken in by the piece across it, and pieces either side of one that a single line
    // or arc follows made one (round the start too).
    absorb(out, tol, maxRadius);
    bool merged = true;
    while (merged && out.size() > 1) {
        merged = false;
        for (size_t k = 0; k < out.size() && out.size() > 1; ++k) {
            Draft& a = out[k];
            Draft& b = out[(k + 1) % out.size()];
            if (a.kind != b.kind || a.kind == Piece::Kind::Spline) {
                continue;
            }
            std::vector<Vec2> both = a.pts;
            both.insert(both.end(), b.pts.begin() + 1, b.pts.end());
            ArcFit f;
            if (misfit(both, a.kind, tol, maxRadius, &f) < 1e300) {
                a.pts = std::move(both);
                if (a.kind == Piece::Kind::Arc) {
                    a.center = f.center;
                    a.radius = f.radius;
                }
                out.erase(out.begin() + static_cast<std::ptrdiff_t>((k + 1) % out.size()));
                merged = true;
                break;
            }
        }
    }
    // The joints across corners too (between the runs), and round the start.
    if (out.size() > 1) {
        refine(out, tol, maxRadius);
        std::rotate(out.begin(), out.end() - 1, out.end());  // (the last and first side by side)
        std::vector<Draft> pair{out[0], out[1]};
        refine(pair, tol, maxRadius);
        out[0] = pair[0];
        out[1] = pair[1];
    }
    settleJoints(out, tol, maxRadius);
    levelLines(out, o.level, axes);
    if (o.splineCurves) {
        curvesAsSplines(out, tol);
    }
    smoothSplines(out, tol);
    return out;
}

// A point inside the area (outer) not in its holes: the middle of the widest stretch across.
bool inside(const std::vector<Vec2>& outer, const std::vector<std::vector<Vec2>>& holes, Vec2& at)
{
    double y0 = 1e300, y1 = -1e300;
    for (Vec2 p : outer) {
        y0 = std::min(y0, p.y);
        y1 = std::max(y1, p.y);
    }
    double widest = 0;
    for (int k = 1; k < 16; ++k) {
        const double y = y0 + (y1 - y0) * k / 16.0 + 1e-7;
        std::vector<double> xs;
        auto crossings = [&](const std::vector<Vec2>& poly) {
            for (size_t i = 0; i < poly.size(); ++i) {
                const Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
                if ((a.y <= y) != (b.y <= y)) {
                    xs.push_back(a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x));
                }
            }
        };
        crossings(outer);
        for (const auto& h : holes) {
            crossings(h);
        }
        std::ranges::sort(xs);
        for (size_t i = 0; i + 1 < xs.size(); i += 2) {
            if (xs[i + 1] - xs[i] > widest) {
                widest = xs[i + 1] - xs[i];
                at = {(xs[i] + xs[i + 1]) / 2, y};
            }
        }
    }
    return widest > 0;
}

std::vector<Seg> segsOf(const potrace_curve_t& curve, auto&& toPixels)
{
    std::vector<Seg> segs;
    const int n = curve.n;
    Vec2 at = toPixels(curve.c[n - 1][2]);
    for (int i = 0; i < n; ++i) {
        const Vec2 end = toPixels(curve.c[i][2]);
        if (curve.tag[i] == POTRACE_CORNER) {
            const Vec2 corner = toPixels(curve.c[i][1]);
            segs.push_back({false, at, at, corner, corner, false});
            segs.push_back({false, corner, corner, end, end, true});
        }
        else {
            segs.push_back({true, at, toPixels(curve.c[i][0]), toPixels(curve.c[i][1]), end, false});
        }
        at = end;
    }
    // (Lines of no length left out: a corner one started at is where the next starts.)
    std::vector<Seg> kept;
    bool carried = false;
    for (Seg s : segs) {
        if (!s.curve && dist(s.p0, s.p3) < 1e-9) {
            carried = carried || s.cornerStart;
            continue;
        }
        s.cornerStart = s.cornerStart || carried;
        carried = false;
        kept.push_back(s);
    }
    if (carried && !kept.empty()) {
        kept.front().cornerStart = true;
    }
    segs = std::move(kept);
    return segs;
}

std::vector<Vec2> polygonOf(const std::vector<Seg>& segs)
{
    std::vector<Vec2> pts = samples(segs, 0, segs.size(), 6);
    if (!pts.empty()) {
        pts.pop_back();  // (back at the start)
    }
    return pts;
}

// How far a piece strays from the edge points it covers: the furthest; their squares added to
// sumSq, their number to count.
double pieceError(const Draft& d, double& sumSq, size_t& count)
{
    double worst = 0;
    count += d.pts.size();
    switch (d.kind) {
        case Piece::Kind::Spline:
            return splineError(d.pts, d.through, d.closed, 1e300, &sumSq, d.control ? core::SplineKind::Control : core::SplineKind::Fit);
        case Piece::Kind::Line:
            for (Vec2 p : d.pts) {
                const double e = toSegment(p, d.pts.front(), d.pts.back());
                worst = std::max(worst, e);
                sumSq += e * e;
            }
            return worst;
        case Piece::Kind::Arc:
        case Piece::Kind::Circle:
            for (Vec2 p : d.pts) {
                const double e = std::abs(dist(p, d.center) - d.radius);
                worst = std::max(worst, e);
                sumSq += e * e;
            }
            return worst;
    }
    return worst;
}

}  // namespace

// ---------------------------------------------------------------------------------------------

QImage decode(const core::Image& image)
{
    if (!image.data) {
        return {};
    }
    const QByteArray bytes = QByteArray::fromRawData(image.data->data(), static_cast<qsizetype>(image.data->size()));
    QImage picture = QImage::fromData(bytes);
    return picture.isNull() ? picture : picture.convertToFormat(QImage::Format_ARGB32);
}

Vec2 toDrawing(const core::Image& image, const QImage& picture, double px, double py)
{
    const double fx = px / picture.width(), fy = py / picture.height();
    const double u = image.flipH ? 1 - fx : fx;
    const double v = image.flipV ? fy : 1 - fy;
    const core::Point p = image.at(u, v);
    return {p.x, p.y};
}

Vec2 toPicture(const core::Image& image, const QImage& picture, Vec2 at)
{
    const core::Point f = image.fractions({at.x, at.y});
    const double fx = image.flipH ? 1 - f.x : f.x;
    const double fy = image.flipV ? f.y : 1 - f.y;
    return {fx * picture.width(), fy * picture.height()};
}

QRect areaOf(const core::Image& image, const QImage& picture, Vec2 a, Vec2 b)
{
    const Vec2 pa = toPicture(image, picture, a), pb = toPicture(image, picture, b);
    const int x0 = static_cast<int>(std::floor(std::min(pa.x, pb.x))), x1 = static_cast<int>(std::ceil(std::max(pa.x, pb.x)));
    const int y0 = static_cast<int>(std::floor(std::min(pa.y, pb.y))), y1 = static_cast<int>(std::ceil(std::max(pa.y, pb.y)));
    return QRect(QPoint(x0, y0), QPoint(x1 - 1, y1 - 1)).intersected(picture.rect());
}

QColor colourAt(const core::Image& image, const QImage& picture, Vec2 at)
{
    const Vec2 p = toPicture(image, picture, at);
    const int x = static_cast<int>(std::floor(p.x)), y = static_cast<int>(std::floor(p.y));
    if (picture.isNull() || x < 0 || y < 0 || x >= picture.width() || y >= picture.height()) {
        return {};
    }
    return QColor::fromRgb(picture.pixel(x, y)).toRgb();
}

QImage picked(const QImage& picture, QRect area, const Options& options)
{
    area = clipped(picture, area);
    if (area.isEmpty()) {
        return {};
    }
    Pixels p = pixelsOf(picture, area);
    blur(p, options.blur);
    const Field field = fieldOf(p, options, options.threshold >= 0 ? options.threshold : otsu(p));
    const std::vector<std::uint8_t> m = maskOf(field, options.close);
    QImage mask(p.w, p.h, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < p.h; ++y) {
        QRgb* line = reinterpret_cast<QRgb*>(mask.scanLine(y));
        for (int x = 0; x < p.w; ++x) {
            line[x] = m[static_cast<size_t>(y) * p.w + x] ? qRgba(255, 255, 255, 255) : qRgba(0, 0, 0, 0);
        }
    }
    return mask;
}

Result trace(const core::Image& image, const QImage& picture, QRect area, const Options& options)
{
    Result result;
    area = clipped(picture, area);
    result.area = area;
    result.picture = picture.size();
    if (picture.isNull() || area.isEmpty()) {
        return result;
    }
    // The pixels picked, as Potrace's bitmap (its rows from the bottom up).
    Pixels px = pixelsOf(picture, area);
    const Pixels original = px;
    blur(px, options.blur);
    result.threshold = options.threshold >= 0 ? options.threshold : otsu(px);
    const Field field = fieldOf(px, options, result.threshold);
    const std::vector<std::uint8_t> chosen = maskOf(field, options.close);
    const int w = px.w, h = px.h;
    constexpr int bits = 8 * sizeof(potrace_word);
    const int dy = (w + bits - 1) / bits;
    std::vector<potrace_word> map(static_cast<size_t>(dy) * h, 0);
    double sum[3] = {0, 0, 0};
    for (int y = 0; y < h; ++y) {
        potrace_word* row = &map[static_cast<size_t>(h - 1 - y) * dy];
        for (int x = 0; x < w; ++x) {
            if (chosen[static_cast<size_t>(y) * w + x]) {
                row[x / bits] |= potrace_word(1) << (bits - 1 - x % bits);
                const float* c = original.at(x, y);
                for (int k = 0; k < 3; ++k) {
                    sum[k] += c[k];
                }
                ++result.picked;
            }
        }
    }
    if (result.picked > 0) {
        result.colour = QColor(static_cast<int>(sum[0] / result.picked), static_cast<int>(sum[1] / result.picked),
                               static_cast<int>(sum[2] / result.picked));
    }
    potrace_bitmap_t bitmap{w, h, dy, map.data()};
    std::unique_ptr<potrace_param_t, decltype(&potrace_param_free)> param(potrace_param_default(), &potrace_param_free);
    if (!param) {
        return result;
    }
    param->turdsize = std::max(0, options.despeckle);
    param->alphamax = std::clamp(options.smoothness, 0.0, 1.3334);
    param->opticurve = 1;
    param->opttolerance = 0.2;
    std::unique_ptr<potrace_state_t, decltype(&potrace_state_free)> state(potrace_trace(param.get(), &bitmap), &potrace_state_free);
    if (!state || state->status != POTRACE_STATUS_OK) {
        return result;
    }

    // Potrace's coordinates (from the area's bottom-left, y up) to the picture's pixels (y down).
    auto toPixels = [&](const potrace_dpoint_t& p) { return Vec2{area.left() + p.x, area.top() + (h - p.y)}; };
    const double perPixel = image.width / picture.width();  // (mm)
    result.perPixel = perPixel;
    auto world = [&](Vec2 p) { return toDrawing(image, picture, p.x, p.y); };
    const double maxRadius = 2.0 * std::hypot(w, h);
    // The drawing's level and upright ways, in the picture's pixels (the image may be turned or
    // mirrored): what Level lines squares lines to.
    std::array<Vec2, 2> axes;
    {
        const Vec2 o = toPicture(image, picture, {0, 0});
        for (int i = 0; i < 2; ++i) {
            const Vec2 v = sub(toPicture(image, picture, i == 0 ? Vec2{1, 0} : Vec2{0, 1}), o);
            axes[i] = mul(v, 1 / len(v));
        }
    }

    // The edge, between pixels: along the normal, the nearest place (within a pixel and a half)
    // where the picked measure crosses 0 (the picture's own edge, not the bitmap's staircase).
    EdgeFinder edge;
    if (options.subpixel) {
        edge = [&](Vec2 p, Vec2 n) {
            const double x = p.x - area.left(), y = p.y - area.top();
            double best = 1e9;
            double prevT = -1.5, prev = field.at(x + n.x * prevT, y + n.y * prevT);
            for (int k = 1; k <= 30; ++k) {
                const double t = -1.5 + 0.1 * k;
                const double v = field.at(x + n.x * t, y + n.y * t);
                if ((prev < 0) != (v < 0) && prev != v) {
                    const double at = prevT + (t - prevT) * prev / (prev - v);
                    if (std::abs(at) < std::abs(best)) {
                        best = at;
                    }
                }
                prev = v;
                prevT = t;
            }
            return best < 1e8 ? add(p, mul(n, best)) : p;
        };
    }
    double sumSq = 0;
    size_t count = 0;

    for (potrace_path_t* path = state->plist; path; path = path->next) {
        const std::vector<Seg> segs = segsOf(path->curve, toPixels);
        if (segs.empty()) {
            continue;
        }
        // What runs along the edge of the area traced (or of the picture) is where it was cut, not
        // the picture's: left out, the outline open there (in pieces, if it's cut more than once).
        const std::vector<Draft> drafts = fit(segs, options, maxRadius, edge, axes);
        const double x0 = area.left(), x1 = area.left() + area.width(), y0 = area.top(), y1 = area.top() + area.height();
        auto onEdge = [&](const Draft& d) {
            if (d.kind != Piece::Kind::Line) {
                return false;
            }
            const Vec2 a = d.pts.front(), b = d.pts.back();
            const double near = 0.75;
            return (std::abs(a.x - x0) < near && std::abs(b.x - x0) < near) || (std::abs(a.x - x1) < near && std::abs(b.x - x1) < near)
                || (std::abs(a.y - y0) < near && std::abs(b.y - y0) < near) || (std::abs(a.y - y1) < near && std::abs(b.y - y1) < near);
        };
        std::vector<std::vector<const Draft*>> chains;
        bool cut = false;
        {
            const size_t n = drafts.size();
            size_t start = 0;
            for (size_t k = 0; k < n; ++k) {
                if (onEdge(drafts[k])) {
                    cut = true;
                    start = (k + 1) % n;  // (just after one: no chain runs round past the start)
                }
            }
            std::vector<const Draft*> chain;
            for (size_t k = 0; k < n; ++k) {
                const Draft& d = drafts[(start + k) % n];
                if (cut && onEdge(d)) {
                    if (!chain.empty()) {
                        chains.push_back(std::move(chain));
                        chain.clear();
                    }
                    continue;
                }
                chain.push_back(&d);
            }
            if (!chain.empty()) {
                chains.push_back(std::move(chain));
            }
        }
        for (const auto& chain : chains) {
            // (What's left of an area the edge cut, by a corner of it: a scrap, not a shape.)
            if (cut) {
                double length = 0, left = 1e300, right = -1e300, top = 1e300, bottom = -1e300;
                for (const Draft* d : chain) {
                    for (size_t i = 0; i < d->pts.size(); ++i) {
                        if (i > 0) {
                            length += dist(d->pts[i - 1], d->pts[i]);
                        }
                        left = std::min(left, d->pts[i].x), right = std::max(right, d->pts[i].x);
                        top = std::min(top, d->pts[i].y), bottom = std::max(bottom, d->pts[i].y);
                    }
                }
                // (short, or a sliver: out from the edge and back to it beside where it left, hardly
                // across; not an edge running across the area, its ends far apart)
                const double ends = dist(chain.front()->pts.front(), chain.back()->pts.back());
                const double reach = std::max(4.0, 4 * options.tolerance);
                if (length < std::max(6.0, 5 * options.tolerance)
                    || (ends < reach && std::min(right - left, bottom - top) < std::max(2.0, 2 * options.tolerance))) {
                    continue;
                }
            }
            Outline outline;
            outline.hole = path->sign == '-';
            outline.open = cut;
            for (const Draft* dp : chain) {
                const Draft& d = *dp;
                Piece piece;
                piece.kind = d.kind;
                piece.error = pieceError(d, sumSq, count);
                result.worst = std::max(result.worst, piece.error);
                const Vec2 s = d.pts.front(), e = d.pts.back();
                switch (d.kind) {
                    case Piece::Kind::Line:
                        piece.points = {world(s), world(e)};
                        ++result.lines;
                        break;
                    case Piece::Kind::Circle:
                        piece.center = world(d.center);
                        piece.radius = d.radius * perPixel;
                        ++result.circles;
                        break;
                    case Piece::Kind::Arc: {
                        piece.center = world(d.center);
                        piece.radius = d.radius * perPixel;
                        piece.points = {world(s), world(e)};
                        // Counter-clockwise on the drawing from the outline's start of it to its end, or
                        // the other way: the way its points turn round its centre (not where one point of
                        // it is: on a flat arc, a point a hair off it can be on the far side), on the
                        // drawing the other way round (the picture's y runs down), again if mirrored.
                        bool oneWay = true;
                        const double turn = sweepAbout(d.pts, d.center, oneWay);
                        const bool mirrored = image.flipH != image.flipV;
                        piece.reversed = (turn > 0) != mirrored;
                        ++result.arcs;
                        break;
                    }
                    case Piece::Kind::Spline:
                        for (Vec2 p : d.through) {
                            piece.points.push_back(world(p));
                        }
                        piece.closed = d.closed && !cut;
                        piece.control = d.control;
                        ++result.splines;
                        break;
                }
                outline.pieces.push_back(std::move(piece));
            }
            result.outlines.push_back(std::move(outline));
        }

        // An area (not a hole, nor cut: then nothing closes it): a point inside it, clear of its
        // holes, to fill it from.
        if (path->sign == '+' && !cut) {
            std::vector<std::vector<Vec2>> holes;
            for (potrace_path_t* child = path->childlist; child; child = child->sibling) {
                holes.push_back(polygonOf(segsOf(child->curve, toPixels)));
            }
            Vec2 at;
            if (inside(polygonOf(segs), holes, at)) {
                result.insides.push_back(world(at));
            }
        }
    }
    result.rms = count > 0 ? std::sqrt(sumSq / static_cast<double>(count)) : 0.0;
    return result;
}

std::vector<Drawn> drawn(const Result& result, double tolerance)
{
    std::vector<Drawn> out;
    const double twoPi = 2 * std::numbers::pi;
    for (const Outline& o : result.outlines) {
        for (const Piece& p : o.pieces) {
            Drawn d;
            d.strays = tolerance > 0 ? p.error / tolerance : 0.0;
            std::vector<Vec2>& line = d.points;
            switch (p.kind) {
                case Piece::Kind::Line:
                    line = {p.points[0], p.points[1]};
                    break;
                case Piece::Kind::Circle:
                    for (int k = 0; k <= 48; ++k) {
                        line.push_back({p.center.x + p.radius * std::cos(twoPi * k / 48), p.center.y + p.radius * std::sin(twoPi * k / 48)});
                    }
                    break;
                case Piece::Kind::Arc: {
                    const Vec2 a = p.reversed ? p.points[1] : p.points[0], b = p.reversed ? p.points[0] : p.points[1];
                    const double a0 = std::atan2(a.y - p.center.y, a.x - p.center.x);
                    double sweep = std::atan2(b.y - p.center.y, b.x - p.center.x) - a0;
                    while (sweep <= 0) {
                        sweep += twoPi;
                    }
                    for (int k = 0; k <= 24; ++k) {
                        const double t = a0 + sweep * k / 24;
                        line.push_back({p.center.x + p.radius * std::cos(t), p.center.y + p.radius * std::sin(t)});
                    }
                    break;
                }
                case Piece::Kind::Spline:
                    for (const auto& b : core::curve::splineBeziers(p.points, p.control ? core::SplineKind::Control : core::SplineKind::Fit, p.closed)) {
                        for (int k = 0; k <= 8; ++k) {
                            line.push_back(b.at(k / 8.0));
                        }
                    }
                    break;
            }
            out.push_back(std::move(d));
        }
    }
    return out;
}

QString made(const Result& r)
{
    QStringList parts;
    auto count = [&](int n, const QString& one, const QString& many) {
        if (n > 0) {
            parts << (n == 1 ? one : many.arg(n));
        }
    };
    count(r.lines, QObject::tr("1 line"), QObject::tr("%1 lines"));
    count(r.arcs, QObject::tr("1 arc"), QObject::tr("%1 arcs"));
    count(r.circles, QObject::tr("1 circle"), QObject::tr("%1 circles"));
    count(r.splines, QObject::tr("1 spline"), QObject::tr("%1 splines"));
    return parts.join(QStringLiteral(", "));
}

namespace
{
int addPieces(Editor& ed, const Result& result, const QColor& fill, double level);  // (below: the lines levelled)

QString num(double v)
{
    return QString::number(v, 'g', 12);
}

// The s.trace(...) call that traces it again, as it was: every setting given (the threshold as
// given: None if it was found, which finds it again).
QString traceCall(const core::Sketch& s, const Result& r, const QColor& fill, core::Id image, const Options& o)
{
    QStringList args{Editor::name(s, image)};
    const core::Image& im = s.image(image);
    if (r.area.isValid() && r.area != QRect(QPoint(0, 0), r.picture)) {
        // (Its corners a quarter pixel in: the same pixels again, whatever the rounding.)
        auto at = [&](double px, double py) {
            const double fx = px / r.picture.width(), fy = py / r.picture.height();
            const core::Point p = im.at(im.flipH ? 1 - fx : fx, im.flipV ? fy : 1 - fy);
            return Editor::pair({p.x, p.y});
        };
        args << QStringLiteral("area=(%1, %2)")
                    .arg(at(r.area.left() + 0.25, r.area.top() + 0.25),
                         at(r.area.left() + r.area.width() - 0.25, r.area.top() + r.area.height() - 0.25));
    }
    switch (o.pick) {
        case Pick::Dark: args << QStringLiteral("pick=\"dark\""); break;
        case Pick::Light: args << QStringLiteral("pick=\"light\""); break;
        case Pick::Colour:
            args << QStringLiteral("pick=\"color\"") << QStringLiteral("color=\"%1\"").arg(o.colour.name())
                 << QStringLiteral("closeness=%1").arg(num(o.closeness));
            break;
    }
    if (o.pick != Pick::Colour) {
        args << QStringLiteral("threshold=%1").arg(o.threshold >= 0 ? QString::number(o.threshold) : QStringLiteral("None"));
    }
    args << QStringLiteral("blur=%1").arg(num(o.blur)) << QStringLiteral("close=%1").arg(o.close)
         << QStringLiteral("despeckle=%1").arg(o.despeckle) << QStringLiteral("smoothness=%1").arg(num(o.smoothness))
         << QStringLiteral("simple=%1").arg(o.simple ? QStringLiteral("True") : QStringLiteral("False"))
         << QStringLiteral("curves=\"%1\"").arg(o.splineCurves ? QStringLiteral("splines") : QStringLiteral("arcs"))
         << QStringLiteral("tolerance=%1").arg(num(o.tolerance)) << QStringLiteral("level=%1").arg(num(o.level))
         << QStringLiteral("subpixel=%1").arg(o.subpixel ? QStringLiteral("True") : QStringLiteral("False"));
    args << QStringLiteral("fill=%1").arg(!fill.isValid() ? QStringLiteral("False")
                                          : fill == r.colour ? QStringLiteral("True")
                                                             : QStringLiteral("\"%1\"").arg(fill.name()));
    return QStringLiteral("s.trace(%1)").arg(args.join(QStringLiteral(", ")));
}

// What the Trace sublayer notes about how it was made (its Info).
std::vector<std::pair<std::string, std::string>> infoOf(const core::Sketch& s, const Result& r, const QColor& fill,
                                                        core::Id image, const Options& o, const QString& call)
{
    std::vector<std::pair<std::string, std::string>> info;
    auto add = [&](const QString& key, const QString& value) { info.emplace_back(key.toStdString(), value.toStdString()); };
    const auto yes = [](bool b) { return b ? QObject::tr("Yes") : QObject::tr("No"); };
    const core::Image& im = s.image(image);
    add(QObject::tr("Made by"), QObject::tr("Trace Image"));
    add(QObject::tr("Image"), QFileInfo(QString::fromStdString(im.source)).fileName());
    const QString size = QStringLiteral("%1 x %2 px").arg(r.picture.width()).arg(r.picture.height());
    if (r.area.isValid() && r.area != QRect(QPoint(0, 0), r.picture)) {
        add(QObject::tr("Area"), QObject::tr("%1, %2 to %3, %4 (%5 x %6 px, of %7)")
                                     .arg(r.area.left()).arg(r.area.top())
                                     .arg(r.area.left() + r.area.width()).arg(r.area.top() + r.area.height())
                                     .arg(r.area.width()).arg(r.area.height()).arg(size));
    }
    else {
        add(QObject::tr("Area"), QObject::tr("All of it (%1)").arg(size));
    }
    switch (o.pick) {
        case Pick::Dark: add(QObject::tr("Trace"), QObject::tr("Dark parts")); break;
        case Pick::Light: add(QObject::tr("Trace"), QObject::tr("Light parts")); break;
        case Pick::Colour: add(QObject::tr("Trace"), QObject::tr("A colour: %1").arg(o.colour.name())); break;
    }
    if (o.pick == Pick::Colour) {
        add(QObject::tr("Closeness"), num(o.closeness));
    }
    else {
        add(QObject::tr("Threshold"), o.threshold >= 0 ? QString::number(o.threshold)
                                                       : QObject::tr("%1 (found from the picture)").arg(r.threshold));
    }
    add(QObject::tr("Smooth first"), QObject::tr("%1 px").arg(num(o.blur)));
    add(QObject::tr("Close gaps"), QObject::tr("%1 px").arg(o.close));
    add(QObject::tr("Ignore specks"), QObject::tr("%1 px").arg(o.despeckle));
    add(QObject::tr("Corners"), num(o.smoothness));
    add(QObject::tr("Simple geometry"), yes(o.simple));
    if (o.simple) {
        add(QObject::tr("Curves"), o.splineCurves ? QObject::tr("Tangent splines") : QObject::tr("Arcs where they fit"));
        add(QObject::tr("Tolerance"), QObject::tr("%1 px").arg(num(o.tolerance)));
    }
    add(QObject::tr("Level lines"), o.level > 0 ? QObject::tr("Within %1 degrees").arg(num(o.level)) : QObject::tr("No"));
    add(QObject::tr("Edges between pixels"), yes(o.subpixel));
    add(QObject::tr("Fill"), fill.isValid() ? fill.name() : QObject::tr("None"));
    add(QObject::tr("Made"), made(r).isEmpty() ? QObject::tr("Nothing") : made(r));
    add(QObject::tr("Follows the edge"),
        QObject::tr("Within %1 px (%2 mm), %3 px on average")
            .arg(r.worst, 0, 'f', 2).arg(r.worst * r.perPixel, 0, 'g', 3).arg(r.rms, 0, 'f', 2));
    add(QObject::tr("Command"), call);
    return info;
}
}  // namespace

core::Id add(Editor& ed, const Result& result, const QColor& fill, core::Id image, const Options& options)
{
    const QString call = traceCall(ed.sketch(), result, fill, image, options);
    core::Id sublayer = core::kNoId;
    {
        Editor::Quiet quiet(ed);  // (s.trace(...) stands for all of it)
        sublayer = ed.addSublayer(Editor::uniqueSublayerName(ed.sketch(), QObject::tr("Trace")));
        const int levelled = addPieces(ed, result, fill, options.level);
        auto info = infoOf(ed.sketch(), result, fill, image, options, call);
        if (options.level > 0) {
            // (after what it made: how many of its lines are held level or upright)
            const std::string madeKey = QObject::tr("Made").toStdString();
            const auto at = std::ranges::find_if(info, [&](const auto& kv) { return kv.first == madeKey; });
            info.insert(at == info.end() ? at : at + 1,
                        {QObject::tr("Levelled").toStdString(),
                         QObject::tr("%1 lines held horizontal or vertical (within %2 degrees)")
                             .arg(levelled).arg(num(options.level)).toStdString()});
        }
        ed.setSublayerInfo(sublayer, std::move(info));
    }
    ed.note(call);
    return sublayer;
}

namespace
{
int addPieces(Editor& ed, const Result& result, const QColor& fill, double level)
{
    int levelled = 0;
    for (const Outline& o : result.outlines) {
        if (o.pieces.size() == 1 && o.pieces[0].kind == Piece::Kind::Circle) {
            const Piece& p = o.pieces[0];
            ed.circle(ed.point(p.center.x, p.center.y), p.radius);
            continue;
        }
        if (o.pieces.size() == 1 && o.pieces[0].kind == Piece::Kind::Spline && o.pieces[0].closed) {
            std::vector<core::Id> ids;
            for (Vec2 v : o.pieces[0].points) {
                ids.push_back(ed.point(v.x, v.y));
            }
            if (ids.size() >= 3) {
                ed.spline(ids, core::SplineKind::Fit, true);
            }
            continue;
        }
        // Each piece from its joint with the one before to its joint with the next (shared points);
        // open, the last's end a point of its own.
        const size_t n = o.pieces.size();
        if (n == 0) {
            continue;
        }
        // One piece all the way round, from its one joint back to it: an arc so is its circle; a
        // spline, a closed one through its points; a line, nothing (it has no length).
        if (n == 1 && !o.open) {
            const Piece& p = o.pieces[0];
            if (p.kind == Piece::Kind::Arc) {
                ed.circle(ed.point(p.center.x, p.center.y), p.radius);
            }
            else if (p.kind == Piece::Kind::Spline) {
                std::vector<core::Id> ids;
                for (size_t k = 0; k + 1 < p.points.size(); ++k) {  // (the last is the first again)
                    ids.push_back(ed.point(p.points[k].x, p.points[k].y));
                }
                if (ids.size() >= 3) {
                    ed.spline(ids, p.control ? core::SplineKind::Control : core::SplineKind::Fit, true);
                }
            }
            continue;
        }
        std::vector<core::Id> joint(n);
        for (size_t i = 0; i < n; ++i) {
            const Vec2 v = o.pieces[i].points.front();
            joint[i] = ed.point(v.x, v.y);
        }
        if (o.open) {
            const Vec2 v = o.pieces.back().points.back();
            joint.push_back(ed.point(v.x, v.y));
        }
        for (size_t i = 0; i < n; ++i) {
            const Piece& p = o.pieces[i];
            const core::Id a = joint[i], b = joint[(i + 1) % joint.size()];
            switch (p.kind) {
                case Piece::Kind::Line: {
                    const core::Id l = ed.line(a, b);
                    // Within `level` of level or upright: held so (made so when it was fitted, so the
                    // splines beside it are tangent to it as it is; this keeps it so).
                    if (level > 0) {
                        const double dx = std::abs(p.points[1].x - p.points[0].x), dy = std::abs(p.points[1].y - p.points[0].y);
                        const double tilt = std::atan2(dy, dx) * 180 / std::numbers::pi;  // (0 level .. 90 upright)
                        if (tilt <= level) {
                            ed.constrain(core::ConstraintType::Horizontal, {l});
                            ++levelled;
                        }
                        else if (90 - tilt <= level) {
                            ed.constrain(core::ConstraintType::Vertical, {l});
                            ++levelled;
                        }
                    }
                    break;
                }
                case Piece::Kind::Arc: {
                    const core::Id c = ed.point(p.center.x, p.center.y);
                    p.reversed ? ed.arc(c, b, a) : ed.arc(c, a, b);
                    break;
                }
                case Piece::Kind::Spline: {
                    std::vector<core::Id> ids{a};
                    for (size_t k = 1; k + 1 < p.points.size(); ++k) {
                        ids.push_back(ed.point(p.points[k].x, p.points[k].y));
                    }
                    ids.push_back(b);
                    ed.spline(ids, p.control ? core::SplineKind::Control : core::SplineKind::Fit, false);
                    break;
                }
                case Piece::Kind::Circle: break;  // (only ever the whole outline)
            }
        }
    }
    if (fill.isValid() && !result.insides.empty()) {
        ed.fill(result.insides, core::Color{static_cast<std::uint8_t>(fill.red()), static_cast<std::uint8_t>(fill.green()),
                                            static_cast<std::uint8_t>(fill.blue()), 255},
                {}, {}, true);
    }
    return levelled;
}
}  // namespace

}  // namespace trace
