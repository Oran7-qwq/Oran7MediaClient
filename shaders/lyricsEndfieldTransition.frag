#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 itemSize;
    float progress; // 0.0 -> 1.0 全流程转场进度
} ubuf;

const float PI = 3.14159265359;
const float TAU = 6.28318530718;

float hash12(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float easeOutCubic(float x)
{
    float t = clamp(x, 0.0, 1.0);
    float inv = 1.0 - t;
    return 1.0 - inv * inv * inv;
}

float easeOutExpo(float x)
{
    float t = clamp(x, 0.0, 1.0);
    return t >= 1.0 ? 1.0 : 1.0 - pow(2.0, -9.0 * t);
}

float easeInOutCubic(float x)
{
    float t = clamp(x, 0.0, 1.0);
    return t < 0.5 ? 4.0 * t * t * t : 1.0 - pow(-2.0 * t + 2.0, 3.0) * 0.5;
}

vec2 rot2(vec2 p, float a)
{
    float c = cos(a), s = sin(a);
    return mat2(c, -s, s, c) * p;
}

float sdBox(vec2 p, vec2 b)
{
    vec2 q = abs(p) - b;
    return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0);
}

// 预乘 Alpha 叠层
vec4 overPremul(vec4 front, vec4 back)
{
    return front + back * (1.0 - clamp(front.a, 0.0, 1.0));
}

