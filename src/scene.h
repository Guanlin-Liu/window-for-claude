// 用 Direct2D 画 SVG：平涂画法的整张场景，和 tools/build.py 里的 CSS 一一对应。按窗口的真实像素画，任何大小都清晰。
#pragma once
#define NOMINMAX
#include <windows.h>
#include <d3d11_4.h>
#include <d2d1_3.h>
#include <d2d1_3helper.h>
#include <d2d1svg.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include <algorithm>
#include <atomic>
using Microsoft::WRL::ComPtr; using u32 = uint32_t; using u8 = uint8_t;
namespace D = D2D1;

// 各段各花了多少处理器时间（每分钟在日志里记一行）
struct Clock { std::atomic<long long> t{ 0 }; std::atomic<int> n{ 0 }; }; inline Clock clk[5];      // 0 取画面 1 分析 2 跟窗口 3 看有没有被盖住 4 画
struct Timed { Clock& c; ULONG64 a; Timed(int i) : c(clk[i]) { QueryThreadCycleTime(GetCurrentThread(), &a); } ~Timed() { ULONG64 b; QueryThreadCycleTime(GetCurrentThread(), &b); c.t += b - a; c.n++; } };
enum Pose { LOOK, WRITE, TOUCH };
struct View { int w = 0, h = 0; float dpr = 1; Pose pose = LOOK; int frame = 0; };

inline std::pair<const void*, size_t> Raw(const wchar_t* name) {
    HRSRC r = FindResourceW(nullptr, name, MAKEINTRESOURCEW(10)); if (!r) return { nullptr, 0 }; return { LockResource(LoadResource(nullptr, r)), SizeofResource(nullptr, r) };
}
inline std::string Resource(const wchar_t* name) { auto r = Raw(name); return std::string((const char*)r.first, r.second); }

class Painter {
    ComPtr<ID2D1DeviceContext5> c; D::Matrix3x2F px; HRESULT err = S_OK;                  // px：CSS 像素 → 真实像素
    void Svg(const std::string& s, const D::Matrix3x2F& m, float opacity = 1) {
        if (s.empty()) { err = E_FAIL; return; }
        ComPtr<IStream> st; st.Attach(SHCreateMemStream((const BYTE*)s.data(), (UINT)s.size()));
        ComPtr<ID2D1SvgDocument> d; HRESULT r = c->CreateSvgDocument(st.Get(), D::SizeF(20000, 20000), &d); if (FAILED(r)) { err = r; return; }
        c->SetTransform(m * px);
        if (opacity < 1) c->PushLayer(D::LayerParameters1(D::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D::IdentityMatrix(), opacity), nullptr);
        c->DrawSvgDocument(d.Get());
        if (opacity < 1) c->PopLayer();
    }
    void Svg(const wchar_t* name, const D::Matrix3x2F& m, float opacity = 1) { Svg(Resource(name), m, opacity); }
    ComPtr<ID2D1GradientStopCollection> Stops(std::initializer_list<D2D1_GRADIENT_STOP> s) { ComPtr<ID2D1GradientStopCollection> g; c->CreateGradientStopCollection(s.begin(), (UINT)s.size(), &g); return g; }
    static D::Matrix3x2F T(float x, float y) { return D::Matrix3x2F::Translation(x, y); }
    static D::Matrix3x2F S(float x, float y) { return D::Matrix3x2F::Scale(x, y); }
    bool Aim(ID3D11Texture2D* t) {
        ComPtr<IDXGISurface> s; ComPtr<ID2D1Bitmap1> b; if (FAILED(t->QueryInterface(IID_PPV_ARGS(&s))) || FAILED(c->CreateBitmapFromDxgiSurface(s.Get(), D::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &b))) return false;
        c->SetTarget(b.Get()); c->SetDpi(96, 96); err = S_OK; return true;
    }
    bool Done() { HRESULT r = c->EndDraw(); c->SetTarget(nullptr); return SUCCEEDED(r) && SUCCEEDED(err); }
public:
    bool Open(ID3D11Device* d) {
        ComPtr<ID2D1Factory6> f; ComPtr<IDXGIDevice> dx; ComPtr<ID2D1Device5> dev;
        return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, f.GetAddressOf())) && SUCCEEDED(d->QueryInterface(IID_PPV_ARGS(&dx))) && SUCCEEDED(f->CreateDevice(dx.Get(), &dev)) && SUCCEEDED(dev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &c));
    }
    // 平涂的整张场景。blink：闭着眼；eye：眼睛那一小块在哪（低头写字时没有）
    bool Flat(ID3D11Texture2D* t, const View& v, bool blink, RECT* eye) {
        if (!Aim(t)) return false; D::Matrix3x2F fig; c->BeginDraw(); All(v, blink, fig); if (!Done()) return false; if (!eye) return true; *eye = {}; if (v.pose == WRITE) return true;
        auto p = (fig * px).TransformPoint({ 780, 570 }), q = (fig * px).TransformPoint({ 1350, 880 }); RECT r{ std::max(0L, (LONG)p.x - 2), std::max(0L, (LONG)p.y - 2), std::min((LONG)v.w, (LONG)q.x + 3), std::min((LONG)v.h, (LONG)q.y + 3) }; if (r.right > r.left && r.bottom > r.top) *eye = r; return true;
    }
