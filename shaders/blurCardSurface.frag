#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 cardSize;
    float cornerRadius;
    float borderWidth;
    vec4 tintColor;
    vec4 borderColor;
    float showTopHighlight;
} ubuf;

layout(binding = 1) uniform sampler2D blurTexture;

float roundedBoxDistance(vec2 p, vec2 halfSize, float radius)
{
    float r = clamp(radius, 0.0, min(halfSize.x, halfSize.y));
    vec2 q = abs(p) - halfSize + vec2(r);
    return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;
}

void main()
{
    vec2 halfSize = ubuf.cardSize * 0.5;
    vec2 p = (qt_TexCoord0 - 0.5) * ubuf.cardSize;
    float d = roundedBoxDistance(p, halfSize, ubuf.cornerRadius);
    // 屏幕空间欧氏梯度对应 1 个物理像素的逻辑距离；线性覆盖度兼顾直边锐利与大圆弧均匀抗锯齿。
    float pixelWidth = max(length(vec2(dFdx(d), dFdy(d))), 0.001);

    float outerAlpha = clamp(0.5 - d / pixelWidth, 0.0, 1.0);
    if (outerAlpha <= 0.0001) {
        fragColor = vec4(0.0);
        return;
    }

    // 模糊纹理已为预乘 RGBA，Qt ShaderEffect 的 color uniform 同样已预乘 alpha。
    vec4 surface = texture(blurTexture, qt_TexCoord0);
    surface = ubuf.tintColor + surface * (1.0 - ubuf.tintColor.a);

    if (ubuf.borderWidth > 0.0 && ubuf.borderColor.a > 0.0) {
        float innerMask = clamp(0.5 + (d + ubuf.borderWidth) / pixelWidth, 0.0, 1.0);
        vec4 borderPremul = ubuf.borderColor * innerMask;
        surface = borderPremul + surface * (1.0 - borderPremul.a);
    }

    if (ubuf.showTopHighlight > 0.5) {
        float topY = qt_TexCoord0.y * ubuf.cardSize.y;
        float topMask = clamp(0.5 + (1.0 - topY) / pixelWidth, 0.0, 1.0);
        float hiAlpha = (34.0 / 255.0) * 0.5 * topMask;
        vec4 hiPremul = vec4(vec3(hiAlpha), hiAlpha);
        surface = hiPremul + surface * (1.0 - hiPremul.a);
    }

    fragColor = surface * (outerAlpha * ubuf.qt_Opacity);
}
