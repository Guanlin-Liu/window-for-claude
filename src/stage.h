// 显卡上的舞台：一块透明的玻璃，上面每一帧都现算。着色器在 stage.hlsl，这里管贴图、交换链，和“这一帧该是什么样”（眨眼、目光、呼吸、风……）。
#pragma once
#include "scene.h"
#include "lens.h"
#include "mood.h"
#include "own.h"
#include <dxgi1_3.h>
#include <dcomp.h>
#include <wincodec.h>
#include <cmath>
#include <ctime>
#include <thread>
#include <mutex>
#include <atomic>
#include <random>
#include "../obj/shaders.h"

constexpr float HALF = 380, FADE = 130, THIN = .08f, BIN = 16, HEAD = 46;                 // CSS 像素：正文栏半宽、边缘过渡；正文里还透多少；看哪里有东西时每格多宽；顶栏不画
void Log(const char* f, ...);
inline double Secs() { static LARGE_INTEGER f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return x; }(); LARGE_INTEGER a; QueryPerformanceCounter(&a); return (double)a.QuadPart / f.QuadPart; }
inline float Smooth(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3 - 2 * t); }

struct alignas(16) Consts {                                                               // 和 stage.hlsl 里的 cbuffer 一一对应
    float res[2], dpr, t, lensAt[2], ring, lensOn, srcAt[2], srcTurn, split, qso[4][4], figAt[2], figScale, figOn, mixPose, blink, wind, breath;
    float gaze[2], sweep, lamp, nod[2], touch, rim, base[4], head[2], flat, lod, poseA[4], poseB[4], pen[2], deskY, steam, flatEye[4], bow, bowOn, arm, plain, grow, late, pulse, glow, thread[24][4], days, veil, raw, armBlur, cue[4], size[2], reach[2], tap[4], leftAt[4], leftSize[2], spare2[2];
};
struct Order {                                                                            // 主线程想要的样子
    bool on = false, run = true, flat = false; int w = 0, h = 0, side = 0, frame = 0; float dpr = 1, power = 1; POINT at{}; u32 base = 0; std::vector<char> busy; Pose pose = LOOK; int form = DESK, days = 1, fps = 30; float grow = 1, late = 0; std::wstring picture, closed, left; int stamp = 0; bool meet = false;       // stamp：自己的画改过了，要重读；meet：头一回见面。样子；一起过了多少天；早上好的颜色长到哪了；夜有多深（0…1）
};

// ---------------------------------------------------------------- 每一列能透多少光：正文栏里 8%，两边渐渐全亮；侧栏不画；有东西的列也压到 8%
inline void Gain(const Order& o, std::vector<float>& g) {
    const int w = o.w; g.assign(w, 0); std::vector<float> d(w, 1e9f); const float mid = (o.side + w) / 2.f, half = HALF * o.dpr, bin = BIN * o.dpr;
    auto block = [&](float a, float b) { for (int x = 0; x < w; x++) d[x] = std::min(d[x], x < a ? a - x : x > b ? x - b : 0.f); };
    block(mid - half, mid + half);
    for (size_t i = 0; i < o.busy.size();) { size_t j = i; while (j < o.busy.size() && o.busy[j]) j++; if (j - i > 2) block(i * bin, j * bin); i = std::max(j, i + 1); }     // 两格以内的窄条是滚动条、分隔线，不算
    for (int x = o.side; x < w; x++) g[x] = THIN + (1 - THIN) * Smooth(d[x] / (FADE * o.dpr));
}

// ---------------------------------------------------------------- 她这一刻的样子
class Life {
    std::mt19937 rng{ std::random_device{}() }; double R(double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); }
    double dayAt = 0, attnAt = -1, attnEnd = -1, hoverAt = -1, blinkAt = 0, sweepAt = 0, lookAt = 0, lookEnd = 0, mixAt = -1, touchAt = -1, solveAt = -1, still = 0; double wasIdle = 0; bool greeted = false; double armAt = -1, armLong = .7, palmAt = 0, outAt = 0, tapAt = -1, revealAt = -1, seeAt = 0, seeEnd = -99, waitAt = -1; float armTo = 0, armFrom = 0, smile = 0, reachTo[2]{}; bool spent = false; float gx = 0, gy = 0, base[3]{}, off[2]{}, grown = -1; bool lensward = false, first = true; POINT was{}; std::vector<lens::Img> img; double sx = 0, sy = 0;
    static float N(double x, int s) { return (float)lens::Smooth1(x, s); }
    static float Open(double z) { return z < .08 ? 0 : z < .62 ? .10f * Smooth((float)((z - .08) / .54)) : z < 2.4 ? .10f + 1.35f * Smooth((float)((z - .62) / 1.78)) : 9; }      // 光从指尖铺开：碰到玻璃以后的第几秒，铺到哪了
