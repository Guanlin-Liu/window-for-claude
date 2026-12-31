# -*- coding: utf-8 -*-
r"""左边那张观测图里，透镜以外的东西：旋涡星系、侧面盘、椭圆星系、并合中的一对、远处的小星系、前景恒星。
透镜和类星体是程序实时算的（glass/src/stage.hlsl），这里只出静止的视场，存成 glass/src/paint/field.png。
坐标：贴图一个像素 = 4K 窗口的一个像素；透镜中心在 (LX, LY)，θ_E = 360。
右下那个椭圆星系的位置和亮度不是随便放的：它就是模型里外部剪切 0.055 @ -20° 的来源（距离 2.55 θ_E、方位 70°、自己的爱因斯坦半径 0.28 θ_E）。
用法：python field.py [--view 目录]
"""
import os, sys
import numpy as np
from PIL import Image
from scipy import ndimage as ndi
HERE = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.join(HERE, "..", "glass", "src", "paint")
S = 2; W, H, LX, LY, RE = 1600, 2088, 760, 960, 360; rng = np.random.default_rng(20261231); C = np.zeros((H*S, W*S, 3), np.float32)
WARM, OLD, BLUE, YOUNG, PINK, RED = (np.array(c, np.float32) for c in ((1, .74, .46), (1, .80, .56), (.42, .60, 1), (.62, .80, 1), (1, .40, .58), (1, .46, .26)))
sm = lambda a, b, x: (lambda t: t*t*(3-2*t))(np.clip((x-a)/(b-a), 0, 1))

def noise(x, y, seed):
    """平滑的格点噪声，0…1"""
    r = np.random.default_rng(seed); T = r.random((256, 256)).astype(np.float32); i, j = np.floor(x).astype(int), np.floor(y).astype(int); f, g = x-i, y-j; f, g = f*f*f*(f*(f*6-15)+10), g*g*g*(g*(g*6-15)+10); a = lambda p, q: T[(q) & 255, (p) & 255]
    return (a(i, j)*(1-f)+a(i+1, j)*f)*(1-g)+(a(i, j+1)*(1-f)+a(i+1, j+1)*f)*g
def fbm(x, y, seed, n=4): return sum(noise(x*2**k+7.3*k, y*2**k-3.1*k, seed+k)*.5**(k+1) for k in range(n))/(1-.5**n)
def stamp(cx, cy, half):
    """一小块画布和以星系中心为原点的坐标（单位：4K 像素）"""
    x0, x1, y0, y1 = max(0, int((cx-half)*S)), min(W*S, int((cx+half)*S)), max(0, int((cy-half)*S)), min(H*S, int((cy+half)*S))
    if x1 <= x0 or y1 <= y0: return None
    y, x = np.mgrid[y0:y1, x0:x1].astype(np.float32); return (slice(y0, y1), slice(x0, x1)), (x+.5)/S-cx, (y+.5)/S-cy
def rot(x, y, a): c, s = np.cos(a), np.sin(a); return c*x+s*y, -s*x+c*y
def sersic(r, n): b = 2*n-1/3+.009876/n; return np.exp(-b*(np.maximum(r, 1e-3)**(1/n)-1))

