// 透镜钟和类星体：背景星系 12 小时绕透镜走一圈（12 点在正上方，顺时针），中心有一颗会变亮变暗的类星体。
// 每个像看到的是同一条光变曲线，只是晚到的天数不同；这里把一天压成一秒。
// 透镜参数和 tools/lens.py、stage.hlsl 是同一套；像的位置、放大率、到达时间用 test/lens_truth.py 核对过。
#pragma once
#include <cmath>
#include <vector>
#include <algorithm>

namespace lens {
constexpr double Q = .72, PA = .48869219055841229, G = .055, PHI = -.3490658503988659;      // SIE 轴比、位置角 28°，外部剪切 0.055 @ -20°
constexpr double DAYS = 189;     // D_Δt·θ_E²/c：D_Δt = 4000 Mpc、θ_E = 1.3″ 时一个单位的费马势差是 189 天
struct Img { double x, y, mu, late; };                                                       // 位置（θ_E）、放大率（负号是鞍点）、晚到几天

inline void Bend(double x, double y, double& ax, double& ay) {
    static const double c = cos(PA), s = sin(PA), f = sqrt(1 - Q * Q), k = sqrt(Q) / f, g1 = G * cos(2 * PHI), g2 = G * sin(2 * PHI);
    const double u = c * x + s * y, v = -s * x + c * y, psi = sqrt(Q * Q * u * u + v * v) + 1e-12, au = k * atan(f * u / psi), av = k * atanh(f * v / psi);
    ax = c * au - s * av + g1 * x + g2 * y; ay = s * au + c * av + g2 * x - g1 * y;
}
inline double Fermat(double x, double y, double sx, double sy) {                              // ½|θ−β|² − ψ；SIE 的势是一次齐次的，所以 ψ = θ·α
    static const double g1 = G * cos(2 * PHI), g2 = G * sin(2 * PHI); double ax, ay; Bend(x, y, ax, ay);
    return .5 * ((x - sx) * (x - sx) + (y - sy) * (y - sy)) - (x * (ax - g1 * x - g2 * y) + y * (ay - g2 * x + g1 * y)) - (.5 * g1 * (x * x - y * y) + g2 * x * y);
}
inline void Jac(double x, double y, double j[4]) {
    const double h = 1e-5; double a, b, c, d; Bend(x + h, y, a, b); Bend(x - h, y, c, d); j[0] = 1 - (a - c) / (2 * h); j[2] = -(b - d) / (2 * h); Bend(x, y + h, a, b); Bend(x, y - h, c, d); j[1] = -(a - c) / (2 * h); j[3] = 1 - (b - d) / (2 * h);
}
inline bool Refine(double& x, double& y, double sx, double sy) {
    for (int n = 0; n < 40; n++) {
        double ax, ay, j[4]; Bend(x, y, ax, ay); Jac(x, y, j); const double fx = x - ax - sx, fy = y - ay - sy, det = j[0] * j[3] - j[1] * j[2]; if (fabs(det) < 1e-9) return false;
        double dx = (j[3] * fx - j[1] * fy) / det, dy = (j[0] * fy - j[2] * fx) / det; const double l = hypot(dx, dy), m = std::min(1., .15 / std::max(l, 1e-12)); x -= dx * m; y -= dy * m; if (l < 1e-10) break;
    }
    double ax, ay; Bend(x, y, ax, ay); return hypot(x - ax - sx, y - ay - sy) < 1e-7 && hypot(x, y) > .05;
}
inline std::vector<Img> Solve(double sx, double sy) {
    std::vector<Img> o;
    for (int i = 0; i < 6; i++) for (int k = 0; k < 24; k++) {
        const double r = .35 + .22 * i, a = 6.283185307179586 * k / 24; double x = r * cos(a), y = r * sin(a); if (!Refine(x, y, sx, sy)) continue;
        bool dup = false; for (auto& p : o) dup |= hypot(p.x - x, p.y - y) < 1e-4; if (dup) continue;
        double j[4]; Jac(x, y, j); o.push_back({ x, y, 1 / (j[0] * j[3] - j[1] * j[2]), Fermat(x, y, sx, sy) });
    }
    std::sort(o.begin(), o.end(), [](const Img& a, const Img& b) { return a.late < b.late; }); const double f0 = o.empty() ? 0 : o[0].late; for (auto& p : o) p.late = (p.late - f0) * DAYS; return o;
}
inline void Source(double hours, double& x, double& y) { const double a = 6.283185307179586 * hours / 12; x = .092 * sin(a); y = -.092 * cos(a); }

// 类星体的光变：几个时标的平滑噪声叠起来，起伏约 ±0.7 等（真的类星体几十天里没这么大，夸张一点才看得出来）。同一时刻永远算出同一个值，所以晚到的像直接取更早的时刻就行
inline double Hash(long long n) { unsigned long long z = (unsigned long long)n * 0x9E3779B97F4A7C15ull; z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; return ((z ^ (z >> 31)) >> 11) * (2. / 9007199254740992.) - 1; }
inline double Smooth1(double x, long long seed) { const double i = floor(x), f = x - i, w = f * f * f * (f * (f * 6 - 15) + 10); const long long n = (long long)i + seed * 1000003; return Hash(n) * (1 - w) + Hash(n + 1) * w; }
inline double Curve(double day) { return exp(.64 * Smooth1(day / 23, 1) + .36 * Smooth1(day / 9, 2) + .13 * Smooth1(day / 3.1, 3)); }
}
