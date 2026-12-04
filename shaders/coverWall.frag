#version 440
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 targetSize;
    float cornerRadius;
    float metadataShade;
    vec2 cropScale;
    float dimming;
    float shadowExtent;
    float shadowStrength;
    vec4 topTint;
    float artworkOpacity;
    vec4 qt_SubRect_source;
    vec4 backdrop;
    vec4 backdropBorder;
} ubuf;
layout(binding = 1) uniform sampler2D source;

float boxDistance(vec2 q)
{
    return length(max(q, vec2(0))) + min(max(q.x, q.y), 0.0) - ubuf.cornerRadius;
}

void main()
{
    vec2 local = qt_TexCoord0 * ubuf.targetSize;
    vec2 cardUv = qt_TexCoord0;
    if (ubuf.shadowExtent > 0.0) {
        local += (qt_TexCoord0 * 2.0 - 1.0) * ubuf.shadowExtent;
        cardUv = local / ubuf.targetSize;
    }
    vec2 uv = (cardUv - 0.5) * ubuf.cropScale + 0.5;
    // 直接采样 Qt 图集子矩形，外阴影区域的 UV 也限制在当前封面内。
    vec2 sampleUv = ubuf.qt_SubRect_source.xy + clamp(uv, vec2(0), vec2(1)) * ubuf.qt_SubRect_source.zw;
    vec4 pixel = texture(source, sampleUv);
    vec2 q = abs(local - ubuf.targetSize * 0.5) - ubuf.targetSize * 0.5 + ubuf.cornerRadius;
    // 静止矩形已经由四边形裁剪，内部距离取最近边即可。
    float distance = max(q.x, q.y);
    float coverage = 1.0;
    if (ubuf.cornerRadius > 0.0 || ubuf.shadowExtent > 0.0) {
        distance = boxDistance(q);
        float aa = max(fwidth(distance), 0.001);
        coverage = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, distance);
    }
    // 常态压低整张封面的亮度，悬停时通过同一个 uniform 平滑减淡遮罩。
    float inset = 0.30 * exp(-max(0.0, -distance) / 14.0);
    float caption = ubuf.metadataShade * 0.76 * smoothstep(0.36, 1.0, cardUv.y);
    pixel.rgb *= (1.0 - inset) * (1.0 - caption) * (1.0 - clamp(ubuf.dimming, 0.0, 1.0));
    pixel *= ubuf.artworkOpacity;
    vec4 tint = ubuf.topTint * clamp(1.0 - cardUv.y / 0.58, 0.0, 1.0);
    pixel = tint + pixel * (1.0 - tint.a);
    pixel *= coverage;
    // 常态矩形的底色与边框和封面一起合成，淡入及透明图片仍会透出底色。
    if (ubuf.backdrop.a > 0.0) {
        vec4 backing = distance > -1.0 ? ubuf.backdropBorder : ubuf.backdrop;
        pixel += backing * (1.0 - pixel.a);
    }
    // 解析距离场外阴影，不创建离屏层、DropShadow 或整卡模糊纹理。
    float shadow = 0.0;
    if (ubuf.shadowStrength > 0.001 && pixel.a < 1.0) {
        vec2 sq = abs(local - vec2(0.0, 3.0) - ubuf.targetSize * 0.5) - ubuf.targetSize * 0.5 + ubuf.cornerRadius;
        float sd = max(boxDistance(sq), 0.0) / 7.0;
        shadow = ubuf.shadowStrength * exp(-sd * sd * 0.5);
    }
    fragColor = (pixel + vec4(0.0, 0.0, 0.0, shadow * (1.0 - pixel.a))) * ubuf.qt_Opacity;
}