def spiral(cx, cy, Rd, inc, pa, m=2, pitch=15, hand=1, bright=1, bulge=.30, bar=0, ph=0, seed=1, flocky=.5, knots=150):
    """盘的标长 Rd、倾角、位置角；m 条旋臂。年轻的蓝星在旋臂上，尘埃带在旋臂内侧，恒星形成区是一颗颗的"""
    st = stamp(cx, cy, 6.6*Rd)
    if st is None: return
    sl, x, y = st; u, v = rot(x, y, np.radians(pa)); q = np.cos(np.radians(inc)); r = np.hypot(u, v/q)/Rd; a = np.arctan2(v/q, u)*hand; L = np.log(r+.22); t = np.tan(np.radians(pitch)); cs, sn = np.cos(a), np.sin(a)
    warp = fbm(cs*r*1.3+20, sn*r*1.3+20, seed, 4)-.5; psi = m*(a-L/t)+ph+flocky*4.2*warp; arm = (.5+.5*np.cos(psi))**1.5; on = sm(.10, .95, r); end = sm(6.4, 3.4, r); fine = fbm(cs*r*4.2+9, sn*r*4.2+9, seed+11, 5); disc = np.exp(-r)
    old = (disc*(.70+.45*arm*on)*end)[..., None]*OLD*.80; young = (np.exp(-r*.72)*arm*on*(.42+1.20*sm(.28, .80, fine))*end)[..., None]*(BLUE*.72+YOUNG*.28)*1.02
    lane = (.5+.5*np.cos(psi+.95))**5*sm(.35, 1.2, r)*np.exp(-r*.35)*(.30+1.0*sm(.35, .70, fbm(cs*r*3+50, sn*r*6+50, seed+23, 4))); T = np.exp(-lane[..., None]*np.array([.70, 1.10, 1.6])*.95)
    out = (old+young)*T
    if bar: bu, bv = rot(u, v/q, np.radians(bar)); out += (np.exp(-(np.abs(bu)/(Rd*.95))**3.2-(bv/(Rd*.20))**2))[..., None]*OLD*.55
    rb = np.hypot(u, v/(q*.45+.55))/(Rd*.34); out += (sersic(rb, 1.8)*bulge)[..., None]*WARM*(.55+.45*T); C[sl] += out*bright
    k = np.random.default_rng(seed+99); n = 0
    while n < knots:                                                                       # 恒星形成区：只长在旋臂上
        rr = k.gamma(2.6, .62); aa = k.uniform(0, 2*np.pi)
        if rr < .5 or rr > 4.2: n += 1; continue
        w = fbm(np.array([np.cos(aa)*rr*1.3+20]), np.array([np.sin(aa)*rr*1.3+20]), seed, 4)[0]-.5; p = (.5+.5*np.cos(m*(aa-np.log(rr+.22)/t)+ph+flocky*4.2*w))**2.5
        if k.random() > p: continue
        n += 1; uu, vv = rr*Rd*np.cos(aa*hand), rr*Rd*np.sin(aa*hand)*q; c, s = np.cos(np.radians(pa)), np.sin(np.radians(pa)); dot(cx+c*uu-s*vv, cy+s*uu+c*vv, k.uniform(.014, .036)*Rd+.35, (.10+.75*k.random()**2.2)*np.exp(-rr*.36)*bright*1.5, PINK if k.random() < .30 else YOUNG)
def dot(cx, cy, w, f, col):
    st = stamp(cx, cy, 4*w+1)
    if st: sl, x, y = st; C[sl] += (f*np.exp(-(x*x+y*y)/(2*w*w)))[..., None]*col
def edge(cx, cy, Rd, pa, bright=1, thick=.10, bulge=.5, seed=1, col=None, warp=0):
    """侧面的盘：中间一条尘埃带"""
    st = stamp(cx, cy, 5*Rd)
    if st is None: return
    sl, x, y = st; u, v = rot(x, y, np.radians(pa)); v = v-warp*(u/Rd)**3*Rd*.02; h = thick*Rd*(1+.25*np.abs(u)/Rd); f = fbm(u/Rd*5+30, v/Rd*9+30, seed, 5); d = np.exp(-np.abs(u)/Rd)/np.cosh(v/h)**2
    I = d[..., None]*((OLD*.75+BLUE*.0) if col is None else col)*1.0+(np.exp(-np.abs(u)/(Rd*1.25))/np.cosh(v/(h*.45))**2*(.3+1.2*sm(.35, .75, f)))[..., None]*BLUE*.50; I += (sersic(np.hypot(u, v/.72)/(Rd*.42), 2.2)*bulge)[..., None]*WARM
    tau = np.exp(-((v+.02*Rd)/(h*(.20+.22*f)))**2)*sm(3.4, 1.6, np.abs(u)/Rd)*(.7+.9*f); C[sl] += I*np.exp(-tau[..., None]*np.array([1.2, 1.9, 2.8]))*bright
