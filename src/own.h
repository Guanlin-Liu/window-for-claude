// 自己的画：放一张深色底（或透明底）的图就能用，再放一张同样大小的“_闭眼”就会眨眼。
// 这扇窗只加光，所以深色底不用抠：减掉底色，剩下的就是该加的光。这里只算像素，不碰显卡；test/own_check.cpp 拿几张图来试它。
#pragma once
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

struct Own {
    int w = 0, h = 0, lw = 0, lh = 0; std::vector<BYTE> art, shut, lid; bool full = false; std::wstring why; // full：外侧（离正文远的那一边）一直画到了边，要贴着窗口边放； art：减掉底色、预乘的 BGRA；shut：闭着眼的（没有就是空的）；lid：四分之一大小，红 = 归眼皮管的地方，绿 = 在两条睫毛线之间的哪里（0 睁着那条，1 合上那条，存成三分之一），蓝 = 两条线隔多远；why：不能用的原因
    static constexpr int TALL = 2784, WIDE = 2784;                                        // 再大也只留这么大
private:
    using Px = std::vector<BYTE>; template <class T> using Com = Microsoft::WRL::ComPtr<T>;
    static bool Read(const std::wstring& path, int fitW, int fitH, int& w, int& h, Px& px) {      // fitW > 0：缩放到正好这么大
        Com<IWICImagingFactory> f; Com<IWICBitmapDecoder> d; Com<IWICBitmapFrameDecode> fr; Com<IWICFormatConverter> cv; Com<IWICBitmapScaler> sc; UINT a = 0, b = 0;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) || FAILED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) || FAILED(d->GetFrame(0, &fr)) || FAILED(fr->GetSize(&a, &b)) || !a || !b) return false;
        double k = fitW > 0 ? 1 : std::min({ 1., (double)WIDE / a, (double)TALL / b }); w = fitW > 0 ? fitW : std::max(1, (int)std::lround(a * k)); h = fitW > 0 ? fitH : std::max(1, (int)std::lround(b * k)); if (FAILED(f->CreateFormatConverter(&cv)) || FAILED(cv->Initialize(fr.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
        px.resize((size_t)w * h * 4); if ((UINT)w == a && (UINT)h == b) return SUCCEEDED(cv->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data()));
        return SUCCEEDED(f->CreateBitmapScaler(&sc)) && SUCCEEDED(sc->Initialize(cv.Get(), w, h, WICBitmapInterpolationModeFant)) && SUCCEEDED(sc->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data()));
    }
    static void Blur(std::vector<float>& v, int w, int h, int r) {                        // 两遍盒式平均，够软就行
        std::vector<float> t(v.size()); for (int pass = 0; pass < 2; pass++) {
            for (int y = 0; y < h; y++) { float s = 0; for (int x = -r; x < w; x++) { if (x + r < w) s += v[(size_t)y * w + x + r]; if (x - r - 1 >= 0) s -= v[(size_t)y * w + x - r - 1]; if (x >= 0) t[(size_t)y * w + x] = s / (2 * r + 1); } }
            for (int x = 0; x < w; x++) { float s = 0; for (int y = -r; y < h; y++) { if (y + r < h) s += t[(size_t)(y + r) * w + x]; if (y - r - 1 >= 0) s -= t[(size_t)(y - r - 1) * w + x]; if (y >= 0) v[(size_t)y * w + x] = s / (2 * r + 1); } } }
    }
    static float Soft(float a, float b, float x) { x = std::clamp((x - a) / (b - a), 0.f, 1.f); return x * x * (3 - 2 * x); }