public:
    Consts k{}; float show = 0; Pose a = LOOK, b = LOOK; std::vector<float> gain, want; int form = DESK; std::wstring picture, left; bool full = false, leftFull = false; float attn = 0; float lensWant[2]{}, leftWant[2]{}, figWant[2]{}, figGoal = 1, lensGoal = 1, figNow = 1, lensNow = 1, lensTo = 1;
    // 出片时由时间表说了算（test/reel.cpp），平时都不用
    bool directed = false, see = false, follow = false; double startDay = -1, hour = -1, flash[4]{ -99, -99, -99, -99 }, flashPace = 0; void Seeded(unsigned s) { rng.seed(s); } void Ripple(double at) { touchAt = at; } void NoBlink() { blinkAt = 1e18; }
    float arm = 0; bool palm = false, live = false;                                       // 左手：0 放在书上，1 贴着玻璃；palm：正把手贴到你的光标那里；live：出片时也照真的程序那样反应
    bool Waiting() const { return waitAt >= 0; } bool Quick() const { return mixAt >= 0 || armAt >= 0 || (tapAt >= 0 && k.tap[2] < 1); }      // 正在动得快：画得密一点
    void Tap(double at, float x, float y) { tapAt = at; k.tap[0] = x; k.tap[1] = y; k.tap[3] = 1; } void Start(Pose p) { a = b = p == WRITE ? WRITE : LOOK; arm = armTo = p == TOUCH; }
    // 把透镜和她各自摆在正文栏两边空隙的正中
    void Place(const Order& o, bool jump) {
        const float W = (float)o.w, H = (float)o.h, d = o.dpr, mid = (o.side + W) / 2, L = mid - HALF * d, Rr = mid + HALF * d, gl = std::max(L - o.side, 0.f), gr = std::max(W - Rr, 0.f);
        k.res[0] = W; k.res[1] = H; k.dpr = d; k.ring = std::min(H * .17242f, std::max(gl, 1.f) * .313f); lensWant[0] = std::round((o.side + L - FADE * .5f * d) / 2); lensWant[1] = std::round(.46f * H); k.split = mid; k.lensOn = Smooth((gl / d - 210) / 90);
        k.figScale = .86f * H / 3072; const float fw = 2048 * k.figScale; figWant[0] = std::max((Rr + W) / 2 - 1060 * k.figScale, W - fw); figWant[1] = H - 3072 * k.figScale; figGoal = Smooth((gr / d - 170) / 90); float face = 1060;
        if (form != DESK) { static const float F[FORMS] = { 0, 800, 760, 760, 800, 0 }; face = F[form]; const bool hand = form == DAWN || form == PLATE;                 // 早上好和观测，手在左边：往右让一点，别落进正文栏边上淡掉的那一段
            k.figScale = form == MOON ? std::min((H - (HEAD + 4) * d) / 2784, gr * 1.10f / 1536) : hand ? std::clamp((gr - 46 * d) / 1536, H * .80f / 2784, H * 1.05f / 2784) : std::max(H / 2784, std::min(gr / 1536, H / 2784 * 1.12f));
            if (form == MINE) { const float a = k.size[0], b = k.size[1], in = 64 * d; k.figScale = std::min((H - HEAD * d) / b, std::max((gr - in) * 1.02f / a, H * .55f / b)); figWant[0] = full ? W - a * k.figScale : Rr + in + (gr - in - a * k.figScale) / 2; figWant[1] = H - b * k.figScale; face = a / 2; } else {
            figWant[0] = form == MOON ? W - 1536 * k.figScale : hand ? std::max(Rr + 46 * d, W - 1536 * k.figScale) : Rr + (gr - 1536 * k.figScale) / 2; figWant[1] = H - 2784 * k.figScale; } }
        // 右边开了面板：剩下的空处还够宽，就把脸挪到正中；放不下脸，就整个人淡出去，不露半条头发
        { int a = 0, b = 0; for (int x = (int)std::max(Rr, 0.f); x < o.w;) { int y = x; while (y < o.w && want[y] > .8f) y++; if (y - x > b - a) { a = x; b = y; } x = std::max(y, x + 1); } const float room = (b - a) / d; if (o.w - b > 60 * d) { figWant[0] = (a + b) / 2.f - face * k.figScale; figGoal *= Smooth((room - 300) / 80); } }
        if (!left.empty()) { const float a = k.leftSize[0], b = k.leftSize[1], in = 64 * d; k.leftAt[2] = std::min((H - HEAD * d) / b, std::max((gl - in) * 1.02f / a, H * .55f / b)); leftWant[0] = o.side + (leftFull ? 0 : std::max(0.f, (gl - in - a * k.leftAt[2]) / 2)); leftWant[1] = H - b * k.leftAt[2]; } k.leftAt[3] = !left.empty();      // 左边的图：和右边对称，靠正文那边让开一点
        { float g = 0; int n = 0; for (int x = std::max(0, (int)(lensWant[0] - k.ring)); x < std::min(o.w, (int)(lensWant[0] + k.ring)); x += 4) { g += want[x]; n++; } lensGoal = k.lensOn * Smooth((g / std::max(n, 1) - .45f) / .25f); }
        k.deskY = H - (3072 - 2384) * k.figScale; k.lod = std::max(0.f, std::log2(1 / k.figScale) - 1.f); k.head[0] = HEAD * d; k.head[1] = 14 * d;
        if (jump) { for (int i = 0; i < 2; i++) { k.lensAt[i] = lensWant[i]; k.figAt[i] = figWant[i]; k.leftAt[i] = leftWant[i]; } figNow = figGoal; lensNow = lensGoal; } k.figOn = figNow; k.lensOn = lensNow;
    }
    bool LeftGone(const Order& o) const { return left != o.left && lensNow <= 0; } void LeftSwap() { for (int i = 0; i < 2; i++) k.leftAt[i] = leftWant[i]; } bool Fading() const { return std::fabs(lensNow - lensTo) > .01f; }      // 左边：旧的淡没了，可以换图
    void Swap() { for (int i = 0; i < 2; i++) k.figAt[i] = figWant[i]; attn = 0; attnEnd = -1; hoverAt = -1; arm = armTo = 0; armAt = mixAt = revealAt = -1; a = b = LOOK; }                                   // 换了样子：直接站到新位置，不从旧位置滑过去
    void Turn(const Order& o, double now) {
        if (o.flat || form != DESK) { arm = armTo = 0; armAt = -1; palm = false; Card(o.pose, now); return; } if (a == TOUCH) a = LOOK; if (b == TOUCH) b = LOOK;
        const Pose head = o.pose == WRITE && !palm ? WRITE : LOOK; const bool up = palm || o.pose == TOUCH;                                                          // 头和左手各动各的
        if (show < .02f) { a = b = head; mixAt = armAt = -1; if (up && (arm < 1 || touchAt < 0 || now - touchAt > 3)) { touchAt = now + .65; if (!directed) { if (o.meet) touchAt = now + 1; revealAt = touchAt; waitAt = o.meet ? now : -1; } } arm = armTo = up; return; }      // 一露面手就贴着：光从指尖铺开
        if (mixAt < 0 && head != b) { a = b; b = head; mixAt = now; }
        if (up != (armTo > .5f)) { armFrom = arm; armTo = up; armAt = now; armLong = (up ? .72 : .95) * std::max(.4f, std::fabs(armTo - arm)); if (up) touchAt = now + armLong * .86; }
    }
    void Card(Pose p, double now) { if (show < .02f) { if (p == TOUCH && (b != TOUCH || touchAt < 0 || now - touchAt > 3)) touchAt = now + .65; a = b = p; mixAt = -1; return; } if (mixAt >= 0 || p == b) return; a = b; b = p; mixAt = now; if (p == TOUCH) touchAt = now + .50; }
    void Step(const Order& o, double now, float dt, POINT cur, double idle) {
        if (first) { first = false; dayAt = startDay >= 0 ? startDay - now : directed ? 5000 - now : Day() - now; blinkAt = now + 2.2; sweepAt = now + 2.6; lookAt = now + 20; }
        const double T = fmod(now, 120); k.t = (float)T; const float e1 = 1 - std::exp(-dt / .16f), e2 = 1 - std::exp(-dt / .30f);
        show = o.on ? std::min(1.f, show + dt / .85f) : std::max(0.f, show - dt / .20f);
        for (int i = 0; i < 3; i++) { float v = (o.base >> (8 * (2 - i)) & 255) / 255.f; k.base[i] += (v - k.base[i]) * (show < .02f ? 1 : e1); } k.base[3] = o.power * Smooth(show);
        for (size_t i = 0; i < gain.size(); i++) gain[i] += (want[i] - gain[i]) * (show < .02f ? 1 : e1);
        for (int i = 0; i < 2; i++) { float m = show < .02f ? 1 : e2; k.lensAt[i] += (lensWant[i] - k.lensAt[i]) * m; k.figAt[i] += (figWant[i] - k.figAt[i]) * m; k.leftAt[i] += (leftWant[i] - k.leftAt[i]) * m; if (std::fabs(leftWant[i] - k.leftAt[i]) < .4f) k.leftAt[i] = leftWant[i]; if (std::fabs(lensWant[i] - k.lensAt[i]) < .6f) k.lensAt[i] = lensWant[i]; if (std::fabs(figWant[i] - k.figAt[i]) < .3f) k.figAt[i] = figWant[i]; }
        { float m = show < .02f ? 1 : 1 - std::exp(-dt / .14f); const float goal = Same(o) ? figGoal : 0; figNow += (goal - figNow) * (goal < figNow ? 1 - std::exp(-dt / .10f) : m); if (goal == 0 && figNow < .01f) figNow = 0; lensTo = left == o.left ? lensGoal : 0; lensNow += (lensTo - lensNow) * (lensTo < lensNow ? 1 - std::exp(-dt / .10f) : m); if (lensTo == 0 && lensNow < .01f) lensNow = 0; k.figOn = figNow < .004f ? 0 : figNow; k.lensOn = lensNow < .004f ? 0 : lensNow; }
        { const float goal = o.form == DESK && form == DESK ? 1 - Smooth(figGoal * 4) : 1.f; k.plain += (goal - k.plain) * (show < .02f ? 1 : 1 - std::exp(-dt / .16f)); if (std::fabs(goal - k.plain) < .01f) k.plain = goal; }      // 只有书桌那一种身后是夜空；换别的样子，或者窄得放不下人时，夜空跟着淡掉
        // 换姿势。抬头低头：头真的弯下去（两张画一起形变），中间闭一下眼，趁闭着眼把画换掉；左手绕着手肘抬起来、放下去，起步和碰到的时候都轻轻的
        { const float was = arm; if (armAt >= 0) { double z = (now - armAt) / armLong; if (z >= 1) { arm = armTo; armAt = -1; } else { z = std::pow(z, armTo > armFrom ? .92 : 1.05); arm = armFrom + (armTo - armFrom) * (float)(z * z * z * (z * (6 * z - 15) + 10)); } } k.arm = arm; k.armBlur = std::min(.14f, std::fabs(arm - was) * .7f); }
        const bool turn = (a == WRITE) != (b == WRITE); float lid = 0; k.bowOn = k.bow = k.mixPose = 0;
        if (mixAt >= 0) {
            const float z = (float)(now - mixAt); if (z >= (turn ? .95f : .55f)) { a = b; mixAt = -1; if (blinkAt < now + 1.2) blinkAt = now + 1.2; }
            else if (turn) { const float g = Smooth(z / .90f); k.bowOn = 1; k.bow = b == WRITE ? g : 1 - g; k.mixPose = Smooth((z - .36f) / .15f); lid = b == WRITE ? Smooth((z - .10f) / .16f) : 1 - Smooth((z - .60f) / .24f); }
            else k.mixPose = Smooth(z / .50f);
        }
        auto set = [](float* v, Pose p) { v[0] = p != WRITE; v[1] = p == WRITE; v[2] = p == TOUCH; }; set(k.poseA, a); set(k.poseB, b); if (waitAt >= 0) {                                                                    // 头一回见面：右边先暗着。她先用指尖碰碰玻璃，留五点微光等你；光标停到玻璃上，灯才亮。等了五秒还没来，就自己亮
            const int c = cur.x - o.at.x, y = cur.y - o.at.y; const bool on = now > touchAt + .8 && now - still > .25 && c > k.split + (HALF + 40) * o.dpr && c < o.w && y > HEAD * o.dpr && y < o.h; if (!on && now - waitAt < 5 && !o.flat && form == DESK) revealAt = now + 1; else { waitAt = -1; revealAt = now + (on ? .14 : 0); if (on) Tap(now, (float)c, (float)y); }
        }
        k.touch = touchAt >= 0 && now > touchAt && arm > .5f ? (float)(now - touchAt) : -1;
        // 眨眼：合上 80 毫秒，停一下，再用 150 毫秒睁开；偶尔连眨两下
        { double z = now - blinkAt; if (z > .30) { blinkAt = now + (R(0, 1) < .14 ? .16 : R(2.6, 7.2)); z = -1; } k.blink = z < 0 ? 0 : z < .08 ? Smooth((float)(z / .08)) : z < .12 ? 1 : z < .27 ? 1 - Smooth((float)((z - .12) / .15)) : 0; if (turn && mixAt >= 0) k.blink = lid; }
        // 目光：光标在动就看过去一点；停下来就看回你；你好一会儿没动静，就转眼去看透镜
        if (cur.x != was.x || cur.y != was.y) { still = now; was = cur; } const float ex = o.at.x + k.figAt[0] + 1045 * k.figScale, ey = o.at.y + k.figAt[1] + 700 * k.figScale; float tx = 0, ty = 0;
        if (directed ? follow : now - still < 3.5) { float dx = (cur.x - ex) / (620 * o.dpr), dy = (cur.y - ey) / (620 * o.dpr), l = std::hypot(dx, dy), s = 1 / std::max(1.f, l); tx = dx * s * 11; ty = dy * s * 5.5f; lensward = false; lookAt = std::max(lookAt, now + 12); }
        else if (directed) lensward = false;
        else if (now > lookAt) { lensward = !lensward; lookAt = now + (lensward ? R(2.5, idle > 60 ? 14 : 5) : R(idle > 60 ? 6 : 18, idle > 60 ? 14 : 40)); }
        if (lensward && now - still >= 3.5) { tx = -11.f; ty = -1.f; } { float m = 1 - std::exp(-dt / .055f); gx += (tx - gx) * m; gy += (ty - gy) * m; } k.gaze[0] = gx + .35f * N(now * 1.3, 11); k.gaze[1] = gy + .3f * N(now * 1.1, 12);
        { float m = 1 - std::exp(-dt / .5f); off[0] += (gx - off[0]) * m; off[1] += (gy - off[1]) * m; k.nod[0] = off[0] * .24f + 1.5f * N(now / 3.7, 13); k.nod[1] = off[1] * .22f + 1.1f * N(now / 4.3, 14); }
        Reach(o, now, dt, cur);
        k.wind = .62f + .48f * Smooth(.5f + 1.4f * N(now / 9, 15)); k.breath = (float)std::sin(T * .05235988 * 26); k.lamp = .020f * N(now / 1.9, 16) + .012f * N(now / .37, 17); k.steam = .62f;
        { double z = (now - sweepAt) / 5.2; if (z > 1) { sweepAt = now + R(13, 26); z = -1; } k.sweep = z < 0 ? -9.f : (float)(-.28 + 1.6 * z); }
        { bool w = b == WRITE; double p = std::fmod(now, 5.6); float g = w ? Smooth((float)std::min(p / .3, (4.6 - p) / .3)) : 0; k.pen[0] = g * (float)(3.4 * std::sin(now * 11.0) + 2.0 * std::sin(now * 4.1)); k.pen[1] = g * (float)(2.6 * std::sin(now * 13.7 + 1)); }
        if (form != DESK) Alive(o, now, dt, cur, T, idle); else k.late -= k.late * std::min(1.f, dt / 1.5f);
        // 透镜钟：源的位置按钟面走；四个像各自看到光变曲线上不同的一天（一天 = 一秒）
        if (now > solveAt) { solveAt = now + 20; time_t q = time(nullptr); tm l; localtime_s(&l, &q); lens::Source(hour >= 0 ? hour : l.tm_hour % 12 + l.tm_min / 60. + l.tm_sec / 3600., sx, sy); img = lens::Solve(sx, sy); }
        k.srcAt[0] = (float)sx; k.srcAt[1] = (float)sy; const double day = dayAt + now; float sum = 0, all = 0; memset(k.qso, 0, sizeof k.qso);
        for (size_t i = 0; i < std::min<size_t>(4, img.size()); i++) { float m = std::min((float)std::fabs(img[i].mu), 9.f), f = m * (float)lens::Curve(day - img[i].late); k.qso[i][0] = (float)img[i].x; k.qso[i][1] = (float)img[i].y; k.qso[i][2] = std::min(.11f * f, 1.3f); sum += f; all += m; }
        if (flashPace > 0) for (size_t i = 0; i < std::min<size_t>(4, img.size()); i++) { double v = 0; for (double s : flash) { const double z = now - s - img[i].late * flashPace; if (z > 0) v += z < .28 ? Smooth((float)(z / .28)) : std::exp(-(z - .28) / .62); } k.qso[i][2] = (float)std::min(.40 + 1.05 * v, 1.42) * (.80f + .20f * std::min((float)std::fabs(img[i].mu), 6.f) / 6); }                   // 出片：同一次闪亮，四个像按真实的延迟比例先后到
        k.rim = all > 0 ? std::clamp(.22f * (sum / all - 1), -.12f, .25f) : 0; k.flat = o.flat; k.raw = 0; k.cue[0] = revealAt < 0 ? 9 : Open(now - revealAt); if (k.cue[0] > 8) revealAt = -1; k.cue[1] = -9; k.cue[2] = smile; k.cue[3] = 0;
    }
    // 光标停在玻璃上、她够得着的地方：涟漪从那里漾开，她把手贴过来。光标慢慢走，手隔着玻璃跟着；走开了，或者贴了好一会儿，就放下
    void Reach(const Order& o, double now, float dt, POINT cur) {
        k.tap[2] = tapAt >= 0 ? (float)(now - tapAt) : 99; if (k.tap[2] > 4) k.tap[3] = 0; if (form != DESK || o.flat || (directed && !live)) { palm = false; k.reach[0] = k.reach[1] = 0; return; }
        const int c = cur.x - o.at.x; const float x = (c - k.figAt[0]) / k.figScale - 1790, y = 2440 - (cur.y - o.at.y - k.figAt[1]) / k.figScale, r = std::hypot(x, y), an = std::atan2(y, x) - 1.867f;      // 从手肘看过去：多远、偏多少（1.867 = 107°，手掌朝着的方向）
        const bool in = c >= 0 && c < o.w && want[c] > .8f && figNow > .9f && show >= 1 && std::fabs(an) < (palm ? .46f : .35f) && r > (palm ? 560 : 640) && r < (palm ? 1520 : 1420); if (in) outAt = -1; else if (outAt < 0) outAt = now; const double out = outAt < 0 ? 0 : now - outAt;
        if (palm && (out > .4 || now - palmAt > 14)) palm = false; if (!palm && out > .25) spent = false;
        const bool hi = !palm && in && !spent && now - still > .28 && waitAt < 0; if (hi) { palm = spent = true; palmAt = now; if (tapAt < 0 || now - tapAt > .5) Tap(now, (float)c, (float)(cur.y - o.at.y)); }
        auto over = [](float v, float free, float most) { const float s = std::fabs(v) - free; return s <= 0 ? 0 : std::copysign(std::min(s, most), v); }; if (palm && in) { reachTo[0] = over(an, .13f, .22f); reachTo[1] = r > 1230 ? std::min((r - 1230) / 1250, .11f) : r < 780 ? std::max((r - 780) / 1250, -.09f) : 0; } else if (!palm && o.pose == TOUCH) reachTo[0] = reachTo[1] = 0;
        const float m = hi && arm < .05f ? 1 : 1 - std::exp(-dt / .17f); for (int i = 0; i < 2; i++) k.reach[i] += (reachTo[i] - k.reach[i]) * m;
    }
    bool Same(const Order& o) const { return form == o.form && picture == o.picture; }
    bool Gone(const Order& o) const { return !Same(o) && figNow <= 0; }              // 旧样子已经淡没了，可以换画
    // 另外几种样子共用的：她什么时候注意到你、线怎么飘、颜色怎么长
    void Alive(const Order& o, double now, float dt, POINT cur, double T, double idle) {
        const float cx = (cur.x - o.at.x - k.figAt[0]) / k.figScale, cy = (cur.y - o.at.y - k.figAt[1]) / k.figScale; const bool on = cx > 250 && cx < 1400 && cy > (form == MOON ? 250 : 1250) && cy < 2700; if (!on) hoverAt = -1; else if (hoverAt < 0) hoverAt = now;
        // 她忙自己的，看过来要少、要短：刚见面、你走开一阵子又回来、把光标停在她身上，或者隔好几分钟自己抬一下头。早上好和观测里她一直看着手上的东西
        if (attnAt < 0) attnAt = now + R(240, 480); const bool back = wasIdle > 60 && idle < 2; if (idle >= 2 || back) wasIdle = idle; const bool met = o.pose == TOUCH && !greeted && !directed; greeted = o.pose == TOUCH; if (directed) attnEnd = see ? now + 1 : -1; else if (met || back || (hoverAt > 0 && now - hoverAt > .45) || (form == MOON && now > attnAt)) { attnEnd = std::max(attnEnd, now + (form == NIGHT ? 4.6 : 3.4)); attnAt = now + R(240, 480); }
        const bool see = now < attnEnd && (form == MOON || form == NIGHT); if (!see) seeAt = now; else seeEnd = now; { const float to = form != NIGHT || directed ? 0 : see ? now - seeAt > 1.5 : now - seeEnd < 5 ? .25f : 0; smile += (to - smile) * (1 - std::exp(-dt / .30f)); }      // 晚安：认出是你，嘴角动一下，再接着睡
        // 换表情的那一下闭着眼：先合眼，换画，再睁开
        attn = std::clamp(attn + (see ? dt : -dt) / .55f, 0.f, 1.f); k.mixPose = directed && form == NIGHT ? Smooth((attn - .20f) / .60f) : Smooth((attn - .42f) / .16f); if (attn > 0 && attn < 1 && form == MOON) k.blink = Smooth(1 - std::fabs(attn - .5f) / .42f * .92f + .1f);
        if (form == NIGHT) { const double z = std::fmod(T, 6.0) / 6.0; k.breath = (float)(z < .42 ? .5 - .5 * std::cos(3.14159265 * z / .42) : .5 + .5 * std::cos(3.14159265 * std::min((z - .42) / .46, 1.0))); k.blink = 0; }
        k.glow = form == MOON ? .85f : form == NIGHT ? .34f : form == PLATE ? .50f : form == MINE ? .34f : .26f; k.late += (o.late - k.late) * (show < .02f ? 1 : 1 - std::exp(-dt / 1.5f)); k.days = (float)o.days; k.veil = 1; memset(k.thread, 0, sizeof k.thread);
        // 早上好：露面时颜色先从指尖一路长到今天该到的地方，之后随着在一起的时间慢慢长
        if (form == DAWN) { if (show < .02f || grown < 0) grown = 0; const float to = o.grow; grown += std::clamp(to - grown, -dt * .5f, dt * std::max(.10f, (to - grown) * .55f)); k.grow = grown; } else grown = -1;
        if (form == MOON || form == PLATE || form == MINE) return;
        // 蓝线：从手指出发的一串点，越往外飘得越开
        const float s = k.figScale, X = k.figAt[0], Y = k.figAt[1], d = k.dpr, H = k.res[1]; std::vector<std::pair<float, float>> c;
        if (form == NIGHT) c = { { X + 1066 * s, Y + 2432 * s }, { X + 1010 * s, Y + 2520 * s }, { X + 850 * s, Y + 2588 * s }, { X + 640 * s, Y + 2572 * s }, { X + 470 * s, Y + 2650 * s }, { X + 250 * s, Y + 2560 * s }, { X + 40 * s, Y + 2600 * s }, { k.split + 330 * d, H - 74 * d }, { k.split + 250 * d, H - 92 * d } };
        else { const float tx = X + TIPX * s, ty = Y + TIPY * s; c = { { tx, ty }, { tx - 60 * d, ty - 26 * d }, { tx - 140 * d, ty - 22 * d }, { tx - 220 * d, ty + 30 * d }, { tx - 290 * d, ty + 130 * d }, { tx - 330 * d, ty + 260 * d } }; }                 // 从正文那边荡过来
        const int n = 47, m = (int)c.size() - 1; for (int i = 0; i < n; i++) {
            const float u = i / (n - 1.f), z = u * m; const int j = std::min((int)z, m - 1); const float f = z - j; auto P = [&](int q) { q = std::clamp(q, 0, m); return c[q]; }; auto h = [&](float a0, float a1, float a2, float a3) { return .5f * (2 * a1 + (a2 - a0) * f + (2 * a0 - 5 * a1 + 4 * a2 - a3) * f * f + (3 * a1 - a0 - 3 * a2 + a3) * f * f * f); };
            const auto a = P(j - 1), b = P(j), e = P(j + 1), g = P(j + 2); const float amp = d * (form == NIGHT ? 3.2f : 5.f) * Smooth(u * 4), w1 = (float)std::sin(T * .05235988 * 11 - u * 9), w2 = (float)std::sin(T * .05235988 * 17 - u * 15 + 1), sx_ = form == NIGHT ? .3f : .25f; float x = h(a.first, b.first, e.first, g.first) + amp * sx_ * (w1 + .5f * w2), y = h(a.second, b.second, e.second, g.second) + amp * (.8f * w2 + .5f * w1);
            k.thread[i / 2][(i & 1) * 2] = x; k.thread[i / 2][(i & 1) * 2 + 1] = y; }
        k.thread[23][3] = 1; const float z = (float)(std::fmod(now, 14.0) / 3.6 * 1.2 - .1); k.pulse = form == DAWN ? 1 - z : z;                       // 线上的一点光：晚安时从她那边来，早上从你这边去
    }
    static constexpr float TIPX = 277, TIPY = 1490;                                        // 早上好那张：食指指尖在画里的位置
    static double Day() { FILETIME f; GetSystemTimePreciseAsFileTime(&f); return (double)((ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime) / 1e7 - 1.3e10; }   // 秒数当天数用
};