// 工业黑胶扇区圆盘：同心微槽 + 放射刻度 + 白色高对比弧段 + 黑白方格数据阵 + 酸绿三角点阵
vec4 renderIndustrialDisc(vec2 p, float discR, float t)
{
    float r = length(p);
    if (r > discR * 1.15)
        return vec4(0.0);

    // 轻微顺时针机械旋入
    float spin = -0.32 * (1.0 - easeOutCubic(t / 0.42)) + 0.12 * t;
    vec2 rp = rot2(p, spin);
    float ang = atan(rp.y, rp.x); // [-pi, pi]
    float normAng = fract(ang / TAU); // [0, 1)

    // 5 个错峰机械快门扇区依次展开拼合成完整圆盘（对应阶段一）
    float secIdx = floor(normAng * 5.0);
    float secDelay = hash12(vec2(secIdx * 3.7, 1.9)) * 0.16;
    float secOpen = easeOutExpo((t - secDelay) / 0.18);
    if (secOpen <= 0.001)
        return vec4(0.0);

    float localSec = fract(normAng * 5.0);
    float secHalfSpan = 0.5 * secOpen;
    float secMask = smoothstep(secHalfSpan + 0.012, secHalfSpan - 0.004, abs(localSec - 0.5));

    float innerR = discR * mix(0.36, 0.16, easeOutCubic(t / 0.30));
    float outerR = discR * mix(0.84, 1.0, secOpen);
    float ringMask = smoothstep(outerR + 1.2, outerR - 1.0, r)
                   * smoothstep(innerR - 1.2, innerR + 1.0, r) * secMask;
    if (ringMask <= 0.001)
        return vec4(0.0);

    float rNorm = clamp((r - innerR) / max(outerR - innerR, 1.0), 0.0, 1.0);

    // 1. 哑光碳黑基底 + 细密同心黑胶凹槽
    float groove = 0.5 + 0.5 * sin(r * 2.15);
    vec3 col = mix(vec3(0.07, 0.075, 0.082), vec3(0.135, 0.142, 0.152), groove * 0.55);

    // 2. 高对比纯白内弧段 + 黑色条码刻槽（左下象限，复刻终末地经典细节）
    float whiteArcAng = smoothstep(0.50, 0.515, normAng) * smoothstep(0.70, 0.685, normAng);
    float whiteArcRad = smoothstep(0.05, 0.09, rNorm) * smoothstep(0.44, 0.40, rNorm);
    float whiteArc = whiteArcAng * whiteArcRad;
    float barcodeCut = step(0.55, fract(normAng * 48.0)) * smoothstep(0.24, 0.28, rNorm);
    col = mix(col, vec3(0.95, 0.96, 0.97), whiteArc * (1.0 - barcodeCut * 0.85));
    // 白弧顶侧一抹极细荧光绿+红色校准条
    float calibLine = smoothstep(0.495, 0.505, normAng) * smoothstep(0.56, 0.55, normAng)
                    * smoothstep(0.06, 0.08, rNorm) * smoothstep(0.38, 0.36, rNorm);
    col = mix(col, vec3(0.79, 1.00, 0.09), calibLine * smoothstep(0.53, 0.515, normAng));
    col = mix(col, vec3(0.92, 0.20, 0.24), calibLine * smoothstep(0.53, 0.545, normAng));

    // 3. 放射状精密银白刻度线（右上与右半扇区）
    float spokeArea = smoothstep(0.02, 0.06, normAng) * smoothstep(0.42, 0.38, normAng)
                    * smoothstep(0.26, 0.30, rNorm) * smoothstep(0.94, 0.90, rNorm);
    float spokeFreq = abs(fract(normAng * 72.0) - 0.5) * 2.0;
    float spokeLine = smoothstep(0.10, 0.02, spokeFreq) * spokeArea;
    col = mix(col, vec3(0.86, 0.88, 0.90), spokeLine * 0.65);

    // 内圈短放射刻度环
    float innerTick = smoothstep(0.14, 0.03, abs(fract(normAng * 48.0) - 0.5) * 2.0)
                    * smoothstep(0.0, 0.02, rNorm) * smoothstep(0.22, 0.18, rNorm);
    col = mix(col, vec3(0.90, 0.92, 0.94), innerTick * 0.80);

    // 4. 酸绿色 (#C9FF17) 直角小三角点阵（中下与左上扇区）
    vec2 triGrid = rp / max(discR * 0.056, 6.0);
    vec2 triCell = floor(triGrid);
    vec2 triLocal = fract(triGrid);
    float triZone = (smoothstep(0.16, 0.22, normAng) * smoothstep(0.44, 0.38, normAng)
                   + smoothstep(0.72, 0.78, normAng) * smoothstep(0.92, 0.86, normAng))
                  * smoothstep(0.28, 0.36, rNorm) * smoothstep(0.76, 0.68, rNorm);
    float triHash = hash12(triCell + vec2(17.3, 9.1));
    if (triZone > 0.05 && triHash < 0.42) {
        // 直角小三角：x + y < 0.78 且带留白边距
        float triInside = smoothstep(0.14, 0.19, triLocal.x)
                        * smoothstep(0.14, 0.19, triLocal.y)
                        * smoothstep(0.86, 0.79, triLocal.x + triLocal.y);
        float triBlink = 0.72 + 0.28 * step(0.35, fract(triHash * 7.0 + t * 2.5));
        col = mix(col, vec3(0.79, 1.00, 0.09), triInside * triZone * triBlink * 0.95);
    }

    // 5. 外缘空心/实心小方格数据矩阵（上下对称分布）
    vec2 sqGrid = rot2(rp, 0.42) / max(discR * 0.048, 5.5);
    vec2 sqCell = floor(sqGrid);
    vec2 sqLocal = abs(fract(sqGrid) - 0.5);
    float sqZone = (smoothstep(0.24, 0.30, normAng) * smoothstep(0.48, 0.42, normAng)
                  + smoothstep(0.74, 0.80, normAng) * smoothstep(0.94, 0.88, normAng))
                 * smoothstep(0.62, 0.70, rNorm) * smoothstep(0.96, 0.90, rNorm);
    float sqHash = hash12(sqCell + vec2(5.1, 31.7));
    if (sqZone > 0.05 && sqHash < 0.58) {
        float boxD = max(sqLocal.x, sqLocal.y);
        float solidSq = step(0.44, sqHash) * smoothstep(0.34, 0.28, boxD);
        float hollowSq = (1.0 - step(0.44, sqHash)) * smoothstep(0.36, 0.31, boxD) * smoothstep(0.20, 0.25, boxD);
        col = mix(col, vec3(0.94, 0.96, 0.98), clamp(solidSq + hollowSq, 0.0, 1.0) * sqZone * 0.88);
    }

    return vec4(col * ringMask, ringMask);
}

// 飞离的斜向浅灰碎板（带深碳灰/银白极简侧边细线，复刻撕裂飞出瞬间的空间层次）
vec4 flyingShard(vec2 p, vec2 startPos, vec2 vel, vec2 halfSize, float angle, float flyT)
{
    if (flyT <= 0.0 || flyT >= 1.0)
        return vec4(0.0);

    float move = easeInOutCubic(flyT);
    vec2 center = startPos + vel * move;
    vec2 lp = rot2(p - center, -(angle + 0.16 * move));
    float d = sdBox(lp, halfSize);
    float mask = smoothstep(1.1, -0.6, d) * smoothstep(1.0, 0.72, flyT);
    if (mask <= 0.001)
        return vec4(0.0);

    vec3 col = vec3(0.90, 0.91, 0.92);
    float rightDist = halfSize.x - lp.x;
    float darkEdge = smoothstep(6.0, 4.5, rightDist) * smoothstep(0.5, 1.8, rightDist);
    float silverEdge = smoothstep(12.0, 10.8, rightDist) * smoothstep(7.8, 9.0, rightDist);
    col = mix(col, vec3(0.14, 0.15, 0.17), darkEdge * 0.85);
    col = mix(col, vec3(0.76, 0.78, 0.81), silverEdge * 0.75);
    return vec4(col * mask, mask);
}

