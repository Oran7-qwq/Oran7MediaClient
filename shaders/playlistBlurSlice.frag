#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 sampleRegion;
    vec2 targetSize;
    float cornerRadius;
} ubuf;

layout(binding = 1) uniform sampler2D source;

void main()
{
    vec2 uv = ubuf.sampleRegion.xy + qt_TexCoord0 * ubuf.sampleRegion.zw;
    float coverage = 1.0;
    if (ubuf.cornerRadius > 0.0) {
        vec2 corner = abs((qt_TexCoord0 - 0.5) * ubuf.targetSize)
            - ubuf.targetSize * 0.5 + ubuf.cornerRadius;
        float distanceToEdge = length(max(corner, vec2(0.0)))
            + min(max(corner.x, corner.y), 0.0) - ubuf.cornerRadius;
        coverage = 1.0 - smoothstep(-0.5, 0.5, distanceToEdge);
    }
    fragColor = texture(source, uv) * (coverage * ubuf.qt_Opacity);
}