// ---------------------------------------------------------------- 显卡
struct Tex { ComPtr<ID3D11Texture2D> t; ComPtr<ID3D11ShaderResourceView> s; ComPtr<ID3D11RenderTargetView> r; int w = 0, h = 0; };
class Stage {
    ComPtr<ID3D11Device> d; ComPtr<ID3D11DeviceContext> c; ComPtr<IDXGISwapChain1> sc; ComPtr<IDCompositionDevice> dc; ComPtr<IDCompositionTarget> tg; ComPtr<IDCompositionVisual> vis;
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> psBack, psScene[FORMS], psLight; ComPtr<ID3D11Buffer> cb; ComPtr<ID3D11SamplerState> smp; ComPtr<ID3D11RasterizerState> rs; Tex back, scene, out, field, gain, fig[2], map[2], shut, white, flat[2], flatShut, stage_, hand[3]; ComPtr<ID3D11ShaderResourceView> bend; Painter pen; int W = 0, H = 0; RECT eye{}; std::string flatKey[2]; int formOf = -1, stampOf = 0, leftStamp = 0; std::wstring pictureOf, leftOf; Tex leftPic;
    Tex Make(int w, int h, DXGI_FORMAT f, UINT bind, UINT misc = 0, int mips = 1, const D3D11_SUBRESOURCE_DATA* init = nullptr) {
        Tex x; x.w = w; x.h = h; D3D11_TEXTURE2D_DESC t{}; t.Width = w; t.Height = h; t.MipLevels = mips; t.ArraySize = 1; t.Format = f; t.SampleDesc.Count = 1; t.BindFlags = bind; t.MiscFlags = misc; if (FAILED(d->CreateTexture2D(&t, init, &x.t))) return {};
        if (bind & D3D11_BIND_SHADER_RESOURCE) d->CreateShaderResourceView(x.t.Get(), nullptr, &x.s); if (bind & D3D11_BIND_RENDER_TARGET) { D3D11_RENDER_TARGET_VIEW_DESC r{}; r.Format = f; r.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D; d->CreateRenderTargetView(x.t.Get(), &r, &x.r); } return x;
    }
    Tex Upload(const std::vector<BYTE>& px, int w, int h) { Tex x = Make(w, h, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, D3D11_RESOURCE_MISC_GENERATE_MIPS, 0); if (!x.t) return {}; c->UpdateSubresource(x.t.Get(), 0, nullptr, px.data(), w * 4, 0); c->GenerateMips(x.s.Get()); return x; }
    Tex Load(const wchar_t* name) {                                                       // PNG：颜色已经预乘，原样读，不许再乘一次
        std::vector<BYTE> disk; if (!folder.empty()) if (FILE* f = _wfopen((folder + L"\\" + name + L".png").c_str(), L"rb")) { fseek(f, 0, SEEK_END); disk.resize(ftell(f)); fseek(f, 0, SEEK_SET); if (fread(disk.data(), 1, disk.size(), f) != disk.size()) disk.clear(); fclose(f); }
        auto raw = disk.empty() ? Raw(name) : std::pair<const void*, size_t>{ disk.data(), disk.size() }; ComPtr<IWICImagingFactory> f; ComPtr<IWICStream> s; ComPtr<IWICBitmapDecoder> dec; ComPtr<IWICBitmapFrameDecode> fr; ComPtr<IWICFormatConverter> cv; UINT w = 0, h = 0;
        if (!raw.first || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) || FAILED(f->CreateStream(&s)) || FAILED(s->InitializeFromMemory((BYTE*)raw.first, (DWORD)raw.second)) || FAILED(f->CreateDecoderFromStream(s.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec)) || FAILED(dec->GetFrame(0, &fr)) || FAILED(fr->GetSize(&w, &h)) || FAILED(f->CreateFormatConverter(&cv)) || FAILED(cv->Initialize(fr.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return {};
        std::vector<BYTE> px((size_t)w * h * 4); if (FAILED(cv->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data()))) return {};
        return Upload(px, (int)w, (int)h);
    }
    void Pass(ID3D11PixelShader* ps, ID3D11RenderTargetView* r, const D3D11_RECT* cut = nullptr) { ID3D11ShaderResourceView* no[18]{}; c->PSSetShaderResources(0, 18, no); c->OMSetRenderTargets(1, &r, nullptr); c->PSSetShader(ps, nullptr, 0); Bind(); D3D11_RECT all{ 0, 0, W, H }; c->RSSetScissorRects(1, cut ? cut : &all); c->Draw(3, 0); c->OMSetRenderTargets(0, nullptr, nullptr); }
    void Bind() { ID3D11ShaderResourceView* s[18] = { back.s.Get(), fig[pa].s.Get(), fig[pb].s.Get(), map[pa].s.Get(), map[pb].s.Get(), shut.s.Get(), field.s.Get(), scene.s.Get(), gain.s.Get(), flat[0].s.Get(), flat[1].s.Get(), flatShut.s.Get(), white.s.Get(), bend.Get(), hand[0].s.Get(), hand[1].s.Get(), hand[2].s.Get(), leftPic.s.Get() };
        ID3D11RenderTargetView* r = nullptr; c->OMGetRenderTargets(1, &r, nullptr); if (r == back.r.Get()) s[0] = nullptr; if (r == scene.r.Get()) s[7] = nullptr; if (r) r->Release(); c->PSSetShaderResources(0, 18, s); }
    int pa = 0, pb = 0;
public:
    HRESULT lost = S_OK; std::wstring folder; bool deep = false;                          // folder：先从这里找画（出片用的大图）；deep：离屏输出用 10 位
    bool Open(ID3D11Device* dev, HWND w) {                                                // w 为空：只给测试用，画在贴图里
        d = dev; d->GetImmediateContext(&c); if (!pen.Open(d.Get())) return false;
        if (FAILED(d->CreateVertexShader(g_Full, sizeof g_Full, nullptr, &vs)) || FAILED(d->CreatePixelShader(g_Back, sizeof g_Back, nullptr, &psBack)) || FAILED(d->CreatePixelShader(g_Scene0, sizeof g_Scene0, nullptr, &psScene[0])) || FAILED(d->CreatePixelShader(g_Scene1, sizeof g_Scene1, nullptr, &psScene[1])) || FAILED(d->CreatePixelShader(g_Scene2, sizeof g_Scene2, nullptr, &psScene[2])) || FAILED(d->CreatePixelShader(g_Scene3, sizeof g_Scene3, nullptr, &psScene[3])) || FAILED(d->CreatePixelShader(g_Scene4, sizeof g_Scene4, nullptr, &psScene[4])) || FAILED(d->CreatePixelShader(g_Scene5, sizeof g_Scene5, nullptr, &psScene[5])) || FAILED(d->CreatePixelShader(g_Light, sizeof g_Light, nullptr, &psLight))) return false;
        D3D11_BUFFER_DESC b{ sizeof(Consts), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER }; D3D11_SAMPLER_DESC s{}; s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; s.MaxLOD = D3D11_FLOAT32_MAX; if (FAILED(d->CreateBuffer(&b, nullptr, &cb)) || FAILED(d->CreateSamplerState(&s, &smp))) return false;
        D3D11_RASTERIZER_DESC rd{ D3D11_FILL_SOLID, D3D11_CULL_NONE }; rd.ScissorEnable = TRUE; d->CreateRasterizerState(&rd, &rs);
        if (w) { ComPtr<IDXGIDevice> dx; d.As(&dx); if (FAILED(DCompositionCreateDevice(dx.Get(), IID_PPV_ARGS(&dc))) || FAILED(dc->CreateTargetForHwnd(w, TRUE, &tg)) || FAILED(dc->CreateVisual(&vis)) || FAILED(tg->SetRoot(vis.Get()))) return false; }
        return true;
    }
    bool Size(int w, int h) {
        if (w == W && h == H) return true; W = w; H = h; back = {}; scene = {}; out = {}; flat[0] = flat[1] = flatShut = {}; flatKey[0].clear(); flatKey[1].clear(); const UINT rw = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        back = Make(w, h, DXGI_FORMAT_R10G10B10A2_UNORM, rw); scene = Make(w, h, DXGI_FORMAT_R10G10B10A2_UNORM, rw, D3D11_RESOURCE_MISC_GENERATE_MIPS, 6); gain = Make(w, 1, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE); if (!back.t || !scene.t || !gain.t) return false;
        if (!dc) { out = Make(w, h, deep ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_RENDER_TARGET); return !!out.t; }
        if (sc) return SUCCEEDED(lost = sc->ResizeBuffers(2, w, h, DXGI_FORMAT_UNKNOWN, 0));
        ComPtr<IDXGIDevice> dx; ComPtr<IDXGIAdapter> ad; ComPtr<IDXGIFactory2> f; d.As(&dx); dx->GetAdapter(&ad); ad->GetParent(IID_PPV_ARGS(&f)); ComPtr<IDXGIDevice1> d1; if (SUCCEEDED(d.As(&d1))) d1->SetMaximumFrameLatency(1);
        DXGI_SWAP_CHAIN_DESC1 s{}; s.Width = w; s.Height = h; s.Format = DXGI_FORMAT_B8G8R8A8_UNORM; s.SampleDesc.Count = 1; s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; s.BufferCount = 2; s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL; s.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED; s.Scaling = DXGI_SCALING_STRETCH;
        return SUCCEEDED(f->CreateSwapChainForComposition(d.Get(), &s, nullptr, &sc)) && SUCCEEDED(vis->SetContent(sc.Get())) && SUCCEEDED(dc->Commit());
    }
    // 把某种样子的画读进来；左边那张视场所有样子共用
    std::wstring why; bool full = false, leftFull = false; int mw = 0, mh = 0;                                                 // 自己的画：读不了的原因，和它的大小
    bool Paints(int f, const std::wstring& picture = {}, const std::wstring& closed = {}, int stamp = 0) {
        if (formOf == f && pictureOf == picture && stampOf == stamp && fig[0].t && field.t) return true; pictureOf = picture; stampOf = stamp; why.clear(); const double t = Secs(); for (auto& x : fig) x = {}; for (auto& x : map) x = {}; for (auto& x : hand) x = {}; shut = white = {}; formOf = f; if (!field.t && !(field = Load(L"p_field")).t) return false;
        if (f == DESK) {
            static const wchar_t* n[2] = { L"p_look", L"p_write" }, *m[2] = { L"m_look", L"m_write" }, *q[3] = { L"p_arm_up", L"p_arm_down", L"p_desk" }; for (int i = 0; i < 2; i++) { fig[i] = Load(n[i]); map[i] = Load(m[i]); if (!fig[i].t || !map[i].t) return false; } for (int i = 0; i < 3; i++) if (!(hand[i] = Load(q[i])).t) return false; shut = Load(L"p_shut"); white = Load(L"p_white"); if (!shut.t || !white.t) return false;
            if (!bend) { auto r = Raw(L"p_morph"); D3D11_TEXTURE3D_DESC q{ 96, 144, 9, 1, DXGI_FORMAT_R16G16B16A16_SNORM, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE }; D3D11_SUBRESOURCE_DATA sd{ r.first, 96 * 8, 96 * 8 * 144 }; ComPtr<ID3D11Texture3D> v; if (r.second != 96 * 144 * 9 * 8 || FAILED(d->CreateTexture3D(&q, &sd, &v)) || FAILED(d->CreateShaderResourceView(v.Get(), nullptr, &bend))) return false; }
        } else if (f == MINE) {
            Own o; if (!o.Load(picture, closed)) { why = o.why; formOf = -1; return false; } why = o.why; full = o.full; mw = o.w; mh = o.h; fig[0] = Upload(o.art, o.w, o.h); if (!o.shut.empty()) { shut = Upload(o.shut, o.w, o.h); map[0] = Upload(o.lid, o.lw, o.lh); } if (!fig[0].t) return false;
        } else {
            static const wchar_t* N[FORMS][5] = { {}, { L"moon_a", L"moon_b", L"moon_m", L"moon_l", L"moon_s" }, { L"night_a", L"night_b", L"night_m", L"night_l", nullptr }, { L"dawn_a", L"dawn_b", L"dawn_m", L"dawn_l", L"dawn_s" }, { L"plate_a", nullptr, L"plate_m", L"plate_l", L"plate_s" } }; auto& n = N[f];
            fig[0] = Load(n[0]); if (n[1]) fig[1] = Load(n[1]); map[0] = Load(n[2]); map[1] = Load(n[3]); if (n[4]) shut = Load(n[4]); if (!fig[0].t || (n[1] && !fig[1].t) || !map[0].t || !map[1].t || (n[4] && !shut.t)) return false;
        }
        Log("样子 %d 的画读进来了，用了 %.0f ms", f, (Secs() - t) * 1000); return true;
    }
    // 左边换成的图。path 为空就是还用透镜；读不了返回 false，原因在 why
    int lw = 0, lh = 0;
    bool Left(const std::wstring& path, int stamp) {
        if (path == leftOf && stamp == leftStamp && (path.empty() || leftPic.t)) return true; leftOf = path; leftStamp = stamp; leftPic = {}; if (path.empty()) return true; const double t = Secs(); Own o; if (!o.Load(path, L"", true)) { why = o.why; leftOf.clear(); return false; }
        lw = o.w; lh = o.h; leftFull = o.full; leftPic = Upload(o.art, o.w, o.h); Log("左边的图读进来了，用了 %.0f ms", (Secs() - t) * 1000); return !!leftPic.t;
    }
    // 平涂：某个姿势的整张场景画进第 slot 张
    bool FlatScene(int slot, const View& v) {
        char key[80]; snprintf(key, 80, "%d %d %.2f %d %d", v.w, v.h, v.dpr, v.pose, v.frame); if (flatKey[slot] == key) return true; if (flatKey[1 - slot] == key) { std::swap(flat[0], flat[1]); std::swap(flatKey[0], flatKey[1]); return true; }
        const UINT rw = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; if (!flat[slot].t) flat[slot] = Make(v.w, v.h, DXGI_FORMAT_B8G8R8A8_UNORM, rw); RECT e; if (!flat[slot].t || !pen.Flat(flat[slot].t.Get(), v, true, &e)) return false;        // 先画一张闭着眼的，把眼睛那一小块抄走
        if (e.right > e.left) { eye = e; flatShut = Make(e.right - e.left, e.bottom - e.top, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_SHADER_RESOURCE); D3D11_BOX b{ (UINT)e.left, (UINT)e.top, 0, (UINT)e.right, (UINT)e.bottom, 1 }; c->CopySubresourceRegion(flatShut.t.Get(), 0, 0, 0, 0, flat[slot].t.Get(), 0, &b); }
        if (!pen.Flat(flat[slot].t.Get(), v, false, nullptr)) return false; flatKey[slot] = key; return true;
    }
    bool Draw(Consts& k, Pose a, Pose b, const std::vector<float>& g, bool redoBack, bool present = true) {
        if (formOf > 0) { pa = 0; pb = 1; } else { pa = a == WRITE; pb = b == WRITE; }
        k.flatEye[0] = (float)eye.left; k.flatEye[1] = (float)eye.top; k.flatEye[2] = (float)eye.right; k.flatEye[3] = (float)eye.bottom;
        c->UpdateSubresource(cb.Get(), 0, nullptr, &k, 0, 0); c->UpdateSubresource(gain.t.Get(), 0, nullptr, g.data(), (UINT)g.size() * 4, 0); ID3D11Buffer* cbs = cb.Get(); ID3D11SamplerState* ss = smp.Get(); D3D11_VIEWPORT vp{ 0, 0, (float)W, (float)H, 0, 1 };
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->IASetInputLayout(nullptr); c->VSSetShader(vs.Get(), nullptr, 0); c->PSSetConstantBuffers(0, 1, &cbs); c->PSSetSamplers(0, 1, &ss); c->RSSetViewports(1, &vp); c->RSSetState(rs.Get());
        if (redoBack && !k.flat) Pass(psBack.Get(), back.r.Get()); Pass(psScene[k.flat ? 0 : std::max(formOf, 0)].Get(), scene.r.Get()); c->GenerateMips(scene.s.Get());
        if (!sc) { Pass(psLight.Get(), out.r.Get()); return true; }
        ComPtr<ID3D11Texture2D> bb; ComPtr<ID3D11RenderTargetView> r; if (FAILED(lost = sc->GetBuffer(0, IID_PPV_ARGS(&bb))) || FAILED(lost = d->CreateRenderTargetView(bb.Get(), nullptr, &r))) return false; Pass(psLight.Get(), r.Get()); ID3D11ShaderResourceView* no[18]{}; c->PSSetShaderResources(0, 18, no);
        if (!present) return true; lost = sc->Present(1, 0); return SUCCEEDED(lost);
    }
    bool Clear() { if (!sc) return true; ComPtr<ID3D11Texture2D> bb; ComPtr<ID3D11RenderTargetView> r; if (FAILED(sc->GetBuffer(0, IID_PPV_ARGS(&bb))) || FAILED(d->CreateRenderTargetView(bb.Get(), nullptr, &r))) return false; const float z[4]{}; c->ClearRenderTargetView(r.Get(), z); return SUCCEEDED(lost = sc->Present(1, 0)); }
    bool Read(std::vector<u32>& o, RECT cut = {}) {                                       // 离屏时把结果读回来；cut 为空就是整张
        if (cut.right <= cut.left) cut = { 0, 0, W, H }; const int w = cut.right - cut.left, h = cut.bottom - cut.top; D3D11_TEXTURE2D_DESC t; out.t->GetDesc(&t); t.Width = w; t.Height = h; t.Usage = D3D11_USAGE_STAGING; t.BindFlags = 0; t.CPUAccessFlags = D3D11_CPU_ACCESS_READ; D3D11_MAPPED_SUBRESOURCE m;
        if (!stage_.t || stage_.w != w || stage_.h != h) { stage_ = {}; stage_.w = w; stage_.h = h; if (FAILED(d->CreateTexture2D(&t, nullptr, &stage_.t))) return false; } D3D11_BOX b{ (UINT)cut.left, (UINT)cut.top, 0, (UINT)cut.right, (UINT)cut.bottom, 1 }; c->CopySubresourceRegion(stage_.t.Get(), 0, 0, 0, 0, out.t.Get(), 0, &b);
        if (FAILED(c->Map(stage_.t.Get(), 0, D3D11_MAP_READ, 0, &m))) return false; o.resize((size_t)w * h); for (int y = 0; y < h; y++) memcpy(&o[(size_t)y * w], (BYTE*)m.pData + (size_t)y * m.RowPitch, (size_t)w * 4); c->Unmap(stage_.t.Get(), 0); return true;
    }
    void Drop() { for (auto& x : fig) x = {}; for (auto& x : map) x = {}; for (auto& x : hand) x = {}; leftPic = {}; leftOf.clear(); shut = white = back = scene = field = gain = flat[0] = flat[1] = flatShut = {}; flatKey[0].clear(); flatKey[1].clear(); formOf = -1; W = H = 0; c->ClearState(); c->Flush(); }     // 好一会儿没人看：贴图全放掉
};
