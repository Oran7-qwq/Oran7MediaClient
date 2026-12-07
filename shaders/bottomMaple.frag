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

float sdSegment(vec2 p, vec2 a, vec2 b)
{
    vec2 pa = p - a;
    vec2 ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 0.0001), 0.0, 1.0);
    return length(pa - ba * h);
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

// 轻量五裂枫叶边界半径：以多项式锐化代替 3 次 pow()，轮廓更利落且大幅缩短 D3DCompile 耗时
float mapleBound(float ang)
{
    float c0 = max(0.0, cos(clamp(ang * 2.55, -1.5708, 1.5708)));
    float c1 = max(0.0, cos(clamp((ang - 0.88) * 2.85, -1.5708, 1.5708)));
    float c2 = max(0.0, cos(clamp((ang - 1.66) * 3.15, -1.5708, 1.5708)));
    float l0 = 1.02 * c0 * (0.68 + 0.32 * c0);
    float l1 = 0.85 * c1 * (0.68 + 0.32 * c1);
    float l2 = 0.56 * c2 * (0.68 + 0.32 * c2);
    float palm = 0.34 * smoothstep(2.30, 1.35, ang);
    return max(palm, max(l0, max(l1, l2)));
}

// 五裂红枫叶解析 SDF：五尖掌状叶裂 + 微锯齿缘 + 细叶柄 + 掌状金脉 + 绯红/橘橙/金琥珀渐变
vec4 mapleLeaf(vec2 p, float r, float spin, float tilt, float variant, float shade)
{
    float len = length(p);
    if (len > r * 1.55)
        return vec4(0.0);

    float c = cos(spin), s = sin(spin);
    vec2 rp = mat2(c, -s, s, c) * p;
    float absTilt = abs(tilt);
    vec2 q = vec2(rp.x / mix(0.42, 1.0, absTilt), rp.y) / max(r, 0.5);

    // 掌状叶脉枢纽位于 (0, -0.22)，利用左右对称仅计算半侧三叶裂
    vec2 h = vec2(abs(q.x), q.y + 0.22);
    float rad = length(h);
    float ang = atan(h.x, h.y);

    float serration = 0.028 * sin(ang * 22.0) * smoothstep(1.95, 0.25, ang);
    float bound = mapleBound(ang) + serration;

    float dBlade = (rad - bound) * 0.68;
    float dStem  = sdSegment(q, vec2(0.0, -0.20), vec2(0.06, -0.88)) - 0.042;
    float dPx = min(dBlade, dStem) * r * mix(0.66, 1.0, absTilt);

    float shape = smoothstep(0.75, -0.45, dPx);
    if (shape <= 0.001)
        return vec4(0.0);

    // 秋枫四重色盘：绯红 -> 丹橘 -> 琥珀金，由叶心暖金向外缘红叶晕染
    float radialT = clamp(rad / max(bound, 0.18), 0.0, 1.0);
    vec3 centerCol = mix(vec3(0.98, 0.58, 0.16), vec3(1.00, 0.78, 0.26), variant);
    vec3 crimson   = vec3(0.86, 0.16, 0.14);
    vec3 vermilion = vec3(0.96, 0.36, 0.12);
    vec3 amber     = vec3(0.98, 0.66, 0.16);
    vec3 edgeCol = mix(crimson, vermilion, smoothstep(0.0, 0.58, variant));
    edgeCol = mix(edgeCol, amber, smoothstep(0.55, 1.0, variant));
    vec3 col = mix(centerCol, edgeCol, smoothstep(0.12, 0.92, radialT));

    // 叶柄偏深棕红
    float isStem = step(dStem, dBlade - 0.01);
    col = mix(col, vec3(0.56, 0.20, 0.12), isStem * 0.75);

    // 掌状主叶脉柔和暖金亮纹
    float v0 = exp(-ang * ang / 0.012);
    float v1 = exp(-(ang - 0.88) * (ang - 0.88) / 0.016);
    float v2 = exp(-(ang - 1.66) * (ang - 1.66) / 0.020);
    float veins = max(v0, max(v1 * 0.85, v2 * 0.65)) * smoothstep(0.95, 0.15, radialT) * (1.0 - isStem);
    col = mix(col, vec3(1.00, 0.86, 0.46), veins * 0.36);

    // 翻面逆光暖辉
    float glow = 0.08 * smoothstep(0.2, 0.95, absTilt) * (1.0 - radialT * 0.5);
    col = min(col + vec3(glow, glow * 0.72, glow * 0.32), vec3(1.0)) * shade;

    float alpha = shape * mix(0.82, 0.97, absTilt);
    return vec4(col * alpha, alpha);
}

