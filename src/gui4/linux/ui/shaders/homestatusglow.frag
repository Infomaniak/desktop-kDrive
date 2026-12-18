// Infomaniak kDrive - Desktop
// Copyright (C) 2023-2026 Infomaniak Network SA
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <http://www.gnu.org/licenses/>.

// Background of the Home status panel with its accent glow: an elliptical gradient clipped to a rounded rectangle.
// The gradient is computed in floating point and dithered: across a large panel, its few 8-bit color steps would
// otherwise show as bands. The shader paints the background too, so that the result is opaque: blending with the
// panel would quantize the gradient again.

#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 backgroundColor;
    vec4 glowColor;
    vec2 itemSize;
    vec2 glowCenter;
    vec2 glowRadius;
    float cornerRadius;
    float intensity;
};

// Per-pixel white noise in [0, 1).
float hash(vec2 pixel) {
    vec3 p = fract(vec3(pixel.xyx) * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

// Triangular noise in (-1, 1): the sum of two uniform noises hides the 8-bit steps entirely.
float ditherNoise(vec2 pixel) {
    return hash(pixel) + hash(pixel + vec2(57.0, 113.0)) - 1.0;
}

// Signed distance to the rounded rectangle that fills the item, negative inside.
float roundedRectDistance(vec2 point) {
    vec2 halfSize = itemSize * 0.5;
    vec2 corner = abs(point - halfSize) - (halfSize - vec2(cornerRadius));
    return length(max(corner, 0.0)) + min(max(corner.x, corner.y), 0.0) - cornerRadius;
}

void main() {
    vec2 point = qt_TexCoord0 * itemSize;
    float distanceToCenter = length((point - glowCenter) / glowRadius);
    float coverage = clamp(0.5 - roundedRectDistance(point), 0.0, 1.0);
    float glow = clamp(1.0 - distanceToCenter, 0.0, 1.0);
    vec3 color = mix(backgroundColor.rgb, glowColor.rgb, intensity * glow);

    // The noise shifts the color by less than one 8-bit step, inside the glow only. Premultiplied output.
    color += vec3(ditherNoise(gl_FragCoord.xy) / 255.0) * step(distanceToCenter, 1.0);
    fragColor = vec4(color, 1.0) * coverage * qt_Opacity;
}
