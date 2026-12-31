// 该是哪种样子：看天黑没黑、你在不在、一起待了多久。这里只有判断，不画画；test/mood_check.cpp 拿编好的几天来试它。
//   白天   早上好（颜色随着在一起的时间长满）→ 书桌          晚上   月牙 → 夜深了换成观测          九点以后你走开十分钟   晚安，回来她会醒
// 如果 Code 页有自己的主题色（底色不是灰的），就再分细一点：Chat 是早上好和月牙，Code 是书桌和观测
#pragma once
#include <algorithm>
#include <cmath>
#include <ctime>

enum Form { DESK, MOON, NIGHT, DAWN, PLATE, MINE, FORMS };                                // 书桌、月牙、晚安、早上好、观测、自己的画
struct Mood {
    static constexpr double NAP = 600, REST = 3 * 3600;                                   // 夜里多久没动静她就先睡；离开多久算是睡过一觉
    // 记在 ini 里的：右键指定的样子（-1 自动）；最近一次见面是哪天（早上 5 点换一天）、一起过了几天、上次睡醒是哪天、今天在一起多少分钟
    int pick = -1, day = 0, days = 0, slept = 0; double mins = 0, lat = 35, lon = 999;    // 纬度、经度：算天黑用。经度没写就按时区推
    float meet = 0;                                                                       // 头一回打开：先在书桌前见一面，还有多少秒
    int form = DESK; float late = 0, grow = 1; bool dirty = false, night = false;         // 结果；dirty：该存一下了
private:
    time_t hit = 0, last = 0, wake = 0; int hold = 0; bool asleep = false;
    static tm Local(time_t t) { tm l; localtime_s(&l, &t); return l; }
    static int Date(time_t t) { tm l = Local(t); return (l.tm_year + 1900) * 10000 + (l.tm_mon + 1) * 100 + l.tm_mday; }
public:
    // 太阳的高度（度）。低精度公式，差不到 0.1°
    static double Sun(time_t t, double lat = 35, double lon = 999) {
        const double R = 3.14159265358979 / 180, d = t / 86400. + 2440587.5 - 2451545, g = (357.529 + .98560028 * d) * R, q = 280.459 + .98564736 * d, L = (q + 1.915 * sin(g) + .020 * sin(2 * g)) * R, e = 23.439 * R;
        tm u; gmtime_s(&u, &t); tm l = Local(t); u.tm_isdst = l.tm_isdst; const double zone = difftime(mktime(&l), mktime(&u)) / 3600, H = (18.697374558 + 24.06570982441908 * d) * 15 * R + (lon < 900 ? lon : zone * 15) * R - atan2(cos(e) * sin(L), cos(L)), dec = asin(sin(e) * sin(L)), phi = lat * R;
        return asin(sin(phi) * sin(dec) + cos(phi) * cos(dec) * cos(H)) / R;
    }
    // now：现在；idle：多少秒没碰键盘鼠标；page：0 是 Code，1 是 Chat，-1 分不出；here：Claude 窗口看得见；seen：屏幕亮着、没锁
    void Step(time_t now, double idle, int page, bool here, bool seen) {
        const tm l = Local(now); const double h = l.tm_hour + l.tm_min / 60., dt = last ? difftime(now, last) : 0; last = now; const time_t h1 = now - (time_t)idle;
        if (!hit) hit = h1; else if (difftime(h1, hit) > 2) {                             // 有动静了：看看这是走开多久之后的第一下
            const double gap = difftime(h1, hit); hit = h1; if (gap >= REST) Rested(now); else if (asleep) { hold = 20; wake = now + hold; } asleep = false;
        }
        const bool dark = Sun(now, lat, lon) < -6; night = dark || (slept != Date(now) && l.tm_hour < 11);                                                        // 天亮了但你还没睡：还算夜里，不急着说早上好
        { const double x = std::clamp((h + (h < 12 ? 24 : 0) - 21) / 5, 0., 1.); late = night ? (float)(x * x * (3 - 2 * x)) : 0; } if (late > 0 && idle >= NAP) asleep = true; if (!seen && now < wake) wake = now + hold;                                                            // 还锁着屏：等看得见了再醒
        const int id = Date(now - 5 * 3600); if (here && idle < 60 && id != day) { day = id; days++; dirty = true; } if (here && idle < 180 && dt > 0 && dt < 5) mins += dt / 60;
        grow = (float)(.06 + .94 * (1 - exp(-mins / 28))); if (grow > .97f) grow = 1;
        if (meet > 0 && here && dt > 0 && dt < 5) meet -= (float)dt;
        form = pick >= 0 ? pick : meet > 0 ? DESK : asleep || now < wake ? NIGHT : night ? (page == 1 || (page < 0 && late < .5f) ? MOON : PLATE) : page == 1 || (page < 0 && grow < 1) ? DAWN : DESK;
    }
    // 离开了很久（或者刚开机）：先看见她趴着醒过来，再换成该有的样子。四点以后的第一次算睡醒：新的一天，颜色从头长
    void Rested(time_t now) { const int d = Date(now); if (Local(now).tm_hour >= 4 && slept != d) { slept = d; mins = 0; } hold = 9; wake = now + hold; dirty = true; }
};