def ell(cx, cy, re, q, pa, bright=1, n=4, col=WARM, core=None):
    st = stamp(cx, cy, 9*re)
    if st is None: return
    sl, x, y = st; u, v = rot(x, y, np.radians(pa)); r = np.sqrt(u*u*q+v*v/q+.6)/re; I = sersic(r, n)*sm(9, 5, r); hot = sm(.8, .05, r)[..., None]; C[sl] += (I*bright)[..., None]*(col*(1-hot)+np.array([1, .90, .72])*hot)
def star(cx, cy, f, col):
    """哈勃的点扩散函数：亮核、光晕、X 形的四根衍射芒，和类星体的像同一个方向"""
    col = np.array(col, np.float32); st = stamp(cx, cy, 40+190*min(f, 1.6)); sl, x, y = st; r2 = x*x+y*y; r = np.sqrt(r2); a, b = np.abs(x+y)*.7071, np.abs(x-y)*.7071; w = 6+44*f
    sp = np.exp(-(a/1.05)**2)*np.exp(-b/w)+np.exp(-(b/1.05)**2)*np.exp(-a/w); rip = 1+.22*np.cos(r*.42)*np.exp(-r/60)                                                             # 芒上隐约的明暗节
    white = np.exp(-r2/(6+20*f))[..., None]; I = min(1.7, 22*f)*np.exp(-r2/(3.0+16*f))+f*(.50*np.exp(-r/(5+9*f))+.050*np.exp(-r/(34+30*f)))+.95*min(f, 1.3)**.8*sp*rip; C[sl] += I[..., None]*(col*(1-white)+white)

def scatter():
    """远处的小星系：越暗越多；颜色分蓝的（在造星）、橙的、红的（更远）"""
    n = 0; P = []
    while n < 330:
        x, y = rng.uniform(0, W), rng.uniform(0, H); d = np.hypot(x-LX, y-LY)/RE
        if d < 1.55 and rng.random() > .10: continue
        if any((x-a)**2+(y-b)**2 < c*c for a, b, c in KEEP): continue
        n += 1; f = .035*rng.pareto(1.25)+.040; f = min(f, .75); re = rng.uniform(1.3, 2.6)*(f/.08)**.33; t = rng.random(); q = rng.uniform(.25, .95); pa = rng.uniform(0, 180)
        if t < .52: ell(x, y, re*1.5, q, pa, f*1.35, 1, BLUE*rng.uniform(.8, 1)+OLD*rng.uniform(0, .35))
        elif t < .80: ell(x, y, re*1.2, max(q, .5), pa, f*1.2, 2.4, WARM)
        else: ell(x, y, re, q, pa, f*1.25, 1.6, RED)
        if t < .16 and f > .10:                                                             # 有的是结块的
            for _ in range(3): dot(x+rng.normal(0, re*1.6), y+rng.normal(0, re*1.6), rng.uniform(.7, 1.2), f*rng.uniform(.6, 1.3), YOUNG)
        P.append((x, y))

