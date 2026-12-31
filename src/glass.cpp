// 贴在 Claude 窗口上面的一层只加光的透明窗。非官方作品，和 Anthropic 无关。
//
// 怎么做到不挡字：窗口的每个像素“不透明度是 0，但有颜色”，系统合成时就是 底下的颜色 + 光，一点也不遮。
// 怎么知道该不该画：Windows 会把 Claude 窗口自己的画面给一份（look.h），看两侧空白处是不是一整片同样的底色。只在内存里算，不保存，不联网。
// 画面在 stage.h / stage.hlsl，全由显卡现算；没人看得见的时候停下来。
// 不碰 Claude 应用本身：不注入、不改文件、不读它的数据。
#include "name.h"
#include "look.h"
#include "stage.h"
#include <shellapi.h>
#include <windowsx.h>
#include <wtsapi32.h>
#include <cstdio>
#include <cstdarg>
#include <clocale>
#include <io.h>
#include <map>

constexpr int HELLO = 6500, SETTLE = 1200;                                                 // 刚见面时把手贴在玻璃上的时间；换到没见过的页面，要等它稳下来多久
enum { T_TICK = 1, T_LOOK, T_BACK }; enum { M_TRAY = WM_APP + 1, M_SHOW, M_SEEN, M_GONE, M_LOST, M_BADPIC }; enum { C_ON = 1, C_DIM, C_MID, C_FULL, C_FLAT, C_BOOT, C_QUIT, C_AUTO, C_SAVE, C_FOLDER, C_FORM = 50, C_MINE = 100 };
#define WIDE_(x) L##x
#define WIDE(x) WIDE_(x)
static const bool zh = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE; static const wchar_t* T(const wchar_t* a, const wchar_t* b) { return zh ? a : b; }      // 系统是中文就说中文，否则说英文

static FILE* logFile = nullptr; static long logLeft = 300000; static std::mutex logLock;
void Log(const char* f, ...) {                                                             // 只记时间、版面数字和决定，不记页面标题和内容；写满 300 KB 就从头再写
    std::lock_guard g(logLock); if (!logFile) return; if (logLeft <= 0) { rewind(logFile); _chsize(_fileno(logFile), 0); logLeft = 300000; } SYSTEMTIME t; GetLocalTime(&t); logLeft -= fprintf(logFile, "%02d-%02d %02d:%02d:%02d.%03d ", t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list a; va_start(a, f); logLeft -= vfprintf(logFile, f, a); va_end(a); fputc('\n', logFile); fflush(logFile);
}
static ULONGLONG Now() { return GetTickCount64(); }
static ULONGLONG Awake() { ULONGLONG t; QueryUnbiasedInterruptTime(&t); return t / 10000; }      // 毫秒，电脑睡着的时间不算
static std::atomic<ULONGLONG> beat{ 0 }, beatDraw{ 0 };                                     // 主线程、画画的线程上一次打卡；0 = 正歇着，不用管
static std::atomic<int> breakIn{ 0 };                                                       // 只给测试用：几秒后装作显卡断了一次
static float fakeCur[4]{}, fakeIdle = -1; static bool fake = false;                                         // 只给测试用：装作光标从第几秒到第几秒停在窗口的哪里（占宽高的几分之几），别的时候在左上角

// ---------------------------------------------------------------- 画画的线程：主线程说想要什么样，它自己慢慢变过去
class Actor {
    std::thread th; std::mutex m; Order want; std::wstring bad, badWhy; int rev = 0; HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr), tick = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); std::atomic<bool> quit{ false };
    void Run(ComPtr<ID3D11Device> d, HWND glass, HWND host) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED); Stage s; Life l; Order o; int seen = -1; double last = Secs(), backAt = 0, goneAt = 0; bool lit = false, loaded = false, palm = false, waits = false; std::string drawn; auto fail = [&](const char* w) { Log("%s %08lx", w, (long)s.lost); PostMessageW(host, M_LOST, 0, 0); };
        if (!s.Open(d.Get(), glass)) return fail("舞台打不开");
        const double born = Secs(); while (!quit) {
            if (breakIn && Secs() - born > breakIn) { breakIn = 0; return fail("（测试）装作显卡断了"); } bool news = false; { std::lock_guard g(m); if (rev != seen) { o = want; seen = rev; news = true; } } const double now = Secs(); const float dt = (float)std::min(now - last, .1); last = now;
            beatDraw = Awake(); if (!o.on && l.show <= 0) {                                                    // 收起来了：擦干净，再等一会儿就把贴图都放掉
                if (lit) { if (!s.Clear()) return fail("擦不掉"); lit = false; goneAt = now; drawn.clear(); PostMessageW(host, M_GONE, 0, 0); }
                if (loaded && now - goneAt > 120) { s.Drop(); loaded = false; Log("好一会儿没用，贴图放掉了"); }
                beatDraw = 0; WaitForSingleObject(wake, loaded ? 15000 : INFINITE); continue;
            }
            if (!o.run && o.on) { beatDraw = 0; WaitForSingleObject(wake, INFINITE); continue; }          // 没人看得见：停在这一帧，一点也不算
            bool swap = false; if (l.show < .02f || o.flat) { news |= !l.Same(o) || l.left != o.left; l.form = o.form; l.picture = o.picture; l.left = o.left; } if (l.Gone(o)) { l.form = o.form; l.picture = o.picture; news = swap = true; } bool leftSwap = false; if (l.LeftGone(o)) { l.left = o.left; news = leftSwap = true; }                    // 换样子：旧的淡没了再换画。左右两边各换各的
            if (news || !loaded) {
                if (!s.Size(o.w, o.h)) return fail("贴图建不起来");
                if (!o.flat && !s.Paints(l.form, l.picture, o.closed, o.stamp)) {                    // 自己的画读不了：说清楚原因，先用自带的
                    if (l.form != MINE) return fail("画读不出来"); { std::lock_guard g(m); bad = l.picture; badWhy = s.why; } PostMessageW(host, M_BADPIC, 0, 0); l.form = DESK; l.picture.clear(); if (!s.Paints(DESK)) return fail("画读不出来");
                } else if (l.form == MINE) { l.k.size[0] = (float)s.mw; l.k.size[1] = (float)s.mh; l.full = s.full; if (!s.why.empty()) { std::lock_guard g(m); bad.clear(); badWhy = s.why; PostMessageW(host, M_BADPIC, 0, 0); s.why.clear(); } }
                if (!o.flat && !s.Left(l.left, o.stamp)) { { std::lock_guard g(m); bad = l.left; badWhy = s.why; } PostMessageW(host, M_BADPIC, 0, 0); s.why.clear(); l.left.clear(); } if (!l.left.empty()) { l.k.leftSize[0] = (float)s.lw; l.k.leftSize[1] = (float)s.lh; l.leftFull = s.leftFull; }
                loaded = true; drawn.clear(); Gain(o, l.want); l.Place(o, l.show < .02f); if (swap) l.Swap(); if (leftSwap) l.LeftSwap(); if (l.gain.size() != l.want.size()) l.gain = l.want;
            }
            POINT cur{}; GetCursorPos(&cur); if (fake) { const double z = Secs() - born; cur = o.at; if (z > fakeCur[2] && z < fakeCur[3]) { cur.x += (LONG)(fakeCur[0] * o.w); cur.y += (LONG)(fakeCur[1] * o.h); } } LASTINPUTINFO li{ sizeof li }; GetLastInputInfo(&li); const double idle = fakeIdle >= 0 ? fakeIdle : (GetTickCount() - li.dwTime) / 1000.; l.Turn(o, now); l.Step(o, now, dt, cur, idle); bool same = false; if (l.palm != palm) { palm = l.palm; Log(palm ? "光标停在玻璃上，她把手贴过来" : "手放下了"); } if (l.Waiting() != waits) { waits = l.Waiting(); Log(waits ? "头一回见面：灯先不亮，等光标来碰玻璃" : "灯亮了"); }
            if (o.flat) {                                                                  // 平涂：画好的整张图，没有变化就不重画
                View v; v.w = o.w; v.h = o.h; v.dpr = o.dpr; v.frame = o.frame; v.pose = l.a; if (!s.FlatScene(0, v)) return fail("平涂画不出来"); v.pose = l.b; if (l.a != l.b && !s.FlatScene(1, v)) return fail("平涂画不出来");
                float g = 0; for (size_t i = 0; i < l.gain.size(); i += 16) g += l.gain[i]; char k[160]; snprintf(k, 160, "%d %d %d %.3f %d %.3f %.1f %.3f %.3f %.3f", l.a, l.b, o.frame, l.k.mixPose, l.k.blink > .5f, l.k.base[3], g, l.k.base[0], l.k.base[1], l.k.base[2]); same = drawn == k; drawn = k;
            }
            if (!same) { Timed timed(4); bool back = now - backAt > (o.fps < 30 ? .5 : .12) || l.show < 1 || news || (l.k.plain > 0 && l.k.plain < 1) || l.Fading(); if (back) backAt = now; if (!s.Draw(l.k, l.a, l.b, l.gain, back)) return fail("画不出来"); lit = true; frames++; }
            const double fps = l.Quick() && !o.flat ? (o.fps < 30 ? 30 : 60) : std::min(o.fps, idle > 180 ? 15 : 30);      // 抬手、低头那不到一秒画得密一点；你走开一会儿了，就画得慢一点
            LARGE_INTEGER due; due.QuadPart = -(LONGLONG)(std::max(.001, 1 / fps - (Secs() - now)) * 1e7); SetWaitableTimer(tick, &due, 0, nullptr, nullptr, FALSE); HANDLE h[2] = { tick, wake }; WaitForMultipleObjects(2, h, FALSE, 200);
        }
    }
