// 拿编好的几天试 mood.h：每一行是一段“这时候在做什么”，看她该是哪种样子、什么时候换。用法：mood_check [blind]   blind：分不出是 Chat 还是 Code（没装配色主题的人）
#include "../src/mood.h"
#include <cstdio>
#include <string>
#include <vector>
static time_t At(int mo, int d, double h) { tm t{}; t.tm_year = 126 + (mo < 6); t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = (int)h; t.tm_min = (int)(h * 60) % 60; t.tm_isdst = -1; return mktime(&t); }
static const char* N[] = { "书桌", "月牙", "晚安", "早上好", "观测", "自己的画" };
int main(int argc, char**) {
    const bool blind = argc > 1;
    printf("东京 天黑（太阳 -6°）和天亮的钟点：\n"); for (int m : { 1, 3, 6, 9, 12 }) { double a = -1, b = -1; for (int i = 0; i < 1440; i++) { bool x = Mood::Sun(At(m, 21, i / 60.), 35.7, 139.7) < -6, y = Mood::Sun(At(m, 21, (i + 1) / 60.), 35.7, 139.7) < -6; if (x && !y) a = i / 60.; if (!x && y) b = i / 60.; } printf("  %2d-21  天亮 %02d:%02d  天黑 %02d:%02d\n", m, (int)a, (int)(a * 60) % 60, (int)b, (int)(b * 60) % 60); }
    struct Seg { int mo, d; double from, to; bool chat, active; const char* what; bool locked = false; };                                             // active：在动键盘鼠标；否则一动不动
    std::vector<Seg> S = { { 12, 31, 4.0, 4.6, true, true, "熬夜，Chat" }, { 12, 31, 4.6, 5.5, false, true, "熬夜，远程会话，跨过 5 点" }, { 12, 31, 5.5, 5.9, true, false, "走开了" }, { 12, 31, 5.9, 7.2, true, true, "又回来，天亮了还没睡" }, { 12, 31, 7.2, 14.5, true, false, "电脑睡了，人也睡了" }, { 12, 31, 14.5, 14.52, true, true, "起来，锁屏界面输密码", true }, { 12, 31, 14.52, 15.5, true, true, "Chat 说早上好" }, { 12, 31, 15.5, 17.6, false, true, "远程会话，做到天黑" }, { 12, 31, 17.6, 21.0, false, false, "出门吃饭 3 个多小时" }, { 12, 31, 21.0, 23.9, true, true, "跨年夜聊天" }, { 1, 1, 0.0, 1.5, true, true, "过了零点" }, { 1, 1, 1.5, 10.2, true, false, "睡觉" }, { 1, 1, 10.2, 10.9, true, true, "元旦早上" } };
    Mood m; m.lon = 139.7; m.lat = 35.7; m.day = 20261230; m.days = 7; double last = 0; int was = -1, lastDays = 0; double lg = -1; auto t0 = At(12, 31, 4.0); last = (double)t0;
    for (auto& s : S) { printf("—— %02d-%02d %05.2f  %s\n", s.mo, s.d, s.from, s.what); for (time_t t = At(s.mo, s.d, s.from), e = At(s.mo, s.d, s.to); t < e; t++) {
        if (s.active) last = (double)t; const double idle = (double)t - last; if (!s.active && idle > 1800) { if (t < e - 5) continue; }                  // 走开半小时后当作电脑睡了：程序不再走
        m.Step(t, idle, blind ? -1 : s.chat, !s.locked, !s.locked); if (m.form != was || m.days != lastDays) { tm l; localtime_s(&l, &t); printf("   %02d:%02d:%02d  %s  夜 %.2f  颜色 %.2f  第 %d 天\n", l.tm_hour, l.tm_min, l.tm_sec, N[m.form], m.late, m.grow, m.days); was = m.form; lastDays = m.days; } }
        printf("   这一段结束时：%s，颜色 %.2f，夜 %.2f\n", N[m.form], m.grow, m.late); }
    (void)lg; return 0;
}
