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

float valueNoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash12(i);
    float b = hash12(i + vec2(1.0, 0.0));
    float c = hash12(i + vec2(0.0, 1.0));
    float d = hash12(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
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

// 六角分叉雪花解析 SDF：6 重旋转对称 + 60° 枝桠分叉
float snowflakeCrystal(vec2 p, float r, float spin)
{
    float len = length(p);
    if (len > r * 1.55)
        return 0.0;

    float c = cos(spin);
    float s = sin(spin);
    vec2 rp = mat2(c, -s, s, c) * p;

    const float sector = 1.04719755; // pi / 3
    float a = mod(atan(rp.y, rp.x) + sector * 0.5, sector) - sector * 0.5;
    vec2 q = vec2(cos(abs(a)), sin(abs(a))) * len;

    float dStem = sdSegment(q, vec2(0.0), vec2(r, 0.0));
    float dBranch = sdSegment(q, vec2(r * 0.52, 0.0), vec2(r * 0.52, 0.0) + vec2(0.5, 0.8660254) * (r * 0.44));
    float d = min(dStem, dBranch) - max(0.42, r * 0.145);

    float crystal = smoothstep(0.85, -0.35, d);
    float glow = 0.24 * exp(-len * len / max(1.0, r * r * 1.15));
    return clamp(crystal + glow, 0.0, 1.0);
}

// 远/中层柔光圆雪点
float softSnowLayer(vec2 pixelPos, float cellSize, float speed, float minRadius, float maxRadius, float density, float seed)
{
    vec2 drifted = pixelPos;
    drifted.y -= ubuf.time * speed;
    drifted.x += sin(ubuf.time * (0.55 + seed * 0.25) + pixelPos.y * 0.014 + seed * 6.28) * (6.5 + seed * 4.0);

    vec2 cell = floor(drifted / cellSize);
    vec2 local = fract(drifted / cellSize);

    if (hash12(cell + vec2(seed * 71.3, seed * 19.7)) > density)
        return 0.0;

    vec2 rnd = hash22(cell + vec2(seed * 37.1, seed * 91.9));
    vec2 offsetPx = (local - (0.18 + 0.64 * rnd)) * cellSize;
    float radius = mix(minRadius, maxRadius, fract(rnd.x * 13.7 + rnd.y * 7.3));
    float twinkle = 0.76 + 0.24 * sin(ubuf.time * (1.8 + rnd.x * 2.4) + rnd.y * 6.2831);

    float distPx = length(offsetPx);
    float core = smoothstep(radius, radius * 0.15, distPx);
    float halo = 0.35 * exp(-distPx * distPx / max(0.4, radius * radius * 2.2));
    return clamp((core + halo) * twinkle, 0.0, 1.0);
}

// 近景稀疏六角冰晶雪花层
float crystalSnowLayer(vec2 pixelPos, float cellSize, float speed, float minRadius, float maxRadius, float density, float seed)
{
    vec2 drifted = pixelPos;
    drifted.y -= ubuf.time * speed;
    drifted.x += sin(ubuf.time * (0.55 + seed * 0.25) + pixelPos.y * 0.014 + seed * 6.28) * (6.5 + seed * 4.0);

    vec2 cell = floor(drifted / cellSize);
    vec2 local = fract(drifted / cellSize);

    if (hash12(cell + vec2(seed * 71.3, seed * 19.7)) > density)
        return 0.0;

    vec2 rnd = hash22(cell + vec2(seed * 37.1, seed * 91.9));
    vec2 offsetPx = (local - (0.18 + 0.64 * rnd)) * cellSize;
    float radius = mix(minRadius, maxRadius, fract(rnd.x * 13.7 + rnd.y * 7.3));
    float twinkle = 0.76 + 0.24 * sin(ubuf.time * (1.8 + rnd.x * 2.4) + rnd.y * 6.2831);
    float spinDir = (rnd.x > 0.5) ? 1.0 : -1.0;
    float spin = rnd.y * 6.2831 + ubuf.time * spinDir * (0.55 + rnd.x * 0.85);
    return clamp(snowflakeCrystal(offsetPx, radius, spin) * twinkle, 0.0, 1.0);
}

// 偶发雪花落地溅射雪粉与重力回落
float snowSplashLayer(vec2 pixel, vec2 panelCenter, vec2 halfPanel)
{
    if (pixel.y < ubuf.snowHeight - 54.0 || pixel.y > ubuf.snowHeight + 58.0)
        return 0.0;

    float slotW = 124.0;
    float slot = floor((pixel.x - panelCenter.x) / slotW);
    float maxRelX = max(8.0, halfPanel.x - 10.0);

    float slotSeed = slot * 13.37 + 5.1;
    vec2 slotRnd = hash22(vec2(slotSeed, 4.3));
    float period = mix(2.4, 4.2, slotRnd.x);
    float shiftedT = ubuf.time + slotRnd.y * period;
    float cycleId = floor(shiftedT / period);
    float age = shiftedT - cycleId * period;

    float life = 0.94;
    float leadIn = 0.48;
    if (age > life && age < period - leadIn)
        return 0.0;

    bool isLeadIn = (age >= period - leadIn);
    float eventCycle = isLeadIn ? (cycleId + 1.0) : cycleId;
    float eventAge = isLeadIn ? (age - period) : age;

    vec2 evRnd = hash22(vec2(slot * 3.1 + 17.0, eventCycle * 7.3 + 2.9));
    if (evRnd.x > 0.28)
        return 0.0;

    float hitRelX = (slot + 0.36 + 0.28 * evRnd.y) * slotW;
    if (abs(hitRelX) > maxRelX)
        return 0.0;

    vec2 hitPos = vec2(panelCenter.x + hitRelX, capsuleTopY(hitRelX, halfPanel));

    if (eventAge < 0.0) {
        vec2 fallingPos = hitPos + vec2(sin(eventAge * 5.0 + slot) * 2.0, eventAge * 58.0);
        float leadFade = smoothstep(-leadIn, -leadIn * 0.45, eventAge);
        return clamp(snowflakeCrystal(pixel - fallingPos, 4.2, eventAge * 1.8 + slot * 2.1) * leadFade * 0.95, 0.0, 1.0);
    }

    float tNorm = eventAge / life;
    float accum = 0.0;
    if (eventAge < 0.24) {
        float flashFade = 1.0 - eventAge / 0.24;
        vec2 dh = pixel - hitPos;
        accum += exp(-dot(dh, dh) / 8.5) * flashFade * flashFade * 0.72;
    }

    float fade = pow(1.0 - tNorm, 1.3) * smoothstep(0.0, 0.04, eventAge) * 0.82;
    float halfG = 56.0 * eventAge * eventAge;
    float basePhase = slot * 9.3 + eventCycle * 13.7;
    for (int k = 0; k < 6; ++k) {
        float fk = float(k);
        vec3 pr = fract(sin(vec3(basePhase + fk * 19.1, basePhase * 0.7 + fk * 31.7, basePhase * 1.3 + fk * 11.3)) * 43758.5453);
        float fan = (fk / 5.0 - 0.5) * 2.0 + (pr.x - 0.5) * 0.34;
        float vx = fan * mix(24.0, 52.0, pr.y);
        float vy0 = -mix(28.0, 56.0, pr.z);

        vec2 dp = pixel - (hitPos + vec2(vx * eventAge, vy0 * eventAge + halfG));
        float dist2 = dot(dp, dp);
        float radius = mix(mix(1.05, 1.85, pr.x), 0.42, tNorm);
        float dotCore = smoothstep(radius, radius * 0.12, sqrt(dist2));
        float dotHalo = 0.32 * exp(-dist2 / max(0.35, radius * radius * 2.5));
        accum += (dotCore + dotHalo) * fade;
    }

    return clamp(accum, 0.0, 1.0);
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

    float snowAccum = 0.0;
    if (pixel.y <= ubuf.snowHeight + 20.0) {
        float farFlakes  = softSnowLayer(pixel, 36.0, 15.0, 1.00, 1.55, 0.42, 1.0) * 0.40;
        float midFlakes  = softSnowLayer(pixel, 52.0, 23.0, 1.35, 2.10, 0.36, 2.3) * 0.68;
        float nearFlakes = crystalSnowLayer(pixel, 128.0, 30.0, 3.80, 5.40, 0.14, 3.7) * 0.92;
        snowAccum = clamp((farFlakes + midFlakes + nearFlakes) * topFade * sideFade * settleFade, 0.0, 1.0);
    }
    snowAccum = clamp(snowAccum + snowSplashLayer(pixel, panelCenter, halfPanel), 0.0, 1.0);

    float frostAlpha = 0.0;
    if (insideCapsule > 0.001 && relPanel.y < halfPanel.y * 0.45) {
        float edgeDepth = max(0.0, -dCapsule);
        float upperWeight = smoothstep(halfPanel.y * 0.38, -halfPanel.y * 0.68, relPanel.y);
        float shoulderBoost = smoothstep(halfPanel.x * 0.45, halfPanel.x, abs(relPanel.x)) * 0.45;
        float bandReach = mix(7.5, 14.5, clamp(upperWeight + shoulderBoost, 0.0, 1.0));

        float n1 = valueNoise(relPanel * 0.18 + vec2(4.2, -1.7));
        float n2 = valueNoise(relPanel * 0.42 + vec2(-9.1, 3.4));
        float nFine = n1 * 0.65 + n2 * 0.35;
        float edgeFalloff = 1.0 - smoothstep(0.0, bandReach, edgeDepth);
        float irregularFrost = smoothstep(0.28, 0.78, edgeFalloff * 0.78 + nFine * 0.55) * edgeFalloff;
        float sparkle = n2 * n2 * n2 * edgeFalloff * 0.55;
        float rimLine = (1.0 - smoothstep(0.0, 1.8, edgeDepth)) * (0.28 + 0.22 * nFine);
        frostAlpha = clamp((irregularFrost * 0.30 + sparkle + rimLine) * upperWeight * insideCapsule, 0.0, 0.62);
    }

    vec4 snowPremul = vec4(vec3(0.95, 0.98, 1.0) * snowAccum, snowAccum);
    vec4 frostPremul = vec4(vec3(0.86, 0.93, 1.0) * frostAlpha, frostAlpha);
    fragColor = (snowPremul + frostPremul * (1.0 - snowPremul.a)) * ubuf.qt_Opacity;
}