# 摆位：亮的几个绕着透镜错开，别对称；(x, y, 不许小星系靠近的半径)
KEEP = [(505, 265, 150), (1075, 1700, 80), (520, 1735, 150), (905, 1945, 90), (1085, 232, 70), (375, 1480, 60)]
def compose():
    scatter()
    spiral(505, 265, 40, 48, 32, m=2, pitch=17, bright=.92, bulge=.42, seed=5, flocky=.55, knots=260)                    # 左上：最显眼的旋涡星系
    ex, ey = LX+2.55*RE*np.cos(np.radians(70)), LY+2.55*RE*np.sin(np.radians(70)); ell(ex, ey, 25, .80, 35, .165, 4); ell(ex, ey, 60, .74, 35, .012, 1.6)      # 剪切的来源
    ell(ex-64, ey+38, 7, .7, 110, .13, 3); ell(ex+52, ey+62, 5.5, .85, 20, .12, 3)                                                                             # 它的两个小伙伴
    edge(520, 1735, 62, -27, bright=.85, thick=.085, bulge=.46, seed=3, warp=.10)                                       # 左下：侧面的盘
    spiral(905, 1965, 15, 32, 110, m=2, pitch=22, hand=-1, bright=.85, bulge=.40, seed=8, flocky=.35, knots=60)          # 并合中的一对，拖着潮汐尾
    spiral(951, 1937, 11, 55, 20, m=2, pitch=26, bright=.80, bulge=.45, seed=12, flocky=.4, knots=40); tail()
    spiral(1235, 470, 15, 25, 0, m=3, pitch=19, bright=.80, bulge=.34, seed=21, flocky=.9, knots=70); spiral(372, 1480, 12, 62, 75, m=2, pitch=16, bright=.80, bulge=.42, bar=35, seed=31, flocky=.4, knots=45)
    spiral(735, 120, 9, 40, 140, m=2, pitch=20, bright=.72, bulge=.45, seed=41, flocky=.5, knots=26); edge(1290, 1130, 17, 68, bright=.75, thick=.12, bulge=.40, seed=43); edge(318, 640, 13, 15, bright=.66, thick=.11, bulge=.30, seed=44, col=BLUE*.7+OLD*.2)
    ell(1320, 760, 11, .72, 130, .15, 4); ell(1180, 1470, 8, .88, 0, .14, 3.5); ell(690, 1540, 6, .6, 40, .14, 3, RED); ell(330, 1010, 8, .8, 70, .14, 3.5)
    star(1085, 232, 1.0, (1, .86, .66)); star(338, 1905, .42, (.80, .90, 1)); star(1390, 1330, .34, (1, .70, .46)); star(1275, 1985, .22, (1, .92, .80)); star(300, 380, .20, (1, .78, .56)); star(840, 1590, .16, (.86, .93, 1)); star(1195, 905, .12, (1, .66, .42))
    for _ in range(34): star(rng.uniform(280, 1500), rng.uniform(70, H), .006+.05*rng.random()**2.5, rng.choice(np.array([(1, .72, .48), (1, .88, .72), (.84, .92, 1), (1, .60, .38)])))
def tail():
    """两个星系互相拉出来的潮汐尾"""
    for sgn, (x0, y0), k in ((1, (905, 1965), 1.0), (-1, (951, 1937), .8)):
        t = np.linspace(0, 1, 90); x = x0-sgn*(18+86*t)*np.cos(.55+1.35*t)*k; y = y0+sgn*(10+58*t)*np.sin(.40+1.25*t)*k
        for i in range(90): dot(x[i]+rng.normal(0, .8), y[i]+rng.normal(0, .8), 2.0+3.0*t[i], .030*(1-t[i])**.8*rng.uniform(.6, 1.4), BLUE*.7+OLD*.3)

if __name__ == "__main__":
    compose(); D = C.reshape(H, S, W, S, 3).mean((1, 3)); D = 1-np.exp(-1.35*D); D = np.clip(D*255+rng.uniform(-.5, .5, D.shape), 0, 255)
    os.makedirs(OUT, exist_ok=True); p = os.path.join(OUT, "field.png"); Image.fromarray(D.round().astype(np.uint8), "RGB").save(p, optimize=True); print(p, os.path.getsize(p)//1024, "KB  平均亮度 %.1f" % D.mean())
    if "--view" in sys.argv:
        v = np.clip(D+np.array([17, 24, 47]), 0, 255).astype(np.uint8); Image.fromarray(v).save(os.path.join(sys.argv[sys.argv.index("--view")+1], "field_v.png"))