// 远景柔焦秋枫剪影层（丰富秋风纵深层次且编译极轻）
vec4 farMapleLayer(vec2 pixelPos)
{
    const float cellSize = 44.0;
    vec2 drifted = pixelPos - vec2(ubuf.time * 24.0, ubuf.time * 17.0);
    drifted.x += sin(ubuf.time * 0.92 + pixelPos.y * 0.014 + 3.1) * 14.0;

    vec2 cell = floor(drifted / cellSize);
    vec2 local = fract(drifted / cellSize);
    if (hash12(cell + vec2(61.7, 27.3)) > 0.48)
        return vec4(0.0);

    vec2 rnd = hash22(cell + vec2(43.9, 91.2));
    vec2 sway = vec2(sin(ubuf.time * (1.1 + rnd.x) + rnd.y * 6.2831) * 0.07, 0.0);
    vec2 offsetPx = (local - (0.25 + 0.50 * rnd + sway)) * cellSize;

    float r = mix(3.2, 4.8, rnd.y);
    float spin = rnd.x * 6.2831 + ubuf.time * (0.45 + rnd.y * 0.55);
    float c = cos(spin), s = sin(spin);
    vec2 rp = mat2(c, -s, s, c) * offsetPx / r;
    // 远景简化星状枫影
    float ang = atan(abs(rp.x), rp.y);
    float star = 0.65 + 0.35 * cos(ang * 4.5);
    float a = smoothstep(0.32, -0.32, length(rp) - star) * 0.48;
    vec3 col = mix(vec3(0.92, 0.24, 0.16), vec3(0.99, 0.64, 0.18), rnd.x);
    return vec4(col * a, a);
}

// 中/近景飘落五裂红枫层（秋风舒展滑翔摇曳）
vec4 mapleLayer(vec2 pixelPos, float cellSize, float fallSpeed, float windSpeed,
                float minRadius, float maxRadius, float density, float seed, float layerOpacity)
{
    vec2 drifted = pixelPos - vec2(ubuf.time * windSpeed, ubuf.time * fallSpeed);
    drifted.x += sin(ubuf.time * (0.72 + seed * 0.20) + pixelPos.y * 0.014 + seed * 6.2831) * (11.0 + seed * 4.0);

    vec2 cell = floor(drifted / cellSize);
    vec2 local = fract(drifted / cellSize);
    if (hash12(cell + vec2(seed * 59.1, seed * 31.7)) > density)
        return vec4(0.0);

    vec2 rnd = hash22(cell + vec2(seed * 41.3, seed * 83.9));
    vec2 extra = hash22(cell * 1.7 + vec2(seed * 19.3, 7.1));
    float swayFreq = 1.05 + rnd.x * 0.95;
    vec2 sway = vec2(
        sin(ubuf.time * swayFreq + rnd.y * 6.2831) * 0.055,
        cos(ubuf.time * swayFreq * 0.72 + rnd.x * 6.2831) * 0.03
    );
    vec2 offsetPx = (local - (0.27 + 0.46 * rnd + sway)) * cellSize;

    float radius = mix(minRadius, maxRadius, extra.y);
    float tilt = cos(ubuf.time * (1.25 + rnd.y * 1.20) + rnd.x * 6.2831);
    // 枫叶偏重舒展摆动滑翔，偶有缓慢翻转
    float spinDir = (rnd.x > 0.5) ? 1.0 : -1.0;
    float spin = (rnd.y - 0.5) * 3.2 + ubuf.time * spinDir * (0.35 + rnd.x * 0.55)
               + 0.55 * sin(ubuf.time * 1.35 + rnd.x * 6.2831);

    return mapleLeaf(offsetPx, radius, spin, tilt, extra.x, 1.0) * layerOpacity;
}

