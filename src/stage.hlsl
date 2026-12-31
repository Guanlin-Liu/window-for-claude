// 玻璃上的画，全在显卡上现算。坐标约定：p 是窗口像素，q 是她那张画自己的像素（2048 x 3072），th 是以 θ_E 为单位的天空坐标。
// 三道工序：Back 画天空、星、透镜和桌沿（慢，不用每帧都重画）→ Scene 把她叠上去 → Light 换成“该加多少光”。
// t 每 120 秒绕回一次，所有动作的频率都是 2π/120 的整数倍，绕回时看不出来。

#ifndef FORM
#define FORM 0                              // 编译时给：0 书桌 1 月牙 2 晚安 3 早上好 4 观测 5 自己的画
#endif
cbuffer C : register(b0) {
    float2 res; float dpr, t;               // 窗口像素、放大倍数、时间（秒，0…120）
    float2 lensAt; float ring, lensOn;      // 透镜中心（像素）、θ_E 有多少像素、亮度
    float2 srcAt; float srcTurn, split;     // 背景星系的位置（θ_E）、盘的转角、左右两幅画的分界（像素，在正文栏正中）
    float4 qso[4];                          // 类星体的四个像：x y（θ_E）、亮度
    float2 figAt; float figScale, figOn;    // 她那张画的左上角（像素）、画的一个像素占多少窗口像素、亮度
    float mixPose, blink, wind, breath;     // 两个姿势之间走到哪、眼皮合了多少、风、呼吸（-1…1）
    float2 gaze; float sweep, lamp;         // 眼珠偏多少（画的像素）、扫过头发的光走到哪、你那边灯的明暗
    float2 nod; float touch, rim;           // 头微微动多少（画的像素）、指尖碰到玻璃多久了（秒，负数 = 没碰）、发丝上蓝光的起伏
    float4 baseCol;                         // 页面底色；a = 总亮度
    float2 head; float flat_, lod;          // 顶栏高度和过渡（像素）、平涂画法 = 1、画缩小时用第几级
    float4 poseA, poseB;                    // x 眼睛能动 y 在写字
    float2 pen; float deskY, steam;         // 写字时手的小动作（画的像素）、桌沿的高度（窗口像素）、热气
    float4 flatEye;                         // 平涂画法里眼睛那一小块（窗口像素：左 上 右 下）
    float bow, bowOn, arm, plain;           // 头低到哪了（0 抬着 … 1 低着）、正在抬头或低头、左手抬到哪了（0 放在书上 … 1 贴着玻璃）、右边不要夜空
    float grow, late, pulse, glow;          // 早上好：颜色长到哪了；夜有多深（0 傍晚 … 1 后半夜）；线上那点光走到哪；这种样子发光多少
    float4 thread[24];                      // 蓝线：48 个点（窗口像素），每个 float4 两个；thread[23].w = 0 就没有线
    float days, veil, raw, armBlur;         // 一起过了多少天（月牙的天上就有多少颗小金星）；玻璃板上的影子显出来多少；1 = 出片用，不加抖动；左手这一帧里走了多少（拖影）
    float4 cue;                             // x 光从指尖铺到哪了（9 = 全亮） z 嘴角；只有出片时才动的（test/reel.cpp）：y 薄云飘到哪了（-9 = 没有） w 灯比平时亮多少
    float2 size, reach;                     // 自己的画有多大（像素）；左手为了够着光标，多转多少（弧度）、多伸多少
    float4 tap;                             // 光标碰到玻璃：在哪（窗口像素）、多久了（秒）、多亮
    float4 leftAt; float2 leftSize, spare2; // 左边换成的图：左上角（窗口像素）、一个像素占多少窗口像素、有没有（0 = 还是透镜）；图有多大
};
SamplerState L : register(s0);              // 线性、贴边
Texture2D back : register(t0);
Texture2D figA : register(t1); Texture2D figB : register(t2);      // 画（颜色已减掉背景），透明度是抠像
Texture2D mapA : register(t3); Texture2D mapB : register(t4);      // r 飘动 g 相位 b 光泽 a 随呼吸动多少。另外几种样子里 mapB 是光（tools/forms.py）
Texture2D shut : register(t5);              // 闭着眼的那一小块；透明度 = 归眼皮管的地方
Texture2D field : register(t6);             // 左边那张观测图里透镜以外的东西（tools/field.py）
Texture2D scene : register(t7);             // Scene 的结果，带逐级缩小
Texture2D<float> gain : register(t8);       // 每一列能透多少光
Texture2D flatA : register(t9); Texture2D flatB : register(t10); Texture2D flatShut : register(t11);     // 平涂画法：整张场景，和闭着的眼睛
Texture2D white : register(t12);            // 拿掉虹膜、补成眼白的那一小块；透明度 = 眼眶以内
Texture3D<float4> morph : register(t13);    // 抬头 ↔ 低头：每一步两张画各自该往哪儿取样
Texture2D armUp : register(t14); Texture2D armDown : register(t15); Texture2D desk : register(t16); Texture2D leftPic : register(t17);      // 左边换成的图。左手：贴着玻璃的、放在书上的、拿走手臂以后的桌面（tools/arm.py）

float4 Full(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0, 1); }
static const float W0 = .05235988;          // 2π/120

// ---------------------------------------------------------------- 随机数和噪声
uint H(uint2 v) { v = v * 1664525u + 1013904223u; v.x += v.y * 1664525u; v.y += v.x * 1664525u; v ^= v >> 16; v.x += v.y * 1664525u; return v.x ^ (v.x >> 16); }
float  R1(int2 c) { return H(uint2(c)) * (1.0 / 4294967296.0); }
float4 R4(int2 c) { uint a = H(uint2(c)), b = H(uint2(c) + 7919u); return float4(a & 65535u, a >> 16, b & 65535u, b >> 16) / 65535.0; }
float Noise(float2 x, int wrap = 0) { float2 i = floor(x), f = x - i; f = f * f * f * (f * (f * 6 - 15) + 10); int2 c = int2(i), d = c + 1; if (wrap) { c.y = c.y & (wrap - 1); d.y = d.y & (wrap - 1); } return lerp(lerp(R1(c), R1(int2(d.x, c.y)), f.x), lerp(R1(int2(c.x, d.y)), R1(d), f.x), f.y); }
float Fbm(float2 x, int n) { float s = 0, a = .5; for (int i = 0; i < n; i++) { s += a * Noise(x); x = float2(1.6 * x.x + 1.2 * x.y, -1.2 * x.x + 1.6 * x.y) + 11.3; a *= .5; } return s; }

