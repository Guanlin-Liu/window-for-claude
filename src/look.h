// 看一眼 Claude 窗口自己的画面，判断这一页是不是空着、东西在哪几列。
// 用 Windows 的“窗口捕获”：拿到的是那个窗口自己的内容，上面盖着什么、我加了多少光都不会混进来；窗口没变化时一帧都不给，所以闲着时不费事。
// 只取 48 行像素，只在内存里算，不保存，不联网。
#pragma once
#define WINRT_NO_SOURCE_LOCATION                                                          // 不把编译那台电脑上的文件路径写进程序里
#include "scene.h"
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <dwmapi.h>
#include <mutex>
#include <thread>
#include <atomic>
#include <memory>
#include <unordered_map>
void Log(const char* f, ...);
namespace WC = winrt::Windows::Graphics::Capture; namespace WX = winrt::Windows::Graphics::DirectX;
constexpr int ROWS = 48;                                                                   // 取几行
struct Pic { int w = 0, h = 0; std::vector<u32> px; std::vector<int> row; };

class Eye {
    struct Box {                                                                           // 回调可能在关掉之后才到，所以状态单独放一份，大家一起拿着
        std::mutex m; ComPtr<ID3D11Device> d; ComPtr<ID3D11DeviceContext> c; ComPtr<ID3D11Texture2D> st; WX::Direct3D11::IDirect3DDevice wd{ nullptr }; HWND win{}, tell{}; UINT msg = 0; bool dead = false, fresh = false; Pic pic; winrt::Windows::Graphics::SizeInt32 size{}; bool slow = false; std::atomic<int> gap{ 200 }; ULONGLONG at = 0; WC::Direct3D11CaptureFrame held{ nullptr }; HANDLE late{};      // slow：系统不能指定多久给一帧，来得太快的先攒着最后一张
        void On(WC::Direct3D11CaptureFramePool const& pool) try {
            Timed timed(0);
            auto f = pool.TryGetNextFrame(); if (!f) return; std::lock_guard g(m); if (dead) return;
            if (slow && GetTickCount64() - at < (ULONGLONG)gap) { if (held) held.Close(); held = f; SetEvent(late); return; } if (held) { held.Close(); held = nullptr; } Look(f, &pool);
        } catch (...) {}
        void Later() try { std::lock_guard g(m); if (dead || !held || GetTickCount64() - at < (ULONGLONG)gap) return; auto f = held; held = nullptr; Look(f, nullptr); } catch (...) {}
        void Look(WC::Direct3D11CaptureFrame const& f, WC::Direct3D11CaptureFramePool const* pool) {
            at = GetTickCount64(); auto now = f.ContentSize(); RECT e, r; POINT o{};
            if (GetClientRect(win, &r) && ClientToScreen(win, &o) && SUCCEEDED(DwmGetWindowAttribute(win, DWMWA_EXTENDED_FRAME_BOUNDS, &e, sizeof e))) {
                ComPtr<ID3D11Texture2D> t; auto a = f.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>(); D3D11_TEXTURE2D_DESC td{}; if (SUCCEEDED(a->GetInterface(IID_PPV_ARGS(&t)))) t->GetDesc(&td);
                const int w = r.right, h = r.bottom, ox = o.x - e.left, oy = o.y - e.top;
                if (t && w > 0 && h > ROWS && ox >= 0 && oy >= 0 && ox + w <= std::min((int)td.Width, now.Width) && oy + h <= std::min((int)td.Height, now.Height)) {
                    if (pic.w != w || pic.h != h || !st) { D3D11_TEXTURE2D_DESC s{}; s.Width = w; s.Height = ROWS; s.MipLevels = s.ArraySize = 1; s.Format = td.Format; s.SampleDesc.Count = 1; s.Usage = D3D11_USAGE_STAGING; s.CPUAccessFlags = D3D11_CPU_ACCESS_READ; st = nullptr; d->CreateTexture2D(&s, nullptr, &st); pic.w = w; pic.h = h; pic.px.assign((size_t)w * ROWS, 0); pic.row.resize(ROWS); for (int i = 0; i < ROWS; i++) pic.row[i] = (2 * i + 1) * h / (2 * ROWS); }
                    for (int i = 0; st && i < ROWS; i++) { D3D11_BOX b{ (UINT)ox, (UINT)(oy + pic.row[i]), 0, (UINT)(ox + w), (UINT)(oy + pic.row[i] + 1), 1 }; c->CopySubresourceRegion(st.Get(), 0, 0, i, 0, t.Get(), 0, &b); }
                    D3D11_MAPPED_SUBRESOURCE mp; if (st && SUCCEEDED(c->Map(st.Get(), 0, D3D11_MAP_READ, 0, &mp))) { for (int i = 0; i < ROWS; i++) memcpy(&pic.px[(size_t)i * w], (BYTE*)mp.pData + (size_t)i * mp.RowPitch, (size_t)w * 4); c->Unmap(st.Get(), 0); fresh = true; PostMessageW(tell, msg, 0, 0); }
                }
            }
            f.Close(); if (pool && (now.Width != size.Width || now.Height != size.Height)) { size = now; pool->Recreate(wd, WX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, now); }
        }
    };
    // 下面这些接口在等待的时候，会顺手把发给本线程窗口的消息也派发掉。放在主线程上，就会“关到一半又被叫进来再关一次”，自己把自己锁死
    // （真的这样卡死过）。所以全部放在单独的线程里做；主线程只说想看哪个窗口、多久看一眼，从不等它。
    struct Want { HWND win{}, tell{}; UINT msg = 0; ComPtr<ID3D11Device> d; int pace = 200; unsigned turn = 0; };
    std::mutex m; Want want; std::shared_ptr<Box> now; HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr); std::thread th; std::atomic<bool> quit{ false }; bool canPace = true;
    void Run() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded); std::shared_ptr<Box> b; WC::GraphicsCaptureItem item{ nullptr }; WC::Direct3D11CaptureFramePool pool{ nullptr }; WC::GraphicsCaptureSession ses{ nullptr }; winrt::event_token tok{}; int pace = 0; unsigned turn = 0;
        auto shut = [&] { try { if (pool && tok) pool.FrameArrived(tok); if (ses) ses.Close(); if (pool) pool.Close(); } catch (...) {} tok = {}; ses = nullptr; pool = nullptr; item = nullptr; b = nullptr; pace = 0; };
        while (WaitForSingleObject(wake, b && b->slow && b->held ? 60 : INFINITE) != WAIT_FAILED && !quit) {
            if (b && b->slow) b->Later();
            Want w; { std::lock_guard g(m); w = want; }
            if (w.turn != turn) {
                shut(); turn = w.turn; if (w.win) try {
                    b = std::make_shared<Box>(); b->d = w.d; w.d->GetImmediateContext(&b->c); b->win = w.win; b->tell = w.tell; b->msg = w.msg; b->slow = !canPace; b->gap = w.pace; b->late = wake;
                    auto in = winrt::get_activation_factory<WC::GraphicsCaptureItem, IGraphicsCaptureItemInterop>(); winrt::check_hresult(in->CreateForWindow(w.win, winrt::guid_of<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem>(), winrt::put_abi(item)));
                    ComPtr<IDXGIDevice> dx; w.d->QueryInterface(IID_PPV_ARGS(&dx)); winrt::com_ptr<::IInspectable> i; winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dx.Get(), i.put())); b->wd = i.as<WX::Direct3D11::IDirect3DDevice>(); b->size = item.Size();
                    pool = WC::Direct3D11CaptureFramePool::CreateFreeThreaded(b->wd, WX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, b->size); ses = pool.CreateCaptureSession(item); ses.IsCursorCaptureEnabled(false); try { ses.IsBorderRequired(false); } catch (...) {}
                    pace = w.pace; if (canPace) try { ses.MinUpdateInterval(std::chrono::milliseconds(w.pace)); } catch (...) {}
                    { std::lock_guard g(m); if (want.turn != turn) continue; now = b; }                                              // 开的这一会儿里又改主意了：下一圈重来
                    tok = pool.FrameArrived([b](auto const& p, auto const&) { b->On(p); }); ses.StartCapture();
                } catch (winrt::hresult_error const& e) { Log("看不了这个窗口 %08x", (unsigned)e.code().value); shut(); PostMessageW(w.tell, w.msg + 100, 0, 0); }
            } else if (ses && w.pace != pace) { pace = w.pace; b->gap = pace; if (canPace) try { ses.MinUpdateInterval(std::chrono::milliseconds(pace)); } catch (...) {} }
        }
        shut();
    }
    void Forget() { if (now) { std::lock_guard g(now->m); now->dead = true; } now = nullptr; }