// 阶段四落定余韵：同心圆声波细纹 + 荧光绿/银白双扫描指针 + 悬浮微三角 + 镜头横光
vec4 renderSettledHud(vec2 p, float discR, float t)
{
    float hudIn = smoothstep(0.56, 0.72, t);
    float hudOut = 1.0 - smoothstep(0.84, 1.00, t);
    float env = hudIn * hudOut;
    if (env <= 0.001)
        return vec4(0.0);

    float r = length(p);
    float ang = atan(p.y, p.x);

    // 1. 扩散的细密同心声波纹环
    float waveExpand = (t - 0.56) * 2.2;
    float ringFront = discR * (0.55 + waveExpand * 1.45);
    float ringBand = smoothstep(ringFront + 18.0, ringFront - 60.0, r) * smoothstep(discR * 0.25, discR * 0.55, r);
    float fineRings = smoothstep(0.86, 0.98, sin(r * 0.85 - t * 9.0)) * ringBand * 0.22;
    float outerRing = smoothstep(1.6, 0.3, abs(r - discR * 1.06)) * 0.42
                    + smoothstep(1.4, 0.3, abs(r - discR * 1.48)) * 0.26;
    vec4 res = vec4(vec3(0.88, 0.92, 0.94) * (fineRings + outerRing), fineRings + outerRing);

    // 2. 绿色秒针与白色分针：用表盘角 theta（0=12点正上方，递增向右侧3点→6点→9点顺时针旋转）
    float hudU = clamp((t - 0.56) / 0.44, 0.0, 1.0);
    float sweep = easeOutCubic(hudU);

    // 绿色秒针（较细长，从 12 点顺时针向右快速扫过约 252°）
    float limeTheta = sweep * 4.40;
    vec2 limeDir = vec2(sin(limeTheta), -cos(limeTheta));
    float limeAlong = dot(p, limeDir);
    float limePerp = abs(dot(p, vec2(-limeDir.y, limeDir.x)));
    float limeNeedle = smoothstep(2.0, 0.65, limePerp) * smoothstep(discR * 0.14, discR * 0.22, limeAlong)
                     * smoothstep(discR * 1.32, discR * 1.24, limeAlong);
    res = overPremul(vec4(vec3(0.79, 1.00, 0.09) * limeNeedle, limeNeedle), res);

    // 白色分针（略短略粗，同步从 12 点顺时针向右稳健转动约 83°）
    float whiteTheta = sweep * 1.45;
    vec2 whiteDir = vec2(sin(whiteTheta), -cos(whiteTheta));
    float whiteAlong = dot(p, whiteDir);
    float whitePerp = abs(dot(p, vec2(-whiteDir.y, whiteDir.x)));
    float whiteNeedle = smoothstep(2.6, 0.85, whitePerp) * smoothstep(discR * 0.14, discR * 0.22, whiteAlong)
                      * smoothstep(discR * 1.04, discR * 0.96, whiteAlong) * 0.92;
    res = overPremul(vec4(vec3(0.95, 0.97, 0.99) * whiteNeedle, whiteNeedle), res);

    // 4. 少量半透明悬浮酸绿三角碎片
    vec2 g = p / max(discR * 0.20, 26.0);
    vec2 gc = floor(g);
    vec2 gl = fract(g);
    float gh = hash12(gc + vec2(3.3, 19.7));
    if (gh < 0.22 && r > discR * 0.55 && r < discR * 1.75) {
        float tri = smoothstep(0.24, 0.29, gl.x) * smoothstep(0.24, 0.29, gl.y)
                  * smoothstep(0.86, 0.78, gl.x + gl.y);
        float ta = tri * 0.52 * smoothstep(discR * 1.75, discR * 1.15, r);
        res = overPremul(vec4(vec3(0.79, 1.00, 0.09) * ta, ta), res);
    }

    // 5. 中心极细水平冷白镜头光晕
    float flare = exp(-abs(p.y) * 0.22) * exp(-abs(p.x) / max(discR * 1.4, 120.0)) * 0.45;
    res = overPremul(vec4(vec3(0.94, 0.99, 0.96) * flare, flare), res);

    return res * env;
}