// ---------------------------------------------------------------- 引力透镜：β = θ − α(θ)，SIE（Kormann 等 1994）加外部剪切。参数和 tools/lens.py 一样
static const float Q = .72, PA = .4886922, G1 = .0421324, G2 = -.0353533;                // 轴比、位置角 28°、剪切 0.055 @ -20°
float2 Bend(float2 p) {
    const float c = cos(PA), s = sin(PA), f = sqrt(1 - Q * Q), k = sqrt(Q) / f; float u = c * p.x + s * p.y, v = -s * p.x + c * p.y, psi = sqrt(Q * Q * u * u + v * v) + 1e-6, z = f * v / psi;
    float au = k * atan(f * u / psi), av = k * .5 * log((1 + z) / (1 - z)); return float2(c * au - s * av, s * au + c * av) + float2(G1 * p.x + G2 * p.y, G2 * p.x - G1 * p.y);
}
// 背景里那个旋涡星系：核球、两条旋臂，旋臂上一颗颗恒星形成区。b：离星系中心多远（θ_E）
float3 Spiral(float2 b) {
    const float c = cos(1.134464), s = sin(1.134464), q = .55, re = .12; float2 d = float2(c * b.x + s * b.y, -s * b.x + c * b.y) / re; d = float2(d.x * sqrt(q), d.y / sqrt(q));
    float r = length(d) + 1e-4, a = atan2(d.y, d.x) + srcTurn; if (r > 4.4) return 0; float ph = 2 * a - 4.6 * log(r + .22);
    float disc = exp(-1.35 * r), arm = .5 + .5 * cos(ph); arm *= arm; float lace = .72 + .56 * Fbm(d * 2.1 + 9, 3); float3 o = float3(.22, .40, .95) * disc * (.16 + 1.25 * arm) * lace;
    float2 g = d / .46; int2 i0 = int2(floor(g)); float3 k = 0;                                                                                  // 一颗颗亮结：每格最多一颗，只长在旋臂上
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) { int2 i = i0 + int2(x, y); float4 z = R4(i + 400); float2 u = (i + .2 + .6 * z.xy) * .46; float ru = length(u), au = .5 + .5 * cos(2 * (atan2(u.y, u.x) + srcTurn) - 4.6 * log(ru + .22)); if (z.z > .25 + .65 * au) continue;
        float2 e = d - u; float w = .055 + .075 * z.w; k += lerp(float3(.50, .72, 1.0), float3(1.0, .46, .66), step(.80, frac(z.w * 7.3))) * exp(-dot(e, e) / (w * w)) * (.25 + .75 * au) * (.5 + z.x); }
    return (o + k * exp(-.95 * r) * 1.25 + float3(1.0, .90, .76) * exp(-r * r / .14) * .62) * smoothstep(4.4, 2.6, r);
}
// 更远处零零碎碎的小星系：撒在源平面上，被透镜拉弯是自动的
float3 Specks(float2 b) {
    float3 o = 0; float2 g = b / .62; int2 c = int2(floor(g)); for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) { int2 i = c + int2(x, y); float4 r = R4(i + 900); if (r.z > .5 || dot(i + .5, i + .5) < 1.2) continue;
        float2 d = (g - (i + .15 + .7 * r.xy)) * .62; float an = r.w * 6.283; d = float2(cos(an) * d.x + sin(an) * d.y, (-sin(an) * d.x + cos(an) * d.y) * (1.6 + 2 * r.z)); float k = length(d) / (.018 + .03 * r.w);
        o += lerp(float3(.40, .58, 1.0), float3(1.0, .60, .34), step(.62, r.w)) * exp(-1.9 * k) * (.35 + .8 * r.z); } return o;
}
float3 Lens(float2 p) {
    float2 th = (p - lensAt) / ring; float rr = length(th); if (rr > 3.4) return 0;
    float2 b = th - Bend(th); float3 o = Spiral(b - srcAt) * 1.30 + Specks(b) * .70 * smoothstep(1.9, 1.35, rr);
    // 前景的椭圆星系：n = 4 的塞西克轮廓
    const float c = cos(PA), s = sin(PA); float2 e = float2(c * th.x + s * th.y, -s * th.x + c * th.y); float r = sqrt(e.x * e.x * .78 + e.y * e.y / .78 + .0016) / .34, S = exp(-7.67 * (pow(r, .25) - 1)) * .055;
    o = 1 - exp(-1.35 * (o + lerp(float3(.86, .44, .20), float3(1.0, .86, .64), saturate(S * 1.15)) * S * 1.3));
    // 类星体的四个像：同一条光变曲线，按各自的时间延迟先后到；带哈勃那样的十字衍射芒
    for (int i = 0; i < 4; i++) { float2 d = (p - lensAt - qso[i].xy * ring) / dpr; float f = qso[i].z, m = dot(d, d); if (m > 14400 || f <= 0) continue;
        float2 a = abs(float2(.7071 * (d.x + d.y), .7071 * (d.x - d.y))); float w = 4 + 21 * f, spike = exp(-a.x * a.x / .55) * exp(-a.y / w) + exp(-a.y * a.y / .55) * exp(-a.x / w), rr = sqrt(m);
        o += float3(.82, .91, 1.0) * (1.25 * exp(-m / (3.2 + 9 * f)) + f * (.62 * exp(-rr / 5.5) + .85 * spike + .10 * exp(-pow((rr - 7.5) / 1.1, 2)))); }                                // 亮核、光晕、衍射芒、第一圈艾里环
    return o;
}
// ---------------------------------------------------------------- 夜空
float3 Stars(float2 c) {                    // c：CSS 像素
    static const float3 K[3] = { float3(30, .30, .85), float3(74, .42, 1.15), float3(236, .52, 1.7) }; float3 o = 0;      // 格子大小、有星的概率、星点大小
    for (int l = 0; l < 3; l++) { float S = K[l].x; int2 g = int2(floor(c / S)); float4 r = R4(g + 1000 * (l + 1)); if (r.z > K[l].y) continue; float4 q = R4(g - 5000 * (l + 1)); float2 d = c - (g + .12 + .76 * r.xy) * S;
        float m = dot(d, d), b = lerp(.12, 1, pow(q.x, 2.2)) * (l == 2 ? 1 : .8), tw = 1 - .34 * q.y * (.5 + .5 * sin(t * W0 * floor(9 + 34 * q.z) + q.w * 6.283));
        float3 k = lerp(float3(.72, .82, 1.0), float3(1.0, .88, .74), smoothstep(.70, .95, q.w)); float w = K[l].z; o += k * b * tw * exp(-m / (w * w));
        if (l == 2) { float2 a = abs(d); o += k * b * tw * tw * (.10 * exp(-m / 60) + .60 * (exp(-a.x * 1.7) * exp(-a.y / 5.5) + exp(-a.y * 1.7) * exp(-a.x / 5.5))); } }
    return o;
}
float3 Sky(float2 p) {
    float2 c = p / dpr; float y = p.y / res.y; float3 a = float3(8, 13, 30) / 255, b = float3(15, 24, 51) / 255, d = float3(26, 36, 71) / 255, o = y < .55 ? lerp(a, b, y / .55) : lerp(b, d, (y - .55) / .45);
    // 一条斜着的银河：蓝灰的星光底，中间夹着暗尘带，边上一点点氢的红
    float2 u = float2(c.x * .80 + c.y * .60, -c.x * .60 + c.y * .80) / 760, w = float2(Fbm(u * 2.1 + 3.1, 5), Fbm(u * 2.1 + 8.7, 5)) - .5; float v = u.y + .30 + .16 * w.x, band = exp(-v * v / .055) + .55 * exp(-pow(v + 1.02, 2) / .05);
    float n = Fbm(u * 3.4 + 1.3 * w, 6), dust = smoothstep(.44, .66, Fbm(u * float2(3.2, 6.4) + 2.4 * w.yx + 20, 6)) * exp(-pow((v + .02) / .17, 2)); float glow = band * (.35 + 1.1 * smoothstep(.25, .75, n)) * (1 - .80 * dust);
    float3 neb = lerp(float3(.115, .155, .30), float3(.27, .235, .33), smoothstep(.40, .72, Fbm(u * 1.7 + 41, 4))) * glow + float3(.30, .075, .12) * smoothstep(.60, .78, Fbm(u * 5.2 + 63 + w, 5)) * band * .55;
    float fine = R1(int2(c * .8)); return o + neb * .80 + band * (1 - dust) * (smoothstep(.975, 1, fine) * .22 + .05 * Noise(c * .9)) + Stars(c) * (1 - .6 * dust * band);
}
float Halo(float2 s, float2 z, float m) { float2 e = smoothstep(-m, m * .4, min(s, z - s)); return e.x * e.y; }      // 光晕晕到画框外面就收掉，不留一道边
// 左边换成的图：黑底的画，只加光，很慢地呼吸
float3 Picture(float2 p) {
    float2 s = (p - leftAt.xy) / leftAt.z, z = leftSize; if (any(s < -80) || any(s > z + 80)) return baseCol.rgb; s.y += z.y * .0014 * sin(t * W0 * 20) * smoothstep(1, .3, s.y / z.y); float r = .25 / leftAt.z, m = max(0, log2(1 / leftAt.z) - 1), k = lerp(1, .62, late); float4 c = 0;
    if (all(s > 1) && all(s < z - 1)) for (int j = 0; j < 4; j++) c += .25 * leftPic.SampleLevel(L, (s + r * float2(j & 1 ? 1 : -1, j & 2 ? 1 : -1)) / z, m); float2 u = s / z; float3 b = (leftPic.SampleLevel(L, u, 4).rgb + leftPic.SampleLevel(L, u, 5).rgb + leftPic.SampleLevel(L, u, 6).rgb * 1.2) * .085 * k * Halo(s, z, 78); float body = saturate(leftPic.SampleLevel(L, u, 5.2).a * 1.15);
    return baseCol.rgb * (1 - c.a * lensOn) + (1 - (1 - saturate(c.rgb * k)) * (1 - saturate(b * (1 - body * .92)))) * lensOn;
}
// 左边：一张观测图。透镜和类星体现算，其余的星系和恒星是静止的视场；右边：她身后的夜空
float3 Field(float2 p) {
    if (leftAt.w > 0) return Picture(p);
    float k = ring / 360; float2 uv = ((p - lensAt) / k + float2(760, 960)) / float2(1600, 2088); float3 o = any(uv <= 0) || any(uv >= 1) ? 0 : field.SampleLevel(L, uv, max(0, -log2(k) - .3)).rgb;
    float g = Noise(p / dpr * 1.1) + .6 * R1(int2(p)); o = (o + Lens(p) + float3(.80, .92, 1.25) * max(g - .62, 0) * .020) * lensOn;                     // 一点点天光的噪声，像真的曝光
    return baseCol.rgb + o * (1 - baseCol.rgb);                                                                                                    // 垫上页面底色：后面减掉底色时，星系的颜色一点不丢
}
float4 Back(float4 at : SV_Position) : SV_Target {
    float2 p = at.xy; float side = smoothstep(-160, 160, (p.x - split) / dpr); if (side <= 0) return float4(Field(p), 1); if (plain >= 1) return float4(side < 1 ? lerp(Field(p), baseCol.rgb, side) : baseCol.rgb, 1); float3 o = Sky(p);
    float k = smoothstep(-1.2, 1.2, (p.y - deskY) / dpr), e = max(p.y - deskY, 0) / dpr; o = lerp(o, float3(.030, .034, .060) + float3(.10, .075, .075) * exp(-e / 2.2), k * .94);                // 她的桌子往正文这边延一点，渐渐没进暗处
    float2 g = (p / res - float2(.5, 1.04)) / float2(.46, .30); o += float3(231, 154, 92) / 255 * .10 * saturate(1 - length(g));                      // 你那边灯光的一点暖色
    o = lerp(o, baseCol.rgb, plain); return float4(side < 1 ? lerp(Field(p), o, side) : o, 1);
}