// 偶发枫叶轻触胶囊上沿后被秋风卷起滑飞，并带出柔和金秋微尘
vec4 mapleTouchLayer(vec2 pixel, vec2 panelCenter, vec2 halfPanel)
{
    if (pixel.y < ubuf.snowHeight - 60.0 || pixel.y > ubuf.snowHeight + 54.0)
        return vec4(0.0);

    float slotW = 128.0;
    float slot = floor((pixel.x - panelCenter.x) / slotW);
    float maxRelX = max(8.0, halfPanel.x - 16.0);

    vec2 slotRnd = hash22(vec2(slot * 14.3 + 5.1, 3.7));
    float period = mix(2.6, 4.4, slotRnd.x);
    float shiftedT = ubuf.time + slotRnd.y * period;
    float cycleId = floor(shiftedT / period);
    float age = shiftedT - cycleId * period;

    float life = 1.38;
    float leadIn = 0.65;
    if (age > life && age < period - leadIn)
        return vec4(0.0);

    bool isLeadIn = (age >= period - leadIn);
    float eventCycle = isLeadIn ? (cycleId + 1.0) : cycleId;
    float eventAge = isLeadIn ? (age - period) : age;

    vec2 evRnd = hash22(vec2(slot * 4.3 + 21.0, eventCycle * 8.7 + 3.9));
    if (evRnd.x > 0.46)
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
        bodyPos = hitPos + vec2(eventAge * 28.0 + sin(eventAge * 4.0 + slot) * 3.5, eventAge * 40.0);
        bodySpin = eventAge * 1.1 + slot * 1.9;
        bodyTilt = cos(eventAge * 2.2 + slot);
        bodyFade = smoothstep(-leadIn, -leadIn * 0.4, eventAge) * 0.94;
    } else {
        float tNorm = eventAge / life;
        float lift = smoothstep(0.16, 1.0, tNorm);
        bodyPos = hitPos + vec2(
            eventAge * mix(18.0, 42.0, lift) + sin(eventAge * 4.6 + slot) * 2.5,
            -sin(lift * 3.14159265) * 15.0 + lift * lift * 8.0
        );
        bodySpin = slot * 1.9 + eventAge * 1.8;
        bodyTilt = cos(eventAge * 2.8 + slot);
        bodyFade = (1.0 - smoothstep(0.62, 1.0, tNorm)) * 0.94;
    }

    vec4 accum = mapleLeaf(pixel - bodyPos, 7.4, bodySpin, bodyTilt, evRnd.y, 1.0) * bodyFade;

    if (eventAge >= 0.0) {
        float tNorm = eventAge / life;
        if (eventAge < 0.32) {
            float gFade = 1.0 - eventAge / 0.32;
            vec2 dh = pixel - hitPos;
            float glow = exp(-dot(dh, dh) / 20.0) * gFade * gFade * 0.38;
            accum = overPremul(accum, vec4(vec3(1.00, 0.72, 0.32) * glow, glow));
        }

        float mFade = pow(1.0 - tNorm, 1.25) * smoothstep(0.0, 0.08, eventAge) * 0.68;
        float mRad = mix(1.25, 0.45, tNorm);
        float basePhase = slot * 8.3 + eventCycle * 12.7;
        for (int k = 0; k < 3; ++k) {
            float fk = float(k);
            vec2 pr = fract(sin(vec2(basePhase + fk * 19.1, basePhase * 0.7 + fk * 27.3)) * 43758.5453);
            vec2 motePos = hitPos + vec2(mix(16.0, 46.0, pr.x) * eventAge + sin(eventAge * 3.8 + fk * 2.0) * 3.5,
                                         -mix(10.0, 26.0, pr.y) * eventAge + 14.0 * eventAge * eventAge);
            vec2 dm = pixel - motePos;
            float dist2 = dot(dm, dm);
            float mAlpha = clamp((smoothstep(mRad, mRad * 0.15, sqrt(dist2))
                                + 0.36 * exp(-dist2 / max(0.4, mRad * mRad * 3.2))) * mFade, 0.0, 1.0);
            vec3 mColor = mix(vec3(1.00, 0.68, 0.28), vec3(1.00, 0.88, 0.48), pr.y);
            accum = overPremul(vec4(mColor * mAlpha, mAlpha), accum);
        }
    }

    return accum;
}