public:
    std::atomic<int> frames{ 0 };
    void Start(ID3D11Device* d, HWND glass, HWND host) { quit = false; ComPtr<ID3D11Device> p = d; th = std::thread([=, this] { Run(p, glass, host); }); }
    std::pair<std::wstring, std::wstring> Bad() { std::lock_guard g(m); return { bad, badWhy }; }
    void Put(const Order& o) { { std::lock_guard g(m); want = o; rev++; } SetEvent(wake); }
    void Stop() { quit = true; SetEvent(wake); if (th.joinable()) th.join(); beatDraw = 0; }
};

static HWND host, glass, target; static DWORD targetPid; static RECT box; static float dpr = 1;                      // host 只收消息，不显示；box：Claude 窗口的客户区（屏幕坐标）
static bool enabled = true; static float asIf = 0; static std::wstring ini, forced;       // asIf、forced：只给测试用
static ComPtr<ID3D11Device> gpu; static Eye eye; static Actor actor; static Order order; static Mood mood; static time_t shift = 0; static const wchar_t* FORM[2][FORMS] = { { L"Desk", L"Crescent", L"Good night", L"Good morning", L"Observing", L"My picture" }, { L"书桌", L"月牙", L"晚安", L"早上好", L"观测", L"自己的画" } }; static std::wstring dir, mine; static std::map<std::wstring, bool> badPic; static bool tinted = false, fresh = false;      // shift：只给测试用，把钟拨到别的时候
static bool wanted = false, sizing = false, leaving = false, veiled = false, dark = false, locked = false, seenOk = false; static ULONGLONG titleAt = 0, helloUntil = 0, movedAt = 0, moveStart = 0, moveEnd = 0, candAt = 0, veilAt = 0;
static Seen seen, cand; static std::vector<u32> last; static std::wstring title, state; static std::map<std::wstring, bool> known; static std::map<std::wstring, ULONGLONG> metAt;    // 见过的页面要不要画、上次什么时候在。只在内存里
static NOTIFYICONDATAW tray{ sizeof(tray) }; static std::vector<HWINEVENTHOOK> hooks;

// 右下角小图标上的话
static void Say(const wchar_t* s) { if (state == s) return; state = s; swprintf_s(tray.szTip, T(WIDE(NAME_ZH) L"：%s", WIDE(NAME_EN) L": %s"), s); tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; if (forced.empty()) Shell_NotifyIconW(NIM_MODIFY, &tray); }
static void Tell(const wchar_t* title, const std::wstring& s) { if (!forced.empty()) { Log("气泡：%ls", s.c_str()); return; } NOTIFYICONDATAW n = tray; n.uFlags = NIF_INFO; n.dwInfoFlags = NIIF_USER | NIIF_NOSOUND; wcsncpy_s(n.szInfoTitle, title, _TRUNCATE); wcsncpy_s(n.szInfo, s.c_str(), _TRUNCATE); Shell_NotifyIconW(NIM_MODIFY, &n); }

