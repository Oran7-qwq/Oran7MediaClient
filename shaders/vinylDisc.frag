#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 discSize;
    float bezelWidth;
    float shadowPadding;
    float innerRadiusRatio;
    float classicMix;
    float discOpacity;
    float discRotation;
} ubuf;

layout(binding = 1) uniform sampler2D blurTexture;

void main()
{
    vec2 totalSize = ubuf.discSize + vec2(2.0 * ubuf.shadowPadding);
    vec2 centered = (qt_TexCoord0 - 0.5) * totalSize;
    float bezelRadius = min(ubuf.discSize.x, ubuf.discSize.y) * 0.5;
    float vinylRadius = max(1.0, bezelRadius - ubuf.bezelWidth);
    float dist = length(centered);
    float pixelWidth = max(length(vec2(dFdx(dist), dFdy(dist))), 0.001);

    // 1. 最底层边缘柔和投影（仅落在玻璃底座外侧，底部略偏下，盘面内部不垫黑底）
    float bezelAlpha = clamp(0.5 + (bezelRadius - dist) / pixelWidth, 0.0, 1.0);
    float shadowDist = length(centered - vec2(0.0, 6.0)) - bezelRadius;
    float shadowAlpha = 0.34 * (1.0 - smoothstep(-2.0, max(1.0, ubuf.shadowPadding), shadowDist));
    vec4 outsideShadow = vec4(0.0, 0.0, 0.0, shadowAlpha * (1.0 - bezelAlpha));

    if (bezelAlpha <= 0.0001) {
        fragColor = outsideShadow * ubuf.qt_Opacity;
        return;
    }

    vec2 discUv = clamp(centered / max(ubuf.discSize, vec2(1.0)) + 0.5, vec2(0.0), vec2(1.0));
    vec4 blurredBg = texture(blurTexture, discUv);

    // 2. 克制的半透明玻璃圆盘外圈底座（参考概念图：通透轻盈、柔和暗化背景并带极细淡白边）
    vec3 bezelRgb = mix(blurredBg.rgb * 0.82, vec3(0.85, 0.90, 0.98), 0.09);
    float innerCrease = 1.0 - smoothstep(0.0, 4.5, max(0.0, dist - vinylRadius));
    bezelRgb *= (1.0 - 0.24 * innerCrease);
    float bezelSurfaceAlpha = 0.44;
    vec4 bezelSurface = vec4(bezelRgb * bezelSurfaceAlpha, bezelSurfaceAlpha);
    float bezelRimMask = clamp(0.5 + (dist - (bezelRadius - 1.0)) / pixelWidth, 0.0, 1.0);
    float bezelRimAlpha = 0.16 * bezelRimMask;
    vec4 bezelRimPremul = vec4(vec3(bezelRimAlpha), bezelRimAlpha);
    bezelSurface = bezelRimPremul + bezelSurface * (1.0 - bezelRimPremul.a);

    // 3. 黑胶唱片本体（位于玻璃底座之上，半径 = vinylRadius）
    float vinylAlpha = clamp(0.5 + (vinylRadius - dist) / pixelWidth, 0.0, 1.0);
    vec4 surface = bezelSurface;

    if (vinylAlpha > 0.0001) {
        float normR = dist / vinylRadius;
        float innerR = ubuf.innerRadiusRatio;
        float angle = atan(centered.y, centered.x);
        float rotAngle = angle - ubuf.discRotation;

        float grooveZone = smoothstep(innerR, innerR + 0.03, normR) * (1.0 - smoothstep(0.955, 0.992, normR));
        float fineGroove = 0.5 + 0.5 * sin(dist * 2.55);
        float microGroove = 0.5 + 0.5 * sin(dist * 5.6 + 0.25 * sin(rotAngle * 2.0));
        float trackBand = 0.5 + 0.5 * sin(normR * 22.0);
        float grooveLine = (fineGroove * 0.62 + microGroove * 0.25 + trackBand * 0.13) * grooveZone;

        float diagA = pow(max(0.0, cos(angle + 0.72)), 4.0);
        float diagB = pow(max(0.0, cos(angle + 0.72 - 3.14159265)), 5.0);
        float sheen = (diagA * 0.8 + diagB * 0.5) * grooveZone;

        float frostStrength = clamp(ubuf.discOpacity, 0.15, 1.0);

        // 透明亚克力黑胶：模糊壁纸 + 极淡灰白磨砂底色 + 半透明白色细纹 + 斜向反光
        vec3 acrylicRgb = blurredBg.rgb;
        acrylicRgb = mix(acrylicRgb, vec3(0.95, 0.97, 1.0), 0.11 * (0.55 + 0.8 * frostStrength));
        acrylicRgb = mix(acrylicRgb, vec3(1.0), 0.15 * grooveLine * (0.65 + 0.55 * frostStrength));
        acrylicRgb = mix(acrylicRgb, vec3(1.0), 0.20 * sheen * (0.6 + 0.6 * frostStrength));
        float acrylicA = clamp(0.32 + 0.66 * frostStrength, 0.24, 0.96);

        // 经典深色黑胶：深炭黑盘面 + 细腻暗银沟槽 + 克制斜向反光（贴合概念图质感）
        vec3 classicRgb = vec3(0.042, 0.046, 0.060);
        classicRgb = mix(classicRgb, vec3(0.75, 0.80, 0.90), 0.085 * grooveLine);
        classicRgb = mix(classicRgb, vec3(0.95, 0.97, 1.0), 0.15 * sheen);
        float classicA = clamp(0.36 + 0.62 * frostStrength, 0.30, 0.98);

        vec3 vinylRgb = mix(acrylicRgb, classicRgb, ubuf.classicMix);
        float vinylA = mix(acrylicA, classicA, ubuf.classicMix);
        vec4 vinylSurface = vec4(vinylRgb * vinylA, vinylA);

        // 黑胶外缘 1px 细腻描边
        float vinylRimMask = clamp(0.5 + (dist - (vinylRadius - 1.0)) / pixelWidth, 0.0, 1.0);
        float vinylRimAlpha = mix(0.32, 0.14, ubuf.classicMix) * vinylRimMask;
        vec4 vinylRimPremul = vec4(vec3(vinylRimAlpha), vinylRimAlpha);
        vinylSurface = vinylRimPremul + vinylSurface * (1.0 - vinylRimPremul.a);

        vec4 vinylLayer = vinylSurface * vinylAlpha;
        surface = vinylLayer + bezelSurface * (1.0 - vinylLayer.a);
    }

    vec4 discOut = surface * bezelAlpha;
    vec4 combined = discOut + outsideShadow * (1.0 - discOut.a);
    fragColor = combined * ubuf.qt_Opacity;
}