public:
    void CanPace(bool yes) { canPace = yes; }
    void Open(HWND win, ID3D11Device* d, HWND tell, UINT msg) { { std::lock_guard g(m); Forget(); want.win = win; want.d = d; want.tell = tell; want.msg = msg; want.pace = 200; want.turn++; } if (!th.joinable()) th = std::thread([this] { Run(); }); SetEvent(wake); }      // 看不了的话会发 msg + 100 过来
    void Close() { { std::lock_guard g(m); if (!want.win && !now) return; Forget(); want.win = nullptr; want.d = nullptr; want.turn++; } SetEvent(wake); }
    bool Take(Pic& p) { std::shared_ptr<Box> b; { std::lock_guard g(m); b = now; } if (!b) return false; std::lock_guard g(b->m); if (!b->fresh) return false; b->fresh = false; p = b->pic; return true; }
    void Pace(int ms) { { std::lock_guard g(m); if (want.pace == ms) return; want.pace = ms; } SetEvent(wake); }                                             // 最快隔多少毫秒看一次
    void Stop() { quit = true; SetEvent(wake); if (!th.joinable()) return; if (WaitForSingleObject(th.native_handle(), 2000) == WAIT_OBJECT_0) th.join(); else th.detach(); }
};

// ---------------------------------------------------------------- 从那 48 行里看出来的
struct Seen { bool flat = false; float share = 0; u32 base = 0; int side = 0; std::vector<char> busy; float moved = 0; };
inline bool Differ(u32 a, u32 b, int t) { for (int k = 0; k < 24; k += 8) if (std::abs(int(a >> k & 255) - int(b >> k & 255)) > t) return true; return false; }
inline Seen See(const Pic& p, float dpr, float half_, float bin_, float head_, std::vector<u32>& last) {
    Seen r; const int w = p.w, h = p.h; const auto& u = p.px; int r0 = 0, r1 = ROWS; while (r0 < ROWS && p.row[r0] < (head_ + 8) * dpr) r0++; while (r1 > r0 && p.row[r1 - 1] > h - 12 * dpr) r1--; const int n = r1 - r0; if (n < 8) return r;
    // 侧栏右边那条从上到下的细线；没有线时，找左右两种底色的交界
    auto med = [&](int x) { u8 v[3][ROWS]; for (int i = 0; i < n; i++) for (int k = 0; k < 3; k++) v[k][i] = u8(u[(size_t)(r0 + i) * w + x] >> (8 * k)); u32 o = 0; for (int k = 0; k < 3; k++) { std::nth_element(v[k], v[k] + n / 2, v[k] + n); o |= (u32)v[k][n / 2] << (8 * k); } return o; };
    const int g = std::max(3, (int)(3 * dpr)), x0 = (int)(120 * dpr), x1 = (int)(w * .45f); std::vector<u32> md(x1 + g + 1); for (int x = x0 - g; x <= x1 + g; x++) md[x] = med(x);
    for (int x = x0; x < x1; x++) {
        u32 m = md[x]; if (!Differ(m, md[x - g], 9) || !Differ(m, md[x + g], 9)) continue; int same = 0; for (int i = r0; i < r1; i++) same += !Differ(u[(size_t)i * w + x], m, 4); if (same < n * .85f) continue;
        r.side = x + 1; while (r.side < x + g && !Differ(md[r.side], m, 5)) r.side++; break;
    }
    auto even = [&](int x, u32 m) { int k = 0; for (int i = r0; i < r1; i++) k += !Differ(u[(size_t)i * w + x], m, 2); return k > n * .8f; };
    for (int x = x0; !r.side && x < x1; x++) { u32 a = md[x - 1], b = md[x]; if (Differ(a, b, 2) && !Differ(a, md[x - g], 1) && !Differ(b, md[x + g], 1) && even(x - 1, a) && even(x, b)) r.side = x; }
    // 两侧空白处最多的颜色，和它占多少
    const float mid = (r.side + w) / 2.f, half = (half_ + 12) * dpr; const bool roomy = mid - half - r.side > 24 * dpr; auto gap = [&](int x) { return !roomy || x < mid - half || x > mid + half; };
    std::unordered_map<u32, int> cnt; int all = 0, best = 0, close = 0; for (int i = r0; i < r1; i++) for (int x = r.side + g; x < w; x += 6) if (gap(x)) { u32 v = u[(size_t)i * w + x] & 0xffffff; int c = ++cnt[v]; all++; if (c > best) { best = c; r.base = v; } }
    for (auto& kv : cnt) if (!Differ(kv.first, r.base, 2)) close += kv.second; r.share = all ? (float)close / all : 0; const int lum = (int(r.base & 255) + 6 * int(r.base >> 8 & 255) + 3 * int(r.base >> 16 & 255)) / 10; r.flat = lum < 90;
    // 哪几列有东西
    const float bin = bin_ * dpr; r.busy.assign((size_t)std::ceil(w / bin), 0);
    for (size_t b = 0; b < r.busy.size(); b++) { int a = std::max((int)(b * bin), r.side + g), z = std::min((int)((b + 1) * bin), w), k = 0; for (int i = r0; i < r1; i++) for (int x = a; x < z; x += 2) if (Differ(u[(size_t)i * w + x], r.base, 12)) { k++; break; } r.busy[b] = k >= 3; }
    // 正文栏里的字有没有在动
    std::vector<u32> col; for (int i = r0; i < r1; i++) for (int x = std::max(0, int(mid - half)); x < std::min((float)w, mid + half); x += 3) col.push_back(u[(size_t)i * w + x]);
    if (col.size() == last.size() && !col.empty()) { size_t k = 0; for (size_t i = 0; i < col.size(); i++) k += Differ(col[i], last[i], 16); r.moved = (float)k / col.size(); } last.swap(col); return r;
}
// 是不是同一个底色被压暗了（开了弹窗、看大图时，应用会给整页罩一层黑）
inline bool Dimmed(u32 now, u32 was) { float a = 0, b = 0; for (int k = 0; k < 24; k += 8) { float n = float(now >> k & 255), o = float(was >> k & 255); a += n * o; b += o * o; } const float f = a / std::max(b, 1.f); if (f > .86f) return false; for (int k = 0; k < 24; k += 8) if (std::fabs(f * (was >> k & 255) - (now >> k & 255)) > 1.6f) return false; return true; }