// ---------------------------------------------------------------- 自己的画：程序旁边的 pictures 文件夹
static bool Exists(const std::wstring& p) { const DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static bool Ends(const std::wstring& n, const std::wstring& t) { return n.size() > t.size() && !n.compare(n.size() - t.size(), t.size(), t); }
static std::wstring Find(const std::wstring& name) { for (auto e : { L".png", L".jpg", L".jpeg", L".webp", L".bmp" }) if (std::wstring p = dir + L"pictures\\" + name + e; Exists(p)) return p; return {}; }
static std::wstring Closed(const std::wstring& name) { for (auto t : { L"_闭眼", L"_closed" }) if (std::wstring p = Find(name + t); !p.empty()) return p; return {}; }
static std::map<std::wstring, ULONGLONG> shelf, coming;                                     // 文件夹里已经写完的图；正在变的
static bool Settled(const std::wstring& p) { return !p.empty() && shelf.count(p.substr(p.rfind(L'\\') + 1)) && !badPic.count(p); }      // 写完了，也读得了
static bool IsLeft(const std::wstring& n) { return n == L"left" || n == L"左边" || Ends(n, L"_left") || Ends(n, L"_左"); }
static std::wstring LeftOf(const std::wstring& pic) {                                      // 左边挂哪张：先看这张画自己配的（gemini 配 gemini_left），再看单放的 left；都没有就是透镜
    if (!pic.empty()) for (auto t : { L"_left", L"_左" }) if (auto p = Find(pic + t); Settled(p)) return p; for (auto t : { L"left", L"左边" }) if (auto p = Find(t); Settled(p)) return p; return {};
}
static std::vector<std::wstring> Pictures() {
    std::vector<std::wstring> o; WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((dir + L"pictures\\*").c_str(), &f); if (h == INVALID_HANDLE_VALUE) return o;
    do { std::wstring n = f.cFileName; const size_t e = n.rfind(L'.'); if (e == n.npos || (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue; n.resize(e); if (!Ends(n, L"_闭眼") && !Ends(n, L"_closed") && !IsLeft(n) && !Find(n).empty() && std::find(o.begin(), o.end(), n) == o.end()) o.push_back(n); } while (FindNextFileW(h, &f) && o.size() < 40);
    FindClose(h); std::sort(o.begin(), o.end()); return o;
}
static std::map<std::wstring, ULONGLONG> Shelf() {                                         // 文件夹里有哪些图：名字 → 大小和改动时间揉成的一个数
    std::map<std::wstring, ULONGLONG> o; WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((dir + L"pictures\\*").c_str(), &f); if (h == INVALID_HANDLE_VALUE) return o;
    do { std::wstring n = f.cFileName; const size_t e = n.rfind(L'.'); if (e == n.npos || (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue; for (auto x : { L".png", L".jpg", L".jpeg", L".webp", L".bmp" }) if (!_wcsicmp(n.c_str() + e, x)) o[n] = ((ULONGLONG)f.ftLastWriteTime.dwHighDateTime << 32 | f.ftLastWriteTime.dwLowDateTime) ^ (ULONGLONG)f.nFileSizeLow << 24; } while (FindNextFileW(h, &f) && o.size() < 200);
    FindClose(h); return o;
}
static std::wstring Slot(int form) {                                                       // 自动时，这三个名字的图会换掉自带的：白天／晚上／睡着（或 day／night／sleep）
    const wchar_t* n[2] = { L"白天", L"day" }; if (form == MOON || form == PLATE) n[0] = L"晚上", n[1] = L"night"; else if (form == NIGHT) n[0] = L"睡着", n[1] = L"sleep"; for (auto x : n) if (Settled(Find(x))) return x; return {};
}

// ---------------------------------------------------------------- 玻璃跟着 Claude 的窗口
static void Stack() {                                                                      // 正好在 Claude 上面、在别的窗口下面
    if (!target || !IsWindowVisible(glass)) return; HWND above = GetWindow(target, GW_HWNDPREV); if (above == glass) return; HWND after = !above || (GetWindowLongPtrW(above, GWL_EXSTYLE) & WS_EX_TOPMOST) ? HWND_TOP : above;
    SetWindowPos(glass, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
}
static void Fit() { SetWindowPos(glass, nullptr, box.left, box.top, box.right - box.left, box.bottom - box.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING); }
static void Wish(bool on) { if (on && !IsWindowVisible(glass)) { Fit(); ShowWindow(glass, SW_SHOWNOACTIVATE); Stack(); } if (on == order.on && !on) return; order.on = on; actor.Put(order); }
static void Vanish() { wanted = false; Wish(false); ShowWindow(glass, SW_HIDE); }
static bool always = false;                                                                // 只给测试用：当作一直看得见
static bool Unseen() {                                                                     // 有没有人看得见：熄屏、锁屏，或者两侧都被别的窗口盖住了（比如在玩游戏）
    if (always) return false;
    static ULONGLONG at = 0; static bool was = false; if (dark || locked) { at = 0; return true; } if (Now() - at < 700) return was; at = Now(); Timed timed(3); struct Q { std::vector<RECT> r; bool hit = false; } q;
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        Q& q = *(Q*)l; if (h == target) { q.hit = true; return FALSE; } if (h == glass || !IsWindowVisible(h) || IsIconic(h) || (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TRANSPARENT)) return TRUE;
        int cl = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cl, sizeof cl); if (cl) return TRUE; RECT r; if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(h, &r); q.r.push_back(r); return TRUE;
    }, (LPARAM)&q);
    if (!q.hit) return was = true; int n = 0, hid = 0; const float mid = (order.side + order.w) / 2.f;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 40; x++) { const float px = (x + .5f) * order.w / 40; if (px < order.side || std::fabs(px - mid) < HALF * dpr) continue; POINT p{ box.left + (LONG)px, box.top + (y * 2 + 1) * order.h / 32 }; n++; for (auto& r : q.r) if (PtInRect(&r, p)) { hid++; break; } }
    return was = n && hid >= n * .97f;
}
static bool IsClaude(HWND h, DWORD* pid) {
    wchar_t c[64]; if (!GetClassNameW(h, c, 64) || wcscmp(c, L"Chrome_WidgetWin_1")) return false; GetWindowThreadProcessId(h, pid);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, *pid); if (!p) return false; wchar_t path[MAX_PATH * 2]; DWORD n = MAX_PATH * 2; bool ok = QueryFullProcessImageNameW(p, 0, path, &n); CloseHandle(p);
    const wchar_t* f = ok ? wcsrchr(path, L'\\') : nullptr; return f && !_wcsicmp(f + 1, L"claude.exe");
}
static bool Usable(HWND h) { RECT r; int cl = 0; DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cl, sizeof cl); return IsWindow(h) && IsWindowVisible(h) && !IsIconic(h) && !cl && GetClientRect(h, &r) && r.right > 700 && r.bottom > 420; }
static HWND Find(DWORD* pid) {
    if (!forced.empty()) { HWND h = FindWindowW(nullptr, forced.c_str()); if (h) GetWindowThreadProcessId(h, pid); return h && Usable(h) ? h : nullptr; }   // 只给测试用
    struct Q { HWND h = nullptr; DWORD pid = 0; } q; EnumWindows([](HWND h, LPARAM l) -> BOOL { Q& q = *(Q*)l; DWORD p; if (Usable(h) && IsClaude(h, &p)) { q.h = h; q.pid = p; return FALSE; } return TRUE; }, (LPARAM)&q); *pid = q.pid; return q.h;
}
static std::wstring Title(HWND h) { wchar_t t[300] = L""; GetWindowTextW(h, t, 300); return t; }
static void Judge();
static void Later(int ms) { SetTimer(host, T_LOOK, ms, nullptr); }
static void NewTitle() {
    std::wstring t = Title(target); if (t == title) return; title = t; titleAt = Now(); last.clear(); veiled = false; auto k = known.find(t); const bool draw = k != known.end() && k->second; Log("换页，%s", k == known.end() ? "没见过" : draw ? "见过，要画" : "见过，不用画");
    if (draw) { leaving = false; Later(120); }
    else if (k != known.end()) { leaving = wanted = false; Wish(false); Later(120); }
    else { leaving = wanted; Later(leaving ? 150 : 250); }                                 // 换页时标题常会先闪过一个中间的名字：没见过的先等一小会儿再收，免得每次换页都闪一下
}
static void CALLBACK OnEvent(HWINEVENTHOOK, DWORD e, HWND h, LONG obj, LONG, DWORD, DWORD);
static void Watch() {
    for (auto x : hooks) UnhookWinEvent(x); hooks.clear(); const DWORD f = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS; hooks.push_back(SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, OnEvent, 0, 0, f)); if (!target) return;
    for (auto r : { std::pair<DWORD, DWORD>{ EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND }, { EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND }, { EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE }, { EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_NAMECHANGE }, { EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED } })
        hooks.push_back(SetWinEventHook(r.first, r.second, nullptr, OnEvent, targetPid, 0, f));
}
static bool Follow() {                                                                     // 看窗口还在不在、在哪。返回能不能画
    static bool in = false; if (in) { Later(60); return false; } struct Door { Door() { in = true; } ~Door() { in = false; } } door; Timed timed(2);              // 不许自己套自己
    HWND fg = GetForegroundWindow(); DWORD pid = 0;
    if (!target || !Usable(target) || (fg != target && forced.empty() && Usable(fg) && IsClaude(fg, &pid))) {
        HWND h = Find(&pid);
        if (h != target) {
            Vanish(); eye.Close(); target = h; targetPid = pid; title.clear(); box = {}; seenOk = false; Watch(); Log(h ? "跟上了一个 Claude 窗口" : "没有能画的 Claude 窗口"); Say(h ? T(L"在看这一页", L"looking at this page") : T(L"在等 Claude 打开", L"waiting for Claude"));
            if (h) { NewTitle(); eye.Open(h, gpu.Get(), host, M_SEEN); }
        }
        if (!target) return false;
    }
    if (!Usable(target)) { Vanish(); return false; }
    RECT r; GetClientRect(target, &r); MapWindowPoints(target, nullptr, (POINT*)&r, 2); const float d = asIf > 0 ? asIf : GetDpiForWindow(target) / 96.f;
    if (r.right - r.left != box.right - box.left || r.bottom - r.top != box.bottom - box.top || d != dpr) {                                       // 大小变了：先收，稳住了再画
        Vanish(); box = r; dpr = d; order.w = r.right - r.left; order.h = r.bottom - r.top; order.dpr = d; order.at = { r.left, r.top }; order.busy.clear(); last.clear(); seenOk = false; movedAt = Now(); Log("窗口 %d x %d，放大 %.2f", order.w, order.h, d); Later(350);
    } else if (r.left != box.left || r.top != box.top) { box = r; order.at = { r.left, r.top }; if (IsWindowVisible(glass)) { Fit(); actor.Put(order); } }
    Stack(); return true;
}
static void Save();
static bool Feel() {                                                                       // 该是哪种样子（怎么定的在 mood.h）。每秒看一次，返回要不要告诉画画的线程
    LASTINPUTINFO li{ sizeof li }; GetLastInputInfo(&li); const int r = order.base >> 16 & 255, g = order.base >> 8 & 255, b = order.base & 255; if (order.base && std::max({ r, g, b }) - std::min({ r, g, b }) >= 8 && !tinted) { tinted = true; mood.dirty = true; }
    const int page = !tinted ? -1 : std::max({ r, g, b }) - std::min({ r, g, b }) >= 8 ? 0 : 1;       // 应用本来的底色是灰的；见过带颜色的底，说明 Code 页装了配色主题，就能分出是哪一页
    mood.Step(time(nullptr) + shift, fakeIdle >= 0 ? fakeIdle : (GetTickCount() - li.dwTime) / 1000., page, target && !Unseen(), !dark && !locked);
    static double kept = 0; if (mood.dirty || mood.mins < kept || mood.mins - kept > 2) { mood.dirty = false; kept = mood.mins; Save(); }
    int f = order.flat ? DESK : mood.form; std::wstring pic; if (!order.flat) { if (mood.pick == MINE) pic = mine; else if (mood.pick < 0) pic = Slot(f); if (!pic.empty() && (Find(pic).empty() || badPic.count(Find(pic)))) pic.clear(); if (!pic.empty()) f = MINE; else if (f == MINE) f = DESK; }
    const std::wstring path = pic.empty() ? L"" : Find(pic), shut = pic.empty() ? L"" : Closed(pic), left = order.flat ? L"" : LeftOf(pic);
    if (f != order.form || path != order.picture) Log("换成%ls（夜 %.2f，颜色 %.2f，第 %d 天）", FORM[1][f], mood.late, mood.grow, mood.days); if (left != order.left) Log(left.empty() ? "左边换回透镜" : "左边换成一张图"); if (f == order.form && path == order.picture && left == order.left && shut == order.closed && mood.days == order.days && std::fabs(mood.late - order.late) < .02f && std::fabs(mood.grow - order.grow) < .008f) return false;
    if (path == order.picture && shut != order.closed) order.stamp++; order.form = f; order.picture = path; order.closed = shut; order.left = left; order.days = mood.days; order.late = mood.late; order.grow = mood.grow; return true;
}
// 图放进文件夹就换上；正挂着的那张改了再存，也跟着换。每秒看一眼，等文件写完了再动。返回要不要告诉画画的线程
static bool Hang() {
    auto s = Shelf(); if (s == shelf) { coming.clear(); return false; } if (s != coming) { coming = s; return false; }
    std::wstring got; bool again = false; for (auto& [n, v] : s) { auto i = shelf.find(n); if (i != shelf.end() && i->second == v) continue; const std::wstring path = dir + L"pictures\\" + n; HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) return false; CloseHandle(f);      // 还有人在写：下一秒再看
        std::wstring name = n.substr(0, n.rfind(L'.')); bool lid = false; for (auto t : { L"_闭眼", L"_closed" }) if (Ends(name, t)) { name.resize(name.size() - wcslen(t)); lid = true; } badPic.erase(path); if (IsLeft(name)) { if (path == order.left) again = true; continue; } if (order.form == MINE && Find(name) == order.picture) again = true; else if (!lid && i == shelf.end() && got.empty()) got = name; }
    shelf = s; coming.clear(); if (got.empty()) { if (again) { order.stamp++; Log("正挂着的画改过了，重读一遍"); Feel(); } return again; }
    bool slot = false; for (auto x : { L"白天", L"day", L"晚上", L"night", L"睡着", L"sleep" }) slot |= got == x; Log(slot ? "放进来一张按时候换的画" : "放进来一张新画，换上"); order.flat = false; if (slot) mood.pick = -1; else { mood.pick = MINE; mine = got; } Save(); const bool now = Feel();
    if (!wanted || (slot && !now)) Tell(T(L"画收到了", L"Got your picture"), got + (slot ? T(L"：到了时候会自动换上", L": it will appear at its time of day") : T(L"：打开 Claude 就能看见", L": open Claude to see it"))); return now;
}
static const wchar_t* Here() {                                                             // 在的时候，小图标上说什么：样子的名字；放不下就说放不下
    const float mid = (order.side + order.w) / 2.f, gap = (order.w - mid) / dpr - HALF; if (gap < 215) return T(L"窗口太窄，两边放不下。拉宽一点，或者收起侧栏", L"the window is too narrow. Make it wider, or collapse the sidebar"); return order.flat ? T(L"平涂", L"Flat") : FORM[zh][order.form];
}
static int FrameNow() { time_t t = time(nullptr); tm l; localtime_s(&l, &t); return (l.tm_hour % 12 * 60 + l.tm_min) / 15 % 48; }

