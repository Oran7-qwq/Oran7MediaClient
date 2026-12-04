#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 tintColor;
    float tintEnabled;
    float cornerRadius;
    vec2 targetSize;
    vec2 cropScale;
} ubuf;
layout(binding = 1) uniform sampler2D source;

void main()
{
    vec2 uv = (qt_TexCoord0 - 0.5) * ubuf.cropScale + 0.5;
    vec4 pixel = texture(source, uv);
    vec4 color = mix(pixel, ubuf.tintColor * pixel.a, ubuf.tintEnabled);
    vec2 q = abs((qt_TexCoord0 - 0.5) * ubuf.targetSize)
        - ubuf.targetSize * 0.5 + ubuf.cornerRadius;
    float distance = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - ubuf.cornerRadius;
    float aa = max(fwidth(distance), 0.001);
    float coverage = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, distance);
    fragColor = color * (coverage * ubuf.qt_Opacity);
}