private:
    void All(const View& v, bool blink, D::Matrix3x2F& fig) {
        const float W = v.w / v.dpr, H = v.h / v.dpr, vw = W / 100, vh = H / 100; const bool tall = W <= H; px = S(v.dpr, v.dpr);
        ComPtr<ID2D1LinearGradientBrush> lin; ComPtr<ID2D1RadialGradientBrush> rad;
        // 天空和星
        c->SetTransform(px);
        c->CreateLinearGradientBrush(D::LinearGradientBrushProperties({ 0, 0 }, { 0, H }), Stops({ { 0, D::ColorF(0x080d1e) }, { .55f, D::ColorF(0x0f1833) }, { 1, D::ColorF(0x1a2447) } }).Get(), &lin); c->FillRectangle({ 0, 0, W, H }, lin.Get());
        { float s = std::max(W / 1600, H / 900); auto m = S(s, s) * T((W - 1600 * s) / 2, 0); Svg(L"stars", m); Svg(L"spark", m, .95f); }
        // 透镜：画布占满窗口高度时正好 38%
        const float big = 1263.158f, ls = std::min(W, H) / big; const auto lens = T(0, .36f * big) * S(ls, ls) * T(tall ? 50 * vw - 4 * vh : 25 * vw + 35, 0); Svg(L"lens", lens);
        { std::string all = Resource(L"frames"); size_t a = 0; for (int i = 0; i < v.frame; i++) a = all.find('\n', a) + 1; Svg("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"20000\" height=\"20000\" overflow=\"visible\">" + all.substr(a, all.find('\n', a) - a) + "</svg>", lens); }
        // 书桌和她：脸摆在正文栏右边那条空隙的正中
        const float tallv = 3572.093f, k1 = 27.6589f, fs = std::min(W / 2048, H / tallv); fig = S(fs, fs) * T(W - 2048 * fs, H - 3072 * fs);
        fig = tall ? fig * T(-W, -H) * S(.72f, .72f) * T(W + k1 * .72f * vh - 50 * vw, H) : fig * T(std::max(265 - 25 * vw + k1 * vh, 0.f), 0);
        Svg(v.pose == WRITE ? L"write" : v.pose == TOUCH ? L"touch" : L"look", fig); if (blink && v.pose != WRITE) Svg(L"lid", fig); Svg(L"steam1", fig, .18f); Svg(L"steam2", fig, .126f);
        // 玻璃的反光、暗角、你这边灯光的一点暖色、写在玻璃上的字
        Svg(L"shine", S(W / 100, H / 100)); c->SetTransform(px);
        c->CreateLinearGradientBrush(D::LinearGradientBrushProperties({ 0, 0 }, { 0, H }), Stops({ { .55f, D::ColorF(0x05060d, 0) }, { 1, D::ColorF(0x05060d, .42f) } }).Get(), &lin); c->FillRectangle({ 0, 0, W, H }, lin.Get());
        c->CreateRadialGradientBrush(D::RadialGradientBrushProperties({ .5f * W, 1.04f * H }, { 0, 0 }, .46f * W, .3f * H), Stops({ { 0, D::ColorF(0xe79a5c, .1f) }, { 1, D::ColorF(0xe79a5c, 0) } }).Get(), &rad); c->FillEllipse(D::Ellipse({ .5f * W, 1.04f * H }, .46f * W, .3f * H), rad.Get());
        Svg(L"notes", lens);
    }
};