// ---------------------------------------------------------------- 画不画，画成什么样
static std::vector<char> Wide(const std::vector<char>& b) { std::vector<char> o(b.size()); for (size_t i = 0; i < b.size();) { size_t j = i; while (j < b.size() && b[j]) j++; if (j - i > 2) std::fill(o.begin() + i, o.begin() + j, 1); i = std::max(j, i + 1); } return o; }
static int Apart(const std::vector<char>& a, const std::vector<char>& b) { if (a.size() != b.size()) return 99; auto x = Wide(a), y = Wide(b); int n = 0; for (size_t i = 0; i < x.size(); i++) n += x[i] != y[i]; return n; }
static bool SameLayout(const Seen& s, u32 base, int side, const std::vector<char>& busy) { return s.base == base && std::abs(s.side - side) <= 2 && Apart(s.busy, busy) <= 3; }
static void Judge() {
    if (!enabled || sizing || !gpu || !Follow()) return; NewTitle(); const ULONGLONG now = Now();
    if (leaving) { if (now - titleAt < 140) { Later(60); return; } leaving = wanted = false; Wish(false); Later(200); return; }
    if (Pic p; eye.Take(p) && p.w == order.w && p.h == order.h) { Timed timed(1); seen = See(p, dpr, HALF, BIN, HEAD, last); seenOk = true; if (seen.moved > .004f) { if (now - moveEnd > 1800) moveStart = now; moveEnd = now; } }
    eye.Pace(wanted || leaving || now - titleAt < 3000 || veiled ? 200 : 600);      // 不用画的页面上少看几眼
    if (!seenOk) return; const Seen& s = seen; auto k = known.find(title); const bool yes = k != known.end() && k->second;
    // 开了弹窗、看大图时整页会暗一层：她先收起来，不画在上面
    if ((wanted || veiled) && (Dimmed(s.base, order.base) || (veiled && !s.flat))) {
        if (!veiled) { veiled = true; veilAt = now; wanted = false; Wish(false); Log("页面暗下来了（弹窗或大图），先让开"); Say(T(L"先让开一下", L"stepping aside")); } if (now - veilAt < 600000) Later(400); return;
    }
    // 不是空页：自己有背景，或者是浅色
    static int odd = 0; const bool ok = s.flat && s.share > (wanted || yes ? .30f : .60f);
    if (!ok) {
        if (wanted && ++odd < 2) { Later(200); return; } if (wanted) { wanted = false; Wish(false); } if (now - titleAt > SETTLE) known[title] = false; Say(s.flat ? T(L"这一页自己有背景，不用画", L"this page has its own background") : T(L"浅色页面，不画", L"light theme, nothing to draw"));
        static std::wstring told; if (told != title) { told = title; Log("这一页不用画：底色 %06x 占 %.0f%%", s.base, s.share * 100); } return;
    }
    odd = 0;
    if (!wanted) {
        const bool back = veiled; veiled = false; if ((!yes && now - std::max(titleAt, movedAt) < (ULONGLONG)SETTLE) || now - movedAt < 400) { Later(200); return; }
        auto a = metAt.find(title); const bool hello = !back && (a == metAt.end() || now - a->second > 300000); helloUntil = hello ? now + HELLO : 0; static bool once = false; order.meet = hello && mood.meet > 0 && !once; if (order.meet) { once = true; helloUntil += 5000; } moveStart = moveEnd = 0; known[title] = wanted = true;
        order.base = s.base; order.side = s.side; order.busy = s.busy; order.pose = hello ? TOUCH : LOOK; order.frame = FrameNow(); order.run = !Unseen(); cand = s; metAt[title] = now; Feel();
        Log("画上：底色 %06x 占 %.0f%%，侧栏 %d，%ls%s", s.base, s.share * 100, s.side, FORM[1][order.form], hello ? "，打个招呼" : ""); Say(Here()); Wish(true); return;
    }
    metAt[title] = now; bool redo = false;
    // 版面变了没有：同一个新样子稳住 160 毫秒才算
    if (!SameLayout(s, order.base, order.side, order.busy)) {
        if (!SameLayout(s, cand.base, cand.side, cand.busy)) { cand = s; candAt = now; Later(170); }
        else if (now - candAt >= 160) { if (s.base != order.base || s.side != order.side) Log("版面变了：底色 %06x 侧栏 %d", s.base, s.side); order.base = s.base; order.side = s.side; order.busy = s.busy; redo = true; }
        else Later(80);
    }
    // 姿势：刚见面贴玻璃；字连着动了两秒就低头写；安静下来抬头看
    const Pose p = now < helloUntil ? TOUCH : moveEnd - moveStart >= 2000 && now - moveEnd < 1800 ? WRITE : now - moveEnd > 4500 || order.pose == TOUCH ? LOOK : order.pose; if (p != order.pose) { order.pose = p; redo = true; }
    if (int f = FrameNow(); f != order.frame) { order.frame = f; redo = true; }
    if (bool run = !Unseen(); run != order.run) { order.run = run; redo = true; Log(run ? "又看得见了" : "没人看得见，停下来"); }
    if (redo) actor.Put(order);
}
static void CALLBACK OnEvent(HWINEVENTHOOK, DWORD e, HWND h, LONG obj, LONG, DWORD, DWORD) {
    if (!gpu) return; if (e == EVENT_SYSTEM_FOREGROUND) { if (enabled) { Follow(); Later(120); } return; } if (h != target || obj != OBJID_WINDOW) return;
    if (e == EVENT_SYSTEM_MOVESIZESTART) { sizing = true; wanted = false; Wish(false); }
    else if (e == EVENT_SYSTEM_MOVESIZEEND) { sizing = false; movedAt = Now(); Later(150); }
    else if (e == EVENT_OBJECT_NAMECHANGE) { if (enabled) NewTitle(); }
    else if (enabled && !sizing) { Follow(); if (e != EVENT_OBJECT_LOCATIONCHANGE) Later(200); }
}