// 紧凑平躺红枫叶（用于右侧落叶堆与零星停驻，保持极速编译且轮廓分明）
vec4 fallenMaple(vec2 lp, float r, float angle, float variant, float shade)
{
    if (dot(lp, lp) > r * r * 2.3)
        return vec4(0.0);

    float c = cos(angle), s = sin(angle);
    vec2 rp = mat2(c, -s, s, c) * lp / max(r, 0.5);
    // 平躺压扁透视，呈现叶片卧在平面上的俯视立体感
    vec2 q = vec2(rp.x, rp.y * 1.48);
    vec2 h = vec2(abs(q.x), q.y + 0.18);
    float rad = length(h);
    float ang = atan(h.x, h.y);

    float bound = mapleBound(ang);
    float d = (rad - bound) * r * 0.55;

    float a = smoothstep(0.68, -0.45, d);
    if (a <= 0.001)
        return vec4(0.0);

    float rt = clamp(rad / max(bound, 0.18), 0.0, 1.0);
    vec3 coreCol = mix(vec3(0.98, 0.62, 0.18), vec3(1.00, 0.80, 0.28), variant);
    vec3 tipCol = mix(vec3(0.84, 0.16, 0.13), vec3(0.96, 0.42, 0.12), smoothstep(0.0, 0.65, variant));
    tipCol = mix(tipCol, vec3(0.98, 0.68, 0.18), smoothstep(0.62, 1.0, variant));
    vec3 col = mix(coreCol, tipCol, smoothstep(0.15, 0.92, rt)) * shade;
    return vec4(col * a, a);
}

vec4 fallenMapleRow(float relX, float dCapsule, float slotW, float offsetX, float yCenter, float ySpread,
                    float minR, float maxR, float density, float seed, float shade, float mask)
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

    float breeze = 0.04 * sin(ubuf.time * (1.1 + r2.x * 0.8) + slot * 1.9);
    float angle = (r2.x - 0.5) * 1.25 + breeze;
    float radius = mix(minR, maxR, r2.y);

    vec2 lp = vec2(relX - driftX, targetD - dCapsule);
    return fallenMaple(lp, radius, angle, r1.y, shade) * mask;
}