void main()
{
    float t = clamp(ubuf.progress, 0.0, 1.0);
    if (t >= 0.999) {
        fragColor = vec4(0.0);
        return;
    }

    vec2 pixel = qt_TexCoord0 * ubuf.itemSize;
    vec2 center = ubuf.itemSize * 0.5;
    vec2 p = pixel - center;
    float minDim = min(ubuf.itemSize.x, ubuf.itemSize.y);
    float discR = minDim * 0.34;
    float maxR = length(center);

    // ===== 1. 45° 旋转菱格分块揭幕遮罩（t = 0.44 -> 0.80 错峰裂开，露出底层真实全屏歌词页） =====
    float tileSize = max(92.0, minDim * 0.165);
    vec2 rotP = rot2(p, 0.78539816); // 45°
    vec2 tileId = floor(rotP / tileSize);
    vec2 tileLocal = abs(fract(rotP / tileSize) - 0.5);
    vec2 tileCenterRot = (tileId + 0.5) * tileSize;
    float tileDist = length(tileCenterRot) / max(maxR, 1.0);
    float tileRand = hash12(tileId + vec2(11.3, 27.9));

    // 中央率先裂开，外圈带随机错峰，复刻 f_06 的交错菱格撕裂质感
    float openStart = 0.44 + tileDist * 0.22 + tileRand * 0.10;
    float openProgress = easeOutCubic((t - openStart) / 0.13);
    // 每个菱格方块按自身中心收缩消失，形成锐利几何镂空窗口
    float tileHalf = 0.5 * (1.0 - openProgress);
    float bgCover = (openProgress < 0.995)
        ? smoothstep(tileHalf + 0.015, tileHalf - 0.008, max(tileLocal.x, tileLocal.y))
        : 0.0;

    // 阶段一背景：第 0 帧即 100% 不透明遮盖底层，由工业暗灰迅速提亮至终末地高明度浅灰 (#E6E8EB)
    vec3 bgCol = mix(vec3(0.18, 0.19, 0.21), vec3(0.905, 0.912, 0.922), easeOutCubic(t / 0.24));
    float bgAlpha = bgCover;
    vec4 canvas = vec4(bgCol * bgAlpha, bgAlpha);

    // ===== 2. 工业黑胶扇区圆盘（保留部分菱格内延迟揭幕，与底层场景交错叠合） =====
    float discHold = 1.0 - easeOutCubic((t - (0.50 + tileRand * 0.16)) / 0.14);
    float discAlphaScale = clamp(max(bgCover, discHold * 0.92), 0.0, 1.0) * (1.0 - smoothstep(0.68, 0.80, t));
    if (discAlphaScale > 0.001) {
        vec4 disc = renderIndustrialDisc(p, discR, t) * discAlphaScale;
        canvas = overPremul(disc, canvas);
    }

    // ===== 3. 阶段三末段：斜向浅灰碎板快速飞出屏幕 =====
    float shardT = clamp((t - 0.56) / 0.32, 0.0, 1.0);
    if (shardT > 0.0 && shardT < 1.0) {
        vec2 sz1 = vec2(minDim * 0.11, minDim * 0.22);
        vec2 sz2 = vec2(minDim * 0.13, minDim * 0.24);
        canvas = overPremul(flyingShard(p, vec2(-minDim * 0.22, -minDim * 0.28),
                                        vec2(-minDim * 0.22, -minDim * 0.48), sz1, 0.24, shardT), canvas);
        canvas = overPremul(flyingShard(p, vec2(minDim * 0.12, -minDim * 0.26),
                                        vec2(minDim * 0.18, -minDim * 0.52), sz2, 0.30, shardT), canvas);
        canvas = overPremul(flyingShard(p, vec2(-minDim * 0.44, minDim * 0.34),
                                        vec2(-minDim * 0.36, minDim * 0.36), sz1 * 0.85, -0.68, shardT), canvas);
    }

    // ===== 5. 阶段四：工业同心圆声波纹 + 荧光绿/银白双扫描指针余韵 =====
    vec4 hud = renderSettledHud(p, discR, t);
    canvas = overPremul(hud, canvas);

    // 中心横向闪白冷光（阶段一 -> 阶段二衔接脉冲）
    float pulse = smoothstep(0.05, 0.20, t) * (1.0 - smoothstep(0.36, 0.56, t));
    if (pulse > 0.001) {
        float flash = exp(-abs(p.y) * 0.14) * exp(-abs(p.x) / max(discR * 1.8, 160.0)) * pulse * 0.72;
        canvas = overPremul(vec4(vec3(0.95, 1.00, 0.90) * flash, flash), canvas);
    }

    fragColor = canvas * ubuf.qt_Opacity;
}
