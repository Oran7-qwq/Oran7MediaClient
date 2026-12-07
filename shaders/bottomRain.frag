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

// 单细胞微斜细雨丝
float rainLayer(vec2 pixelPos, vec2 cellSize, float speed, float streakLen, float thickness, float density, float seed)
{
    const float slant = 0.16;
    vec2 p = vec2(pixelPos.x - pixelPos.y * slant, pixelPos.y - ubuf.time * speed);

    vec2 cell = floor(p / cellSize);
    vec2 local = fract(p / cellSize);

    if (hash12(cell + vec2(seed * 41.7, seed * 83.1)) > density)
        return 0.0;

    vec2 rnd = hash22(cell + vec2(seed * 19.3, seed * 67.9));
    vec2 headCell = vec2(0.16 + 0.68 * rnd.x, 0.48 + 0.46 * rnd.y);
    vec2 deltaPx = (local - headCell) * cellSize;

    float len = streakLen * mix(0.72, 1.18, rnd.y);
    float along = clamp(-deltaPx.y / max(len, 1.0), 0.0, 1.0);
    float insideY = step(-len, deltaPx.y) * step(deltaPx.y, 1.4);
    float widthAtY = mix(thickness, thickness * 0.32, along);
    float lineMask = smoothstep(widthAtY + 0.55, max(0.0, widthAtY - 0.2), abs(deltaPx.x));
    float tailFade = pow(1.0 - along, 1.65) * smoothstep(1.4, -0.5, deltaPx.y);
    float headGlow = 0.45 * exp(-dot(deltaPx, deltaPx) / max(0.6, thickness * thickness * 2.2));
    return clamp(lineMask * tailFade * insideY + headGlow * 0.45, 0.0, 1.0);
}

// 雨滴撞击胶囊上沿水花涟漪与回落水珠
float rainSplashLayer(vec2 pixel, vec2 panelCenter, vec2 halfPanel)
{
    if (pixel.y < ubuf.snowHeight - 52.0 || pixel.y > ubuf.snowHeight + 46.0)
        return 0.0;

    float slotW = 78.0;
    float slot = floor((pixel.x - panelCenter.x) / slotW);
    float maxRelX = max(8.0, halfPanel.x - 10.0);

    vec2 slotRnd = hash22(vec2(slot * 17.9 + 9.4, 2.3));
    float period = mix(0.85, 1.65, slotRnd.x);
    float shiftedT = ubuf.time + slotRnd.y * period;
    float cycleId = floor(shiftedT / period);
    float age = shiftedT - cycleId * period;

    float life = 0.54;
    if (age < 0.0 || age > life)
        return 0.0;

    vec2 evRnd = hash22(vec2(slot * 4.7 + 23.0, cycleId * 9.1 + 5.3));
    if (evRnd.x > 0.55)
        return 0.0;

    float hitRelX = (slot + 0.34 + 0.32 * evRnd.y) * slotW;
    if (abs(hitRelX) > maxRelX)
        return 0.0;

    vec2 hitPos = vec2(panelCenter.x + hitRelX, capsuleTopY(hitRelX, halfPanel));
    float tNorm = age / life;
    float accum = 0.0;

    if (age < 0.26) {
        float rt = age / 0.26;
        vec2 dp = pixel - hitPos;
        float rx = mix(2.0, 12.0, rt);
        float ry = mix(1.0, 3.6, rt);
        float ringDist = abs(length(vec2(dp.x / rx, dp.y / ry)) - 1.0);
        accum += smoothstep(0.32, 0.0, ringDist) * (1.0 - rt) * 0.52
               + exp(-dot(dp, dp) / 5.5) * (1.0 - rt) * (1.0 - rt) * 0.65;
    }

    float fade = pow(1.0 - tNorm, 1.25) * smoothstep(0.0, 0.025, age) * 0.85;
    float halfG = 97.5 * age * age;
    float basePhase = slot * 11.7 + cycleId * 17.1;
    for (int k = 0; k < 5; ++k) {
        float fk = float(k);
        vec3 pr = fract(sin(vec3(basePhase + fk * 23.3, basePhase * 0.8 + fk * 13.7, basePhase * 1.4 + fk * 9.7)) * 43758.5453);
        float fan = (fk / 4.0 - 0.5) * 2.0 + (pr.x - 0.5) * 0.36;
        float vx = fan * mix(20.0, 46.0, pr.y);
        float vy0 = -mix(32.0, 66.0, pr.z);

        vec2 dp = pixel - (hitPos + vec2(vx * age, vy0 * age + halfG));
        float dist2 = dot(dp, dp);
        float radius = mix(mix(0.85, 1.45, pr.x), 0.35, tNorm);
        float dotCore = smoothstep(radius, radius * 0.12, sqrt(dist2));
        float dotHalo = 0.28 * exp(-dist2 / max(0.3, radius * radius * 2.2));
        accum += (dotCore + dotHalo) * fade;
    }

    return clamp(accum, 0.0, 1.0);
}