// 胶囊顶缘：右侧秋风吹聚的红枫落叶堆 + 其余位置极稀疏零星枫叶
vec4 mapleRimLayer(vec2 relPanel, vec2 halfPanel, float dCapsule, float insideCapsule)
{
    if (relPanel.y > halfPanel.y * 0.36 || dCapsule > 16.0 || dCapsule < -12.0)
        return vec4(0.0);

    float edgeDepth = max(0.0, -dCapsule);
    float upperWeight = smoothstep(halfPanel.y * 0.30, -halfPanel.y * 0.70, relPanel.y);
    float shoulderInset = min(halfPanel.y * 0.92, 36.0);
    float shoulderMask = smoothstep(halfPanel.x - 3.0, halfPanel.x - shoulderInset, abs(relPanel.x))
                       * smoothstep(halfPanel.y * 0.06, -halfPanel.y * 0.48, relPanel.y);

    // 1. 胶囊上沿极轻柔的秋阳琥珀暖边光
    vec4 base = vec4(0.0);
    if (insideCapsule > 0.001) {
        float softBand = (1.0 - smoothstep(0.0, 6.0, edgeDepth)) * 0.13;
        float crispRim = (1.0 - smoothstep(0.0, 1.5, edgeDepth)) * 0.20;
        float rimAlpha = clamp((softBand + crispRim) * upperWeight * insideCapsule, 0.0, 0.32);
        base = vec4(vec3(1.00, 0.74, 0.44) * rimAlpha, rimAlpha);
    }

    if (shoulderMask <= 0.001)
        return base;

    // 2. 右侧风积红枫落叶堆（左缓右收，自适应贴靠右肩内侧）
    float rightAnchor = halfPanel.x - shoulderInset - clamp(halfPanel.x * 0.14, 24.0, 54.0);
    float moundHalfW = clamp(halfPanel.x * 0.26, 40.0, 96.0);
    float u = (relPanel.x - rightAnchor) / max(moundHalfW, 1.0);
    float moundProfile = exp(-u * u * (u < 0.0 ? 2.0 : 3.2)) * shoulderMask;

    if (insideCapsule > 0.001 && moundProfile > 0.05) {
        float shadowBand = (1.0 - smoothstep(0.0, 6.8 * moundProfile + 1.5, edgeDepth)) * 0.30 * moundProfile;
        base = overPremul(vec4(vec3(0.22, 0.08, 0.04) * shadowBand, shadowBand), base);
    }

    vec4 pile = vec4(0.0);

    // 3. 右侧红枫落叶堆实体（紧实暗红/橘金斑驳堆底 + 两层清晰五裂枫叶堆面）
    if (moundProfile > 0.06) {
        float bump = sin(relPanel.x * 0.18 + 0.5) * 1.25 + cos(relPanel.x * 0.38 - 0.6) * 0.70;
        float moundTop = moundProfile * (7.6 + bump);
        float moundBottom = -mix(1.2, 3.2, moundProfile);

        float topEdge = smoothstep(moundTop + 1.1, moundTop - 0.9, dCapsule);
        float botEdge = smoothstep(moundBottom - 1.2, moundBottom + 1.0, dCapsule);
        float coreAlpha = topEdge * botEdge * smoothstep(0.10, 0.42, moundProfile) * 0.88;
        if (coreAlpha > 0.001) {
            float dapple = 0.5 + 0.5 * sin(relPanel.x * 0.25 + sin(dCapsule * 0.46) * 1.3)
                                     * cos(dCapsule * 0.35 - relPanel.x * 0.16);
            float heightT = clamp((dCapsule - moundBottom) / max(moundTop - moundBottom, 1.0), 0.0, 1.0);
            vec3 coreRed  = mix(vec3(0.56, 0.12, 0.10), vec3(0.90, 0.32, 0.14), heightT);
            vec3 coreGold = mix(vec3(0.74, 0.36, 0.10), vec3(0.98, 0.66, 0.20), heightT);
            vec3 coreCol = mix(coreRed, coreGold, smoothstep(0.45, 0.78, dapple) * 0.75);
            pile = vec4(coreCol * coreAlpha, coreAlpha);
        }

        float heapMask = smoothstep(0.16, 0.46, moundProfile);
        vec4 heapMid = fallenMapleRow(relPanel.x, dCapsule, 26.0,  0.0, moundTop * 0.50 - 0.4, 2.0,
                                      5.0, 6.8, 0.96, 1.4, 0.86, heapMask * 0.95);
        vec4 heapTop = fallenMapleRow(relPanel.x, dCapsule, 30.0, 14.0, moundTop - 0.5, 1.6,
                                      5.4, 7.6, 0.94, 3.1, 1.02, heapMask * 0.98);
        pile = overPremul(heapTop, overPremul(heapMid, pile));
    }

    // 4. 其余区域极稀疏的零星枫叶（平贴顶缘，克制点缀）
    float strayMask = shoulderMask * (1.0 - smoothstep(0.08, 0.35, moundProfile));
    if (strayMask > 0.01 && dCapsule > -6.5 && dCapsule < 6.0) {
        vec4 stray = fallenMapleRow(relPanel.x, dCapsule, 148.0, 52.0, 0.3, 1.4,
                                    5.2, 6.8, 0.40, 6.3, 0.96, strayMask * 0.90);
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

    vec4 skyMaple = vec4(0.0);
    if (pixel.y <= ubuf.snowHeight + 24.0) {
        vec4 farMaple  = farMapleLayer(pixel);
        vec4 midMaple  = mapleLayer(pixel, 68.0, 22.0, 32.0, 5.4, 7.6, 0.48, 2.1, 0.88);
        vec4 nearMaple = mapleLayer(pixel, 104.0, 29.0, 42.0, 7.4, 10.0, 0.38, 3.9, 0.97);
        skyMaple = overPremul(nearMaple, overPremul(midMaple, farMaple));
        skyMaple *= (topFade * sideFade * settleFade);
    }

    vec4 touchMaple = mapleTouchLayer(pixel, panelCenter, halfPanel);
    vec4 rimMaple = mapleRimLayer(relPanel, halfPanel, dCapsule, insideCapsule);
    fragColor = overPremul(touchMaple, overPremul(rimMaple, skyMaple)) * ubuf.qt_Opacity;
}
