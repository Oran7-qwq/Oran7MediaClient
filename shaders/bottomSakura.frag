#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 itemSize;
    vec2 panelSize;
    float snowHeight;
    float sidePadding;
    float time;
} ubuf;

float hash12(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

vec2 hash22(vec2 p)
{
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

float capsuleDistance(vec2 p, vec2 halfSize)
{
    float r = min(halfSize.x, halfSize.y);
    vec2 q = abs(p) - halfSize + vec2(r);
    return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

float capsuleTopY(float relX, vec2 halfPanel)
{
    float r = min(halfPanel.x, halfPanel.y);
    float straightHalf = max(0.0, halfPanel.x - r);
    float dx = max(0.0, abs(relX) - straightHalf);
    float dy = sqrt(max(0.0, r * r - min(dx * dx, r * r)));
    return ubuf.snowHeight + (r - dy);
}

vec4 overPremul(vec4 front, vec4 back)
{
    return front + back * (1.0 - clamp(front.a, 0.0, 1.0));
}

// 樱花花瓣解析 SDF：双瓣外展微倾 + 顶端经典 V 形缺口 + 娇粉到浅奶白渐变
vec4 sakuraPetal(vec2 p, float r, float spin, float tilt, float variant)
{
    float len = length(p);
    if (len > r * 1.65)
        return vec4(0.0);

    float c = cos(spin), s = sin(spin);
    vec2 rp = mat2(c, -s, s, c) * p;
    float absTilt = abs(tilt);
    vec2 q = vec2(rp.x / mix(0.38, 1.0, absTilt), rp.y) / max(r, 0.5);

    vec2 v = vec2(abs(q.x), q.y) - vec2(0.16, 0.08);
    vec2 e = vec2(0.970 * v.x - 0.242 * v.y, 0.242 * v.x + 0.970 * v.y);
    float dPx = ((length(e / vec2(0.35, 0.78)) - 1.0) * 0.48) * r * mix(0.62, 1.0, absTilt);

    float shape = smoothstep(0.75, -0.45, dPx);
    if (shape <= 0.001)
        return vec4(0.0);

    float tipGrad = smoothstep(-0.68, 0.78, q.y);
    vec3 col = mix(vec3(0.99, 0.62 + 0.06 * variant, 0.75 + 0.05 * variant),
                   vec3(1.00, 0.94, 0.96), tipGrad * 0.85);
    col += vec3(0.07) * smoothstep(0.15, 0.95, absTilt) * exp(-dot(q, q) * 1.4);

    float alpha = shape * mix(0.80, 0.97, absTilt);
    return vec4(min(col, vec3(1.0)) * alpha, alpha);
}

// 樱花嫩叶解析 SDF：微弯修长尖叶 + 主叶脉 + 嫩绿染微粉叶尖
vec4 sakuraLeaf(vec2 p, float r, float spin, float tilt, float variant)
{
    float len = length(p);
    if (len > r * 1.75)
        return vec4(0.0);

    float c = cos(spin), s = sin(spin);
    vec2 rp = mat2(c, -s, s, c) * p;
    float absTilt = abs(tilt);
    vec2 q = vec2(rp.x / mix(0.42, 1.0, absTilt), rp.y) / max(r, 0.5);

    vec2 curved = vec2(q.x - 0.085 * (q.y * q.y - 0.28), q.y);
    float ax = abs(curved.x);
    float ty = curved.y * (curved.y > 0.0 ? 0.92 : 1.08);
    float dPx = (length(vec2(ax + 1.1025, ty)) - 1.5225) * r * mix(0.65, 1.0, absTilt);

    float shape = smoothstep(0.75, -0.45, dPx);
    if (shape <= 0.001)
        return vec4(0.0);

    float tipGrad = smoothstep(-0.85, 0.92, curved.y);
    vec3 col = mix(vec3(0.45, 0.76, 0.41), vec3(0.68, 0.89, 0.52), smoothstep(0.0, 0.72, tipGrad));
    col = mix(col, vec3(0.92, 0.71, 0.65), smoothstep(0.58, 1.0, tipGrad) * mix(0.28, 0.55, variant));
    float midrib = exp(-ax * ax / 0.0065) * smoothstep(0.92, -0.85, curved.y);
    col = mix(col, vec3(0.88, 0.96, 0.76), midrib * 0.42);

    float alpha = shape * mix(0.80, 0.95, absTilt);
    return vec4(col * alpha, alpha);
}

// 远景丰盈落樱与春叶点缀（营造春日樱吹雪层次）
vec4 farSakuraLayer(vec2 pixelPos)
{
    const float cellSize = 38.0;
    vec2 drifted = pixelPos - vec2(ubuf.time * 22.0, ubuf.time * 18.0);
    drifted.x += sin(ubuf.time * 1.04 + pixelPos.y * 0.015 + 7.54) * 12.5;

    vec2 cell = floor(drifted / cellSize);
    vec2 local = fract(drifted / cellSize);
    if (hash12(cell + vec2(73.5, 35.6)) > 0.56)
        return vec4(0.0);

    vec2 rnd = hash22(cell + vec2(51.7, 104.8));
    vec2 offsetPx = (local - (0.24 + 0.52 * rnd + vec2(sin(ubuf.time * (1.3 + rnd.x) + rnd.y * 6.2831) * 0.07, 0.0))) * cellSize;
    float r = mix(2.5, 4.0, rnd.y);
    float spin = rnd.x * 6.2831 + ubuf.time * (0.7 + rnd.y * 0.6);
    float c = cos(spin), s = sin(spin);
    vec2 rp = mat2(c, -s, s, c) * offsetPx;
    float isLeaf = step(rnd.x, 0.30);
    float aspect = mix(0.64, 0.42, isLeaf);
    float a = smoothstep(0.36, -0.36, length(rp / vec2(r * aspect, r)) - 1.0) * 0.52;
    vec3 col = (isLeaf > 0.5)
        ? mix(vec3(0.56, 0.84, 0.48), vec3(0.76, 0.91, 0.58), rnd.y)
        : mix(vec3(1.00, 0.76, 0.85), vec3(1.00, 0.93, 0.96), rnd.y);
    return vec4(col * a, a);
}

// 中/近景详细樱花花瓣与嫩叶层
vec4 sakuraLayer(vec2 pixelPos, float cellSize, float fallSpeed, float windSpeed,
                 float minRadius, float maxRadius, float density, float leafRatio,
                 float seed, float layerOpacity)
{
    vec2 drifted = pixelPos - vec2(ubuf.time * windSpeed, ubuf.time * fallSpeed);
    drifted.x += sin(ubuf.time * (0.78 + seed * 0.22) + pixelPos.y * 0.015 + seed * 6.2831) * (9.0 + seed * 3.5);

    vec2 cell = floor(drifted / cellSize);
    vec2 local = fract(drifted / cellSize);
    if (hash12(cell + vec2(seed * 61.3, seed * 29.7)) > density)
        return vec4(0.0);

    vec2 rnd = hash22(cell + vec2(seed * 43.1, seed * 87.3));
    vec2 extra = hash22(cell * 1.9 + vec2(seed * 17.5, 9.2));
    float swayFreq = 1.25 + rnd.x * 1.15;
    vec2 sway = vec2(
        sin(ubuf.time * swayFreq + rnd.y * 6.2831) * 0.055,
        cos(ubuf.time * swayFreq * 0.75 + rnd.x * 6.2831) * 0.03
    );
    vec2 offsetPx = (local - (0.27 + 0.46 * rnd + sway)) * cellSize;

    float radius = mix(minRadius, maxRadius, extra.y);
    float tilt = cos(ubuf.time * (1.55 + rnd.y * 1.45) + rnd.x * 6.2831);

    vec4 sampleRgba;
    if (extra.x < leafRatio) {
        float leafSpin = -0.35 + (rnd.y - 0.5) * 1.5 + 0.58 * sin(ubuf.time * (1.1 + rnd.x * 0.75) + rnd.y * 6.2831);
        sampleRgba = sakuraLeaf(offsetPx, radius * 1.12, leafSpin, tilt, rnd.x);
    } else {
        float spinDir = (rnd.x > 0.5) ? 1.0 : -1.0;
        float petalSpin = rnd.y * 6.2831 + ubuf.time * spinDir * (0.65 + rnd.x * 0.90)
                        + 0.40 * sin(ubuf.time * 1.85 + rnd.x * 6.2831);
        sampleRgba = sakuraPetal(offsetPx, radius, petalSpin, tilt, rnd.y);
    }
    return sampleRgba * layerOpacity;
}

// 偶发落瓣轻触胶囊上沿后被微风斜拂扬起，并带出柔和樱色花粉微光
vec4 sakuraTouchLayer(vec2 pixel, vec2 panelCenter, vec2 halfPanel)
{
    if (pixel.y < ubuf.snowHeight - 58.0 || pixel.y > ubuf.snowHeight + 52.0)
        return vec4(0.0);

    float slotW = 112.0;
    float slot = floor((pixel.x - panelCenter.x) / slotW);
    float maxRelX = max(8.0, halfPanel.x - 14.0);

    vec2 slotRnd = hash22(vec2(slot * 15.7 + 3.9, 2.1));
    float period = mix(2.2, 3.8, slotRnd.x);
    float shiftedT = ubuf.time + slotRnd.y * period;
    float cycleId = floor(shiftedT / period);
    float age = shiftedT - cycleId * period;

    float life = 1.30;
    float leadIn = 0.62;
    if (age > life && age < period - leadIn)
        return vec4(0.0);

    bool isLeadIn = (age >= period - leadIn);
    float eventCycle = isLeadIn ? (cycleId + 1.0) : cycleId;
    float eventAge = isLeadIn ? (age - period) : age;

    vec2 evRnd = hash22(vec2(slot * 3.9 + 19.0, eventCycle * 8.1 + 4.3));
    if (evRnd.x > 0.54)
        return vec4(0.0);

    float hitRelX = (slot + 0.24 + 0.26 * evRnd.y) * slotW;
    if (abs(hitRelX) > maxRelX)
        return vec4(0.0);

    vec2 hitPos = vec2(panelCenter.x + hitRelX, capsuleTopY(hitRelX, halfPanel));

    vec2 bodyPos;
    float bodySpin;
    float bodyTilt;
    float bodyFade;
    if (eventAge < 0.0) {
        bodyPos = hitPos + vec2(eventAge * 26.0 + sin(eventAge * 4.5 + slot) * 3.0, eventAge * 42.0);
        bodySpin = eventAge * 1.4 + slot * 1.7;
        bodyTilt = cos(eventAge * 2.6 + slot);
        bodyFade = smoothstep(-leadIn, -leadIn * 0.4, eventAge) * 0.92;
    } else {
        float tNorm = eventAge / life;
        float lift = smoothstep(0.18, 1.0, tNorm);
        bodyPos = hitPos + vec2(
            eventAge * mix(16.0, 38.0, lift) + sin(eventAge * 5.0 + slot) * 2.5,
            -sin(lift * 3.14159265) * 16.0 + lift * lift * 9.0
        );
        bodySpin = slot * 1.7 + eventAge * 2.4;
        bodyTilt = cos(eventAge * 3.2 + slot);
        bodyFade = (1.0 - smoothstep(0.62, 1.0, tNorm)) * 0.92;
    }

    vec4 accum = sakuraPetal(pixel - bodyPos, 5.6, bodySpin, bodyTilt, evRnd.y) * bodyFade;

    if (eventAge >= 0.0) {
        float tNorm = eventAge / life;
        if (eventAge < 0.34) {
            float gFade = 1.0 - eventAge / 0.34;
            vec2 dh = pixel - hitPos;
            float glow = exp(-dot(dh, dh) / 18.0) * gFade * gFade * 0.42;
            accum = overPremul(accum, vec4(vec3(1.00, 0.82, 0.89) * glow, glow));
        }

        float mFade = pow(1.0 - tNorm, 1.25) * smoothstep(0.0, 0.08, eventAge) * 0.72;
        float mRad = mix(1.25, 0.45, tNorm);
        float basePhase = slot * 7.7 + eventCycle * 11.9;
        for (int k = 0; k < 3; ++k) {
            float fk = float(k);
            vec2 pr = fract(sin(vec2(basePhase + fk * 17.3, basePhase * 0.8 + fk * 29.1)) * 43758.5453);
            vec2 motePos = hitPos + vec2(mix(14.0, 44.0, pr.x) * eventAge + sin(eventAge * 4.0 + fk * 2.1) * 3.5,
                                         -mix(10.0, 28.0, pr.y) * eventAge + 14.0 * eventAge * eventAge);
            vec2 dm = pixel - motePos;
            float dist2 = dot(dm, dm);
            float mAlpha = clamp((smoothstep(mRad, mRad * 0.15, sqrt(dist2))
                                + 0.38 * exp(-dist2 / max(0.4, mRad * mRad * 3.2))) * mFade, 0.0, 1.0);
            vec3 mColor = mix(vec3(1.00, 0.84, 0.90), vec3(1.00, 0.95, 0.84), pr.y);
            accum = overPremul(vec4(mColor * mAlpha, mAlpha), accum);
        }
    }

    return accum;
}

// 单片停驻积叶 / 积瓣（无分支紧凑解析形状，兼顾积叶尖形与花瓣粉白缺口且极速编译）
vec4 fallenPiece(vec2 lp, float r, float angle, float isLeaf, float variant, float shade)
{
    if (dot(lp, lp) > r * r * 2.4)
        return vec4(0.0);

    float c = cos(angle), s = sin(angle);
    vec2 rp = mat2(c, -s, s, c) * lp / max(r, 0.5);
    float rx = rp.x;
    float ay = abs(rp.y - isLeaf * 0.08 * (rx * rx - 0.32));

    // 叶片两端收尖、花瓣圆润并在右端(x>0)带轻柔 V 形浅缺口
    float widthScale = mix(0.56 - 0.10 * smoothstep(-0.7, 0.1, -rx),
                           0.38 * max(0.12, 1.0 - 0.72 * rx * rx), isLeaf);
    float notch = (1.0 - isLeaf) * smoothstep(0.28, 0.86, rx) * max(0.0, 0.28 - ay) * 1.15;
    float d = (length(vec2(rx / mix(0.86, 1.04, isLeaf), ay / max(widthScale, 0.08))) - 1.0 + notch) * r * 0.55;

    float a = smoothstep(0.65, -0.45, d);
    if (a <= 0.001)
        return vec4(0.0);

    float t = smoothstep(-0.80, 0.85, rx);
    vec3 petalCol = mix(vec3(0.98, 0.60 + 0.07 * variant, 0.74 + 0.05 * variant),
                        vec3(1.00, 0.93, 0.96), t * 0.82);
    vec3 leafCol = mix(vec3(0.44, 0.74, 0.40), vec3(0.68, 0.89, 0.50), smoothstep(0.0, 0.72, t));
    leafCol = mix(leafCol, vec3(0.90, 0.69, 0.63), smoothstep(0.60, 1.0, t) * mix(0.25, 0.52, variant));
    leafCol = mix(leafCol, vec3(0.86, 0.95, 0.74), exp(-ay * ay / 0.012) * 0.34);

    vec3 col = mix(petalCol, leafCol, isLeaf) * shade;
    return vec4(col * a, a);
}

// 单层堆面 / 零星停驻落瓣与落叶
vec4 fallenRow(float relX, float dCapsule, float slotW, float offsetX, float yCenter, float ySpread,
               float minR, float maxR, float density, float leafRatio, float seed, float shade, float mask)
{
    if (mask <= 0.001)
        return vec4(0.0);

    float shiftedX = relX + offsetX;
    float slot = floor(shiftedX / slotW);
    if (hash12(vec2(slot * 7.3 + seed * 19.1, seed * 11.7 + 3.1)) > density)
        return vec4(0.0);

    vec2 r1 = hash22(vec2(slot * 5.3 + seed * 13.7, seed * 23.1 + 7.9));
    vec2 r2 = hash22(vec2(slot * 11.1 + 2.3, seed * 31.3 + 4.7));

    float driftX = (slot + 0.30 + 0.40 * r1.x) * slotW - offsetX;
    float targetD = yCenter + (r1.y - 0.5) * ySpread;

    float breeze = 0.04 * sin(ubuf.time * (1.2 + r2.x * 0.9) + slot * 1.7);
    float angle = (r2.x - 0.5) * 0.85 + breeze;
    float radius = mix(minR, maxR, r2.y);
    float isLeaf = step(hash12(vec2(slot * 3.7 + 9.1, seed * 17.3)), leafRatio);

    // lp.y 使用 targetD - dCapsule（dCapsule 向上为正探出顶缘，向下为负进入胶囊）
    vec2 lp = vec2(relX - driftX, targetD - dCapsule);
    return fallenPiece(lp, radius, angle, isLeaf, r1.y, shade) * mask;
}

// 胶囊顶缘：右侧微风吹聚的紧实落叶/花瓣堆 + 其余位置极稀疏零星落瓣
vec4 sakuraRimLayer(vec2 relPanel, vec2 halfPanel, float dCapsule, float insideCapsule)
{
    if (relPanel.y > halfPanel.y * 0.36 || dCapsule > 15.0 || dCapsule < -12.0)
        return vec4(0.0);

    float edgeDepth = max(0.0, -dCapsule);
    float upperWeight = smoothstep(halfPanel.y * 0.30, -halfPanel.y * 0.70, relPanel.y);
    float shoulderInset = min(halfPanel.y * 0.92, 36.0);
    float shoulderMask = smoothstep(halfPanel.x - 3.0, halfPanel.x - shoulderInset, abs(relPanel.x))
                       * smoothstep(halfPanel.y * 0.06, -halfPanel.y * 0.48, relPanel.y);

    // 1. 胶囊上沿极轻柔的樱色暖光
    vec4 base = vec4(0.0);
    if (insideCapsule > 0.001) {
        float softBand = (1.0 - smoothstep(0.0, 6.0, edgeDepth)) * 0.14;
        float crispRim = (1.0 - smoothstep(0.0, 1.5, edgeDepth)) * 0.22;
        float rimAlpha = clamp((softBand + crispRim) * upperWeight * insideCapsule, 0.0, 0.34);
        base = vec4(vec3(1.00, 0.84, 0.90) * rimAlpha, rimAlpha);
    }

    if (shoulderMask <= 0.001)
        return base;

    // 2. 右侧风积落叶堆轮廓（随播放条宽窄自适应贴靠右肩内侧，左缓右收）
    float rightAnchor = halfPanel.x - shoulderInset - clamp(halfPanel.x * 0.14, 24.0, 52.0);
    float moundHalfW = clamp(halfPanel.x * 0.26, 38.0, 92.0);
    float u = (relPanel.x - rightAnchor) / max(moundHalfW, 1.0);
    float moundProfile = exp(-u * u * (u < 0.0 ? 2.0 : 3.2)) * shoulderMask;

    // 落叶堆下方的局部接触阴影，仅出现在右侧堆底
    if (insideCapsule > 0.001 && moundProfile > 0.05) {
        float shadowBand = (1.0 - smoothstep(0.0, 6.5 * moundProfile + 1.5, edgeDepth)) * 0.28 * moundProfile;
        base = overPremul(vec4(vec3(0.20, 0.07, 0.13) * shadowBand, shadowBand), base);
    }

    vec4 pile = vec4(0.0);

    // 3. 右侧落叶堆实体（紧实斑驳花叶底层 + 紧贴堆顶起伏的两层清晰落瓣/尖叶）
    if (moundProfile > 0.06) {
        float bump = sin(relPanel.x * 0.19 + 0.7) * 1.15 + cos(relPanel.x * 0.41 - 0.5) * 0.65;
        float moundTop = moundProfile * (7.2 + bump);
        float moundBottom = -mix(1.2, 3.2, moundProfile);

        // 紧实内堆体：柔和斑驳的花叶暗影基底，让落叶堆聚拢成“堆”而不是分散的点
        float topEdge = smoothstep(moundTop + 1.1, moundTop - 0.9, dCapsule);
        float botEdge = smoothstep(moundBottom - 1.2, moundBottom + 1.0, dCapsule);
        float coreAlpha = topEdge * botEdge * smoothstep(0.10, 0.42, moundProfile) * 0.86;
        if (coreAlpha > 0.001) {
            float dapple = 0.5 + 0.5 * sin(relPanel.x * 0.27 + sin(dCapsule * 0.48) * 1.3)
                                     * cos(dCapsule * 0.36 - relPanel.x * 0.15);
            float heightT = clamp((dCapsule - moundBottom) / max(moundTop - moundBottom, 1.0), 0.0, 1.0);
            vec3 corePink = mix(vec3(0.80, 0.45, 0.59), vec3(0.99, 0.78, 0.86), heightT);
            vec3 coreLeaf = mix(vec3(0.36, 0.62, 0.34), vec3(0.62, 0.84, 0.48), heightT);
            vec3 coreCol = mix(corePink, coreLeaf, smoothstep(0.56, 0.76, dapple) * 0.75);
            pile = vec4(coreCol * coreAlpha, coreAlpha);
        }

        // 堆面清晰的樱花瓣与嫩叶（紧贴 moundTop 曲线分布，不向外发散）
        float heapMask = smoothstep(0.16, 0.46, moundProfile);
        vec4 heapMid = fallenRow(relPanel.x, dCapsule, 24.0,  0.0, moundTop * 0.50 - 0.4, 2.0,
                                 4.4, 6.0, 0.96, 0.40, 1.3, 0.88, heapMask * 0.95);
        vec4 heapTop = fallenRow(relPanel.x, dCapsule, 27.0, 12.5, moundTop - 0.5, 1.6,
                                 4.8, 6.6, 0.94, 0.36, 2.9, 1.02, heapMask * 0.98);
        pile = overPremul(heapTop, overPremul(heapMid, pile));
    }

    // 4. 其余区域极稀疏的零星落瓣/嫩叶（平贴在顶缘，克制点缀）
    float strayMask = shoulderMask * (1.0 - smoothstep(0.08, 0.35, moundProfile));
    if (strayMask > 0.01 && dCapsule > -6.5 && dCapsule < 5.5) {
        vec4 stray = fallenRow(relPanel.x, dCapsule, 138.0, 42.0, 0.2, 1.4,
                               4.4, 6.0, 0.42, 0.38, 5.7, 0.95, strayMask * 0.88);
        pile = overPremul(stray, pile);
    }

    return overPremul(pile, base);
}

void main()
{
    vec2 pixel = qt_TexCoord0 * ubuf.itemSize;
    vec2 halfPanel = ubuf.panelSize * 0.5;
    vec2 panelCenter = vec2(ubuf.sidePadding + halfPanel.x, ubuf.snowHeight + halfPanel.y);
    vec2 relPanel = pixel - panelCenter;

    float dCapsule = capsuleDistance(relPanel, halfPanel);
    float pixelWidth = max(length(vec2(dFdx(dCapsule), dFdy(dCapsule))), 0.001);
    float insideCapsule = clamp(0.5 - dCapsule / pixelWidth, 0.0, 1.0);

    float topFade = smoothstep(0.0, max(16.0, ubuf.snowHeight * 0.42), pixel.y);
    float sideFade = smoothstep(0.0, max(24.0, ubuf.sidePadding + 36.0), pixel.x)
                   * smoothstep(ubuf.itemSize.x, ubuf.itemSize.x - max(24.0, ubuf.sidePadding + 36.0), pixel.x);
    float settleFade = smoothstep(-3.0, 12.0, dCapsule);

    vec4 skySakura = vec4(0.0);
    if (pixel.y <= ubuf.snowHeight + 24.0) {
        vec4 farSakura  = farSakuraLayer(pixel);
        vec4 midSakura  = sakuraLayer(pixel, 56.0, 24.0, 31.0, 4.4, 6.3, 0.54, 0.34, 2.6, 0.86);
        vec4 nearSakura = sakuraLayer(pixel, 88.0, 32.0, 42.0, 6.0, 8.4, 0.42, 0.36, 4.1, 0.96);
        skySakura = overPremul(nearSakura, overPremul(midSakura, farSakura));
        skySakura *= (topFade * sideFade * settleFade);
    }

    vec4 touchSakura = sakuraTouchLayer(pixel, panelCenter, halfPanel);
    vec4 rimSakura = sakuraRimLayer(relPanel, halfPanel, dCapsule, insideCapsule);
    fragColor = overPremul(touchSakura, overPremul(rimSakura, skySakura)) * ubuf.qt_Opacity;
}