// ---------------------------------------------------------------- 开机自动打开；右下角的小图标
static const wchar_t *RUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", *ALLOW = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"; static std::wstring NAME;      // 启动项的名字就是程序的名字
static bool Boot() {                                                                       // 任务管理器里也能把它关掉，那边关了这里也算关
    wchar_t v[600]; DWORD n = sizeof v; if (RegGetValueW(HKEY_CURRENT_USER, RUN, NAME.c_str(), RRF_RT_REG_SZ, nullptr, v, &n)) return false; BYTE a[16]{}; n = sizeof a; if (RegGetValueW(HKEY_CURRENT_USER, ALLOW, NAME.c_str(), RRF_RT_REG_BINARY, nullptr, a, &n)) return true; return !(a[0] & 1);
}
static void SetBoot(bool on) {
    if (!on) { RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN, NAME.c_str()); return; } wchar_t me[MAX_PATH]; GetModuleFileNameW(nullptr, me, MAX_PATH); std::wstring v = L"\"" + std::wstring(me) + L"\"";
    RegSetKeyValueW(HKEY_CURRENT_USER, RUN, NAME.c_str(), REG_SZ, v.c_str(), (DWORD)(v.size() + 1) * 2); RegDeleteKeyValueW(HKEY_CURRENT_USER, ALLOW, NAME.c_str());
}
static void Save() { if (!forced.empty()) return; auto put = [](const wchar_t* k, int v) { WritePrivateProfileStringW(L"glass", k, std::to_wstring(v).c_str(), ini.c_str()); }; put(L"on", enabled); put(L"power", (int)std::lround(order.power * 100)); put(L"flat", order.flat); put(L"form", mood.pick); WritePrivateProfileStringW(L"glass", L"picture", mine.c_str(), ini.c_str()); put(L"save", order.fps < 30); put(L"tinted", tinted); put(L"day", mood.day); put(L"days", mood.days); put(L"slept", mood.slept); put(L"mins", (int)mood.mins); }
static void Turn(bool on) {
    const bool was = enabled; enabled = on; if (was != on) Save(); Log(on ? "叫她出来" : "收起来"); wanted = veiled = leaving = false;
    if (on) { titleAt = movedAt = 0; known.erase(title); metAt.erase(title); Say(T(L"在看这一页", L"looking at this page")); Judge(); } else { Wish(false); Say(T(L"收起来了（点一下就出来）", L"hidden (click to show)")); }
}
static void Click() { Turn(!(enabled && wanted)); }                                         // 看得见就收，看不见就叫出来：点一下总会有反应
static void Menu() {
    HMENU m = CreatePopupMenu(), d = CreatePopupMenu(), s = CreatePopupMenu(), o = CreatePopupMenu(); auto on = [](bool b) { return b ? MF_CHECKED : 0u; }; const bool boot = Boot(); const float p = order.power; const auto pics = Pictures(); badPic.clear();
    AppendMenuW(s, on(!order.flat && mood.pick < 0), C_AUTO, T(L"自动：跟着白天黑夜换", L"Automatic: follows day and night")); AppendMenuW(s, MF_SEPARATOR, 0, nullptr); for (int f : { DAWN, DESK, MOON, PLATE, NIGHT }) AppendMenuW(s, on(!order.flat && mood.pick == f), C_FORM + f, FORM[zh][f]); AppendMenuW(s, on(order.flat), C_FLAT, T(L"平涂（几乎不动，最省电）", L"Flat (nearly still, saves most power)")); AppendMenuW(s, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < pics.size(); i++) AppendMenuW(o, on(!order.flat && mood.pick == MINE && mine == pics[i]), C_MINE + i, pics[i].c_str()); if (!pics.empty()) AppendMenuW(o, MF_SEPARATOR, 0, nullptr); AppendMenuW(o, 0, C_FOLDER, T(L"打开放画的文件夹", L"Open the pictures folder")); AppendMenuW(s, MF_POPUP, (UINT_PTR)o, T(L"自己的画", L"My pictures"));
    AppendMenuW(d, on(p < .6f), C_DIM, T(L"淡", L"Dim")); AppendMenuW(d, on(p >= .6f && p < .9f), C_MID, T(L"适中", L"Medium")); AppendMenuW(d, on(p >= .9f), C_FULL, T(L"亮", L"Bright"));
    AppendMenuW(m, on(enabled), C_ON, T(L"显示\tCtrl+Alt+X", L"Show\tCtrl+Alt+X")); AppendMenuW(m, MF_POPUP, (UINT_PTR)s, T(L"样子", L"Look")); AppendMenuW(m, MF_POPUP, (UINT_PTR)d, T(L"亮度", L"Brightness")); AppendMenuW(m, on(order.fps < 30), C_SAVE, T(L"省电（动得慢一点）", L"Save power (fewer frames)")); AppendMenuW(m, on(boot), C_BOOT, T(L"开机自动打开", L"Start with Windows")); AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, 0, C_QUIT, T(L"退出", L"Quit"));
    POINT q; GetCursorPos(&q); SetForegroundWindow(host); const int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, q.x, q.y, 0, host, nullptr); PostMessageW(host, WM_NULL, 0, 0); DestroyMenu(m); if (!c) return;
    if (c == C_ON) Turn(!enabled); else if (c == C_BOOT) SetBoot(!boot); else if (c == C_QUIT) DestroyWindow(host);
    else if (c == C_FOLDER) { CreateDirectoryW((dir + L"pictures").c_str(), nullptr); ShellExecuteW(nullptr, L"open", (dir + L"pictures").c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
    else {
        if (c == C_DIM) order.power = .5f; else if (c == C_MID) order.power = .75f; else if (c == C_FULL) order.power = 1; else if (c == C_SAVE) order.fps = order.fps < 30 ? 30 : 12;
        else { order.flat = c == C_FLAT; if (c == C_AUTO) mood.pick = -1; else if (c >= C_MINE) { mood.pick = MINE; mine = pics[c - C_MINE]; } else if (c >= C_FORM) mood.pick = c - C_FORM; Feel(); if (wanted) Say(Here()); } Save(); actor.Put(order);
    }
}
static bool Lights() {                                                                     // 显卡设备；驱动重启、显卡掉线后会再来一次
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &gpu, nullptr, nullptr))) return false;
    ComPtr<ID3D11Multithread> m; ComPtr<ID3D11DeviceContext> c; gpu->GetImmediateContext(&c); if (SUCCEEDED(c.As(&m))) m->SetMultithreadProtected(TRUE); actor.Start(gpu.Get(), glass, host); return true;
}
static void Bill() {                                                                       // 每分钟记一次账：各段花了多少处理器时间
    static ULONGLONG at = Now(); static int n = 0; if (Now() - at < 60000) return; const double s = (Now() - at) / 1000.; at = Now(); static const double hz = [] { ULONG64 a, b; LARGE_INTEGER f, x, y; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&x); a = __rdtsc(); do QueryPerformanceCounter(&y); while (y.QuadPart - x.QuadPart < f.QuadPart / 200); b = __rdtsc(); return (b - a) * (double)f.QuadPart / (y.QuadPart - x.QuadPart); }();
    double v[5]; int k[5]; for (int i = 0; i < 5; i++) { v[i] = clk[i].t.exchange(0) / hz * 1000; k[i] = clk[i].n.exchange(0); } FILETIME c, e, q, u; GetProcessTimes(GetCurrentProcess(), &c, &e, &q, &u); auto ms = [](FILETIME t) { return ((ULONGLONG)t.dwHighDateTime << 32 | t.dwLowDateTime) / 1e4; }; static double was = 0; const double all = ms(q) + ms(u), d = all - was; was = all;
    if (n++ < 30) Log("账：每秒 %.1f ms（取画面 %.1f/%d 次，分析 %.1f/%d，跟窗口 %.1f/%d，看遮挡 %.1f/%d，画 %.1f/%d）", d / s, v[0] / s, k[0], v[1] / s, k[1], v[2] / s, k[2], v[3] / s, k[3], v[4] / s, k[4]);
}
// ---------------------------------------------------------------- 看门的：谁半分钟没打卡就是卡死了。记下主线程停在哪，换一份新的接着画
static int hangIn = 0, stuck = 30, tries = 0; static ULONGLONG bornAt = Now();              // hangIn 只给测试用；tries：这已经是第几次换了，越多等得越久，免得一直重开
static void Where(HANDLE t) {
    DWORD64 at[24]; int n = 0; SuspendThread(t); alignas(16) CONTEXT c{}; c.ContextFlags = CONTEXT_FULL; if (GetThreadContext(t, &c)) while (n < 24 && c.Rip) { at[n++] = c.Rip; DWORD64 base; auto* f = RtlLookupFunctionEntry(c.Rip, &base, nullptr); if (!f) { c.Rip = *(DWORD64*)c.Rsp; c.Rsp += 8; continue; } void* hd; DWORD64 fr; RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &hd, &fr, nullptr); } ResumeThread(t);
    for (int i = 0; i < n; i++) { HMODULE m = nullptr; wchar_t p[MAX_PATH] = L"?"; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)at[i], &m); if (m) GetModuleFileNameW(m, p, MAX_PATH); const wchar_t* f = wcsrchr(p, L'\\'); Log("    %ls+%llx", f ? f + 1 : p, at[i] - (DWORD64)m); }
}
static void Again() {                                                                      // 再开一份自己，参数照旧；它会等这一份退干净
    int n; wchar_t** a = CommandLineToArgvW(GetCommandLineW(), &n); wchar_t me[MAX_PATH]; GetModuleFileNameW(nullptr, me, MAX_PATH); std::wstring c = L"\"" + std::wstring(me) + L"\""; for (int i = 1; i + 1 < n; i += 2) { std::wstring k = a[i]; if (k != L"--hang" && k != L"--after" && k != L"--tries") c += L" " + k + L" \"" + a[i + 1] + L"\""; }
    c += L" --after " + std::to_wstring(GetCurrentProcessId()) + L" --tries " + std::to_wstring(tries + 1); STARTUPINFOW si{ sizeof si }; PROCESS_INFORMATION pi{}; if (CreateProcessW(me, c.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}
static void Guard(HANDLE mainThread) {
    const ULONGLONG limit = stuck * 1000ull << std::min(tries, 5); for (;;) { Sleep((DWORD)std::min(limit / 5, 5000ull)); const ULONGLONG t = Awake(), a = beat, b = beatDraw; const bool m = a && t > a + limit, d = b && t > b + limit; if (!m && !d) continue;
        Log("%s %llu 秒没有动静，换一份新的。主线程停在：", m ? "主线程" : "画画的线程", (t - (m ? a : b)) / 1000); Again(); Shell_NotifyIconW(NIM_DELETE, &tray); Where(mainThread); TerminateProcess(GetCurrentProcess(), 3); }
}
static bool Alone(DWORD after) {                                                           // 只开一份。已经开着的那份还有回话就叫它出来；没回话就是卡死了，换掉它
    if (after) if (HANDLE p = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, after)) { if (WaitForSingleObject(p, 10000) == WAIT_TIMEOUT) { TerminateProcess(p, 3); WaitForSingleObject(p, 3000); } CloseHandle(p); }
    if (!forced.empty()) return true; CreateMutexW(nullptr, FALSE, L"window-for-claude"); if (GetLastError() != ERROR_ALREADY_EXISTS) return true; HWND o = FindWindowW(L"WindowForClaudeHost", nullptr); if (!o) return false; DWORD_PTR r; DWORD pid = 0;
    if (SendMessageTimeoutW(o, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 3000, &r)) { PostMessageW(o, M_SHOW, 0, 0); return false; }
    GetWindowThreadProcessId(o, &pid); HANDLE p = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid); if (!p) return false; TerminateProcess(p, 3); WaitForSingleObject(p, 3000); CloseHandle(p); return true;
}
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    static UINT born = RegisterWindowMessageW(L"TaskbarCreated"); if (h != host && host) return DefWindowProcW(h, m, w, l);
    switch (m) {
    case WM_TIMER:
        beat = Awake();                                                                     // 右键菜单开着时也会走到这里
        if (hangIn && Now() - bornAt > (ULONGLONG)hangIn * 1000) Sleep(INFINITE);              // 只给测试用：装作卡死
        if (w == T_LOOK) { KillTimer(h, T_LOOK); Judge(); } else if (w == T_TICK) { const bool hung = Hang(); if (enabled && (Feel() || hung) && wanted) { Say(Here()); actor.Put(order); } Judge(); Bill(); }
        else if (w == T_BACK) { KillTimer(h, T_BACK); if (Lights()) { target = nullptr; Later(100); } else SetTimer(h, T_BACK, 5000, nullptr); }
        break;
    case M_SEEN: Judge(); break;
    case M_SEEN + 100: Say(T(L"看不了这个窗口", L"cannot see this window")); break;
    case M_BADPIC: { auto [p, w] = actor.Bad(); if (!p.empty() && badPic.count(p)) break; if (!p.empty()) badPic[p] = true; Log("自己的画：%ls", w.c_str()); Tell(T(L"这张画用不了", L"This picture cannot be used"), w); if (Feel()) actor.Put(order); break; }
    case M_GONE: if (!order.on) ShowWindow(glass, SW_HIDE); break;
    case M_LOST: Log("显卡那边断了，过一会儿重来"); eye.Close(); actor.Stop(); Vanish(); gpu = nullptr; SetTimer(h, T_BACK, 1500, nullptr); break;
    case WM_HOTKEY: Click(); break;
    case M_TRAY: if (LOWORD(l) == WM_RBUTTONUP || LOWORD(l) == WM_CONTEXTMENU) Menu(); else if (LOWORD(l) == WM_LBUTTONUP) Click(); break;
    case M_SHOW: Turn(true); break;
    case WM_DISPLAYCHANGE: Later(500); break;
    case WM_POWERBROADCAST: if (w == PBT_POWERSETTINGCHANGE) { auto* p = (POWERBROADCAST_SETTING*)l; if (IsEqualGUID(p->PowerSetting, GUID_CONSOLE_DISPLAY_STATE)) { dark = *(DWORD*)p->Data == 0; Later(100); } } return TRUE;
    case WM_WTSSESSION_CHANGE: if (w == WTS_SESSION_LOCK) locked = true; else if (w == WTS_SESSION_UNLOCK) locked = false; Later(100); break;
    case WM_DESTROY: Shell_NotifyIconW(NIM_DELETE, &tray); for (auto x : hooks) UnhookWinEvent(x); eye.Stop(); actor.Stop(); PostQuitMessage(0); break;
    default: if (m == born && born) { Shell_NotifyIconW(NIM_ADD, &tray); break; } return DefWindowProcW(h, m, w, l);
    }
    return 0;
}
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    setlocale(LC_CTYPE, ".UTF8"); int n; wchar_t** a = CommandLineToArgvW(GetCommandLineW(), &n); int life = 0, flat = -1, form = DESK; DWORD after = 0; bool oldCapture = false; std::wstring dirAs; std::wstring logTo, clock;
    for (int i = 1; i + 1 < n; i += 2) { std::wstring k = a[i]; if (k == L"--log") logTo = a[i + 1]; else if (k == L"--window") forced = a[i + 1]; else if (k == L"--seconds") life = _wtoi(a[i + 1]); else if (k == L"--flat") flat = _wtoi(a[i + 1]); else if (k == L"--dpr") asIf = (float)_wtof(a[i + 1]); else if (k == L"--break") breakIn = _wtoi(a[i + 1]); else if (k == L"--form") form = _wtoi(a[i + 1]); else if (k == L"--clock") clock = a[i + 1]; else if (k == L"--hang") hangIn = _wtoi(a[i + 1]); else if (k == L"--stuck") stuck = _wtoi(a[i + 1]); else if (k == L"--after") after = _wtoi(a[i + 1]); else if (k == L"--tries") tries = _wtoi(a[i + 1]); else if (k == L"--oldcapture") oldCapture = _wtoi(a[i + 1]) > 0; else if (k == L"--dir") dirAs = a[i + 1]; else if (k == L"--seen") always = _wtoi(a[i + 1]) > 0; else if (k == L"--meet") mood.meet = (float)_wtof(a[i + 1]); else if (k == L"--idle") fakeIdle = (float)_wtof(a[i + 1]); else if (k == L"--cursor") fake = swscanf_s(a[i + 1], L"%f,%f,%f,%f", &fakeCur[0], &fakeCur[1], &fakeCur[2], &fakeCur[3]) == 4; else if (k == L"--picture") { mine = a[i + 1]; form = MINE; } }
    { typedef LONG(WINAPI * V)(OSVERSIONINFOW*); OSVERSIONINFOW v{ sizeof v }; if (auto f = (V)GetProcAddress(GetModuleHandleW(L"ntdll"), "RtlGetVersion")) f(&v); if (v.dwBuildNumber < 22000) { MessageBoxW(nullptr, T(WIDE(NAME_ZH) L"需要 Windows 11。\n\n旧系统上，截取窗口画面时会一直带着一圈黄框，去不掉。", L"This needs Windows 11.\n\nOlder versions always draw a yellow border around a captured window."), T(WIDE(NAME_ZH), WIDE(NAME_EN)), MB_ICONINFORMATION); return 0; } eye.CanPace(v.dwBuildNumber >= 26100 && !oldCapture); }
    if (!Alone(after)) return 0;
    wchar_t me[MAX_PATH]; GetModuleFileNameW(nullptr, me, MAX_PATH); std::wstring stem = me; stem = stem.substr(0, stem.rfind(L'.')); dir = stem.substr(0, stem.rfind(L'\\') + 1); NAME = stem.substr(dir.size());
    if (HANDLE t = CreateFileW((dir + L"~w").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr); t != INVALID_HANDLE_VALUE) CloseHandle(t); else { wchar_t a[MAX_PATH]; if (GetEnvironmentVariableW(L"LOCALAPPDATA", a, MAX_PATH)) { dir = std::wstring(a) + L"\\" + NAME + L"\\"; CreateDirectoryW(dir.c_str(), nullptr); stem = dir + stem.substr(stem.rfind(L'\\') + 1); } }      // 放在不能写的地方时，设置和日志改存到用户目录
    ini = stem + L".ini"; fresh = !Exists(ini); logFile = _wfopen(logTo.empty() ? (stem + L".log").c_str() : logTo.c_str(), after ? L"ab" : L"wb"); if (after) Log("上一份卡住了，这是换上来的第 %d 份", tries);
    if (forced.empty()) { auto get = [](const wchar_t* k, int d) { return (int)GetPrivateProfileIntW(L"glass", k, d, ini.c_str()); }; enabled = get(L"on", 1) != 0; order.power = std::clamp(get(L"power", 100) / 100.f, .2f, 1.f); order.flat = get(L"flat", 0) != 0;
        mood.pick = std::clamp(get(L"form", -1), -1, (int)MINE); mood.day = get(L"day", mood.day); mood.days = get(L"days", mood.days); mood.slept = get(L"slept", 0); mood.mins = get(L"mins", 0); order.fps = get(L"save", 0) ? 12 : 30; tinted = get(L"tinted", 0) != 0; { wchar_t v[200]; auto text = [&](const wchar_t* k) { GetPrivateProfileStringW(L"glass", k, L"", v, 200, ini.c_str()); return std::wstring(v); }; mine = text(L"picture"); if (auto x = text(L"lat"); !x.empty()) mood.lat = _wtof(x.c_str()); if (auto x = text(L"lon"); !x.empty()) mood.lon = _wtof(x.c_str()); } if (GetTickCount64() < 900000 && !fresh) mood.Rested(time(nullptr)); if (fresh) mood.meet = 180; }        // 刚开机：算是一觉醒来
    else { mood.pick = form; int h, m; if (swscanf_s(clock.c_str(), L"%d:%d", &h, &m) == 2) { time_t t = time(nullptr); tm l; localtime_s(&l, &t); shift = (h - l.tm_hour) * 3600 + (m - l.tm_min) * 60; } } if (flat >= 0) order.flat = flat > 0;
    if (!dirAs.empty()) dir = dirAs + L"\\";                                             // 只给测试用
    shelf = Shelf();
    WNDCLASSW c{}; c.lpfnWndProc = Proc; c.hInstance = inst; c.lpszClassName = L"WindowForClaudeHost"; c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); RegisterClassW(&c); c.lpszClassName = L"WindowForClaude"; RegisterClassW(&c);
    HWND me_ = CreateWindowExW(WS_EX_TOOLWINDOW, L"WindowForClaudeHost", WIDE(NAME_ZH), WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr); host = me_;
    glass = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP, L"WindowForClaude", WIDE(NAME_ZH), WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr); SetLayeredWindowAttributes(glass, 0, 255, LWA_ALPHA);
    tray.hWnd = host; tray.uID = 1; tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; tray.uCallbackMessage = M_TRAY; tray.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    if (forced.empty()) { Shell_NotifyIconW(NIM_ADD, &tray); if (!RegisterHotKey(host, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'X')) Log("Ctrl+Alt+X 已经被别的程序占着"); if (fresh) Tell(T(WIDE(NAME_ZH) L"已经开着", WIDE(NAME_EN) L" is running"), T(L"打开 Claude 就能看见。右键点这朵雏菊，可以换样子、放自己的画。需要深色主题。", L"Open Claude to see it. Right-click this daisy to change the look or use your own picture. Needs the dark theme.")); } Say(enabled ? T(L"在等 Claude 打开", L"waiting for Claude") : T(L"收起来了（点一下就出来）", L"hidden (click to show)"));
    RegisterPowerSettingNotification(host, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE); WTSRegisterSessionNotification(host, NOTIFY_FOR_THIS_SESSION); SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    if (!Lights()) { Log("现在没有能用的显卡，过一会儿再试"); SetTimer(host, T_BACK, 5000, nullptr); }
    { HANDLE t = nullptr; DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &t, 0, FALSE, DUPLICATE_SAME_ACCESS); beat = Awake(); std::thread(Guard, t).detach(); }
    Watch(); SetTimer(host, T_TICK, 1000, nullptr); if (enabled) Later(50); const ULONGLONG end = life ? Now() + life * 1000ull : 0; MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) { beat = Awake(); TranslateMessage(&m); DispatchMessageW(&m); if (end && Now() > end) { Log("一共画了 %d 帧", actor.frames.load()); DestroyWindow(host); break; } }
    if (logFile) { std::lock_guard g(logLock); fclose(logFile); logFile = nullptr; } return 0;
}
