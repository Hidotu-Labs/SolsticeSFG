/*
 * SolsticeSFG - GLSL shaders for the OpenGL command stream renderer
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef SOL_GPU_GL_SHADERS_H
#define SOL_GPU_GL_SHADERS_H

#if defined(__ANDROID__) && !defined(SOL_USE_GLES3)
    #define SOL_USE_GLES3 1
#endif

#ifdef SOL_USE_GLES3
static const char *const sol__gl_shader_header = "#version 300 es\n"
                                                 "precision highp float;\n"
                                                 "precision highp int;\n"
                                                 "precision highp sampler2D;\n";
#else
static const char *const sol__gl_shader_header = "#version 330 core\n";
#endif

static const char *const sol__gl_vertex =
    "layout(location=0) in vec4 a_rect;\n"
    "layout(location=1) in vec4 a_shape;\n"
    "layout(location=2) in vec4 a_radii;\n"
    "layout(location=3) in vec4 a_params;\n"
    "layout(location=4) in vec4 a_source;\n"
    "layout(location=5) in uvec4 a_colors;\n"
    "layout(location=6) in uint a_kind;\n"
    "uniform vec2 u_size;\n"
    "out vec2 pixel, uv;\n"
    "flat out vec4 shape, radii, params, source;\n"
    "flat out uvec4 colors;\n"
    "flat out uint kind;\n"
    "void main() {\n"
    "    uv = vec2(gl_VertexID & 1, gl_VertexID >> 1);\n"
    "    pixel = a_rect.xy + uv * a_rect.zw;\n"
    "    gl_Position = vec4(pixel / u_size * vec2(2,-2) + vec2(-1,1), 0, 1);\n"
    "    shape = a_shape; radii = a_radii; params = a_params; source = a_source;\n"
    "    colors = a_colors; kind = a_kind;\n"
    "}\n";

static const char *const sol__gl_fragment_common =
    "uniform vec2 u_size;\n"
    "uniform sampler2D u_image, u_background;\n"
    "uniform int u_blend;\n"
    "in vec2 pixel, uv;\n"
    "flat in vec4 shape, radii, params, source;\n"
    "flat in uvec4 colors;\n"
    "flat in uint kind;\n"
    "out vec4 color;\n"
    "vec4 argb(uint c) {\n"
    "    return vec4((uvec4(c) >> uvec4(16,8,0,24)) & 255u) / 255.0;\n"
    "}\n"
    "float coverage(float d) { return clamp(0.5 - d, 0.0, 1.0); }\n"
    "float rounded_distance() {\n"
    "    vec2 half_size = shape.zw * 0.5;\n"
    "    vec2 p = pixel - shape.xy - half_size;\n"
    "    vec2 r = p.x > 0.0 ? radii.yz : radii.xw;\n"
    "    float radius = clamp(p.y > 0.0 ? r.y : r.x, 0.0, min(half_size.x, half_size.y));\n"
    "    vec2 q = abs(p) - half_size + radius;\n"
    "    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;\n"
    "}\n"
    "vec4 blur(vec2 step_uv) {\n"
    "    vec2 p = gl_FragCoord.xy / u_size;\n"
    "    return texture(u_image, p) * 0.22\n"
    "        + (texture(u_image, p + step_uv) + texture(u_image, p - step_uv)) * 0.19\n"
    "        + (texture(u_image, p + 2.5 * step_uv) + texture(u_image, p - 2.5 * step_uv)) * 0.13\n"
    "        + (texture(u_image, p + 4.0 * step_uv) + texture(u_image, p - 4.0 * step_uv)) * "
    "0.07;\n"
    "}\n"
    "vec4 blend_image(vec4 s) {\n"
    "    if (u_blend < 2) return s;\n"
    "    vec4 d = texelFetch(u_background, ivec2(gl_FragCoord.xy), 0);\n"
    "    float a = s.a + d.a * (1.0 - s.a);\n"
    "    if (u_blend == 2) return vec4(s.rgb * s.a * d.a, s.a * d.a);\n"
    "    if (u_blend == 3) return vec4(s.rgb, s.a * (1.0 - d.a));\n"
    "    if (u_blend == 4) return vec4(mix(d.rgb, s.rgb, s.a), d.a);\n"
    "    if (u_blend == 5) return vec4(mix(s.rgb, d.rgb, d.a), d.a + s.a * (1.0 - d.a));\n"
    "    if (u_blend == 6) return d + vec4(s.rgb * s.a, s.a);\n"
    "    vec3 c = s.rgb * d.rgb;\n"
    "    if (u_blend == 8) c = 1.0 - (1.0 - s.rgb) * (1.0 - d.rgb);\n"
    "    if (u_blend == 9) c = mix(2.0*c, 1.0 - 2.0*(1.0 - s.rgb)*(1.0 - d.rgb),\n"
    "                              greaterThanEqual(d.rgb, vec3(0.5)));\n"
    "    return vec4(mix(d.rgb, c, s.a), a);\n"
    "}\n";

static const char *const sol__gl_fragment_image =
    "vec4 premultiplied_texel(ivec2 p) {\n"
    "    vec4 c = texelFetch(u_image, p, 0);\n"
    "    return vec4(c.rgb * c.a, c.a);\n"
    "}\n"
    "vec4 sample_sprite(vec2 p, vec2 size) {\n"
    "    if (params.x == 0.0) return texture(u_image, p / size);\n"
    "    vec2 base = p - 0.5;\n"
    "    ivec2 first = ivec2(floor(base));\n"
    "    ivec2 last = min(first + 1, ivec2(min(source.zw, size)) - 1);\n"
    "    vec2 f = fract(base);\n"
    "    vec4 top = mix(premultiplied_texel(first), premultiplied_texel(ivec2(last.x, first.y)), "
    "f.x);\n"
    "    vec4 bottom = mix(premultiplied_texel(ivec2(first.x, last.y)), premultiplied_texel(last), "
    "f.x);\n"
    "    vec4 c = mix(top, bottom, f.y);\n"
    "    if (c.a > 0.0) c.rgb /= c.a;\n"
    "    return c;\n"
    "}\n";

/* Draw kinds follow sol_cmd_kind_t. A NOP instance is used for the horizontal blur pass. */
static const char *const sol__gl_fragment_draw =
    "void main() {\n"
    "    color = argb(colors.x);\n"
    "    switch (kind) {\n"
    "    case 0u: color = blur(vec2(params.x / (4.0 * u_size.x), 0.0)); break;\n"
    "    case 4u: color.a *= coverage(rounded_distance()); break;\n"
    "    case 5u: {\n"
    "        float d = rounded_distance();\n"
    "        color.a *= coverage(d) * coverage(-d - params.x);\n"
    "        break;\n"
    "    }\n"
    "    case 6u: {\n"
    "        float d = length(pixel - params.yz) - params.x;\n"
    "        if (params.w > 0.0) d = abs(d) - params.w * 0.5;\n"
    "        color.a *= coverage(d);\n"
    "        break;\n"
    "    }\n"
    "    case 7u: {\n"
    "        vec2 a = source.xy, v = source.zw - a;\n"
    "        float t = clamp(dot(pixel-a,v) / max(dot(v,v), 1e-6), 0.0, 1.0);\n"
    "        color.a *= coverage(length(pixel-a-v*t) - max(params.x * 0.5, 0.5));\n"
    "        break;\n"
    "    }\n"
    "    case 8u: {\n"
    "        vec2 t = clamp((uv * shape.zw - 0.5) / max(shape.zw - 1.0, 1.0), 0.0, 1.0);\n"
    "        color = mix(mix(color, argb(colors.y), t.x),\n"
    "                    mix(argb(colors.w), argb(colors.z), t.x), t.y);\n"
    "        break;\n"
    "    }\n"
    "    case 9u: {\n"
    "        float r = max(params.x, 0.5);\n"
    "        color.a *= 1.0 - smoothstep(-r, r, rounded_distance());\n"
    "        break;\n"
    "    }\n"
    "    case 10u:\n"
    "        color = blur(vec2(0.0, params.x / (4.0 * u_size.y)));\n"
    "        color.a = coverage(rounded_distance());\n"
    "        break;\n"
    "    case 11u:\n"
    "    case 12u: {\n"
    "        vec2 p = mix(source.xy, source.zw, uv);\n"
    "        vec2 size = vec2(textureSize(u_image, 0));\n"
    "        if (any(lessThan(p, vec2(0))) || any(greaterThanEqual(p, size))) discard;\n"
    "        p = clamp(p, max(source.xy, vec2(0)) + 0.5, min(source.zw, size) - 0.5);\n"
    "        if (kind == 11u) color = blend_image(color * sample_sprite(p, size));\n"
    "        else color.a *= texture(u_image, p / size).r;\n"
    "        break;\n"
    "    }\n"
    "    }\n"
    "}\n";

#endif