public:
    bool Load(const std::wstring& path, const std::wstring& closed, bool left = false) {      // left：放在左边的图，靠正文的那一边是右边，淡出也就反过来
        *this = {}; Px p; if (!Read(path, 0, 0, w, h, p)) { why = L"这张图读不出来（支持 PNG、JPG、BMP、WEBP）"; return false; } if (w < 200 || h < 300) { why = L"这张图太小了，至少要 200 x 300"; return false; } const size_t n = (size_t)w * h;
        // 有没有透明：透明的地方超过百分之二就按透明底算；不然就把四周最常见的颜色当成底色
        size_t clear = 0; for (size_t i = 0; i < n; i++) clear += p[i * 4 + 3] < 250; const bool see = clear > n / 50; float bg[3]{};
        if (!see) { std::vector<BYTE> e[3]; const int m = std::max(4, std::min(w, h) / 60); for (int y = 0; y < h * 2 / 3; y += 3) for (int x = 0; x < w; x += 3) if (y < m || ((x < m || x >= w - m) && y < h / 2)) for (int c = 0; c < 3; c++) e[c].push_back(p[((size_t)y * w + x) * 4 + c]); for (int c = 0; c < 3; c++) { std::nth_element(e[c].begin(), e[c].begin() + e[c].size() / 2, e[c].end()); bg[c] = e[c][e[c].size() / 2]; } }
        if (!see && .1f * bg[0] + .6f * bg[1] + .3f * bg[2] > 70) { why = L"底色太亮。这扇窗只会加光，请用接近黑色的底，或者透明底"; return false; }
        { int on = 0, all = 0; for (int y = h / 12; y < h; y += 4) { float d = 0; for (int i = 2; i < 10; i++) { const BYTE* a = &p[((size_t)y * w + (left ? i : w - 1 - i)) * 4]; for (int c = 0; c < 3; c++) d = std::max(d, see ? a[c] * a[3] / 255.f : std::fabs(a[c] - bg[c])); } on += d > 45; all++; } full = on > all * .06f; }
        auto light = [&](const Px& q, Px& o) { o.resize(n * 4); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            const BYTE* a = &q[((size_t)y * w + x) * 4]; float d = 0, al; for (int c = 0; c < 3; c++) d = std::max(d, std::fabs(a[c] - bg[c])); al = see ? a[3] / 255.f : std::min(1.f, d / 25);      // 25 是 Claude 深色页面的底：比它暗的地方正好一点光都不加，往黑里淡的时候不会中途又亮起来
            const float in = (left ? w - x : x + 1) / (w * .035f), out = full ? 1 : (left ? x + 1 : w - x) / (w * .012f); float edge = std::min({ 1.f, in, out, (y + 1) / (h * .012f) }); al *= edge * edge * (3 - 2 * edge); BYTE* b = &o[((size_t)y * w + x) * 4];                                              // 边上淡出，别留一条硬边
            for (int c = 0; c < 3; c++) b[c] = (BYTE)std::clamp((see ? a[c] * al : (a[c] - bg[c] * (1 - al)) * std::min(1.f, edge)) + .5f, 0.f, 255.f); b[3] = (BYTE)(al * 255 + .5f); } };
        light(p, art); int cw, ch; Px c; if (closed.empty() || !Read(closed, w, h, cw, ch, c)) return true;
        // 闭眼那张：和睁眼的不一样的地方，就是眼皮。先在四分之一大小上找，免得一粒噪点也算
        const int W = w / 4, H = h / 4; std::vector<float> m((size_t)W * H); float off[3]; { std::vector<short> v; for (int k = 0; k < 3; k++) { v.clear(); for (size_t i = 0; i < n; i += 37) v.push_back(short(p[i * 4 + k] - c[i * 4 + k])); std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); off[k] = v[v.size() / 2]; } }        // 整体色差先抵掉
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { float s[3]{}; for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) { const size_t z = ((size_t)(y * 4 + j) * w + x * 4 + i) * 4 + k; s[k] += p[z] - c[z] - off[k]; } m[(size_t)y * W + x] = std::max({ std::fabs(s[0]), std::fabs(s[1]), std::fabs(s[2]) }) / 16; }
        // 从变得最多的地方往外长，长到几乎没变为止。眼睛只占很小一块，所以大多数地方的差就是两张图本来的噪声
        Blur(m, W, H, 1); std::vector<float> t = m; const size_t q9 = t.size() * 9 / 10; std::nth_element(t.begin(), t.begin() + q9, t.end()); const float low = std::max(2.5f, t[q9] * 2.5f), high = std::max(12.f, low * 2); std::vector<int> far_((size_t)W * H, -1), go; const int most = std::max(W, H) / 10;
        for (int i = 0; i < W * H; i++) if (m[i] > high) { far_[i] = 0; go.push_back(i); } if (go.size() < 12) return true;
        for (size_t n = 0; n < go.size(); n++) { const int i = go[n], x = i % W, y = i / W; if (far_[i] >= most) continue; const int k[4] = { x > 0 ? i - 1 : -1, x < W - 1 ? i + 1 : -1, y > 0 ? i - W : -1, y < H - 1 ? i + W : -1 }; for (int j : k) if (j >= 0 && far_[j] < 0 && m[j] > low) { far_[j] = far_[i] + 1; go.push_back(j); } }
        if (go.size() > (size_t)W * H / 4) { why = L"闭眼那张和睁眼的差得太多，先不眨眼。两张要同样大小，除了眼睛别处都不要动"; return true; }
        std::vector<float> on((size_t)W * H); for (int i : go) on[i] = 1; Blur(on, W, H, 2); for (auto& v : on) v = v > .12f ? 1.f : 0.f;                              // 填掉小洞，往外多要一圈
        // 每只眼睛量两条线：睁着时眼睛的上缘、合上时的睫毛。眼皮就带着睫毛从上面那条走到下面那条
        auto dark = [&](const Px& q, int x, int y) { float v = 0; for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) { const BYTE* a = &q[((size_t)(y * 4 + j) * w + x * 4 + i) * 4]; v += .1f * a[0] + .6f * a[1] + .3f * a[2]; } return v / 16; };
        std::vector<float> down((size_t)W * H), way((size_t)W * H); std::vector<char> done((size_t)W * H); for (int i0 = 0; i0 < W * H; i0++) { if (on[i0] < .5f || done[i0]) continue; std::vector<int> eye{ i0 }; done[i0] = 1; for (size_t n = 0; n < eye.size(); n++) { const int i = eye[n], x = i % W, y = i / W; for (int j : { x > 0 ? i - 1 : i, x < W - 1 ? i + 1 : i, y > 0 ? i - W : i, y < H - 1 ? i + W : i }) if (!done[j] && on[j] > .5f) { done[j] = 1; eye.push_back(j); } }
            std::vector<int> top(W, H), end(W, -1); int a = W, b = -1, most_ = 0; for (int i : eye) { const int x = i % W, y = i / W; top[x] = std::min(top[x], y); end[x] = std::max(end[x], y); a = std::min(a, x); b = std::max(b, x); } for (int x = a; x <= b; x++) most_ = std::max(most_, end[x] - top[x]);
            // 一列一列地量，再拟合成抛物线（离得太远的不算），这样睫毛尖、头发挡住一点都不要紧
            auto fit = [&](const std::vector<float>& yy, const std::vector<float>& ww, std::vector<float>& out) {
                const float mid = (a + b) / 2.f, half = std::max(1.f, (b - a) / 2.f); double c[3]{}; int got = 0; for (int x = a; x <= b; x++) got += ww[x] > 0; if (got < std::max(4.f, (b - a) * .35f)) return false;
                for (int turn = 0; turn < 4; turn++) { double M[3][4]{}; for (int x = a; x <= b; x++) if (ww[x] > 0) { const double u = (x - mid) / half, p[3] = { 1, u, u * u }; if (turn && std::fabs(c[0] + c[1] * u + c[2] * u * u - yy[x]) > std::max(1.5, most_ * (.30 - .07 * turn))) continue; for (int r = 0; r < 3; r++) { for (int k = 0; k < 3; k++) M[r][k] += ww[x] * p[r] * p[k]; M[r][3] += ww[x] * p[r] * yy[x]; } }
                    for (int r = 0; r < 3; r++) { if (std::fabs(M[r][r]) < 1e-3) return false; for (int k = 0; k < 3; k++) if (k != r) { const double f = M[k][r] / M[r][r]; for (int j = 0; j < 4; j++) M[k][j] -= f * M[r][j]; } } for (int r = 0; r < 3; r++) c[r] = M[r][3] / M[r][r]; }
                for (int x = a; x <= b; x++) { const double u = std::clamp((x - mid) / half, -.9f, .9f); out[x] = (float)(c[0] + c[1] * u + c[2] * u * u); } return true; };
            std::vector<float> yo(W), yc(W), y1(W), y2(W), y3(W), w1(W), w3(W); float peak = 0; for (int i : eye) peak = std::max(peak, m[i]);
            for (int x = a; x <= b; x++) { const float cut = std::max(high, peak * .30f); int t = -1, e = -1; for (int y = top[x]; y <= end[x]; y++) if (m[(size_t)y * W + x] > cut) { if (t < 0) t = y; e = y; } if (e - t < 4) continue; y1[x] = t + 1.f; y2[x] = (float)e; w1[x] = (float)(e - t);      // 眼睛的上缘和下缘：两张图从哪里开始、到哪里为止明显不一样
                float lo = 999, sum = 0; int n_ = 0; for (int y = t + (e - t) * 35 / 100; y <= std::min(e + 2, H - 1); y++) { const float v = dark(c, x, y); sum += v; n_++; if (v < lo) { lo = v; y3[x] = (float)y; } } w3[x] = std::max(0.f, sum / n_ - lo - 10); }
            if (!fit(y1, w1, yo) || !fit(y2, w1, yc)) { for (int x = a; x <= b; x++) { yo[x] = top[x] + (end[x] - top[x]) * .2f; yc[x] = top[x] + (end[x] - top[x]) * .7f; } } else { std::vector<float> lash(W); const bool ok = fit(y3, w3, lash); for (int x = a; x <= b; x++) { const float est = yo[x] + (yc[x] - yo[x]) * .72f; yc[x] = ok ? std::clamp(lash[x], yo[x] + (yc[x] - yo[x]) * .35f, yc[x] + 2) : est; } }      // 合上那条线：睫毛（最暗的一行）；没有睫毛就按眼睛的七成高估
            for (int y = 0; y < H; y++) for (int x = std::max(0, a - 6); x <= std::min(W - 1, b + 6); x++) { const int k = std::clamp(x, a, b); if (end[k] < 0 || y < top[k] - 6 || y > end[k] + 6) continue; const float go_ = std::max(1.5f, yc[k] - yo[k]); down[(size_t)y * W + x] = std::clamp(((y - yo[k]) / go_ + 1) / 3, 0.f, 1.f); way[(size_t)y * W + x] = std::min(1.f, go_ * 4 / 255); } }
        Blur(on, W, H, 1); lid.resize((size_t)W * H * 4); for (int i = 0; i < W * H; i++) { lid[i * 4 + 2] = (BYTE)(on[i] * 255 + .5f); lid[i * 4 + 1] = (BYTE)(down[i] * 255 + .5f); lid[i * 4] = (BYTE)(way[i] * 255 + .5f); lid[i * 4 + 3] = 255; } lw = W; lh = H;
        for (size_t i = 0; i < n; i++) for (int k = 0; k < 3; k++) c[i * 4 + k] = (BYTE)std::clamp(c[i * 4 + k] + off[k], 0.f, 255.f); light(c, shut);
        return true;
    }
};
