#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 panelSize;
    float shadowPadding;
} ubuf;

float capsuleDistance(vec2 point, vec2 halfSize)
{
    float radius = min(halfSize.x, halfSize.y);
    vec2 corner = abs(point) - halfSize + radius;
    return length(max(corner, vec2(0.0))) + min(max(corner.x, corner.y), 0.0) - radius;
}

void main()
{
    vec2 point = (qt_TexCoord0 - 0.5) * (ubuf.panelSize + 2.0 * ubuf.shadowPadding);
    vec2 halfSize = ubuf.panelSize * 0.5;
    float panelDistance = capsuleDistance(point, halfSize);
    // 用屏幕空间导数做抗锯齿，避免大圆角/高 DPI 下外侧出现一圈硬边锯齿。
    float edgeAA = max(1.0, fwidth(panelDistance) * 1.5);
    float outside = smoothstep(-edgeAA, edgeAA, panelDistance);
    float shadowDistance = capsuleDistance(point - vec2(0.0, 3.0), halfSize);
    float shadow = 0.28 * (1.0 - smoothstep(-4.0, 10.0, shadowDistance));
    fragColor = vec4(0.0, 0.0, 0.0, shadow * outside * ubuf.qt_Opacity);
}