// 胶囊顶缘凝结的微湿光泽与晶莹水珠
float wetRimLayer(vec2 relPanel, vec2 halfPanel, float dCapsule, float insideCapsule)
{
    if (insideCapsule <= 0.001 || relPanel.y > halfPanel.y * 0.42)
        return 0.0;

    float edgeDepth = max(0.0, -dCapsule);
    float upperWeight = smoothstep(halfPanel.y * 0.34, -halfPanel.y * 0.72, relPanel.y);

    float glossBand = (1.0 - smoothstep(0.0, 5.5, edgeDepth)) * 0.22;
    float crispRim = (1.0 - smoothstep(0.0, 1.5, edgeDepth)) * 0.34;

    float bead = 0.0;
    if (edgeDepth < 9.0) {
        vec2 beadGrid = vec2(relPanel.x * 0.085, edgeDepth * 0.28 - ubuf.time * 0.06);
        vec2 bc = floor(beadGrid);
        vec2 bf = fract(beadGrid);
        if (hash12(bc + vec2(11.3, 4.7)) < 0.36) {
            vec2 br = hash22(bc + vec2(3.1, 8.9));
            vec2 bPos = 0.2 + 0.6 * br;
            float bd = length((bf - bPos) * vec2(1.0, 0.85));
            float beadRadius = mix(0.10, 0.20, br.x);
            float spec = smoothstep(beadRadius, beadRadius * 0.15, length(bf - (bPos - vec2(0.04, 0.05))));
            bead = smoothstep(beadRadius, beadRadius * 0.2, bd) * 0.30 + spec * 0.35;
        }
    }

    return clamp((glossBand + crispRim + bead) * upperWeight * insideCapsule, 0.0, 0.65);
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

    float rainAccum = 0.0;
    if (pixel.y <= ubuf.snowHeight + 24.0) {
        float farRain  = rainLayer(pixel, vec2(26.0, 46.0), 250.0, 15.0, 0.52, 0.34, 1.1) * 0.34;
        float midRain  = rainLayer(pixel, vec2(38.0, 64.0), 355.0, 23.0, 0.78, 0.30, 2.7) * 0.56;
        float nearRain = rainLayer(pixel, vec2(58.0, 88.0), 460.0, 30.0, 1.02, 0.22, 4.3) * 0.76;
        rainAccum = clamp((farRain + midRain + nearRain) * topFade * sideFade * settleFade, 0.0, 1.0);
    }
    rainAccum = clamp(rainAccum + rainSplashLayer(pixel, panelCenter, halfPanel), 0.0, 1.0);

    float wetAlpha = wetRimLayer(relPanel, halfPanel, dCapsule, insideCapsule);
    vec4 rainPremul = vec4(vec3(0.82, 0.91, 1.0) * rainAccum, rainAccum);
    vec4 wetPremul = vec4(vec3(0.78, 0.89, 1.0) * wetAlpha, wetAlpha);
    fragColor = (rainPremul + wetPremul * (1.0 - rainPremul.a)) * ubuf.qt_Opacity;
}