#if FORM == 0
// ---------------------------------------------------------------- 她：坐在书桌对面
static const float2 FIG = float2(2048, 3072);
static const float4 IRIS[2] = { float4(891, 742, 50, 51), float4(1197, 652, 49, 50) };     // 两边的虹膜（左右以画面为准）：中心、半径
static const float4 LIDBOX = float4(736, 536, 1376, 888);                                  // 下面几行由 tools/paint.py 量出来：眼皮管的范围、上眼睑睁着和合上时的曲线（三次）
static const float2 LID[2] = { float2(869, 79), float2(1207, 89) };
static const float4 OPEN[2] = { float4(712.865, 13.781, 13.775, -18.934), float4(608.444, -12.834, 23.17, -1.283) }, SHUT[2] = { float4(789.111, -16.772, -15.567, 1.479), float4(686.116, -32.831, -14.733, 4.229) };

float2 Drift(float4 m, float2 q, float4 pose) {                                            // 这一点此刻被风、呼吸和头的小动作带到哪儿去了
    float ph = m.g * 6.283, y = q.y * .0021, s1 = sin(t * W0 * 16 + ph - y * 2.1), s2 = sin(t * W0 * 31 + ph * 1.7 - y * 4.3), s3 = sin(t * W0 * 7 + ph * .6);
    float2 d = m.r * wind * float2(9.0 * s1 + 4.2 * s2 + 5.0 * s3, 2.0 * s2 - 1.4 * s1); float h = smoothstep(1240, 760, q.y); d += h * (nod + float2(-(q.y - 1040), q.x - 1070) * nod.x * .00035);
    if (pose.y > 0) d += pose.y * pen * smoothstep(1, .45, length((q - float2(290, 2260)) / float2(300, 400)));
    return d + float2(0, -2.6 * breath * m.a);
}
float3 Glance(Texture2D img, float2 s, float3 o) {                                         // 眼珠转动：虹膜整块在眼白上移动，出不了眼眶
    float2 uv = (s - LIDBOX.xy) / (LIDBOX.zw - LIDBOX.xy); if (any(uv <= 0) || any(uv >= 1)) return o; float4 w = white.SampleLevel(L, uv, 0); if (w.a <= 0) return o; int i = s.x > 1030; float2 u = s - gaze;
    float now = 1 - smoothstep(.97, 1.03, length((u - IRIS[i].xy) / IRIS[i].zw)); return lerp(o, lerp(w.rgb, img.SampleLevel(L, u / FIG, lod).rgb, now), w.a * saturate(length(gaze)));
}
float3 Lids(float2 s, float3 o) {                                                          // 上眼睑带着睫毛往下走，不是两张图互相淡化
    float2 uv = (s - LIDBOX.xy) / (LIDBOX.zw - LIDBOX.xy); if (any(uv <= 0) || any(uv >= 1)) return o; float m = shut.SampleLevel(L, uv, 0).a; if (m <= 0) return o;
    int i = s.x > 1030; float x = (s.x - LID[i].x) / LID[i].y; if (abs(x) > 1.5) return o; float xc = clamp(x, -1.12, 1.12); float4 pw = float4(1, xc, xc * xc, xc * xc * xc); float yo = dot(OPEN[i], pw), yc = dot(SHUT[i], pw), yb = lerp(yo, yc, blink);
    float k = smoothstep(yo - 70, yb - 12, s.y); float3 c = shut.SampleLevel(L, (float2(s.x, s.y + (yc - yb) * k) - LIDBOX.xy) / (LIDBOX.zw - LIDBOX.xy), 0).rgb; float lash = 1 - smoothstep(.24, .50, dot(c, float3(.3, .6, .1)));
    float over = max(1 - smoothstep(yb - 3, yb + 3, s.y), lash * (1 - smoothstep(yb + 13, yb + 22, s.y))); over = lerp(over, 1, smoothstep(.86, 1, blink)); return lerp(o, c, over * m * smoothstep(0, .12, blink));
}
float4 Figure(Texture2D img, Texture2D map, float2 q, float4 pose, out float gloss) {
    float4 m = map.SampleLevel(L, q / FIG, 0); float2 s = q - Drift(m, q, pose); gloss = map.SampleLevel(L, s / FIG, 0).b; if (any(s < 1) || any(s >= FIG - 1)) { gloss = 0; return 0; }
    float r = .25 / figScale; float4 o = 0; for (int j = 0; j < 4; j++) { float2 u = s + r * float2(j & 1 ? 1 : -1, j & 2 ? 1 : -1); float4 c = img.SampleLevel(L, u / FIG, lod); if (pose.x > 0) { c.rgb = Glance(img, u, c.rgb); if (blink > 0) c.rgb = Lids(u, c.rgb); } o += c; }
    return o * .25;
}
// 左手：两只抠好的手臂绕手肘转，抬到一半换过去。离手肘越远转得越满，袖子就跟着弯；手腕以后再多弯一点；换的时候手变窄，像手心正转过来
static const float2 ELBOW = float2(1790, 2440); static const float TURN = 1.0646508, WRIST = .2967060; static const float4 UP = float4(1216, 1152, 688, 1408), DOWN = float4(560, 2176, 1344, 416), TOP = float4(544, 2176, 1216, 576);
static const float3 UPAX = float3(-.14549, -.98936, -218.24), DOWNAX = float3(-.99954, -.03029, -19.99);                                  // 手的朝向，和它离手肘偏多少
float4 Limb(Texture2D img, float4 box, float3 ax, float2 q, float turn, float wrist, float thin, float far) {
    float2 d = q - ELBOW; float r = length(d), a = turn * smoothstep(40, 420, r) + wrist * smoothstep(560, 1000, r), c = cos(a), s = sin(a); d = float2(c * d.x - s * d.y, s * d.x + c * d.y) * (1 - far * smoothstep(200, 1250, r));
    float2 n = float2(-ax.y, ax.x); d += n * (dot(d, n) - ax.z) * (1 / thin - 1) * smoothstep(560, 760, r); float2 uv = (ELBOW + d - box.xy) / box.zw; return any(uv <= 0) || any(uv >= 1) ? 0 : img.SampleLevel(L, uv, lod);
}
float2 Pad(float2 f) { float2 d = f - ELBOW; float r = length(d), a = reach.x * smoothstep(40, 420, r), c = cos(a), s = sin(a); return ELBOW + float2(c * d.x + s * d.y, -s * d.x + c * d.y) / (1 - reach.y * smoothstep(200, 1250, r)); }      // 指尖此刻在哪
float4 Hand(float2 q, float4 a, inout float gloss) {
    float2 e = (q - TOP.xy) / TOP.zw; if (all(e > 0) && all(e < 1)) { float4 k = desk.SampleLevel(L, e, lod); e = min(e, 1 - e) * TOP.zw; k.a = max(k.a, smoothstep(2440, 2500, q.y) * smoothstep(1700, 1640, q.x) * smoothstep(0, 60, min(e.x, e.y)) * smoothstep(0, .35, arm)); a = lerp(a, float4(k.rgb, 1), k.a); }      // 手离开以后的桌面；手底下的影子慢慢散掉
    if (length(q - ELBOW) > 1480) return a; float4 up = 0, down = 0; const int N = armBlur > .002 ? 8 : 4; const float jit = armBlur > .002 ? R1(int2(q * figScale + 9000)) : .5; for (int j = 0; j < N; j++) {
        float2 u = q + .25 / figScale * float2(j & 1 ? 1 : -1, j & 2 ? 1 : -1); float g = saturate(arm + armBlur * ((j + jit) / N - .5)), z = (g - .51) / .16, thin = 1 - .38 * exp(-z * z), ex = reach.x * g;
        if (arm > .40) up += Limb(armUp, UP, UPAX, u, (1 - g) * TURN + ex, (1 - g) * WRIST, thin, reach.y * g); if (arm < .62) down += Limb(armDown, DOWN, DOWNAX, u, ex - g * TURN, -.4 * g * WRIST, thin, 0); }
    float k = smoothstep(.45, .57, arm); up *= smoothstep(0, .6, k) / N; down *= (1 - smoothstep(.4, 1, k)) / N; gloss *= (1 - down.a) * (1 - up.a); a = a * (1 - down.a) + down; return a * (1 - up.a) + up;
}
float4 Scene(float4 at : SV_Position) : SV_Target {
    float2 p = at.xy; if (flat_ > 0) { float3 a = flatA.Load(int3(p, 0)).rgb; if (mixPose > 0) a = lerp(a, flatB.Load(int3(p, 0)).rgb, mixPose); if (blink > .5 && all(p >= flatEye.xy) && all(p < flatEye.zw)) a = flatShut.Load(int3(p - flatEye.xy, 0)).rgb; return float4(a, 1); }
    float2 q = (p - figAt) / figScale; float3 o = back.Load(int3(p, 0)).rgb, wave = 0;
    if (all(q > -40) && all(q < FIG + 40)) {
        float ga, gb = 0; float4 to = bowOn > 0 ? morph.SampleLevel(L, float3(q / FIG, (bow * 8 + .5) / 9), 0) * 512 : 0;      // 抬头低头时两张画都跟着弯，五官始终对得上
        float4 a = Figure(figA, mapA, q + (poseA.y > 0 ? to.zw : to.xy), poseA, ga); if (mixPose > 0) { float4 b = Figure(figB, mapB, q + (poseB.y > 0 ? to.zw : to.xy), poseB, gb); a = lerp(a, b, mixPose); ga = lerp(ga, gb, mixPose); }
        if (arm > 0) a = Hand(q, a, ga);
        // 一道光沿着头发慢慢扫过去：只提亮本来就亮的发丝，发梢带一点透镜那边的蓝
        float u = (q.x * .42 + q.y - 260) / 2300, w = exp(-pow((u - sweep) / .10, 2)), lum = dot(a.rgb, float3(.3, .6, .1)); a.rgb += ga * w * smoothstep(.30, .78, lum) * lerp(float3(.30, .235, .15), float3(.20, .25, .36), saturate(u * 1.5 - .45));
        a.rgb *= 1 + lamp * smoothstep(.05, .5, a.r - a.b) + rim * smoothstep(.02, .3, a.b - a.r);
        o = lerp(o, o * (1 - a.a) + a.rgb, figOn);
        // 杯子上的热气
        float2 h = float2(q.x - 1856, 2424 - q.y) / float2(1, 760); if (steam > 0 && h.y > 0 && h.y < 1) { float sway = 26 * sin(h.y * 5 - t * W0 * 12) * h.y, wd = lerp(44, 150, h.y), x = (h.x - sway) / wd, n = Noise(float2(x * 1.7 + 5, h.y * 5 - t * 64 / 120.0), 64) * .6 + Noise(float2(x * 3.6 + 31, h.y * 11 - t * 128 / 120.0), 128) * .4;
            o += (1 - saturate(o)) * float3(1.04, .97, .93) * steam * smoothstep(.40, .82, n) * exp(-x * x * 1.6) * smoothstep(0, .10, h.y) * pow(1 - h.y, 1.4) * figOn; }
        // 指尖贴上玻璃：先荡开一圈涟漪，然后留一点光
        float tw = smoothstep(.80, 1, arm) * figOn; if (touch >= 0 && tw > 0) { static const float2 F[5] = { float2(1422, 1229), float2(1531, 1206), float2(1611, 1274), float2(1695, 1422), float2(1256, 1468) }; for (int i = 0; i < 5; i++) { float d = length(q - Pad(F[i])), z = touch - .07 * i, rr = 30 + 330 * (1 - exp(-1.5 * max(z, 0)));
            wave += float3(.62, .80, 1.0) * tw * (exp(-pow((d - rr) / (10 + 26 * saturate(z)), 2)) * .34 * exp(-2.1 * max(z, 0)) * step(0, z) + .16 * exp(-d * d / 1500) * smoothstep(0, .5, z)); } }
    }
    if (tap.w > 0) for (int i = 0; i < 2; i++) { float d = length(p - tap.xy) / dpr, z = tap.z - .17 * i; if (z > 0) wave += float3(.62, .80, 1.0) * tap.w * (exp(-pow((d - 4 - 132 * (1 - exp(-1.7 * z))) / (2.4 + 10 * saturate(z)), 2)) * (i ? .24 : .42) * exp(-2.3 * z) + (i ? 0 : .24) * exp(-d * d / 60) * exp(-3.5 * z)); }      // 光标碰到玻璃，从那里漾开
    float lit = 1; if (cue.x < 8) {                                                                                                                   // 手贴上来，光跟着涟漪铺开
        float R = cue.x * 3900, d = length(q - float2(1500, 1290)); lit = 1 - smoothstep(R - 1300 * saturate(cue.x * 1.6), R, d); lit = lit * lit * (3 - 2 * lit) * step(.0005, cue.x); lit = lerp(1, lit, smoothstep(-330, -90, (p.x - split) / dpr)); o = lerp(baseCol.rgb, o, lit);
        if (cue.x > 0) wave += float3(.30, .46, .80) * .10 * exp(-pow((d - R + 300) / 260, 2)) * saturate(1.2 - cue.x) * saturate(cue.x * 9) * (p.x > split); }
    o += wave;
    // 玻璃的反光
    float x = p.x / res.x + .18 * p.y / res.y, sh = smoothstep(.785, .80, x) * smoothstep(.885, .87, x) + smoothstep(.908, .913, x) * smoothstep(.936, .931, x);
    return float4(o + float3(234, 240, 255) / 255 * .026 * sh * lit, 1);
}
#else
// ---------------------------------------------------------------- 她：另外几种样子。画都是 1536 x 2784，正好占满正文右边那一条
#if FORM == 5
#define FIG size
#else
static const float2 FIG = float2(1536, 2784);
#endif
#if FORM == 1                                 // 闭眼那一小块在画里的位置（tools/forms.py）
static const float4 EYES = float4(520, 430, 860, 690);
#elif FORM == 4
static const float4 EYES = float4(480, 580, 1040, 830);
#elif FORM != 5
static const float4 EYES = float4(540, 1170, 1010, 1470);
#endif
#if FORM == 5
static const float4 EYES = 0;
#endif
float4 Shut(float2 s) { float2 u = (s - EYES.xy) / (EYES.zw - EYES.xy); return any(u <= 0) || any(u >= 1) ? 0 : shut.SampleLevel(L, u, 0); }
float3 Taps(Texture2D img, float2 s, out float a) { a = 0; if (any(s < 1) || any(s > FIG - 1)) return 0; float r = .25 / figScale; float4 o = 0; for (int j = 0; j < 4; j++) o += img.SampleLevel(L, (s + r * float2(j & 1 ? 1 : -1, j & 2 ? 1 : -1)) / FIG, lod); o *= .25; a = o.a; return o.rgb * smoothstep(.004, .020, max(o.r, max(o.g, o.b))); }      // 底稿空处剩的一点点纸纹不要
float4 Lamp(float2 s) { float4 m = mapB.SampleLevel(L, s / FIG, 0); return float4(lerp(m.r, m.g, late).xxx, m.b); }      // 底稿都画足亮，这里照夜的深浅压下来；w 是每种样子自己的那一层
float3 Bloom(Texture2D img, float2 s) { return (img.SampleLevel(L, s / FIG, 4).rgb + img.SampleLevel(L, s / FIG, 5).rgb + img.SampleLevel(L, s / FIG, 6).rgb * 1.2 + img.SampleLevel(L, s / FIG, 7).rgb * 1.4) * .25; }      // 亮处往四周晕开一点
float2 Sway(float4 m, float2 q, float amp) { float ph = m.g * 6.283, y = q.y * .0024; return m.r * wind * amp * float2(sin(t * W0 * 14 + ph - y * 2.1) + .45 * sin(t * W0 * 29 + ph * 1.7 - y * 4.3) + .5 * sin(t * W0 * 6 + ph * .6), .25 * sin(t * W0 * 27 + ph * 1.3)); }
static const float2 HEART = float2(.228, .215);      // 那簇小金星的中心（右边这一条里的比例）
// 版画里那种八角星：四长四短，每根芒一半亮一半暗
float3 Star8(float2 d, float R, float tw) {
    float r = length(d); if (r > R) return 0; float a = atan2(d.y, d.x), o = 0;
    for (int k = 0; k < 8; k++) { float an = k * .7853982, l = (k & 1) ? .46 : 1; float2 e = float2(cos(an), sin(an)); float x = dot(d, e), y = d.x * e.y - d.y * e.x; if (x < 0) continue; float w = R * .060 * (1 - x / (R * l)); if (w <= 0) continue; o = max(o, smoothstep(w + .6, w - .4, abs(y)) * (y > 0 ? 1 : .62)); }
    return float3(.93, .70, .34) * (o + .9 * exp(-r * r / (R * R * .006)) + .16 * exp(-r * 5 / R)) * tw;
}
float3 GoldSky(float2 p) {                   // 几颗大的八角星，加一层金色的碎星；位置按窗口右边那一条摆
    static const float4 S[7] = { float4(.115, .060, 34, .9), float4(.345, .135, 22, .3), float4(.055, .560, 15, .1), float4(.480, .055, 16, .75), float4(.640, .115, 11, .45), float4(.215, .600, 10, .2), float4(.905, .045, 20, .85) };
    float2 g0 = float2(split + 380 * dpr, 0), sz = float2(res.x - g0.x, res.y); float3 o = 0; for (int i = 0; i < 7; i++) o += Star8(p - g0 - S[i].xy * sz, S[i].z * dpr, .72 + .28 * sin(t * W0 * floor(9 + 20 * S[i].w) + S[i].w * 40));
    float2 c = p / dpr; int2 g = int2(floor(c / 24)); float4 r = R4(g + 7000), q = R4(g - 7000); float far = smoothstep(60, 110, length((p - g0 - HEART * sz) / dpr)); if (r.z < .30) { float2 d = c - (g + .15 + .7 * r.xy) * 24; o += far * float3(.90, .70, .38) * lerp(.08, .50, q.x * q.x) * (1 - .4 * q.y * (.5 + .5 * sin(t * W0 * floor(10 + 30 * q.z) + q.w * 6.283))) * exp(-dot(d, d) / (.7 + 1.1 * q.x)); }
    return o * smoothstep(res.y * .80, res.y * .42, p.y);
}
// 一起过的每一天是一颗小金星。前 100 颗是花盘：第 n 颗放在黄金角 137.5° 的第 n 步上，就是雏菊排种子的办法。
// 第 101 天起长花瓣：13 瓣轮着长，从根部往外，一年正好开满。整朵花一直收在同一个圈里，所以越长越密
static const float DISC = 100, PETALS = 13, ROWS_ = 20.4, LONG = 1.5;
float2 Seed(int n) { float an = n * 2.3999632; return sqrt((n + .5) / DISC) * float2(cos(an), sin(an)); }                                                 // 花盘半径 = 1
float2 Petal(int m, out float u) { int k = (m * 5) % 13, j = m / 13, side = j % 3; u = (j / 3 + (side == 2 ? .95 : .45)) / 7.2; float v = side == 2 ? 0 : side * 2 - 1, wide = .225 * pow(sin(3.14159 * min(pow(u, .80), .985)), .60), an = (k + .5) * .4833219; float2 a = float2(cos(an), sin(an)); return a * (1.12 + LONG * u) + float2(-a.y, a.x) * v * wide; }
float3 Star(float2 e, float n, float3 k) { float q = R1(int2(n, 77)), tw = 1 - .35 * (.5 + .5 * sin(t * W0 * floor(7 + 20 * q) + q * 50)), m = dot(e, e); return k * tw * (.95 * exp(-m / 1.25) + .16 * exp(-m / 9)); }
float3 Days(float2 p) {
    const float R = 64; float2 g0 = float2(split + 380 * dpr, 0), d = (p - g0 - HEART * float2(res.x - g0.x, res.y)) / dpr; float r = length(d); if (r > R + 14 || days < 1) return 0; float3 o = 0; int N = int(days);
    float g = saturate((days - DISC) / (PETALS * ROWS_)), c = R / (sqrt(clamp(days, 60, DISC) / DISC) * (1.02 + (LONG + .08) * g)), q = r / c; int m = int(q * q * DISC), w = 5 + int(3.4 * q * sqrt(DISC));                // c：花盘半径（CSS 像素）
    if (q < 1.3) for (int n = max(0, m - w); n < min(min(N, int(DISC)), m + w); n++) o += Star(d - c * Seed(n), n, float3(1.0, .78, .38));
    if (N > DISC && q > .95) { float a = atan2(d.y, d.x) / .4833219; for (int s = -1; s <= 1; s++) { int k = int(((int(floor(a)) + s) % 13 + 13) % 13), i0 = (k * 8) % 13; for (int j = 0; j < 21; j++) { int i = i0 + 13 * j; if (i >= N - int(DISC) || i >= 266) break; float u; float2 z = Petal(i, u); o += Star(d - c * z, i + 100, lerp(float3(1.0, .60, .24), float3(1.0, .80, .52), u)); } } }
    { float u; int n = min(N, 366) - 1; float2 e = d - c * (n < int(DISC) ? Seed(n) : Petal(n - int(DISC), u)); float k = dot(e, e); float2 a = abs(e); o += float3(1.0, .80, .46) * (.30 * exp(-k / 14) + .60 * (exp(-a.x * 1.9) * exp(-a.y / 3.4) + exp(-a.y * 1.9) * exp(-a.x / 3.4))) * (.62 + .38 * sin(t * W0 * 24)); }      // 今天这颗最亮
    return o;
}
float Pencil(float2 p) { return .62 + .55 * Noise(p / dpr * float2(1.5, 1.5)) ; }          // 彩铅蹭在纸纹上，断断续续的
float3 PencilStars(float2 p) {               // 深色纸上用白铅笔点的星：小十字和圆点，很少
    float2 c = p / dpr; float3 o = 0; for (int l = 0; l < 2; l++) { float S = l ? 118 : 46; int2 g = int2(floor(c / S)); float4 r = R4(g + 3100 * (l + 1)), q = R4(g - 3100 * (l + 1)); if (r.z > (l ? .46 : .20)) continue; float2 d = c - (g + .2 + .6 * r.xy) * S; float an = q.w * .5 - .25; d = float2(cos(an) * d.x + sin(an) * d.y, -sin(an) * d.x + cos(an) * d.y);
        float R = l ? 5 + 6 * q.x : 1.6, tw = 1 - .45 * q.y * (.5 + .5 * sin(t * W0 * floor(6 + 16 * q.z) + q.w * 6.283)); float k = l ? smoothstep(1.15, .35, min(abs(d.x) + abs(d.y) * .10, abs(d.y) + abs(d.x) * .10) * (1 + 3 * length(d) / R)) * step(length(d), R) : exp(-dot(d, d) / (R * R * .5)); o += float3(.95, .91, .80) * k * tw * Pencil(p) * (l ? .62 : .34); }
    return o;
}
float3 Thread(float2 p, float3 o) {          // 蓝线：一头系在手指上，一头往你打字的地方去。是画上去的，不是只加光，不然在白书页上看不出蓝
    if (thread[23].w <= 0) return o; float best = 1e9, at = 0; for (int i = 0; i < 46; i++) { float2 a = i & 1 ? thread[i / 2].zw : thread[i / 2].xy, b = i & 1 ? thread[i / 2 + 1].xy : thread[i / 2].zw, e = b - a, d = p - a; float h = saturate(dot(d, e) / max(dot(e, e), 1e-3)), l = length(d - e * h); if (l < best) { best = l; at = i + h; } }
    float w = best / dpr, u = at / 46, ink = smoothstep(1.6, .55, w) * saturate(Pencil(p * 1.7) + .1) * thread[23].w, hot = exp(-pow((u - pulse) / .030, 2)) * thread[23].w;
    o = lerp(o, lerp(float3(.25, .47, .98), float3(.80, .90, 1.0), hot), ink); return o + float3(.30, .52, 1.0) * (.10 * exp(-w / 4.5) * thread[23].w + hot * .50 * exp(-w * w / 34)) * (1 - o);
}
// 玻璃底片是负片：天空是一层淡淡的灰，星是黑的，越亮的星黑点越大（以前就是量黑点的大小来定亮度）
float3 Negative(float2 s, float m) {
    if (m <= 0) return 0; float w = dot(float3(3.62352e-05, -5.77275e-05, 1), float3(s, 1)); float2 u = float2(dot(float3(.00265724, -.000276145, -.0287451), float3(s, 1)), dot(float3(-7.49677e-05, .0018592, -.982286), float3(s, 1))) / w, e = (u - float2(.52, .42)) * float2(372, 516), th = e / 124;
    float2 bt = th - Bend(th); float dark = dot(Spiral(bt - srcAt) * 1.5, float3(.3, .5, .2)) + .55 * exp(-dot(th, th) / .020) + .30 * exp(-dot(th, th) / .12); float g = Noise(s * .55) * .6 + Noise(s * 1.3 + 50) * .4; dark = 1 - exp(-2.6 * dark * (.7 + .6 * g));
    for (int i = 0; i < 4; i++) { float f = qso[i].z; if (f <= 0) continue; float r = 5.4 + 5.6 * log2(1 + 6 * f), d = length(e - qso[i].xy * 124); dark = max(dark, smoothstep(r + 3.4, r - 2.0, d)); }
    static const float3 ST[7] = { float3(.16, .16, 3.2), float3(.86, .12, 2.2), float3(.80, .84, 3.8), float3(.44, .92, 2.0), float3(.12, .55, 1.8), float3(.90, .55, 1.7), float3(.34, .08, 1.6) }; for (int j = 0; j < 7; j++) dark = max(dark, smoothstep(ST[j].z + 1.6, ST[j].z - 1.2, length((u - ST[j].xy) * float2(372, 516))) * .92);       // 视场里别的星
    float edge = smoothstep(0, .05, min(min(u.x, 1 - u.x), min(u.y, 1 - u.y))); return float3(.66, .74, .90) * .40 * m * (.35 + .65 * edge) * (.86 + .28 * g) * (1 - .94 * dark);
}
float4 Scene(float4 at : SV_Position) : SV_Target {
    float2 p = at.xy, q = (p - figAt) / figScale; float3 o = back.Load(int3(p, 0)).rgb; if ((p.x - split) / dpr < 150) return float4(o, 1); float3 x = 0; bool in_ = all(q > -60) && all(q < FIG + 60);
#if FORM == 1                                // 月牙：只有月光。人不晃（细刻线一挪就闪），动的是光：薄云从月亮前面过，她身上就暗一点再亮回来
    x += GoldSky(p) + Days(p); float al = 0; float3 c = 0, b = 0; if (in_) {
        float4 m = mapA.SampleLevel(L, q / FIG, 0); float2 s = q - Sway(m, q, 1.6) - float2((1 - m.a) * 9 * sin(t * W0 * 2), 0);
        c = Taps(figA, s, al); if (mixPose > 0) { float al2; float3 c2 = Taps(figB, s, al2); c = lerp(c, c2, mixPose); al = lerp(al, al2, mixPose); } float4 e = Shut(s); c = lerp(c, e.rgb, e.a * saturate(max(blink, 0)) * (1 - mixPose));
        float4 k = Lamp(s); float cloud = .5 + .5 * sin(t * W0 * 5 - s.x * .0026 - s.y * .0011) * sin(t * W0 * 3 + s.y * .0017 + 1); c *= k.rgb * (1 - (1 - k.w) * .20 * cloud) * (1 + k.w * .035 * sin(t * W0 * 8)); if (cue.y > -8) { float u = s.x / 1536 + .22 * s.y / 2784 + .10 * (Noise(s * .0042 + 3) - .5) - cue.y; c *= 1 - exp(-u * u / .055) * lerp(.62, .46, k.w); }
        float g = mapA.SampleLevel(L, s / FIG, 0).b, f = Noise(s * .045 + 40) * .6 + Noise(s * .11 + 9) * .4; c += c * g * pow(saturate(.5 + .5 * sin(f * 24 + (s.x + s.y) * .010 - t * W0 * 9)), 5) * 1.05; b = Bloom(figA, s) * glow * lerp(.85, .55, late) * (1 + .08 * sin(t * W0 * 8)); }
#elif FORM == 2                              // 晚安：趴在书上睡着了，呼吸很慢，只留一盏小灯；一根蓝线从手指往你这边来
    x += PencilStars(p) * smoothstep(res.y * .62, res.y * .30, p.y) * lerp(1, .7, late); float al = 0; float3 c = 0, b = 0; if (in_) {
        float4 m = mapA.SampleLevel(L, q / FIG, 0); float2 s = q - float2(1.6 * breath * m.a, -7.0 * breath * m.a) - Sway(m, q, 3.0) * (.6 + .4 * breath); { float2 e = s - float2(784, 2162); s -= cue.z * float2(5.0, -8.5) * exp(-dot(e, e) / 1100); } c = Taps(figA, s, al); if (mixPose > 0) { float al2; float3 c2 = Taps(figB, s, al2); c = lerp(c, c2, mixPose); al = lerp(al, al2, mixPose); }
        float3 k = lerp(Lamp(s).rgb, 1, cue.w); c *= k * (1 + (lamp * 1.6 - .02) * smoothstep(1500, 200, q.x)); b = Bloom(figA, s) * glow * k * .8; }
#elif FORM == 3                              // 早上好：还没上色的一张画。线从你那边来，系在她指尖上；颜色从指尖长过去，待得越久越多
    x += PencilStars(p) * smoothstep(res.y * .46, res.y * .20, p.y) * .7; float al = 0; float3 c = 0, b = 0; if (in_) {
        float4 m = mapA.SampleLevel(L, q / FIG, 0); float2 s = q - float2(0, -3.4 * breath * m.a) - Sway(m, q, 4.0); float al2; float3 pen_ = Taps(figB, s, al2); c = Taps(figA, s, al); float4 e = Shut(s); c = lerp(c, e.rgb, e.a * saturate(blink)); if (e.a * blink > 0) { static const float3 Y = float3(.3, .6, .1); float3 a5 = figA.SampleLevel(L, s / FIG, 4).rgb, b5 = figB.SampleLevel(L, s / FIG, 4).rgb; pen_ = lerp(pen_, dot(e.rgb, Y) / max(dot(a5, Y), .05) * b5, e.a * saturate(blink)); }
        float2 h = float2(s.x * .819 + s.y * .574, -s.x * .574 + s.y * .819); float hatch = Noise(h * float2(.012, .16)) * .6 + Noise(h * float2(.03, .42) + 40) * .4, far = lerp(-.05, 1.12, grow) - Lamp(s).w, k = smoothstep(-.035, .035, far + .11 * (hatch - .5));                   // 边上是一笔一笔斜着涂过去的
        c = lerp(pen_, c, k); al = lerp(al2, al, k); b = Bloom(figA, s) * glow * k; }
#elif FORM == 5                              // 自己的画：呼吸、眨眼、光晕，夜越深越暗
    float al = 0; float3 c = 0, b = 0; if (in_) {
        float2 s = q - float2(0, -FIG.y * .0017 * breath * smoothstep(1, .3, q.y / FIG.y)); c = Taps(figA, s, al); if (blink > 0) { float4 e = mapA.SampleLevel(L, s / FIG, 0); if (e.r > 0) {      // 眼皮带着睫毛往下走：合上那张往上挪一点再盖，越往上挪得越少
            float g = e.g * 3 - 1; float4 z = shut.SampleLevel(L, (s + float2(0, e.b * 255 * (1 - blink) * smoothstep(-.9, blink - .05, g))) / FIG, lod); float k = e.r * smoothstep(0, .12, blink) * lerp(smoothstep(blink + .34, blink + .16, g), 1, smoothstep(.84, 1, blink)); c = lerp(c, z.rgb, k); al = lerp(al, z.a, k); } }
        float k = lerp(1, .62, late) * (1 + .025 * sin(t * W0 * 7)); c *= k; b = Bloom(figA, s) * glow * k * Halo(s, FIG, 58); }
#else                                        // 观测：对着透镜那边的光看一张玻璃底片。底片上是同一颗类星体的四个像，和左边同时变
    float al = 0; float3 c = 0, b = 0; if (in_) {
        float4 m = mapA.SampleLevel(L, q / FIG, 0); float2 s = q - float2(0, -2.6 * breath * m.a) - Sway(m, q, 2.4); c = Taps(figA, s, al); float4 e = Shut(s); c = lerp(c, e.rgb, e.a * saturate(blink));
        float4 k = Lamp(s); c *= k.rgb * (1 + rim * .35); c += Negative(s, k.w) * k.rgb * veil; b = Bloom(figA, s) * glow * k.rgb; }
#endif
    float body = in_ ? saturate(figA.SampleLevel(L, q / FIG, 5.2).a * 1.15) : 0;                                                                   // 光晕只往外晕；用很糊的轮廓来分里外，边上才不会露出抠像的锯齿
    o = o * (1 - al * figOn) + (1 - (1 - saturate(c)) * (1 - saturate(b * (1 - body * .92)))) * figOn + x * (1 - al) * figOn;
    return float4(lerp(o, Thread(p, o), figOn), 1);
}
#endif

// ---------------------------------------------------------------- 光 =（场景 − 页面底色）x 这一列能透多少；透明度永远是 0，所以只会加亮，不会遮住东西
float4 Light(float4 at : SV_Position) : SV_Target {
    float2 p = at.xy; float g = gain.Load(int3(p.x, 0, 0)), m = g * smoothstep(0, 1, (p.y - head.x) / head.y) * baseCol.a; if (m <= 0) return 0;
    float3 s = g > .985 ? scene.Load(int3(p, 0)).rgb : scene.SampleLevel(L, p / res, (1 - g) * 5.2).rgb, o = max(s - baseCol.rgb, 0) * m;       // 靠近正文的地方，画面也跟着变模糊
    if (raw > 0) return float4(saturate(o), 0);                                                                                                      // 出片：10 位，原样给，最后合成时再加抖动
    float n = (R1(int2(p)) + R1(int2(p) + 3571) - 1) / 255; return float4(any(o > .0015) ? saturate(o + n) : 0, 0);                             // 加半级抖动，暗处不出现色带
}
