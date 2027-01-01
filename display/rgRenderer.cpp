#include "rgRenderer.h"

#include "util/sokol_imgui.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>

namespace w2sdl
{

namespace
{

struct VsParams
{
  float u_mvp[16];
};

struct VsThickLineParams
{
  float u_mvp[16];
  float u_line_params[4]; // viewportW, viewportH, lineWidthPx, 0
};

struct FsTintParams
{
  float u_tint[4];
};

struct VsStarParams
{
  float u_mvp[16];
  float u_params[4]; // viewportW, viewportH, timeSec, sizeScale
};

struct VsAtmoParams
{
  float u_mvp[16];
  float u_eye[4]; // eye.x, eye.y, eye.z, intensity
};

struct VsSatParams
{
  float u_mvp[16];
  float u_model[16];
  float u_sun_dir[4];
};

struct FsOrbitParams
{
  float u_color[4]; // r, g, b, alpha
  float u_phase[4]; // satPhase, trailLen, dashCount, 0
};

struct VsIsoParams
{
  float u_mvp[16];
};

struct FsIsoParams
{
  float u_color[4];
  float u_eye_pos[4]; // eye.x, eye.y, eye.z, fresnelBoost
  float u_up_dir[4];  // xyz = custom up vector when w > 0.5, else spherical normalize(v_pos)
};

struct QuadCorner
{
  float a;
  float b;
};

#ifdef __EMSCRIPTEN__

const char* kTexVS = R"(#version 300 es
precision highp float;
uniform mat4 u_mvp;
layout(location=0) in vec3 a_pos;
layout(location=1) in vec2 a_uv;
out vec2 v_uv;
void main() {
  v_uv = a_uv;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kTexFS = R"(#version 300 es
precision highp float;
precision highp sampler2D;
uniform sampler2D u_tex;
uniform vec4 u_tint;
in vec2 v_uv;
out vec4 frag_color;
void main() {
  vec4 c = texture(u_tex, v_uv) * u_tint;
  if (c.a < 0.01) discard;
  frag_color = c;
}
)";

const char* kLineVS = R"(#version 300 es
precision highp float;
uniform mat4 u_mvp;
layout(location=0) in vec3 a_pos;
void main() {
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kLineFS = R"(#version 300 es
precision highp float;
uniform vec4 u_tint;
out vec4 frag_color;
void main() {
  frag_color = u_tint;
}
)";

const char* kThickLineVS = R"(#version 300 es
precision highp float;
uniform mat4 u_mvp;
uniform vec4 u_line_params;
layout(location=0) in vec3 a_p0;
layout(location=1) in vec3 a_p1;
layout(location=2) in float a_side;
layout(location=3) in float a_end;
void main() {
  vec4 c0 = u_mvp * vec4(a_p0, 1.0);
  vec4 c1 = u_mvp * vec4(a_p1, 1.0);
  if (c0.w < 1e-4 && c1.w < 1e-4) {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    return;
  }
  if (c0.w < 1e-4) {
    float t = (1e-4 - c0.w) / max(c1.w - c0.w, 1e-6);
    c0 = mix(c0, c1, clamp(t, 0.0, 1.0));
  } else if (c1.w < 1e-4) {
    float t = (1e-4 - c1.w) / max(c0.w - c1.w, 1e-6);
    c1 = mix(c1, c0, clamp(t, 0.0, 1.0));
  }
  vec2 vp = max(u_line_params.xy, vec2(1.0));
  vec2 s0 = (c0.xy / c0.w) * (vp * 0.5);
  vec2 s1 = (c1.xy / c1.w) * (vp * 0.5);
  vec2 dir = s1 - s0;
  float len = length(dir);
  vec2 normal = (len > 1e-4) ? vec2(-dir.y, dir.x) / len : vec2(0.0, 1.0);
  vec4 c = mix(c0, c1, a_end);
  c.xy += normal * a_side * (u_line_params.z * 0.5) * (2.0 / vp) * c.w;
  gl_Position = c;
}
)";

const char* kMapPointVS = R"(#version 300 es
precision highp float;
uniform mat4 u_mvp;
uniform vec4 u_point_params;
layout(location=0) in vec2 a_corner;
layout(location=1) in vec3 a_pos;
out vec2 v_uv;
void main() {
  vec4 clip = u_mvp * vec4(a_pos, 1.0);
  if (clip.w <= 1e-4) {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    v_uv = vec2(0.0);
    return;
  }
  vec2 vp = max(u_point_params.xy, vec2(1.0));
  clip.xy += a_corner * u_point_params.z * (2.0 / vp) * clip.w;
  v_uv = a_corner;
  gl_Position = clip;
}
)";

const char* kMapPointFS = R"(#version 300 es
precision highp float;
uniform vec4 u_tint;
in vec2 v_uv;
out vec4 frag_color;
void main() {
  float r2 = dot(v_uv, v_uv);
  if (r2 > 1.0) discard;
  if (r2 > 0.48) {
    frag_color = vec4(0.0, 0.0, 0.0, u_tint.a * 0.92);
  } else {
    frag_color = u_tint;
  }
}
)";

const char* kStippleVS = R"(#version 300 es
precision highp float;
uniform mat4 u_mvp;
layout(location=0) in vec3 a_pos;
layout(location=1) in float a_dist;
out float v_dist;
void main() {
  v_dist = a_dist;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kStippleFS = R"(#version 300 es
precision highp float;
uniform vec4 u_stipple;
in float v_dist;
out vec4 frag_color;
void main() {
  float period = max(u_stipple.y, 2.0);
  float phase = mod(v_dist + u_stipple.x, period);
  float alpha = clamp(u_stipple.z, 0.0, 1.0);
  if (phase < period * 0.5) {
    frag_color = vec4(1.0, 1.0, 1.0, alpha);
  } else {
    frag_color = vec4(0.0, 0.0, 1.0, alpha);
  }
}
)";

const char* kStarVS = R"(#version 300 es
precision highp float;
uniform mat4 u_mvp;
uniform vec4 u_params;
layout(location=0) in vec3 a_pos;
layout(location=1) in vec3 a_corner_size;
layout(location=2) in vec3 a_color;
layout(location=3) in vec2 a_twinkle;
out vec2 v_uv;
out vec3 v_color;
out vec2 v_meta;
void main() {
  vec4 clip = u_mvp * vec4(a_pos, 1.0);
  if (clip.w <= 1e-4) {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    v_uv = vec2(0.0);
    v_color = vec3(0.0);
    v_meta = vec2(0.0);
    return;
  }
  float radPx = a_corner_size.z * u_params.w;
  vec2 vp = max(u_params.xy, vec2(1.0));
  clip.xy += a_corner_size.xy * radPx * (2.0 / vp) * clip.w;
  gl_Position = clip;
  float tw = 1.0;
  if (a_twinkle.y > 0.0) {
    float s1 = sin(u_params.z * a_twinkle.y + a_twinkle.x);
    float s2 = cos(u_params.z * a_twinkle.y * 0.37 - a_twinkle.x);
    tw = clamp(0.55 + 0.45 * s1 * (0.85 + 0.15 * s2), 0.18, 1.0);
  }
  v_uv = a_corner_size.xy;
  v_color = a_color;
  v_meta = vec2(tw, radPx);
}
)";

const char* kStarFS = R"(#version 300 es
precision highp float;
uniform vec4 u_tint;
in vec2 v_uv;
in vec3 v_color;
in vec2 v_meta;
out vec4 frag_color;
void main() {
  float r2 = dot(v_uv, v_uv);
  if (r2 > 1.0) discard;
  float core = exp(-r2 * 6.5);
  float halo = 0.32 * exp(-r2 * 2.2);
  float glow = core + halo;
  if (v_meta.y >= 3.0) {
    float spikeX = exp(-abs(v_uv.x) * 11.0 - abs(v_uv.y) * 2.4);
    float spikeY = exp(-abs(v_uv.y) * 11.0 - abs(v_uv.x) * 2.4);
    glow += 0.42 * smoothstep(3.0, 6.0, v_meta.y) * (spikeX + spikeY);
  }
  float a = clamp(glow, 0.0, 1.0) * v_meta.x * u_tint.a;
  if (a < 0.01) discard;
  frag_color = vec4(v_color * u_tint.rgb, a);
}
)";

const char* kAtmoVS = R"(#version 300 es
precision highp float;
uniform mat4 u_mvp;
uniform vec4 u_eye;
layout(location=0) in vec3 a_pos;
out vec3 v_normal;
out vec3 v_view;
out float v_intensity;
void main() {
  v_normal = normalize(a_pos);
  v_view = normalize(u_eye.xyz - a_pos);
  v_intensity = u_eye.w;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kAtmoFS = R"(#version 300 es
precision highp float;
in vec3 v_normal;
in vec3 v_view;
in float v_intensity;
out vec4 frag_color;
void main() {
  float ndv = dot(normalize(v_normal), normalize(v_view));
  if (ndv <= 0.0) discard;
  float limb = smoothstep(0.0, 0.24, ndv) * pow(1.0 - ndv, 2.8);
  vec3 col = mix(vec3(0.20, 0.55, 1.0), vec3(0.55, 0.85, 1.0), smoothstep(0.18, 0.04, ndv));
  frag_color = vec4(col, clamp(limb * v_intensity, 0.0, 0.85));
}
)";

const char* kSatVS = R"(#version 300 es
precision highp float;
uniform mat4 u_mvp;
uniform mat4 u_model;
uniform vec4 u_sun_dir;
layout(location=0) in vec3 a_pos;
layout(location=1) in vec3 a_norm;
layout(location=2) in vec3 a_color;
out vec3 v_norm;
out vec3 v_up;
out vec3 v_color;
out vec3 v_sun;
void main() {
  v_norm = normalize((u_model * vec4(a_norm, 0.0)).xyz);
  vec3 wPos = (u_model * vec4(a_pos, 1.0)).xyz;
  v_up = normalize(wPos);
  v_color = a_color;
  v_sun = normalize(u_sun_dir.xyz);
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kSatFS = R"(#version 300 es
precision highp float;
in vec3 v_norm;
in vec3 v_up;
in vec3 v_color;
in vec3 v_sun;
out vec4 frag_color;
void main() {
  vec3 N = normalize(v_norm);
  float diff = max(dot(N, normalize(v_sun)), 0.0);
  float earthshine = max(dot(N, -normalize(v_up)), 0.0);
  vec3 col = v_color * (0.30 + 0.78 * diff) + vec3(0.10, 0.24, 0.42) * earthshine * 0.35;
  frag_color = vec4(col, 1.0);
}
)";

const char* kOrbitVS = R"(#version 300 es
precision highp float;
uniform mat4 u_mvp;
layout(location=0) in vec3 a_pos;
layout(location=1) in float a_dist;
out float v_angle;
void main() {
  v_angle = a_dist;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kOrbitFS = R"(#version 300 es
precision highp float;
uniform vec4 u_color;
uniform vec4 u_phase;
in float v_angle;
out vec4 frag_color;
void main() {
  float behind = fract(u_phase.x - v_angle);
  float trail = smoothstep(u_phase.y, 0.0, behind);
  float dash = step(0.45, fract(v_angle * u_phase.z));
  float alpha = max(trail * 0.90, dash * 0.16) * u_color.a;
  if (alpha < 0.01) discard;
  vec3 c = mix(u_color.rgb, vec3(1.0), trail * trail * 0.55);
  frag_color = vec4(c, alpha);
}
)";

const char* kIsoVS = R"(#version 300 es
precision highp float;
uniform mat4 u_mvp;
layout(location=0) in vec3 a_pos;
layout(location=1) in vec3 a_norm;
out vec3 v_pos;
out vec3 v_norm;
void main() {
  v_pos = a_pos;
  v_norm = a_norm;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kIsoFS = R"(#version 300 es
precision highp float;
uniform vec4 u_color;
uniform vec4 u_eye_pos;
uniform vec4 u_up_dir;
in vec3 v_pos;
in vec3 v_norm;
out vec4 frag_color;
void main() {
  vec3 N = normalize(v_norm);
  if (!gl_FrontFacing) N = -N;
  vec3 V = normalize(u_eye_pos.xyz - v_pos);
  vec3 U = (u_up_dir.w > 0.5) ? normalize(u_up_dir.xyz) : normalize(v_pos);
  vec3 L = normalize(V + 0.35 * U);
  float diff = max(dot(N, L), 0.0);
  float hemi = 0.5 + 0.5 * dot(N, U);
  vec3 H = normalize(L + V);
  float spec = pow(max(dot(N, H), 0.0), 24.0) * 0.26;
  vec3 col = u_color.rgb * (0.44 + 0.46 * diff + 0.22 * hemi) + vec3(spec);
  col = min(col, vec3(1.0));
  float ndv = clamp(abs(dot(N, V)), 0.0, 1.0);
  float fresnel = pow(1.0 - ndv, 2.0);
  float a = clamp(u_color.a + u_eye_pos.w * (1.0 - u_color.a) * fresnel, 0.0, 1.0);
  frag_color = vec4(col, a);
}
)";

#else

const char* kTexVS = R"(#version 330
uniform mat4 u_mvp;
layout(location=0) in vec3 a_pos;
layout(location=1) in vec2 a_uv;
out vec2 v_uv;
void main() {
  v_uv = a_uv;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kTexFS = R"(#version 330
uniform sampler2D u_tex;
uniform vec4 u_tint;
in vec2 v_uv;
out vec4 frag_color;
void main() {
  vec4 c = texture(u_tex, v_uv) * u_tint;
  if (c.a < 0.01) discard;
  frag_color = c;
}
)";

const char* kLineVS = R"(#version 330
uniform mat4 u_mvp;
layout(location=0) in vec3 a_pos;
void main() {
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kLineFS = R"(#version 330
uniform vec4 u_tint;
out vec4 frag_color;
void main() {
  frag_color = u_tint;
}
)";

const char* kThickLineVS = R"(#version 330
uniform mat4 u_mvp;
uniform vec4 u_line_params;
layout(location=0) in vec3 a_p0;
layout(location=1) in vec3 a_p1;
layout(location=2) in float a_side;
layout(location=3) in float a_end;
void main() {
  vec4 c0 = u_mvp * vec4(a_p0, 1.0);
  vec4 c1 = u_mvp * vec4(a_p1, 1.0);
  if (c0.w < 1e-4 && c1.w < 1e-4) {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    return;
  }
  if (c0.w < 1e-4) {
    float t = (1e-4 - c0.w) / max(c1.w - c0.w, 1e-6);
    c0 = mix(c0, c1, clamp(t, 0.0, 1.0));
  } else if (c1.w < 1e-4) {
    float t = (1e-4 - c1.w) / max(c0.w - c1.w, 1e-6);
    c1 = mix(c1, c0, clamp(t, 0.0, 1.0));
  }
  vec2 vp = max(u_line_params.xy, vec2(1.0));
  vec2 s0 = (c0.xy / c0.w) * (vp * 0.5);
  vec2 s1 = (c1.xy / c1.w) * (vp * 0.5);
  vec2 dir = s1 - s0;
  float len = length(dir);
  vec2 normal = (len > 1e-4) ? vec2(-dir.y, dir.x) / len : vec2(0.0, 1.0);
  vec4 c = mix(c0, c1, a_end);
  c.xy += normal * a_side * (u_line_params.z * 0.5) * (2.0 / vp) * c.w;
  gl_Position = c;
}
)";

const char* kMapPointVS = R"(#version 330
uniform mat4 u_mvp;
uniform vec4 u_point_params;
layout(location=0) in vec2 a_corner;
layout(location=1) in vec3 a_pos;
out vec2 v_uv;
void main() {
  vec4 clip = u_mvp * vec4(a_pos, 1.0);
  if (clip.w <= 1e-4) {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    v_uv = vec2(0.0);
    return;
  }
  vec2 vp = max(u_point_params.xy, vec2(1.0));
  clip.xy += a_corner * u_point_params.z * (2.0 / vp) * clip.w;
  v_uv = a_corner;
  gl_Position = clip;
}
)";

const char* kMapPointFS = R"(#version 330
uniform vec4 u_tint;
in vec2 v_uv;
out vec4 frag_color;
void main() {
  float r2 = dot(v_uv, v_uv);
  if (r2 > 1.0) discard;
  if (r2 > 0.48) {
    frag_color = vec4(0.0, 0.0, 0.0, u_tint.a * 0.92);
  } else {
    frag_color = u_tint;
  }
}
)";

const char* kStippleVS = R"(#version 330
uniform mat4 u_mvp;
layout(location=0) in vec3 a_pos;
layout(location=1) in float a_dist;
out float v_dist;
void main() {
  v_dist = a_dist;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kStippleFS = R"(#version 330
uniform vec4 u_stipple;
in float v_dist;
out vec4 frag_color;
void main() {
  float period = max(u_stipple.y, 2.0);
  float phase = mod(v_dist + u_stipple.x, period);
  float alpha = clamp(u_stipple.z, 0.0, 1.0);
  if (phase < period * 0.5) {
    frag_color = vec4(1.0, 1.0, 1.0, alpha);
  } else {
    frag_color = vec4(0.0, 0.0, 1.0, alpha);
  }
}
)";

const char* kStarVS = R"(#version 330
uniform mat4 u_mvp;
uniform vec4 u_params;
layout(location=0) in vec3 a_pos;
layout(location=1) in vec3 a_corner_size;
layout(location=2) in vec3 a_color;
layout(location=3) in vec2 a_twinkle;
out vec2 v_uv;
out vec3 v_color;
out vec2 v_meta;
void main() {
  vec4 clip = u_mvp * vec4(a_pos, 1.0);
  if (clip.w <= 1e-4) {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    v_uv = vec2(0.0);
    v_color = vec3(0.0);
    v_meta = vec2(0.0);
    return;
  }
  float radPx = a_corner_size.z * u_params.w;
  vec2 vp = max(u_params.xy, vec2(1.0));
  clip.xy += a_corner_size.xy * radPx * (2.0 / vp) * clip.w;
  gl_Position = clip;
  float tw = 1.0;
  if (a_twinkle.y > 0.0) {
    float s1 = sin(u_params.z * a_twinkle.y + a_twinkle.x);
    float s2 = cos(u_params.z * a_twinkle.y * 0.37 - a_twinkle.x);
    tw = clamp(0.55 + 0.45 * s1 * (0.85 + 0.15 * s2), 0.18, 1.0);
  }
  v_uv = a_corner_size.xy;
  v_color = a_color;
  v_meta = vec2(tw, radPx);
}
)";

const char* kStarFS = R"(#version 330
uniform vec4 u_tint;
in vec2 v_uv;
in vec3 v_color;
in vec2 v_meta;
out vec4 frag_color;
void main() {
  float r2 = dot(v_uv, v_uv);
  if (r2 > 1.0) discard;
  float core = exp(-r2 * 6.5);
  float halo = 0.32 * exp(-r2 * 2.2);
  float glow = core + halo;
  if (v_meta.y >= 3.0) {
    float spikeX = exp(-abs(v_uv.x) * 11.0 - abs(v_uv.y) * 2.4);
    float spikeY = exp(-abs(v_uv.y) * 11.0 - abs(v_uv.x) * 2.4);
    glow += 0.42 * smoothstep(3.0, 6.0, v_meta.y) * (spikeX + spikeY);
  }
  float a = clamp(glow, 0.0, 1.0) * v_meta.x * u_tint.a;
  if (a < 0.01) discard;
  frag_color = vec4(v_color * u_tint.rgb, a);
}
)";

const char* kAtmoVS = R"(#version 330
uniform mat4 u_mvp;
uniform vec4 u_eye;
layout(location=0) in vec3 a_pos;
out vec3 v_normal;
out vec3 v_view;
out float v_intensity;
void main() {
  v_normal = normalize(a_pos);
  v_view = normalize(u_eye.xyz - a_pos);
  v_intensity = u_eye.w;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kAtmoFS = R"(#version 330
in vec3 v_normal;
in vec3 v_view;
in float v_intensity;
out vec4 frag_color;
void main() {
  float ndv = dot(normalize(v_normal), normalize(v_view));
  if (ndv <= 0.0) discard;
  float limb = smoothstep(0.0, 0.24, ndv) * pow(1.0 - ndv, 2.8);
  vec3 col = mix(vec3(0.20, 0.55, 1.0), vec3(0.55, 0.85, 1.0), smoothstep(0.18, 0.04, ndv));
  frag_color = vec4(col, clamp(limb * v_intensity, 0.0, 0.85));
}
)";

const char* kSatVS = R"(#version 330
uniform mat4 u_mvp;
uniform mat4 u_model;
uniform vec4 u_sun_dir;
layout(location=0) in vec3 a_pos;
layout(location=1) in vec3 a_norm;
layout(location=2) in vec3 a_color;
out vec3 v_norm;
out vec3 v_up;
out vec3 v_color;
out vec3 v_sun;
void main() {
  v_norm = normalize((u_model * vec4(a_norm, 0.0)).xyz);
  vec3 wPos = (u_model * vec4(a_pos, 1.0)).xyz;
  v_up = normalize(wPos);
  v_color = a_color;
  v_sun = normalize(u_sun_dir.xyz);
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kSatFS = R"(#version 330
in vec3 v_norm;
in vec3 v_up;
in vec3 v_color;
in vec3 v_sun;
out vec4 frag_color;
void main() {
  vec3 N = normalize(v_norm);
  float diff = max(dot(N, normalize(v_sun)), 0.0);
  float earthshine = max(dot(N, -normalize(v_up)), 0.0);
  vec3 col = v_color * (0.30 + 0.78 * diff) + vec3(0.10, 0.24, 0.42) * earthshine * 0.35;
  frag_color = vec4(col, 1.0);
}
)";

const char* kIsoVS = R"(#version 330
uniform mat4 u_mvp;
layout(location=0) in vec3 a_pos;
layout(location=1) in vec3 a_norm;
out vec3 v_pos;
out vec3 v_norm;
void main() {
  v_pos = a_pos;
  v_norm = a_norm;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kIsoFS = R"(#version 330
uniform vec4 u_color;
uniform vec4 u_eye_pos;
uniform vec4 u_up_dir;
in vec3 v_pos;
in vec3 v_norm;
out vec4 frag_color;
void main() {
  vec3 N = normalize(v_norm);
  if (!gl_FrontFacing) N = -N;
  vec3 V = normalize(u_eye_pos.xyz - v_pos);
  vec3 U = (u_up_dir.w > 0.5) ? normalize(u_up_dir.xyz) : normalize(v_pos);
  vec3 L = normalize(V + 0.35 * U);
  float diff = max(dot(N, L), 0.0);
  float hemi = 0.5 + 0.5 * dot(N, U);
  vec3 H = normalize(L + V);
  float spec = pow(max(dot(N, H), 0.0), 24.0) * 0.26;
  vec3 col = u_color.rgb * (0.44 + 0.46 * diff + 0.22 * hemi) + vec3(spec);
  col = min(col, vec3(1.0));
  float ndv = clamp(abs(dot(N, V)), 0.0, 1.0);
  float fresnel = pow(1.0 - ndv, 2.0);
  float a = clamp(u_color.a + u_eye_pos.w * (1.0 - u_color.a) * fresnel, 0.0, 1.0);
  frag_color = vec4(col, a);
}
)";

const char* kOrbitVS = R"(#version 330
uniform mat4 u_mvp;
layout(location=0) in vec3 a_pos;
layout(location=1) in float a_dist;
out float v_angle;
void main() {
  v_angle = a_dist;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

const char* kOrbitFS = R"(#version 330
uniform vec4 u_color;
uniform vec4 u_phase;
in float v_angle;
out vec4 frag_color;
void main() {
  float behind = fract(u_phase.x - v_angle);
  float trail = smoothstep(u_phase.y, 0.0, behind);
  float dash = step(0.45, fract(v_angle * u_phase.z));
  float alpha = max(trail * 0.90, dash * 0.16) * u_color.a;
  if (alpha < 0.01) discard;
  vec3 c = mix(u_color.rgb, vec3(1.0), trail * trail * 0.55);
  frag_color = vec4(c, alpha);
}
)";

#endif

} // namespace

bool PaneFBO::ensureSize(int w, int h)
{
  w = std::max(w, 1);
  h = std::max(h, 1);
  if (width == w && height == h && colorImg.id != SG_INVALID_ID) {
    return true;
  }
  destroy();

  sg_image_desc cdesc = {};
  cdesc.usage.color_attachment = true;
  cdesc.width = w;
  cdesc.height = h;
  cdesc.pixel_format = SG_PIXELFORMAT_RGBA8;
  cdesc.sample_count = 1;
  cdesc.label = "wg_pane_color";
  colorImg = sg_make_image(&cdesc);

  sg_image_desc ddesc = {};
  ddesc.usage.depth_stencil_attachment = true;
  ddesc.width = w;
  ddesc.height = h;
  ddesc.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  ddesc.sample_count = 1;
  ddesc.label = "wg_pane_depth";
  depthImg = sg_make_image(&ddesc);

  sg_view_desc cav = {};
  cav.color_attachment.image = colorImg;
  cav.label = "wg_pane_color_att";
  colorAttView = sg_make_view(&cav);

  sg_view_desc dav = {};
  dav.depth_stencil_attachment.image = depthImg;
  dav.label = "wg_pane_depth_att";
  depthAttView = sg_make_view(&dav);

  sg_view_desc tv = {};
  tv.texture.image = colorImg;
  tv.label = "wg_pane_tex_view";
  texView = sg_make_view(&tv);

  width = w;
  height = h;
  return true;
}

void PaneFBO::destroy()
{
  if (overlayVbuf.id != SG_INVALID_ID) { sg_destroy_buffer(overlayVbuf); overlayVbuf.id = SG_INVALID_ID; }
  if (texView.id != SG_INVALID_ID) { sg_destroy_view(texView); texView.id = SG_INVALID_ID; }
  if (colorAttView.id != SG_INVALID_ID) { sg_destroy_view(colorAttView); colorAttView.id = SG_INVALID_ID; }
  if (depthAttView.id != SG_INVALID_ID) { sg_destroy_view(depthAttView); depthAttView.id = SG_INVALID_ID; }
  if (colorImg.id != SG_INVALID_ID) { sg_destroy_image(colorImg); colorImg.id = SG_INVALID_ID; }
  if (depthImg.id != SG_INVALID_ID) { sg_destroy_image(depthImg); depthImg.id = SG_INVALID_ID; }
  width = 0;
  height = 0;
}

ImTextureID PaneFBO::imguiTexId() const
{
  if (texView.id == SG_INVALID_ID) return (ImTextureID)0;
  return static_cast<ImTextureID>(simgui_imtextureid(texView));
}

wg_Renderer::~wg_Renderer()
{
  shutdown();
}

bool wg_Renderer::init(IDataBackend* backend)
{
  myBackend = backend;
  if (myInitialized) return true;

  // Textured 3D shader
  sg_shader_desc tsd = {};
  tsd.vertex_func.source = kTexVS;
  tsd.fragment_func.source = kTexFS;
  tsd.attrs[0].glsl_name = "a_pos";
  tsd.attrs[0].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  tsd.attrs[1].glsl_name = "a_uv";
  tsd.attrs[1].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  tsd.uniform_blocks[0].stage = SG_SHADERSTAGE_VERTEX;
  tsd.uniform_blocks[0].size = sizeof(VsParams);
  tsd.uniform_blocks[0].glsl_uniforms[0] = { SG_UNIFORMTYPE_MAT4, 1, "u_mvp" };
  tsd.uniform_blocks[1].stage = SG_SHADERSTAGE_FRAGMENT;
  tsd.uniform_blocks[1].size = sizeof(FsTintParams);
  tsd.uniform_blocks[1].glsl_uniforms[0] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_tint" };
  tsd.views[0].texture.stage = SG_SHADERSTAGE_FRAGMENT;
  tsd.views[0].texture.image_type = SG_IMAGETYPE_2D;
  tsd.views[0].texture.sample_type = SG_IMAGESAMPLETYPE_FLOAT;
  tsd.samplers[0].stage = SG_SHADERSTAGE_FRAGMENT;
  tsd.samplers[0].sampler_type = SG_SAMPLERTYPE_FILTERING;
  tsd.texture_sampler_pairs[0].stage = SG_SHADERSTAGE_FRAGMENT;
  tsd.texture_sampler_pairs[0].view_slot = 0;
  tsd.texture_sampler_pairs[0].sampler_slot = 0;
  tsd.texture_sampler_pairs[0].glsl_name = "u_tex";
  tsd.label = "wg_tex_shader";
  myTexShader = sg_make_shader(&tsd);

  // Earth pipeline (opaque, depth write on)
  sg_pipeline_desc epd = {};
  epd.shader = myTexShader;
  epd.layout.buffers[0].stride = sizeof(VertexPosUV);
  epd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  epd.layout.attrs[0].offset = offsetof(VertexPosUV, x);
  epd.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT2;
  epd.layout.attrs[1].offset = offsetof(VertexPosUV, u);
  epd.index_type = SG_INDEXTYPE_UINT32;
  epd.cull_mode = SG_CULLMODE_NONE;
  epd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  epd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  epd.depth.write_enabled = true;
  epd.color_count = 1;
  epd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  epd.sample_count = 1;
  epd.label = "wg_earth_pip";
  myEarthPip = sg_make_pipeline(&epd);

  // Product pipeline (alpha blended, depth write off)
  sg_pipeline_desc ppd = epd;
  ppd.depth.write_enabled = false;
  ppd.colors[0].blend.enabled = true;
  ppd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  ppd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  ppd.colors[0].blend.src_factor_alpha = SG_BLENDFACTOR_ONE;
  ppd.colors[0].blend.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  ppd.label = "wg_product_pip";
  myProdPip = sg_make_pipeline(&ppd);

  // Product / 3D Slice pipeline with depth writes for true 3D intersection
  sg_pipeline_desc pdpd = ppd;
  pdpd.depth.write_enabled = true;
  pdpd.depth.bias = 1.0f;
  pdpd.depth.bias_slope_scale = 1.0f;
  pdpd.label = "wg_product_depth_pip";
  myProdDepthPip = sg_make_pipeline(&pdpd);

  // Line shader & pipeline
  sg_shader_desc lsd = {};
  lsd.vertex_func.source = kLineVS;
  lsd.fragment_func.source = kLineFS;
  lsd.attrs[0].glsl_name = "a_pos";
  lsd.attrs[0].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  lsd.uniform_blocks[0].stage = SG_SHADERSTAGE_VERTEX;
  lsd.uniform_blocks[0].size = sizeof(VsParams);
  lsd.uniform_blocks[0].glsl_uniforms[0] = { SG_UNIFORMTYPE_MAT4, 1, "u_mvp" };
  lsd.uniform_blocks[1].stage = SG_SHADERSTAGE_FRAGMENT;
  lsd.uniform_blocks[1].size = sizeof(FsTintParams);
  lsd.uniform_blocks[1].glsl_uniforms[0] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_tint" };
  lsd.label = "wg_line_shader";
  myLineShader = sg_make_shader(&lsd);

  sg_pipeline_desc lpd = {};
  lpd.shader = myLineShader;
  lpd.layout.buffers[0].stride = sizeof(VertexPos);
  lpd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  lpd.layout.attrs[0].offset = 0;
  lpd.primitive_type = SG_PRIMITIVETYPE_LINES;
  lpd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  lpd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  lpd.depth.write_enabled = false;
  lpd.color_count = 1;
  lpd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  lpd.colors[0].blend.enabled = true;
  lpd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  lpd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  lpd.colors[0].blend.src_factor_alpha = SG_BLENDFACTOR_ONE;
  lpd.colors[0].blend.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  lpd.sample_count = 1;
  lpd.label = "wg_line_pip";
  myLinePip = sg_make_pipeline(&lpd);

  // Screen-space thick-line quad shader & pipeline (used for Polar Legend)
  sg_shader_desc tlsd = {};
  tlsd.vertex_func.source = kThickLineVS;
  tlsd.fragment_func.source = kLineFS;
  tlsd.attrs[0].glsl_name = "a_p0";
  tlsd.attrs[0].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  tlsd.attrs[1].glsl_name = "a_p1";
  tlsd.attrs[1].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  tlsd.attrs[2].glsl_name = "a_side";
  tlsd.attrs[2].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  tlsd.attrs[3].glsl_name = "a_end";
  tlsd.attrs[3].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  tlsd.uniform_blocks[0].stage = SG_SHADERSTAGE_VERTEX;
  tlsd.uniform_blocks[0].size = sizeof(VsThickLineParams);
  tlsd.uniform_blocks[0].glsl_uniforms[0] = { SG_UNIFORMTYPE_MAT4, 1, "u_mvp" };
  tlsd.uniform_blocks[0].glsl_uniforms[1] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_line_params" };
  tlsd.uniform_blocks[1].stage = SG_SHADERSTAGE_FRAGMENT;
  tlsd.uniform_blocks[1].size = sizeof(FsTintParams);
  tlsd.uniform_blocks[1].glsl_uniforms[0] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_tint" };
  tlsd.label = "wg_thick_line_shader";
  myThickLineShader = sg_make_shader(&tlsd);

  sg_pipeline_desc tlpd = {};
  tlpd.shader = myThickLineShader;
  tlpd.layout.buffers[0].stride = sizeof(VertexThickLine);
  tlpd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  tlpd.layout.attrs[0].offset = offsetof(VertexThickLine, x0);
  tlpd.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT3;
  tlpd.layout.attrs[1].offset = offsetof(VertexThickLine, x1);
  tlpd.layout.attrs[2].format = SG_VERTEXFORMAT_FLOAT;
  tlpd.layout.attrs[2].offset = offsetof(VertexThickLine, side);
  tlpd.layout.attrs[3].format = SG_VERTEXFORMAT_FLOAT;
  tlpd.layout.attrs[3].offset = offsetof(VertexThickLine, endT);
  tlpd.primitive_type = SG_PRIMITIVETYPE_TRIANGLES;
  tlpd.cull_mode = SG_CULLMODE_NONE;
  tlpd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  tlpd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  tlpd.depth.write_enabled = false;
  tlpd.color_count = 1;
  tlpd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  tlpd.colors[0].blend.enabled = true;
  tlpd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  tlpd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  tlpd.sample_count = 1;
  tlpd.label = "wg_thick_line_pip";
  myThickLinePip = sg_make_pipeline(&tlpd);

  // Instanced thick-line pipeline for shapefile overlays (reuses VertexPos line segment buffers)
  static const QuadCorner kLineQuadVerts[6] = {
    { -1.0f, 0.0f }, {  1.0f, 0.0f }, {  1.0f, 1.0f },
    { -1.0f, 0.0f }, {  1.0f, 1.0f }, { -1.0f, 1.0f }
  };
  sg_buffer_desc lqbd = {};
  lqbd.usage.vertex_buffer = true;
  lqbd.data = sg_range{kLineQuadVerts, sizeof(kLineQuadVerts)};
  lqbd.label = "wg_line_quad_vb";
  myLineQuadVbuf = sg_make_buffer(&lqbd);

  sg_pipeline_desc itlpd = {};
  itlpd.shader = myThickLineShader;
  itlpd.layout.buffers[0].stride = sizeof(QuadCorner);
  itlpd.layout.buffers[0].step_func = SG_VERTEXSTEP_PER_VERTEX;
  itlpd.layout.buffers[0].step_rate = 1;
  itlpd.layout.buffers[1].stride = sizeof(VertexPos) * 2;
  itlpd.layout.buffers[1].step_func = SG_VERTEXSTEP_PER_INSTANCE;
  itlpd.layout.buffers[1].step_rate = 1;
  itlpd.layout.attrs[0].buffer_index = 1;
  itlpd.layout.attrs[0].offset = 0;
  itlpd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  itlpd.layout.attrs[1].buffer_index = 1;
  itlpd.layout.attrs[1].offset = sizeof(VertexPos);
  itlpd.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT3;
  itlpd.layout.attrs[2].buffer_index = 0;
  itlpd.layout.attrs[2].offset = offsetof(QuadCorner, a);
  itlpd.layout.attrs[2].format = SG_VERTEXFORMAT_FLOAT;
  itlpd.layout.attrs[3].buffer_index = 0;
  itlpd.layout.attrs[3].offset = offsetof(QuadCorner, b);
  itlpd.layout.attrs[3].format = SG_VERTEXFORMAT_FLOAT;
  itlpd.primitive_type = SG_PRIMITIVETYPE_TRIANGLES;
  itlpd.cull_mode = SG_CULLMODE_NONE;
  itlpd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  itlpd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  itlpd.depth.write_enabled = false;
  itlpd.color_count = 1;
  itlpd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  itlpd.colors[0].blend.enabled = true;
  itlpd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  itlpd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  itlpd.sample_count = 1;
  itlpd.label = "wg_inst_thick_line_pip";
  myInstThickLinePip = sg_make_pipeline(&itlpd);

  // Instanced point-marker shader & pipeline for ESRI_Point shapefiles
  static const QuadCorner kPointQuadVerts[6] = {
    { -1.0f, -1.0f }, {  1.0f, -1.0f }, {  1.0f,  1.0f },
    { -1.0f, -1.0f }, {  1.0f,  1.0f }, { -1.0f,  1.0f }
  };
  sg_buffer_desc pqbd = {};
  pqbd.usage.vertex_buffer = true;
  pqbd.data = sg_range{kPointQuadVerts, sizeof(kPointQuadVerts)};
  pqbd.label = "wg_point_quad_vb";
  myPointQuadVbuf = sg_make_buffer(&pqbd);

  sg_shader_desc mpsd = {};
  mpsd.vertex_func.source = kMapPointVS;
  mpsd.fragment_func.source = kMapPointFS;
  mpsd.attrs[0].glsl_name = "a_corner";
  mpsd.attrs[0].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  mpsd.attrs[1].glsl_name = "a_pos";
  mpsd.attrs[1].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  mpsd.uniform_blocks[0].stage = SG_SHADERSTAGE_VERTEX;
  mpsd.uniform_blocks[0].size = sizeof(VsThickLineParams);
  mpsd.uniform_blocks[0].glsl_uniforms[0] = { SG_UNIFORMTYPE_MAT4, 1, "u_mvp" };
  mpsd.uniform_blocks[0].glsl_uniforms[1] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_point_params" };
  mpsd.uniform_blocks[1].stage = SG_SHADERSTAGE_FRAGMENT;
  mpsd.uniform_blocks[1].size = sizeof(FsTintParams);
  mpsd.uniform_blocks[1].glsl_uniforms[0] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_tint" };
  mpsd.label = "wg_map_point_shader";
  myMapPointShader = sg_make_shader(&mpsd);

  sg_pipeline_desc mppd = {};
  mppd.shader = myMapPointShader;
  mppd.layout.buffers[0].stride = sizeof(QuadCorner);
  mppd.layout.buffers[0].step_func = SG_VERTEXSTEP_PER_VERTEX;
  mppd.layout.buffers[0].step_rate = 1;
  mppd.layout.buffers[1].stride = sizeof(VertexPos);
  mppd.layout.buffers[1].step_func = SG_VERTEXSTEP_PER_INSTANCE;
  mppd.layout.buffers[1].step_rate = 1;
  mppd.layout.attrs[0].buffer_index = 0;
  mppd.layout.attrs[0].offset = 0;
  mppd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2;
  mppd.layout.attrs[1].buffer_index = 1;
  mppd.layout.attrs[1].offset = 0;
  mppd.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT3;
  mppd.primitive_type = SG_PRIMITIVETYPE_TRIANGLES;
  mppd.cull_mode = SG_CULLMODE_NONE;
  mppd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  mppd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  mppd.depth.write_enabled = false;
  mppd.color_count = 1;
  mppd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  mppd.colors[0].blend.enabled = true;
  mppd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  mppd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  mppd.sample_count = 1;
  mppd.label = "wg_map_point_pip";
  myMapPointPip = sg_make_pipeline(&mppd);

  // Animated stipple outline shader & pipeline
  sg_shader_desc ssd = {};
  ssd.vertex_func.source = kStippleVS;
  ssd.fragment_func.source = kStippleFS;
  ssd.attrs[0].glsl_name = "a_pos";
  ssd.attrs[0].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  ssd.attrs[1].glsl_name = "a_dist";
  ssd.attrs[1].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  ssd.uniform_blocks[0].stage = SG_SHADERSTAGE_VERTEX;
  ssd.uniform_blocks[0].size = sizeof(VsParams);
  ssd.uniform_blocks[0].glsl_uniforms[0] = { SG_UNIFORMTYPE_MAT4, 1, "u_mvp" };
  ssd.uniform_blocks[1].stage = SG_SHADERSTAGE_FRAGMENT;
  ssd.uniform_blocks[1].size = sizeof(FsTintParams);
  ssd.uniform_blocks[1].glsl_uniforms[0] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_stipple" };
  ssd.label = "wg_stipple_shader";
  myStippleShader = sg_make_shader(&ssd);

  sg_pipeline_desc spd = {};
  spd.shader = myStippleShader;
  spd.layout.buffers[0].stride = sizeof(VertexPosDist);
  spd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  spd.layout.attrs[0].offset = offsetof(VertexPosDist, x);
  spd.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT;
  spd.layout.attrs[1].offset = offsetof(VertexPosDist, dist);
  spd.primitive_type = SG_PRIMITIVETYPE_LINES;
  spd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  spd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  spd.depth.write_enabled = false;
  spd.color_count = 1;
  spd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  spd.colors[0].blend.enabled = true;
  spd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  spd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  spd.sample_count = 1;
  spd.label = "wg_stipple_pip";
  myStipplePip = sg_make_pipeline(&spd);

  // 3D Isosurface lit shader & pipelines (opaque + two-pass translucent)
  sg_shader_desc isosd = {};
  isosd.vertex_func.source = kIsoVS;
  isosd.fragment_func.source = kIsoFS;
  isosd.attrs[0].glsl_name = "a_pos";
  isosd.attrs[0].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  isosd.attrs[1].glsl_name = "a_norm";
  isosd.attrs[1].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  isosd.uniform_blocks[0].stage = SG_SHADERSTAGE_VERTEX;
  isosd.uniform_blocks[0].size = sizeof(VsIsoParams);
  isosd.uniform_blocks[0].glsl_uniforms[0] = { SG_UNIFORMTYPE_MAT4, 1, "u_mvp" };
  isosd.uniform_blocks[1].stage = SG_SHADERSTAGE_FRAGMENT;
  isosd.uniform_blocks[1].size = sizeof(FsIsoParams);
  isosd.uniform_blocks[1].glsl_uniforms[0] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_color" };
  isosd.uniform_blocks[1].glsl_uniforms[1] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_eye_pos" };
  isosd.uniform_blocks[1].glsl_uniforms[2] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_up_dir" };
  isosd.label = "wg_iso_shader";
  myIsoShader = sg_make_shader(&isosd);

  sg_pipeline_desc isopd = {};
  isopd.shader = myIsoShader;
  isopd.layout.buffers[0].stride = sizeof(VertexPosNorm);
  isopd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  isopd.layout.attrs[0].offset = offsetof(VertexPosNorm, x);
  isopd.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT3;
  isopd.layout.attrs[1].offset = offsetof(VertexPosNorm, nx);
  isopd.index_type = SG_INDEXTYPE_UINT32;
  isopd.primitive_type = SG_PRIMITIVETYPE_TRIANGLES;
  isopd.cull_mode = SG_CULLMODE_NONE;
  isopd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  isopd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  isopd.depth.write_enabled = true;
  isopd.color_count = 1;
  isopd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  isopd.colors[0].blend.enabled = false;
  isopd.sample_count = 1;
  isopd.label = "wg_iso_opaque_pip";
  myIsoOpaquePip = sg_make_pipeline(&isopd);

  isopd.cull_mode = SG_CULLMODE_FRONT;
  isopd.depth.write_enabled = false;
  isopd.colors[0].blend.enabled = true;
  isopd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  isopd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  isopd.colors[0].blend.src_factor_alpha = SG_BLENDFACTOR_ONE;
  isopd.colors[0].blend.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  isopd.label = "wg_iso_trans_back_pip";
  myIsoTransBackPip = sg_make_pipeline(&isopd);

  isopd.cull_mode = SG_CULLMODE_BACK;
  isopd.label = "wg_iso_trans_front_pip";
  myIsoTransFrontPip = sg_make_pipeline(&isopd);

  // Isosurface Chart floor backing pipeline & transient buffers
  sg_pipeline_desc icfpd = {};
  icfpd.shader = myLineShader;
  icfpd.layout.buffers[0].stride = sizeof(VertexPos);
  icfpd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  icfpd.layout.attrs[0].offset = offsetof(VertexPos, x);
  icfpd.primitive_type = SG_PRIMITIVETYPE_TRIANGLES;
  icfpd.cull_mode = SG_CULLMODE_NONE;
  icfpd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  icfpd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  icfpd.depth.write_enabled = false;
  icfpd.color_count = 1;
  icfpd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  icfpd.colors[0].blend.enabled = true;
  icfpd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  icfpd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  icfpd.colors[0].blend.src_factor_alpha = SG_BLENDFACTOR_ONE;
  icfpd.colors[0].blend.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  icfpd.sample_count = 1;
  icfpd.label = "wg_iso_chart_fill_pip";
  myIsoChartFillPip = sg_make_pipeline(&icfpd);

  sg_buffer_desc iclbd = {};
  iclbd.usage.vertex_buffer = true;
  iclbd.usage.write_transient = true;
  iclbd.size = kMaxIsoChartLineVerts * sizeof(VertexPos);
  iclbd.label = "wg_iso_chart_line_vb";
  myIsoChartLineVbuf = sg_make_buffer(&iclbd);

  sg_buffer_desc icflbd = {};
  icflbd.usage.vertex_buffer = true;
  icflbd.usage.write_transient = true;
  icflbd.size = 6 * sizeof(VertexPosUV);
  icflbd.label = "wg_iso_chart_floor_vb";
  myIsoChartFloorVbuf = sg_make_buffer(&icflbd);

  static const uint32_t kIsoFloorIdx[6] = { 0, 1, 2, 3, 4, 5 };
  sg_buffer_desc icflibd = {};
  icflibd.usage.index_buffer = true;
  icflibd.data = sg_range{kIsoFloorIdx, sizeof(kIsoFloorIdx)};
  icflibd.label = "wg_iso_chart_floor_ib";
  myIsoChartFloorIbuf = sg_make_buffer(&icflibd);

  sg_buffer_desc icfbbd = {};
  icfbbd.usage.vertex_buffer = true;
  icfbbd.usage.write_transient = true;
  icfbbd.size = 6 * sizeof(VertexPos);
  icfbbd.label = "wg_iso_chart_floor_bg_vb";
  myIsoChartFloorBgVbuf = sg_make_buffer(&icfbbd);

  // Samplers
  sg_sampler_desc lsmp = {};
  lsmp.min_filter = SG_FILTER_LINEAR;
  lsmp.mag_filter = SG_FILTER_LINEAR;
  lsmp.wrap_u = SG_WRAP_REPEAT;
  lsmp.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
  lsmp.label = "wg_linear_smp";
  myLinearSampler = sg_make_sampler(&lsmp);

  sg_sampler_desc nwsmp = {};
  nwsmp.min_filter = SG_FILTER_NEAREST;
  nwsmp.mag_filter = SG_FILTER_NEAREST;
  nwsmp.wrap_u = SG_WRAP_REPEAT;
  nwsmp.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
  nwsmp.label = "wg_nearest_wrapu_smp";
  myNearestWrapUSampler = sg_make_sampler(&nwsmp);

  sg_sampler_desc ncsmp = {};
  ncsmp.min_filter = SG_FILTER_NEAREST;
  ncsmp.mag_filter = SG_FILTER_NEAREST;
  ncsmp.wrap_u = SG_WRAP_CLAMP_TO_EDGE;
  ncsmp.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
  ncsmp.label = "wg_nearest_clamp_smp";
  myNearestClampSampler = sg_make_sampler(&ncsmp);

  initSpaceAssets();
  initCompassAssets();

  myInitialized = true;
  return true;
}

void wg_Renderer::shutdown()
{
  if (!myInitialized) return;
  if (myBackend) {
    for (const auto& kv : myPendingEarthReqs) {
      myBackend->cancelRequest(kv.second);
    }
    for (const auto& kv : myPendingShapefileReqs) {
      myBackend->cancelRequest(kv.second);
    }
  }
  myPendingEarthReqs.clear();
  myFailedEarthUntilSec.clear();
  myPendingShapefileReqs.clear();
  myFailedShapefileUntilSec.clear();

  flushRetiredResources();
  destroySpaceAssets();
  destroyCompassAssets();
  destroyEarth(myFallbackEarth);
  for (auto& kv : myEarthCache) destroyEarth(kv.second);
  myEarthCache.clear();
  for (auto& kv : myProductCache) destroyProduct(kv.second);
  myProductCache.clear();
  for (auto& kv : myShapefileCache) destroyShapefile(kv.second);
  myShapefileCache.clear();

  sg_destroy_sampler(myLinearSampler);
  sg_destroy_sampler(myNearestWrapUSampler);
  sg_destroy_sampler(myNearestClampSampler);
  sg_destroy_pipeline(myEarthPip);
  sg_destroy_pipeline(myProdPip);
  sg_destroy_pipeline(myProdDepthPip);
  sg_destroy_pipeline(myLinePip);
  sg_destroy_pipeline(myThickLinePip);
  sg_destroy_pipeline(myInstThickLinePip);
  sg_destroy_pipeline(myMapPointPip);
  sg_destroy_pipeline(myStipplePip);
  sg_destroy_pipeline(myIsoOpaquePip);
  sg_destroy_pipeline(myIsoTransBackPip);
  sg_destroy_pipeline(myIsoTransFrontPip);
  sg_destroy_pipeline(myIsoChartFillPip);
  sg_destroy_buffer(myIsoChartLineVbuf);
  sg_destroy_buffer(myIsoChartFloorVbuf);
  sg_destroy_buffer(myIsoChartFloorIbuf);
  sg_destroy_buffer(myIsoChartFloorBgVbuf);
  sg_destroy_buffer(myLineQuadVbuf);
  sg_destroy_buffer(myPointQuadVbuf);
  sg_destroy_shader(myTexShader);
  sg_destroy_shader(myLineShader);
  sg_destroy_shader(myThickLineShader);
  sg_destroy_shader(myMapPointShader);
  sg_destroy_shader(myStippleShader);
  sg_destroy_shader(myIsoShader);
  myInitialized = false;
}

void wg_Renderer::flushRetiredResources()
{
  for (const auto& v : myRetiredViews) {
    if (v.id != SG_INVALID_ID) sg_destroy_view(v);
  }
  myRetiredViews.clear();
  for (const auto& img : myRetiredImages) {
    if (img.id != SG_INVALID_ID) sg_destroy_image(img);
  }
  myRetiredImages.clear();
  for (const auto& buf : myRetiredBuffers) {
    if (buf.id != SG_INVALID_ID) sg_destroy_buffer(buf);
  }
  myRetiredBuffers.clear();
}

void wg_Renderer::retireSliceGPU(SliceGPU& gpu)
{
  if (gpu.texView.id != SG_INVALID_ID) myRetiredViews.push_back(gpu.texView);
  if (gpu.img.id != SG_INVALID_ID) myRetiredImages.push_back(gpu.img);
  if (gpu.vbuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(gpu.vbuf);
  if (gpu.ibuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(gpu.ibuf);
  if (gpu.borderVbuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(gpu.borderVbuf);
  if (gpu.groundBorderVbuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(gpu.groundBorderVbuf);
  if (gpu.highlightVbuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(gpu.highlightVbuf);
  gpu = SliceGPU{};
}

void wg_Renderer::retireIsoGPU(IsoGPU& gpu)
{
  for (int i = 0; i < kMaxIsoSurfaces; ++i) {
    if (gpu.slots[i].vbuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(gpu.slots[i].vbuf);
    if (gpu.slots[i].ibuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(gpu.slots[i].ibuf);
    if (gpu.chartSlots[i].vbuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(gpu.chartSlots[i].vbuf);
    if (gpu.chartSlots[i].ibuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(gpu.chartSlots[i].ibuf);
  }
  if (gpu.boxVbuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(gpu.boxVbuf);
  if (gpu.floorTexView.id != SG_INVALID_ID) myRetiredViews.push_back(gpu.floorTexView);
  if (gpu.floorImg.id != SG_INVALID_ID) myRetiredImages.push_back(gpu.floorImg);
  gpu = IsoGPU{};
}

void wg_Renderer::syncIsoFloorGPU(IsoGPU& gpu, int w, int h,
                                  const std::vector<uint8_t>& rgba, uint64_t floorGen)
{
  if (!myInitialized) return;
  if (floorGen == gpu.uploadedFloorGen) return;

  if (gpu.floorTexView.id != SG_INVALID_ID) {
    myRetiredViews.push_back(gpu.floorTexView);
    gpu.floorTexView = {0};
  }
  if (gpu.floorImg.id != SG_INVALID_ID) {
    myRetiredImages.push_back(gpu.floorImg);
    gpu.floorImg = {0};
  }
  gpu.floorW = 0;
  gpu.floorH = 0;

  if (w > 0 && h > 0 && rgba.size() >= static_cast<size_t>(w) * static_cast<size_t>(h) * 4) {
    sg_image_desc idesc = {};
    idesc.width = w;
    idesc.height = h;
    idesc.pixel_format = SG_PIXELFORMAT_RGBA8;
    idesc.data = sg_range{rgba.data(), static_cast<size_t>(w) * static_cast<size_t>(h) * 4};
    idesc.label = "wg_iso_floor_tex";
    gpu.floorImg = sg_make_image(&idesc);
    if (gpu.floorImg.id != SG_INVALID_ID) {
      sg_view_desc tv = {};
      tv.texture.image = gpu.floorImg;
      tv.label = "wg_iso_floor_tex_view";
      gpu.floorTexView = sg_make_view(&tv);
      gpu.floorW = w;
      gpu.floorH = h;
    }
  }
  gpu.uploadedFloorGen = floorGen;
}

void wg_Renderer::retireTimeHeightGPU(TimeHeightGPU& gpu)
{
  if (gpu.texView.id != SG_INVALID_ID) myRetiredViews.push_back(gpu.texView);
  if (gpu.img.id != SG_INVALID_ID) myRetiredImages.push_back(gpu.img);
  gpu = TimeHeightGPU{};
}

void wg_Renderer::syncTimeHeightGPU(TimeHeightGPU& gpu, int w, int h,
                                    const std::vector<uint8_t>& rgba, uint64_t gen)
{
  if (!myInitialized) return;
  if (gen == gpu.uploadedGen) return;

  if (gpu.texView.id != SG_INVALID_ID) {
    myRetiredViews.push_back(gpu.texView);
    gpu.texView = {0};
  }
  if (gpu.img.id != SG_INVALID_ID) {
    myRetiredImages.push_back(gpu.img);
    gpu.img = {0};
  }
  gpu.texW = 0;
  gpu.texH = 0;

  if (w > 0 && h > 0 && rgba.size() >= static_cast<size_t>(w) * static_cast<size_t>(h) * 4) {
    sg_image_desc idesc = {};
    idesc.width = w;
    idesc.height = h;
    idesc.pixel_format = SG_PIXELFORMAT_RGBA8;
    idesc.data = sg_range{rgba.data(), static_cast<size_t>(w) * static_cast<size_t>(h) * 4};
    idesc.label = "wg_time_height_tex";
    gpu.img = sg_make_image(&idesc);
    if (gpu.img.id != SG_INVALID_ID) {
      sg_view_desc tv = {};
      tv.texture.image = gpu.img;
      tv.label = "wg_time_height_tex_view";
      gpu.texView = sg_make_view(&tv);
      gpu.texW = w;
      gpu.texH = h;
    }
  }
  gpu.uploadedGen = gen;
}

void wg_Renderer::syncIsoSlotGPU(IsoSlotGPU& gpu, const IsoMeshData& mesh, uint64_t meshGen)
{
  if (!myInitialized) return;
  if (meshGen == gpu.uploadedMeshGen) return;

  if (gpu.vbuf.id != SG_INVALID_ID) { myRetiredBuffers.push_back(gpu.vbuf); gpu.vbuf = {0}; }
  if (gpu.ibuf.id != SG_INVALID_ID) { myRetiredBuffers.push_back(gpu.ibuf); gpu.ibuf = {0}; }
  gpu.indexCount = 0;
  gpu.valid = false;

  if (!mesh.posNormVerts.empty() && !mesh.indices.empty()) {
    sg_buffer_desc vbd = {};
    vbd.usage.vertex_buffer = true;
    vbd.data = sg_range{mesh.posNormVerts.data(), mesh.posNormVerts.size() * sizeof(float)};
    vbd.label = "wg_iso_vb";
    gpu.vbuf = sg_make_buffer(&vbd);

    sg_buffer_desc ibd = {};
    ibd.usage.index_buffer = true;
    ibd.data = sg_range{mesh.indices.data(), mesh.indices.size() * sizeof(uint32_t)};
    ibd.label = "wg_iso_ib";
    gpu.ibuf = sg_make_buffer(&ibd);

    if (gpu.vbuf.id != SG_INVALID_ID && gpu.ibuf.id != SG_INVALID_ID) {
      gpu.indexCount = static_cast<int>(mesh.indices.size());
      gpu.valid = true;
    }
  }
  gpu.uploadedMeshGen = meshGen;
}

void wg_Renderer::syncIsoBoxGPU(IsoGPU& gpu, const std::vector<float>& boxLineVerts, uint64_t boxGen)
{
  if (!myInitialized) return;
  if (boxGen == gpu.uploadedBoxGen) return;

  if (gpu.boxVbuf.id != SG_INVALID_ID) { myRetiredBuffers.push_back(gpu.boxVbuf); gpu.boxVbuf = {0}; }
  gpu.boxVertCount = 0;

  if (!boxLineVerts.empty()) {
    sg_buffer_desc bbd = {};
    bbd.usage.vertex_buffer = true;
    bbd.data = sg_range{boxLineVerts.data(), boxLineVerts.size() * sizeof(float)};
    bbd.label = "wg_iso_box_vb";
    gpu.boxVbuf = sg_make_buffer(&bbd);
    if (gpu.boxVbuf.id != SG_INVALID_ID) {
      gpu.boxVertCount = static_cast<int>(boxLineVerts.size() / 3);
    }
  }
  gpu.uploadedBoxGen = boxGen;
}

void wg_Renderer::syncSliceGPU(SliceGPU& gpu, int texW, int texH,
                               const std::vector<uint8_t>& rgba, uint64_t texGen,
                               const SliceMeshData& mesh, uint64_t meshGen)
{
  if (!myInitialized) return;

  if (texGen != gpu.uploadedTexGen && texW > 0 && texH > 0 &&
      rgba.size() >= static_cast<size_t>(texW) * static_cast<size_t>(texH) * 4) {
    if (gpu.texView.id != SG_INVALID_ID) {
      myRetiredViews.push_back(gpu.texView);
      gpu.texView = {0};
    }
    if (gpu.img.id != SG_INVALID_ID) {
      myRetiredImages.push_back(gpu.img);
      gpu.img = {0};
    }

    sg_image_desc idesc = {};
    idesc.width = texW;
    idesc.height = texH;
    idesc.pixel_format = SG_PIXELFORMAT_RGBA8;
    idesc.data = sg_range{rgba.data(), static_cast<size_t>(texW) * static_cast<size_t>(texH) * 4};
    idesc.label = "wg_slice_tex";
    gpu.img = sg_make_image(&idesc);

    if (gpu.img.id != SG_INVALID_ID) {
      sg_view_desc tv = {};
      tv.texture.image = gpu.img;
      tv.label = "wg_slice_tex_view";
      gpu.texView = sg_make_view(&tv);
    }

    gpu.texW = texW;
    gpu.texH = texH;
    gpu.uploadedTexGen = texGen;
  }

  if (meshGen != gpu.uploadedMeshGen) {
    if (gpu.vbuf.id != SG_INVALID_ID) { myRetiredBuffers.push_back(gpu.vbuf); gpu.vbuf = {0}; }
    if (gpu.ibuf.id != SG_INVALID_ID) { myRetiredBuffers.push_back(gpu.ibuf); gpu.ibuf = {0}; }
    if (gpu.borderVbuf.id != SG_INVALID_ID) { myRetiredBuffers.push_back(gpu.borderVbuf); gpu.borderVbuf = {0}; }
    if (gpu.groundBorderVbuf.id != SG_INVALID_ID) {
      myRetiredBuffers.push_back(gpu.groundBorderVbuf);
      gpu.groundBorderVbuf = {0};
    }
    if (gpu.highlightVbuf.id != SG_INVALID_ID) {
      myRetiredBuffers.push_back(gpu.highlightVbuf);
      gpu.highlightVbuf = {0};
    }
    gpu.indexCount = 0;
    gpu.borderVertCount = 0;
    gpu.groundBorderVertCount = 0;
    gpu.highlightVertCount = 0;

    if (!mesh.posUvVerts.empty() && !mesh.indices.empty()) {
      sg_buffer_desc vbd = {};
      vbd.usage.vertex_buffer = true;
      vbd.data = sg_range{mesh.posUvVerts.data(), mesh.posUvVerts.size() * sizeof(float)};
      vbd.label = "wg_slice_vb";
      gpu.vbuf = sg_make_buffer(&vbd);

      sg_buffer_desc ibd = {};
      ibd.usage.index_buffer = true;
      ibd.data = sg_range{mesh.indices.data(), mesh.indices.size() * sizeof(uint32_t)};
      ibd.label = "wg_slice_ib";
      gpu.ibuf = sg_make_buffer(&ibd);
      if (gpu.vbuf.id != SG_INVALID_ID && gpu.ibuf.id != SG_INVALID_ID) {
        gpu.indexCount = static_cast<int>(mesh.indices.size());
      }
    }

    if (!mesh.borderLineVerts.empty()) {
      sg_buffer_desc bbd = {};
      bbd.usage.vertex_buffer = true;
      bbd.data = sg_range{mesh.borderLineVerts.data(), mesh.borderLineVerts.size() * sizeof(float)};
      bbd.label = "wg_slice_border_vb";
      gpu.borderVbuf = sg_make_buffer(&bbd);
      if (gpu.borderVbuf.id != SG_INVALID_ID) {
        gpu.borderVertCount = static_cast<int>(mesh.borderLineVerts.size() / 3);
      }
    }

    if (!mesh.groundBorderLineVerts.empty()) {
      sg_buffer_desc gbd = {};
      gbd.usage.vertex_buffer = true;
      gbd.data = sg_range{mesh.groundBorderLineVerts.data(), mesh.groundBorderLineVerts.size() * sizeof(float)};
      gbd.label = "wg_slice_gborder_vb";
      gpu.groundBorderVbuf = sg_make_buffer(&gbd);
      if (gpu.groundBorderVbuf.id != SG_INVALID_ID) {
        gpu.groundBorderVertCount = static_cast<int>(mesh.groundBorderLineVerts.size() / 3);
      }
    }

    if (!mesh.highlightLineVerts.empty()) {
      sg_buffer_desc hbd = {};
      hbd.usage.vertex_buffer = true;
      hbd.data = sg_range{mesh.highlightLineVerts.data(), mesh.highlightLineVerts.size() * sizeof(float)};
      hbd.label = "wg_slice_highlight_vb";
      gpu.highlightVbuf = sg_make_buffer(&hbd);
      if (gpu.highlightVbuf.id != SG_INVALID_ID) {
        gpu.highlightVertCount = static_cast<int>(mesh.highlightLineVerts.size() / 3);
      }
    }

    gpu.uploadedMeshGen = meshGen;
  }

  gpu.valid = (gpu.img.id != SG_INVALID_ID && gpu.texView.id != SG_INVALID_ID &&
               gpu.vbuf.id != SG_INVALID_ID && gpu.ibuf.id != SG_INVALID_ID &&
               gpu.indexCount > 0);
}

void wg_Renderer::destroyEarth(EarthGPU& e)
{
  if (e.texView.id != SG_INVALID_ID) sg_destroy_view(e.texView);
  if (e.img.id != SG_INVALID_ID) sg_destroy_image(e.img);
  if (e.vbuf.id != SG_INVALID_ID) sg_destroy_buffer(e.vbuf);
  if (e.ibuf.id != SG_INVALID_ID) sg_destroy_buffer(e.ibuf);
  e = EarthGPU{};
}

void wg_Renderer::destroyProduct(ProductGPU& p)
{
  if (p.texView.id != SG_INVALID_ID) sg_destroy_view(p.texView);
  if (p.img.id != SG_INVALID_ID) sg_destroy_image(p.img);
  if (p.vbuf.id != SG_INVALID_ID) sg_destroy_buffer(p.vbuf);
  if (p.ibuf.id != SG_INVALID_ID) sg_destroy_buffer(p.ibuf);
  if (p.legendVbuf.id != SG_INVALID_ID) sg_destroy_buffer(p.legendVbuf);
  if (p.heightFrameVbuf.id != SG_INVALID_ID) sg_destroy_buffer(p.heightFrameVbuf);
  p = ProductGPU{};
}

void wg_Renderer::retireProduct(ProductGPU& p)
{
  if (p.texView.id != SG_INVALID_ID) myRetiredViews.push_back(p.texView);
  if (p.img.id != SG_INVALID_ID) myRetiredImages.push_back(p.img);
  if (p.vbuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(p.vbuf);
  if (p.ibuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(p.ibuf);
  if (p.legendVbuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(p.legendVbuf);
  if (p.heightFrameVbuf.id != SG_INVALID_ID) myRetiredBuffers.push_back(p.heightFrameVbuf);
  p = ProductGPU{};
}

void wg_Renderer::retireAllProducts()
{
  for (auto& kv : myProductCache) {
    retireProduct(kv.second);
  }
  myProductCache.clear();
}

void wg_Renderer::destroyShapefile(ShapefileGPU& s)
{
  if (s.vbuf.id != SG_INVALID_ID) sg_destroy_buffer(s.vbuf);
  if (s.pointVbuf.id != SG_INVALID_ID) sg_destroy_buffer(s.pointVbuf);
  s = ShapefileGPU{};
}

bool wg_Renderer::buildEarthGPU(const RgEarthImage& earthImg, EarthGPU& e)
{
  if (!earthImg.valid()) return false;

  sg_image_desc idesc = {};
  idesc.width = earthImg.width;
  idesc.height = earthImg.height;
  idesc.pixel_format = SG_PIXELFORMAT_RGBA8;
  idesc.data = sg_range{earthImg.rgba.data(), earthImg.rgba.size()};
  idesc.label = "wg_earth_tex";
  e.img = sg_make_image(&idesc);

  if (e.img.id != SG_INVALID_ID) {
    sg_view_desc tv = {};
    tv.texture.image = e.img;
    e.texView = sg_make_view(&tv);
  }

  constexpr int kLatSegs = 90;
  constexpr int kLonSegs = 180;
  std::vector<VertexPosUV> verts;
  std::vector<uint32_t> indices;
  verts.reserve((kLatSegs + 1) * (kLonSegs + 1));
  indices.reserve(kLatSegs * kLonSegs * 6);

  for (int i = 0; i <= kLatSegs; ++i) {
    double v = static_cast<double>(i) / kLatSegs;
    double lat = 90.0 - 180.0 * v;
    for (int j = 0; j <= kLonSegs; ++j) {
      double u = static_cast<double>(j) / kLonSegs;
      double lon = -180.0 + 360.0 * u;
      Vec3d p = latLonHeightToECEF(lat, lon, 0.0);
      verts.push_back({
        static_cast<float>(p.x),
        static_cast<float>(p.y),
        static_cast<float>(p.z),
        static_cast<float>(u),
        static_cast<float>(v)
      });
    }
  }

  for (int i = 0; i < kLatSegs; ++i) {
    for (int j = 0; j < kLonSegs; ++j) {
      uint32_t a = static_cast<uint32_t>(i * (kLonSegs + 1) + j);
      uint32_t b = a + static_cast<uint32_t>(kLonSegs + 1);
      indices.push_back(a);
      indices.push_back(b);
      indices.push_back(a + 1);
      indices.push_back(a + 1);
      indices.push_back(b);
      indices.push_back(b + 1);
    }
  }

  sg_buffer_desc vbd = {};
  vbd.usage.vertex_buffer = true;
  vbd.data = sg_range{verts.data(), verts.size() * sizeof(VertexPosUV)};
  vbd.label = "wg_earth_vb";
  e.vbuf = sg_make_buffer(&vbd);

  sg_buffer_desc ibd = {};
  ibd.usage.index_buffer = true;
  ibd.data = sg_range{indices.data(), indices.size() * sizeof(uint32_t)};
  ibd.label = "wg_earth_ib";
  e.ibuf = sg_make_buffer(&ibd);

  e.indexCount = static_cast<int>(indices.size());
  e.valid = (e.img.id != SG_INVALID_ID && e.texView.id != SG_INVALID_ID &&
             e.vbuf.id != SG_INVALID_ID && e.ibuf.id != SG_INVALID_ID &&
             e.indexCount > 0);
  if (!e.valid) {
    destroyEarth(e);
    return false;
  }
  return true;
}

const wg_Renderer::EarthGPU* wg_Renderer::getOrCreateFallbackEarth()
{
  if (myFallbackEarth.valid) return &myFallbackEarth;
  RgEarthImage earthImg;
  earthImg.width = 4;
  earthImg.height = 2;
  earthImg.rgba.assign(4 * 2 * 4, 255);
  for (int i = 0; i < 8; ++i) {
    earthImg.rgba[static_cast<size_t>(i) * 4 + 0] = 24;
    earthImg.rgba[static_cast<size_t>(i) * 4 + 1] = 52;
    earthImg.rgba[static_cast<size_t>(i) * 4 + 2] = 74;
  }
  if (!buildEarthGPU(earthImg, myFallbackEarth)) return nullptr;
  return &myFallbackEarth;
}

const wg_Renderer::EarthGPU* wg_Renderer::getOrCreateEarth(const std::string& ppmPath)
{
  auto it = myEarthCache.find(ppmPath);
  if (it != myEarthCache.end() && it->second.valid) {
    return &it->second;
  }

  if (myPendingEarthReqs.find(ppmPath) != myPendingEarthReqs.end()) {
    return nullptr;
  }

  auto failIt = myFailedEarthUntilSec.find(ppmPath);
  if (failIt != myFailedEarthUntilSec.end() && myElapsedSec < failIt->second) {
    return getOrCreateFallbackEarth();
  }

  if (myBackend) {
    const RequestId reqId = myBackend->requestEarthTexture(ppmPath);
    if (reqId != kInvalidRequestId) {
      myPendingEarthReqs[ppmPath] = reqId;
    }
  }
  return nullptr;
}

void wg_Renderer::onEarthTextureLoaded(RequestId reqId, const std::string& mapId,
                                       bool ok, RgEarthImage&& img)
{
  auto pendIt = myPendingEarthReqs.find(mapId);
  if (pendIt == myPendingEarthReqs.end() || pendIt->second != reqId) {
    return;
  }
  myPendingEarthReqs.erase(pendIt);

  if (!myInitialized || !ok || !img.valid()) {
    myFailedEarthUntilSec[mapId] = myElapsedSec + kFailedAssetRetrySec;
    return;
  }

  myFailedEarthUntilSec.erase(mapId);
  EarthGPU& e = myEarthCache[mapId];
  destroyEarth(e);
  e.path = mapId;
  if (!buildEarthGPU(img, e)) {
    myEarthCache.erase(mapId);
    myFailedEarthUntilSec[mapId] = myElapsedSec + kFailedAssetRetrySec;
  }
}

void wg_Renderer::buildRadialLegendBuffer(ProductGPU& gpu, const RgRadialData& rs,
                                          bool flatMode, float legendGapKm, double heightScale)
{
  if (gpu.legendVbuf.id != SG_INVALID_ID) return;
  const size_t nRads = rs.numRadials;
  const size_t maxGates = rs.numGates;
  if (nRads == 0 || maxGates == 0) return;
  const int texH = static_cast<int>(std::min<size_t>(maxGates, 4096));
  const double hs = std::max(1.0, heightScale);

  const double er = earthRadiusKm();
  const RgLLH& radLoc = rs.radarLocation;
  const Vec3d center = latLonHeightToECEF(
    radLoc.latDeg, radLoc.lonDeg, radLoc.heightKm);
  const Vec3d uz = center.unit();
  const Vec3d ux = Vec3d(0.0, 0.0, 1.0).cross(uz).unit();
  const Vec3d uy = uz.cross(ux);

  const double minR = rs.distToFirstGateM * 0.001;
  const double gateW = rs.gateWidthKm;
  const double maxR = minR + static_cast<double>(texH) * gateW;
  const double elev = degToRad(rs.elevationDeg);
  const double cosE = std::cos(elev);
  const double sinE = std::sin(elev);

  const double clampedGap = std::clamp<double>(legendGapKm, 2.0, 1000.0);
  const int maxInterior = std::min(200, static_cast<int>(std::floor((maxR - 1e-3) / clampedGap)));
  std::vector<double> ringRadiiKm;
  ringRadiiKm.reserve(static_cast<size_t>(maxInterior) + 1);
  for (int ring = 1; ring <= maxInterior; ++ring) {
    ringRadiiKm.push_back(static_cast<double>(ring) * clampedGap);
  }
  if (ringRadiiKm.empty() || (maxR - ringRadiiKm.back()) > 1e-2) {
    ringRadiiKm.push_back(maxR);
  }

  auto conePoint = [&](double azDeg, double rngKm) -> VertexPos {
    double azRad = degToRad(azDeg);
    Vec3d dirH = uy * std::cos(azRad) + ux * std::sin(azRad);
    Vec3d surfDir = dirH * cosE + uz * sinE;
    Vec3d p = center + surfDir * rngKm;
    double len = p.norm();
    if (flatMode) {
      p = p.unit() * (er + 0.45);
    } else {
      const double hKm = std::max(0.25, (len - er) * hs) + 0.2;
      p = p.unit() * (er + hKm);
    }
    return { static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) };
  };

  std::vector<VertexThickLine> legVerts;
  auto pushSeg = [&](const VertexPos& a, const VertexPos& b) {
    legVerts.push_back({ a.x, a.y, a.z, b.x, b.y, b.z, -1.0f, 0.0f });
    legVerts.push_back({ a.x, a.y, a.z, b.x, b.y, b.z,  1.0f, 0.0f });
    legVerts.push_back({ a.x, a.y, a.z, b.x, b.y, b.z,  1.0f, 1.0f });
    legVerts.push_back({ a.x, a.y, a.z, b.x, b.y, b.z, -1.0f, 0.0f });
    legVerts.push_back({ a.x, a.y, a.z, b.x, b.y, b.z,  1.0f, 1.0f });
    legVerts.push_back({ a.x, a.y, a.z, b.x, b.y, b.z, -1.0f, 1.0f });
  };

  for (double rng : ringRadiiKm) {
    for (int deg = 0; deg < 360; deg += 3) {
      pushSeg(conePoint(deg, rng), conePoint(deg + 3, rng));
    }
  }
  const int spokeSegs = std::clamp(static_cast<int>(std::ceil(maxR / 25.0)), 4, 64);
  for (int deg = 0; deg < 360; deg += 30) {
    for (int s = 0; s < spokeSegs; ++s) {
      const double r0 = maxR * (static_cast<double>(s) / spokeSegs);
      const double r1 = maxR * (static_cast<double>(s + 1) / spokeSegs);
      pushSeg(conePoint(deg, r0), conePoint(deg, r1));
    }
  }

  if (!legVerts.empty()) {
    sg_buffer_desc lbd = {};
    lbd.usage.vertex_buffer = true;
    lbd.data = sg_range{legVerts.data(), legVerts.size() * sizeof(VertexThickLine)};
    lbd.label = "wg_radial_legend_vb";
    gpu.legendVbuf = sg_make_buffer(&lbd);
    if (gpu.legendVbuf.id != SG_INVALID_ID) {
      gpu.legendVertCount = static_cast<int>(legVerts.size());
      gpu.legendGapKm = static_cast<float>(clampedGap);
    } else {
      gpu.legendVertCount = 0;
    }
  }
}

void wg_Renderer::buildLatLonGridLegendBuffer(ProductGPU& gpu, const RgGridData& llg,
                                              bool flatMode, int mode, int divisions, float stepDeg,
                                              double heightScale)
{
  if (gpu.legendVbuf.id != SG_INVALID_ID) return;
  if (llg.numLats == 0 || llg.numLons == 0) return;

  const int clampedMode = std::clamp(mode, 0, 1);
  const int clampedDiv = std::clamp(divisions, 1, 40);
  const float clampedStep = std::clamp(stepDeg, 0.05f, 30.0f);

  std::vector<double> latLines;
  std::vector<double> lonLines;
  computeLatLonGridLines(llg, clampedMode, clampedDiv, clampedStep, latLines, lonLines);
  if (latLines.size() < 2 || lonLines.size() < 2) return;

  const double minLat = latLines.front();
  const double maxLat = latLines.back();
  const double minLon = lonLines.front();
  const double maxLon = lonLines.back();
  const double hs = std::max(1.0, heightScale);
  const double htKm = flatMode ? 0.45 : (std::max(0.25, llg.origin.heightKm * hs) + 0.15);

  const int subLon = std::clamp(static_cast<int>(std::ceil((maxLon - minLon) * 1.5)), 8, 96);
  const int subLat = std::clamp(static_cast<int>(std::ceil((maxLat - minLat) * 1.5)), 8, 96);

  std::vector<VertexThickLine> legVerts;
  legVerts.reserve((latLines.size() * static_cast<size_t>(subLon) +
                    lonLines.size() * static_cast<size_t>(subLat)) * 6);

  auto pushSeg = [&](const Vec3d& a, const Vec3d& b) {
    const float ax = static_cast<float>(a.x), ay = static_cast<float>(a.y), az = static_cast<float>(a.z);
    const float bx = static_cast<float>(b.x), by = static_cast<float>(b.y), bz = static_cast<float>(b.z);
    legVerts.push_back({ ax, ay, az, bx, by, bz, -1.0f, 0.0f });
    legVerts.push_back({ ax, ay, az, bx, by, bz,  1.0f, 0.0f });
    legVerts.push_back({ ax, ay, az, bx, by, bz,  1.0f, 1.0f });
    legVerts.push_back({ ax, ay, az, bx, by, bz, -1.0f, 0.0f });
    legVerts.push_back({ ax, ay, az, bx, by, bz,  1.0f, 1.0f });
    legVerts.push_back({ ax, ay, az, bx, by, bz, -1.0f, 1.0f });
  };

  for (double lat : latLines) {
    for (int s = 0; s < subLon; ++s) {
      const double lon0 = minLon + (maxLon - minLon) * (static_cast<double>(s) / subLon);
      const double lon1 = minLon + (maxLon - minLon) * (static_cast<double>(s + 1) / subLon);
      pushSeg(latLonHeightToECEF(lat, lon0, htKm), latLonHeightToECEF(lat, lon1, htKm));
    }
  }
  for (double lon : lonLines) {
    for (int s = 0; s < subLat; ++s) {
      const double lat0 = minLat + (maxLat - minLat) * (static_cast<double>(s) / subLat);
      const double lat1 = minLat + (maxLat - minLat) * (static_cast<double>(s + 1) / subLat);
      pushSeg(latLonHeightToECEF(lat0, lon, htKm), latLonHeightToECEF(lat1, lon, htKm));
    }
  }

  if (!legVerts.empty()) {
    sg_buffer_desc lbd = {};
    lbd.usage.vertex_buffer = true;
    lbd.data = sg_range{legVerts.data(), legVerts.size() * sizeof(VertexThickLine)};
    lbd.label = "wg_llg_legend_vb";
    gpu.legendVbuf = sg_make_buffer(&lbd);
    if (gpu.legendVbuf.id != SG_INVALID_ID) {
      gpu.legendVertCount = static_cast<int>(legVerts.size());
      gpu.llgGridMode = clampedMode;
      gpu.llgGridDivisions = clampedDiv;
      gpu.llgGridStepDeg = clampedStep;
    } else {
      gpu.legendVertCount = 0;
    }
  }
}

const wg_Renderer::ProductGPU* wg_Renderer::getOrCreateProduct(
  const LoadedProduct& prod, int heightLayerIdx, bool flatMode, bool needLegend, const RenderPaneParams& params)
{
  if (!prod.data.isValid() || !prod.colorMap) return nullptr;

  const RgGridData* llg = prod.data.activeGrid(heightLayerIdx);
  const bool isLLHG = (prod.data.kind == RgProductData::Kind::LatLonHeightGrid && prod.data.heightGrid);
  const int clampedLayer = isLLHG ? static_cast<int>(prod.data.heightGrid->clampLayer(heightLayerIdx)) : 0;

  const float clampedGap = std::clamp(params.legendGridGapKm, 2.0f, 1000.0f);
  const int clampedMode = std::clamp(params.llgGridMode, 0, 1);
  const int clampedDiv = std::clamp(params.llgGridDivisions, 1, 40);
  const float clampedStep = std::clamp(params.llgGridStepDeg, 0.05f, 30.0f);
  const int clampedHeightScale = std::clamp(params.heightScale, 1, 20);
  const double hs = static_cast<double>(clampedHeightScale);
  ++myUseTick;
  const std::string key = std::to_string(prod.generationId) + (flatMode ? "|F" : "|3") +
                          (isLLHG ? ("|L" + std::to_string(clampedLayer)) : "") +
                          ((!flatMode && clampedHeightScale > 1) ? ("|H" + std::to_string(clampedHeightScale)) : "");
  auto it = myProductCache.find(key);
  if (it != myProductCache.end()) {
    it->second.lastUsedTick = myUseTick;
    if (needLegend && it->second.valid) {
      if (prod.data.kind == RgProductData::Kind::Radial && prod.data.radial) {
        if (it->second.legendVbuf.id != SG_INVALID_ID &&
            std::abs(it->second.legendGapKm - clampedGap) > 1e-3f) {
          myRetiredBuffers.push_back(it->second.legendVbuf);
          it->second.legendVbuf.id = SG_INVALID_ID;
          it->second.legendVertCount = 0;
        }
        if (it->second.legendVbuf.id == SG_INVALID_ID) {
          buildRadialLegendBuffer(it->second, *prod.data.radial, flatMode, clampedGap, hs);
        }
      } else if (llg) {
        const bool llgDirty =
          (it->second.llgGridMode != clampedMode) ||
          (clampedMode == 0 && it->second.llgGridDivisions != clampedDiv) ||
          (clampedMode == 1 && std::abs(it->second.llgGridStepDeg - clampedStep) > 1e-4f);
        if (it->second.legendVbuf.id != SG_INVALID_ID && llgDirty) {
          myRetiredBuffers.push_back(it->second.legendVbuf);
          it->second.legendVbuf.id = SG_INVALID_ID;
          it->second.legendVertCount = 0;
        }
        if (it->second.legendVbuf.id == SG_INVALID_ID) {
          buildLatLonGridLegendBuffer(it->second, *llg, flatMode,
                                      clampedMode, clampedDiv, clampedStep, hs);
        }
      }
    }
    return it->second.valid ? &it->second : nullptr;
  }

  // Validate product type and non-empty geometry BEFORE inserting into cache
  const RgRadialData* rs = (prod.data.kind == RgProductData::Kind::Radial) ? prod.data.radial.get() : nullptr;
  size_t rsMaxGates = 0;
  if (rs) {
    if (rs->numRadials == 0 || rs->numGates == 0 || rs->values.empty()) return nullptr;
    rsMaxGates = rs->numGates;
  } else if (llg) {
    if (llg->numLats == 0 || llg->numLons == 0 || llg->values.empty()) return nullptr;
  } else {
    return nullptr;
  }

  // Keep GPU product cache bounded via true LRU eviction + deferred destruction
  while (myProductCache.size() >= kMaxProductCacheEntries) {
    auto lruIt = myProductCache.begin();
    for (auto cur = std::next(lruIt); cur != myProductCache.end(); ++cur) {
      if (cur->second.lastUsedTick < lruIt->second.lastUsedTick) {
        lruIt = cur;
      }
    }
    retireProduct(lruIt->second);
    myProductCache.erase(lruIt);
  }

  ProductGPU& gpu = myProductCache[key];
  gpu.generationId = prod.generationId;
  gpu.lastUsedTick = myUseTick;
  gpu.flatMode = flatMode;

  const double er = earthRadiusKm();

  if (rs) {
    constexpr int kAzCols = 360 * 4;
    const int texH = static_cast<int>(std::min<size_t>(rsMaxGates, 4096));

    const double minR = rs->distToFirstGateM * 0.001;
    const double gateW = rs->gateWidthKm;
    const double sampleRangeKm = minR + 0.5 * std::max(gateW, 0.001);
    std::vector<uint8_t> rgba(static_cast<size_t>(kAzCols) * static_cast<size_t>(texH) * 4, 0);

    const double degPerPx = 360.0 / kAzCols;
    for (int col = 0; col < kAzCols; ++col) {
      const double azDeg = (col + 0.5) * degPerPx;
      int radNo = -1;
      int gateNo = -1;
      if (!rs->azRangeToRadialGate(azDeg, sampleRangeKm, radNo, gateNo) || radNo < 0) continue;
      for (int row = 0; row < texH; ++row) {
        const float val = rs->valueAt(static_cast<size_t>(radNo), static_cast<size_t>(row));
        if (!RgConstants::isGoodApprox(val)) continue;
        const RgColor c = prod.colorForRawValue(val);
        if (c.a == 0) continue;
        const size_t idx = (static_cast<size_t>(row) * kAzCols + static_cast<size_t>(col)) * 4;
        rgba[idx + 0] = c.r;
        rgba[idx + 1] = c.g;
        rgba[idx + 2] = c.b;
        rgba[idx + 3] = c.a;
      }
    }

    sg_image_desc idesc = {};
    idesc.width = kAzCols;
    idesc.height = texH;
    idesc.pixel_format = SG_PIXELFORMAT_RGBA8;
    idesc.data = sg_range{rgba.data(), rgba.size()};
    idesc.label = "wg_radial_tex";
    gpu.img = sg_make_image(&idesc);

    if (gpu.img.id != SG_INVALID_ID) {
      sg_view_desc tv = {};
      tv.texture.image = gpu.img;
      gpu.texView = sg_make_view(&tv);
    }

    const RgLLH& radLoc = rs->radarLocation;
    const Vec3d center = latLonHeightToECEF(
      radLoc.latDeg, radLoc.lonDeg, radLoc.heightKm);
    const Vec3d uz = center.unit();
    const Vec3d ux = Vec3d(0.0, 0.0, 1.0).cross(uz).unit();
    const Vec3d uy = uz.cross(ux);

    const double maxR = minR + static_cast<double>(texH) * gateW;
    const double elev = degToRad(rs->elevationDeg);
    const double cosE = std::cos(elev);
    const double sinE = std::sin(elev);

    constexpr int kAzSegs = 360;
    constexpr int kRingSegs = 16;
    std::vector<VertexPosUV> verts;
    std::vector<uint32_t> indices;
    verts.reserve((kRingSegs + 1) * (kAzSegs + 1));
    indices.reserve(kRingSegs * kAzSegs * 6);

    for (int r = 0; r <= kRingSegs; ++r) {
      double v = static_cast<double>(r) / kRingSegs;
      double rangeKm = minR + (maxR - minR) * v;
      for (int a = 0; a <= kAzSegs; ++a) {
        double u = static_cast<double>(a) / kAzSegs;
        double azRad = degToRad(360.0 * u);
        Vec3d dirH = uy * std::cos(azRad) + ux * std::sin(azRad);
        Vec3d surfDir = dirH * cosE + uz * sinE;
        Vec3d p = center + surfDir * rangeKm;
        double len = p.norm();
        if (flatMode) {
          p = p.unit() * (er + 0.25);
        } else {
          const double hKm = std::max(0.25, (len - er) * hs);
          p = p.unit() * (er + hKm);
        }
        verts.push_back({
          static_cast<float>(p.x),
          static_cast<float>(p.y),
          static_cast<float>(p.z),
          static_cast<float>(u),
          static_cast<float>(v)
        });
      }
    }

    for (int r = 0; r < kRingSegs; ++r) {
      for (int a = 0; a < kAzSegs; ++a) {
        uint32_t i0 = static_cast<uint32_t>(r * (kAzSegs + 1) + a);
        uint32_t i1 = i0 + static_cast<uint32_t>(kAzSegs + 1);
        indices.push_back(i0);
        indices.push_back(i1);
        indices.push_back(i0 + 1);
        indices.push_back(i0 + 1);
        indices.push_back(i1);
        indices.push_back(i1 + 1);
      }
    }

    sg_buffer_desc vbd = {};
    vbd.usage.vertex_buffer = true;
    vbd.data = sg_range{verts.data(), verts.size() * sizeof(VertexPosUV)};
    gpu.vbuf = sg_make_buffer(&vbd);

    sg_buffer_desc ibd = {};
    ibd.usage.index_buffer = true;
    ibd.data = sg_range{indices.data(), indices.size() * sizeof(uint32_t)};
    gpu.ibuf = sg_make_buffer(&ibd);
    gpu.indexCount = static_cast<int>(indices.size());

    if (needLegend) {
      buildRadialLegendBuffer(gpu, *rs, flatMode, clampedGap, hs);
    }
  } else if (llg) {
    const size_t rows = llg->numLats;
    const size_t cols = llg->numLons;

    std::vector<uint8_t> rgba(rows * cols * 4, 0);
    for (size_t y = 0; y < rows; ++y) {
      for (size_t x = 0; x < cols; ++x) {
        const float val = llg->valueAt(y, x);
        if (!RgConstants::isGoodApprox(val)) continue;
        const RgColor c = prod.colorForRawValue(val);
        if (c.a == 0) continue;
        const size_t idx = (y * cols + x) * 4;
        rgba[idx + 0] = c.r;
        rgba[idx + 1] = c.g;
        rgba[idx + 2] = c.b;
        rgba[idx + 3] = c.a;
      }
    }

    sg_image_desc idesc = {};
    idesc.width = static_cast<int>(cols);
    idesc.height = static_cast<int>(rows);
    idesc.pixel_format = SG_PIXELFORMAT_RGBA8;
    idesc.data = sg_range{rgba.data(), rgba.size()};
    idesc.label = "wg_llg_tex";
    gpu.img = sg_make_image(&idesc);

    if (gpu.img.id != SG_INVALID_ID) {
      sg_view_desc tv = {};
      tv.texture.image = gpu.img;
      gpu.texView = sg_make_view(&tv);
    }

    const RgLLH& orig = llg->origin;
    const double latNW = orig.latDeg;
    const double lonNW = orig.lonDeg;
    const double dLat = llg->latSpacingDeg;
    const double dLon = llg->lonSpacingDeg;
    const double latSE = latNW - static_cast<double>(rows) * dLat;
    const double lonSE = lonNW + static_cast<double>(cols) * dLon;
    const double htKm = flatMode ? 0.25 : std::max(0.25, orig.heightKm * hs);

    const int subLat = std::clamp(static_cast<int>(std::ceil(std::abs(latNW - latSE) * 3.0)), 8, 128);
    const int subLon = std::clamp(static_cast<int>(std::ceil(std::abs(lonSE - lonNW) * 3.0)), 8, 128);

    std::vector<VertexPosUV> verts;
    std::vector<uint32_t> indices;
    verts.reserve((subLat + 1) * (subLon + 1));
    indices.reserve(subLat * subLon * 6);

    for (int i = 0; i <= subLat; ++i) {
      double v = static_cast<double>(i) / subLat;
      double lat = latNW + (latSE - latNW) * v;
      for (int j = 0; j <= subLon; ++j) {
        double u = static_cast<double>(j) / subLon;
        double lon = lonNW + (lonSE - lonNW) * u;
        Vec3d p = latLonHeightToECEF(lat, lon, htKm);
        verts.push_back({
          static_cast<float>(p.x),
          static_cast<float>(p.y),
          static_cast<float>(p.z),
          static_cast<float>(u),
          static_cast<float>(v)
        });
      }
    }
    for (int i = 0; i < subLat; ++i) {
      for (int j = 0; j < subLon; ++j) {
        uint32_t i0 = static_cast<uint32_t>(i * (subLon + 1) + j);
        uint32_t i1 = i0 + static_cast<uint32_t>(subLon + 1);
        indices.push_back(i0);
        indices.push_back(i1);
        indices.push_back(i0 + 1);
        indices.push_back(i0 + 1);
        indices.push_back(i1);
        indices.push_back(i1 + 1);
      }
    }

    sg_buffer_desc vbd = {};
    vbd.usage.vertex_buffer = true;
    vbd.data = sg_range{verts.data(), verts.size() * sizeof(VertexPosUV)};
    gpu.vbuf = sg_make_buffer(&vbd);

    sg_buffer_desc ibd = {};
    ibd.usage.index_buffer = true;
    ibd.data = sg_range{indices.data(), indices.size() * sizeof(uint32_t)};
    gpu.ibuf = sg_make_buffer(&ibd);
    gpu.indexCount = static_cast<int>(indices.size());

    if (isLLHG && !flatMode && orig.heightKm > 0.25) {
      std::vector<VertexPos> frameVerts;
      constexpr int kEdgeSteps = 16;
      frameVerts.reserve((4 * kEdgeSteps * 2 + 4) * 2);
      auto pushSeg = [&](const Vec3d& a, const Vec3d& b) {
        frameVerts.push_back({ static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(a.z) });
        frameVerts.push_back({ static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.z) });
      };
      auto pushPerimeter = [&](double hKm) {
        auto pushEdge = [&](double latA, double lonA, double latB, double lonB) {
          for (int k = 0; k < kEdgeSteps; ++k) {
            const double t0 = static_cast<double>(k) / kEdgeSteps;
            const double t1 = static_cast<double>(k + 1) / kEdgeSteps;
            pushSeg(latLonHeightToECEF(latA + (latB - latA) * t0, lonA + (lonB - lonA) * t0, hKm),
                    latLonHeightToECEF(latA + (latB - latA) * t1, lonA + (lonB - lonA) * t1, hKm));
          }
        };
        pushEdge(latNW, lonNW, latNW, lonSE);
        pushEdge(latNW, lonSE, latSE, lonSE);
        pushEdge(latSE, lonSE, latSE, lonNW);
        pushEdge(latSE, lonNW, latNW, lonNW);
      };
      pushPerimeter(htKm);
      pushPerimeter(0.35);
      pushSeg(latLonHeightToECEF(latNW, lonNW, 0.35), latLonHeightToECEF(latNW, lonNW, htKm));
      pushSeg(latLonHeightToECEF(latNW, lonSE, 0.35), latLonHeightToECEF(latNW, lonSE, htKm));
      pushSeg(latLonHeightToECEF(latSE, lonSE, 0.35), latLonHeightToECEF(latSE, lonSE, htKm));
      pushSeg(latLonHeightToECEF(latSE, lonNW, 0.35), latLonHeightToECEF(latSE, lonNW, htKm));
      sg_buffer_desc fbd = {};
      fbd.usage.vertex_buffer = true;
      fbd.data = sg_range{frameVerts.data(), frameVerts.size() * sizeof(VertexPos)};
      fbd.label = "wg_llhg_frame_vb";
      gpu.heightFrameVbuf = sg_make_buffer(&fbd);
      if (gpu.heightFrameVbuf.id != SG_INVALID_ID) {
        gpu.heightFrameVertCount = static_cast<int>(frameVerts.size());
      }
    }

    if (needLegend) {
      buildLatLonGridLegendBuffer(gpu, *llg, flatMode, clampedMode, clampedDiv, clampedStep, hs);
    }
  }

  gpu.valid = (gpu.img.id != SG_INVALID_ID && gpu.texView.id != SG_INVALID_ID &&
               gpu.vbuf.id != SG_INVALID_ID && gpu.ibuf.id != SG_INVALID_ID &&
               gpu.indexCount > 0);
  if (!gpu.valid) {
    retireProduct(gpu);
    myProductCache.erase(key);
    return nullptr;
  }
  return &gpu;
}

const wg_Renderer::ShapefileGPU* wg_Renderer::getOrCreateShapefile(const std::string& shpPath)
{
  auto it = myShapefileCache.find(shpPath);
  if (it != myShapefileCache.end() && it->second.valid) {
    return &it->second;
  }

  if (myPendingShapefileReqs.find(shpPath) != myPendingShapefileReqs.end()) {
    return nullptr;
  }

  auto failIt = myFailedShapefileUntilSec.find(shpPath);
  if (failIt != myFailedShapefileUntilSec.end() && myElapsedSec < failIt->second) {
    return nullptr;
  }

  if (myBackend) {
    const RequestId reqId = myBackend->requestShapefile(shpPath);
    if (reqId != kInvalidRequestId) {
      myPendingShapefileReqs[shpPath] = reqId;
    }
  }
  return nullptr;
}

void wg_Renderer::prefetchShapefile(const std::string& shpPath)
{
  if (!myInitialized || shpPath.empty()) return;
  (void)getOrCreateShapefile(shpPath);
}

const std::vector<std::string>* wg_Renderer::getShapefileFields(const std::string& shpPath) const
{
  auto it = myShapefileCache.find(shpPath);
  if (it != myShapefileCache.end() && it->second.valid) {
    return &it->second.dbfFields;
  }
  return nullptr;
}

RgMapShapeType wg_Renderer::getShapefileType(const std::string& shpPath) const
{
  auto it = myShapefileCache.find(shpPath);
  if (it != myShapefileCache.end() && it->second.valid) {
    return it->second.shapeType;
  }
  return RgMapShapeType::Unknown;
}

const ShapefileBounds* wg_Renderer::getShapefileBounds(const std::string& shpPath) const
{
  auto it = myShapefileCache.find(shpPath);
  if (it != myShapefileCache.end() && it->second.valid && it->second.bounds.valid) {
    return &it->second.bounds;
  }
  return nullptr;
}

bool wg_Renderer::isShapefileLoading(const std::string& shpPath) const
{
  return myPendingShapefileReqs.find(shpPath) != myPendingShapefileReqs.end();
}

void wg_Renderer::onShapefileLoaded(RequestId reqId, const std::string& mapId,
                                    bool ok, RgPolylineSet&& polylines)
{
  auto pendIt = myPendingShapefileReqs.find(mapId);
  if (pendIt == myPendingShapefileReqs.end() || pendIt->second != reqId) {
    return;
  }
  myPendingShapefileReqs.erase(pendIt);

  if (!myInitialized || !ok || polylines.empty()) {
    myFailedShapefileUntilSec[mapId] = myElapsedSec + kFailedAssetRetrySec;
    return;
  }

  std::vector<VertexPos> lineVerts;
  lineVerts.reserve(polylines.segments.size() * 2);
  constexpr double kLiftKm = 0.35;
  for (const auto& seg : polylines.segments) {
    Vec3d pa = latLonHeightToECEF(seg.latA, seg.lonA, kLiftKm);
    Vec3d pb = latLonHeightToECEF(seg.latB, seg.lonB, kLiftKm);
    lineVerts.push_back({static_cast<float>(pa.x), static_cast<float>(pa.y), static_cast<float>(pa.z)});
    lineVerts.push_back({static_cast<float>(pb.x), static_cast<float>(pb.y), static_cast<float>(pb.z)});
  }

  std::vector<VertexPos> pointVerts;
  pointVerts.reserve(polylines.points.size());
  constexpr double kPointLiftKm = 0.40;
  for (const auto& pt : polylines.points) {
    Vec3d p = latLonHeightToECEF(pt.lat, pt.lon, kPointLiftKm);
    pointVerts.push_back({static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)});
  }

  if (lineVerts.empty() && pointVerts.empty()) {
    myFailedShapefileUntilSec[mapId] = myElapsedSec + kFailedAssetRetrySec;
    return;
  }

  myFailedShapefileUntilSec.erase(mapId);
  ShapefileGPU& sg = myShapefileCache[mapId];
  destroyShapefile(sg);
  sg.path = mapId;
  sg.shapeType = polylines.shapeType;
  sg.dbfFields = std::move(polylines.dbfFields);

  // Compute geographic bounding box (shortest-arc across antimeridian when needed)
  {
    ShapefileBounds& bnd = sg.bounds;
    bnd = ShapefileBounds{};
    bnd.shapeType = sg.shapeType;
    bnd.totalSegments = polylines.segments.size();
    bnd.totalPoints = polylines.points.size();

    bool haveBounds = false;
    double minLat = 90.0, maxLat = -90.0;
    double minLon180 = 180.0, maxLon180 = -180.0;
    double minLon360 = 360.0, maxLon360 = 0.0;
    auto expandBounds = [&](float lat, float lon) {
      if (!std::isfinite(lat) || !std::isfinite(lon)) return;
      if (lat < -90.0f || lat > 90.0f || lon < -180.0f || lon > 180.0f) return;
      const double dlat = static_cast<double>(lat);
      double dlon = static_cast<double>(lon);
      const double dlon360 = (dlon < 0.0) ? (dlon + 360.0) : dlon;
      if (!haveBounds) {
        minLat = maxLat = dlat;
        minLon180 = maxLon180 = dlon;
        minLon360 = maxLon360 = dlon360;
        haveBounds = true;
      } else {
        minLat = std::min(minLat, dlat);
        maxLat = std::max(maxLat, dlat);
        minLon180 = std::min(minLon180, dlon);
        maxLon180 = std::max(maxLon180, dlon);
        minLon360 = std::min(minLon360, dlon360);
        maxLon360 = std::max(maxLon360, dlon360);
      }
    };

    for (const auto& seg : polylines.segments) {
      expandBounds(seg.latA, seg.lonA);
      expandBounds(seg.latB, seg.lonB);
    }
    for (const auto& pt : polylines.points) {
      expandBounds(pt.lat, pt.lon);
    }

    if (haveBounds && (!lineVerts.empty() || !pointVerts.empty())) {
      const double span180 = maxLon180 - minLon180;
      const double span360 = maxLon360 - minLon360;
      bnd.minLat = static_cast<float>(minLat);
      bnd.maxLat = static_cast<float>(maxLat);
      bnd.centerLat = static_cast<float>(0.5 * (minLat + maxLat));
      if (span360 < span180) {
        double cLon = 0.5 * (minLon360 + maxLon360);
        if (cLon > 180.0) cLon -= 360.0;
        bnd.minLon = static_cast<float>(minLon360);
        bnd.maxLon = static_cast<float>(maxLon360);
        bnd.centerLon = static_cast<float>(cLon);
        bnd.spanLonDeg = static_cast<float>(span360);
      } else {
        bnd.minLon = static_cast<float>(minLon180);
        bnd.maxLon = static_cast<float>(maxLon180);
        bnd.centerLon = static_cast<float>(0.5 * (minLon180 + maxLon180));
        bnd.spanLonDeg = static_cast<float>(span180);
      }
      bnd.valid = true;
    }
  }

  if (!lineVerts.empty()) {
    sg_buffer_desc vbd = {};
    vbd.usage.vertex_buffer = true;
    vbd.data = sg_range{lineVerts.data(), lineVerts.size() * sizeof(VertexPos)};
    vbd.label = "wg_shp_vb";
    sg.vbuf = sg_make_buffer(&vbd);
    if (sg.vbuf.id != SG_INVALID_ID) {
      sg.vertCount = static_cast<int>(lineVerts.size());
    }
  }

  if (!pointVerts.empty()) {
    sg_buffer_desc pbd = {};
    pbd.usage.vertex_buffer = true;
    pbd.data = sg_range{pointVerts.data(), pointVerts.size() * sizeof(VertexPos)};
    pbd.label = "wg_shp_pts_vb";
    sg.pointVbuf = sg_make_buffer(&pbd);
    if (sg.pointVbuf.id != SG_INVALID_ID) {
      sg.pointCount = static_cast<int>(pointVerts.size());
    }
  }

  sg.valid = (sg.vbuf.id != SG_INVALID_ID && sg.vertCount > 0) ||
             (sg.pointVbuf.id != SG_INVALID_ID && sg.pointCount > 0);
  if (!sg.valid) {
    destroyShapefile(sg);
    myShapefileCache.erase(mapId);
    myFailedShapefileUntilSec[mapId] = myElapsedSec + kFailedAssetRetrySec;
  }
}

void wg_Renderer::renderPane(PaneFBO& fbo, const RenderPaneParams& params)
{
  if (!myInitialized || !params.camera) return;
  const int w = std::max(params.width, 1);
  const int h = std::max(params.height, 1);
  fbo.ensureSize(w, h);

  const double aspect = static_cast<double>(w) / static_cast<double>(h);
  const Mat4d vpMat = params.camera->viewProjMatrix(aspect);
  const Mat4f mvp = vpMat.toFloat();
  VsParams vsParams;
  std::memcpy(vsParams.u_mvp, mvp.m, sizeof(vsParams.u_mvp));

  // Build and upload transient stippled bounding-box vertices BEFORE sg_begin_pass()
  std::vector<VertexPosDist> outlineVerts;
  if (params.tableOutline.size() >= 2) {
    const size_t nPts = params.tableOutline.size();
    outlineVerts.reserve(std::min<size_t>(nPts * 2, kMaxOverlayVerts));
    float distAcc = 0.0f;
    for (size_t k = 0; k < nPts; ++k) {
      if (outlineVerts.size() + 2 > kMaxOverlayVerts) break;
      const Vec3d& p0 = params.tableOutline[k];
      const Vec3d& p1 = params.tableOutline[(k + 1) % nPts];

      double x0, y0, z0, w0;
      double x1, y1, z1, w1;
      vpMat.transformPoint(p0.x, p0.y, p0.z, 1.0, x0, y0, z0, w0);
      vpMat.transformPoint(p1.x, p1.y, p1.z, 1.0, x1, y1, z1, w1);

      float segPx = 4.0f;
      if (w0 > 1e-5 && w1 > 1e-5) {
        const double sx0 = (x0 / w0) * 0.5 * static_cast<double>(w);
        const double sy0 = (y0 / w0) * 0.5 * static_cast<double>(h);
        const double sx1 = (x1 / w1) * 0.5 * static_cast<double>(w);
        const double sy1 = (y1 / w1) * 0.5 * static_cast<double>(h);
        const double d = std::hypot(sx1 - sx0, sy1 - sy0);
        if (std::isfinite(d) && d < 10000.0) {
          segPx = static_cast<float>(d);
        }
      }

      outlineVerts.push_back({
        static_cast<float>(p0.x), static_cast<float>(p0.y), static_cast<float>(p0.z),
        distAcc
      });
      distAcc += segPx;
      outlineVerts.push_back({
        static_cast<float>(p1.x), static_cast<float>(p1.y), static_cast<float>(p1.z),
        distAcc
      });
    }

    if (!outlineVerts.empty()) {
      if (fbo.overlayVbuf.id == SG_INVALID_ID) {
        sg_buffer_desc obd = {};
        obd.usage.vertex_buffer = true;
        obd.usage.write_transient = true;
        obd.size = kMaxOverlayVerts * sizeof(VertexPosDist);
        obd.label = "wg_pane_overlay_vb";
        fbo.overlayVbuf = sg_make_buffer(&obd);
      }
      sg_write_buffer_desc wbd = {};
      wbd.src.data = sg_range{outlineVerts.data(), outlineVerts.size() * sizeof(VertexPosDist)};
      wbd.dst.buffer = fbo.overlayVbuf;
      wbd.dst.offset = 0;
      sg_write_buffer_transient(&wbd);
    }
  }

  // Pre-resolve GPU resources BEFORE sg_begin_pass() so buffer/image/view allocation & LRU eviction stay outside the pass
  const EarthGPU* earthGpu = nullptr;
  for (const auto& m : params.maps) {
    if (m.isEarth && m.visible && !m.url.empty()) {
      earthGpu = getOrCreateEarth(m.url);
      break;
    }
  }

  std::vector<const ProductGPU*> prodGpus(params.products.size(), nullptr);
  for (size_t pi = 0; pi < params.products.size(); ++pi) {
    const auto& layer = params.products[pi];
    if (!layer.visible || !layer.product) continue;
    prodGpus[pi] = getOrCreateProduct(*layer.product, layer.heightLayerIdx,
                                      params.flatProjection, layer.legend, params);
  }

  std::vector<const ShapefileGPU*> shpGpus(params.maps.size(), nullptr);
  for (size_t mi = 0; mi < params.maps.size(); ++mi) {
    const auto& m = params.maps[mi];
    if (m.isEarth || !m.visible || m.url.empty()) continue;
    shpGpus[mi] = getOrCreateShapefile(m.url);
  }

  sg_pass pass = {};
  pass.action.colors[0].load_action = SG_LOADACTION_CLEAR;
  pass.action.colors[0].store_action = SG_STOREACTION_STORE;
  pass.action.colors[0].clear_value = {
    std::clamp(params.bgColor[0], 0.0f, 1.0f),
    std::clamp(params.bgColor[1], 0.0f, 1.0f),
    std::clamp(params.bgColor[2], 0.0f, 1.0f),
    1.0f
  };
  pass.action.depth.load_action = SG_LOADACTION_CLEAR;
  pass.action.depth.store_action = SG_STOREACTION_DONTCARE;
  pass.action.depth.clear_value = 1.0f;
  pass.attachments.colors[0] = fbo.colorAttView;
  pass.attachments.depth_stencil = fbo.depthAttView;
  pass.label = "wg_pane_pass";

  sg_begin_pass(&pass);
  sg_apply_viewport(0, 0, w, h, true);
  sg_apply_scissor_rect(0, 0, w, h, true);

  // 0. Optional 3D Space Backdrop: Twinkling Starfield (drawn behind Earth)
  if (!params.flatProjection && params.showSpaceBackdrop) {
    renderSpaceStars(params, aspect);
  }

  // 1. Earth sphere
  if (earthGpu && earthGpu->valid &&
      earthGpu->vbuf.id != SG_INVALID_ID && earthGpu->ibuf.id != SG_INVALID_ID &&
      earthGpu->texView.id != SG_INVALID_ID && earthGpu->indexCount > 0) {
    sg_apply_pipeline(myEarthPip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = earthGpu->vbuf;
    bind.index_buffer = earthGpu->ibuf;
    bind.views[0] = earthGpu->texView;
    bind.samplers[0] = myLinearSampler;
    sg_apply_bindings(&bind);
    sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
    const float eb = std::clamp(params.earthBrightness, 0.15f, 1.0f);
    FsTintParams tint = {{eb, eb, eb, 1.0f}};
    sg_apply_uniforms(1, sg_range{&tint, sizeof(tint)});
    sg_draw(0, earthGpu->indexCount, 1);
  }

  // 1b. Subtle Atmospheric Limb Glow
  if (!params.flatProjection && params.showSpaceBackdrop && earthGpu && earthGpu->valid) {
    renderSpaceAtmosphere(params, mvp);
  }

  const bool useDepth3D = (!params.flatProjection && params.depthIntersect3D);
  const sg_pipeline activeProdPip = useDepth3D ? myProdDepthPip : myProdPip;

  auto drawSliceLayer = [&](const RenderSliceLayer& sl) {
    if (!sl.gpu || !sl.gpu->valid) return;
    if (sl.gpu->vbuf.id == SG_INVALID_ID || sl.gpu->ibuf.id == SG_INVALID_ID ||
        sl.gpu->texView.id == SG_INVALID_ID || sl.gpu->indexCount <= 0) {
      return;
    }
    sg_apply_pipeline(activeProdPip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = sl.gpu->vbuf;
    bind.index_buffer = sl.gpu->ibuf;
    bind.views[0] = sl.gpu->texView;
    bind.samplers[0] = myNearestClampSampler;
    sg_apply_bindings(&bind);
    sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
    FsTintParams tint = {{1.0f, 1.0f, 1.0f, sl.opacity}};
    sg_apply_uniforms(1, sg_range{&tint, sizeof(tint)});
    sg_draw(0, sl.gpu->indexCount, 1);

    if (sl.drawGroundBorder && sl.gpu->groundBorderVbuf.id != SG_INVALID_ID &&
        sl.gpu->groundBorderVertCount > 0) {
      sg_apply_pipeline(myLinePip);
      sg_bindings lbind = {};
      lbind.vertex_buffers[0] = sl.gpu->groundBorderVbuf;
      sg_apply_bindings(&lbind);
      sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
      FsTintParams col = {{sl.borderColor[0], sl.borderColor[1], sl.borderColor[2], sl.borderColor[3]}};
      sg_apply_uniforms(1, sg_range{&col, sizeof(col)});
      sg_draw(0, sl.gpu->groundBorderVertCount, 1);
    }
    if (sl.gpu->borderVbuf.id != SG_INVALID_ID && sl.gpu->borderVertCount > 0) {
      sg_apply_pipeline(myLinePip);
      sg_bindings lbind = {};
      lbind.vertex_buffers[0] = sl.gpu->borderVbuf;
      sg_apply_bindings(&lbind);
      sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
      FsTintParams col = {{sl.borderColor[0], sl.borderColor[1], sl.borderColor[2], sl.borderColor[3]}};
      sg_apply_uniforms(1, sg_range{&col, sizeof(col)});
      sg_draw(0, sl.gpu->borderVertCount, 1);
    }
    if (sl.gpu->highlightVbuf.id != SG_INVALID_ID && sl.gpu->highlightVertCount > 0) {
      sg_apply_pipeline(myLinePip);
      sg_bindings lbind = {};
      lbind.vertex_buffers[0] = sl.gpu->highlightVbuf;
      sg_apply_bindings(&lbind);
      sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
      FsTintParams col = {{sl.highlightColor[0], sl.highlightColor[1], sl.highlightColor[2], sl.highlightColor[3]}};
      sg_apply_uniforms(1, sg_range{&col, sizeof(col)});
      sg_draw(0, sl.gpu->highlightVertCount, 1);
    }
  };

  auto drawProductsAndCappi = [&]() {
    // Radar / Grid product layers
    for (size_t pi = 0; pi < params.products.size(); ++pi) {
      const auto& layer = params.products[pi];
      const ProductGPU* pgpu = prodGpus[pi];
      if (!pgpu || !pgpu->valid) continue;
      if (pgpu->vbuf.id == SG_INVALID_ID || pgpu->ibuf.id == SG_INVALID_ID ||
          pgpu->texView.id == SG_INVALID_ID || pgpu->indexCount <= 0) {
        continue;
      }

      const bool isRadial = (layer.product->data.kind == RgProductData::Kind::Radial);
      sg_apply_pipeline(activeProdPip);
      sg_bindings bind = {};
      bind.vertex_buffers[0] = pgpu->vbuf;
      bind.index_buffer = pgpu->ibuf;
      bind.views[0] = pgpu->texView;
      bind.samplers[0] = isRadial ? myNearestWrapUSampler : myNearestClampSampler;
      sg_apply_bindings(&bind);
      sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
      FsTintParams tint = {{1.0f, 1.0f, 1.0f, layer.opacity}};
      sg_apply_uniforms(1, sg_range{&tint, sizeof(tint)});
      sg_draw(0, pgpu->indexCount, 1);

      if (pgpu->heightFrameVbuf.id != SG_INVALID_ID && pgpu->heightFrameVertCount > 0) {
        sg_apply_pipeline(myLinePip);
        sg_bindings fbind = {};
        fbind.vertex_buffers[0] = pgpu->heightFrameVbuf;
        sg_apply_bindings(&fbind);
        sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
        FsTintParams fcol = {{ 0.45f, 0.85f, 1.0f, 0.38f * std::clamp(layer.opacity, 0.0f, 1.0f) }};
        sg_apply_uniforms(1, sg_range{&fcol, sizeof(fcol)});
        sg_draw(0, pgpu->heightFrameVertCount, 1);
      }
    }

    // 3D CAPPI slices (drawn with products so overlay stack order applies cleanly)
    for (const auto& sl : params.cappiSlices) {
      drawSliceLayer(sl);
    }
  };

  auto drawShapefileAt = [&](size_t mi) {
    if (mi >= params.maps.size() || mi >= shpGpus.size()) return;
    const auto& m = params.maps[mi];
    if (m.isEarth || !m.visible) return;
    const ShapefileGPU* shp = shpGpus[mi];
    if (!shp || !shp->valid) return;

    const FsTintParams col = {{m.r, m.g, m.b, std::clamp(m.opacity, 0.0f, 1.0f)}};
    const int lw = std::clamp(m.lineWidth, 1, 5);

    if (shp->vbuf.id != SG_INVALID_ID && shp->vertCount >= 2) {
      if (lw <= 1) {
        sg_apply_pipeline(myLinePip);
        sg_bindings bind = {};
        bind.vertex_buffers[0] = shp->vbuf;
        sg_apply_bindings(&bind);
        sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
        sg_apply_uniforms(1, sg_range{&col, sizeof(col)});
        sg_draw(0, shp->vertCount, 1);
      } else if (myLineQuadVbuf.id != SG_INVALID_ID) {
        sg_apply_pipeline(myInstThickLinePip);
        sg_bindings bind = {};
        bind.vertex_buffers[0] = myLineQuadVbuf;
        bind.vertex_buffers[1] = shp->vbuf;
        sg_apply_bindings(&bind);
        VsThickLineParams tlParams = {};
        for (int k = 0; k < 16; ++k) tlParams.u_mvp[k] = vsParams.u_mvp[k];
        tlParams.u_line_params[0] = static_cast<float>(std::max(1, params.width));
        tlParams.u_line_params[1] = static_cast<float>(std::max(1, params.height));
        tlParams.u_line_params[2] = static_cast<float>(lw);
        tlParams.u_line_params[3] = 0.0f;
        sg_apply_uniforms(0, sg_range{&tlParams, sizeof(tlParams)});
        sg_apply_uniforms(1, sg_range{&col, sizeof(col)});
        sg_draw(0, 6, shp->vertCount / 2);
      }
    }

    if (shp->pointVbuf.id != SG_INVALID_ID && shp->pointCount > 0 &&
        myPointQuadVbuf.id != SG_INVALID_ID) {
      sg_apply_pipeline(myMapPointPip);
      sg_bindings bind = {};
      bind.vertex_buffers[0] = myPointQuadVbuf;
      bind.vertex_buffers[1] = shp->pointVbuf;
      sg_apply_bindings(&bind);
      VsThickLineParams ptParams = {};
      for (int k = 0; k < 16; ++k) ptParams.u_mvp[k] = vsParams.u_mvp[k];
      ptParams.u_line_params[0] = static_cast<float>(std::max(1, params.width));
      ptParams.u_line_params[1] = static_cast<float>(std::max(1, params.height));
      ptParams.u_line_params[2] = 2.5f + 1.25f * static_cast<float>(lw);
      ptParams.u_line_params[3] = 0.0f;
      sg_apply_uniforms(0, sg_range{&ptParams, sizeof(ptParams)});
      sg_apply_uniforms(1, sg_range{&col, sizeof(col)});
      sg_draw(0, 6, shp->pointCount);
    }
  };

  auto drawLegends = [&](RgProductData::Kind targetKind) {
    for (size_t pi = 0; pi < params.products.size(); ++pi) {
      const auto& layer = params.products[pi];
      if (!layer.visible || !layer.legend || !layer.product) continue;
      const bool matchKind =
        (layer.product->data.kind == targetKind) ||
        (targetKind == RgProductData::Kind::LatLonGrid &&
         layer.product->data.kind == RgProductData::Kind::LatLonHeightGrid);
      if (!matchKind) continue;
      const ProductGPU* pgpu = prodGpus[pi];
      if (!pgpu || !pgpu->valid || pgpu->legendVbuf.id == SG_INVALID_ID || pgpu->legendVertCount <= 0) {
        continue;
      }

      const bool isLlg = (targetKind == RgProductData::Kind::LatLonGrid);
      const int rawLw = isLlg ? params.llgGridLineSize : params.legendLineSize;
      const float* legCol = isLlg ? params.llgGridColor : params.legendColor;

      sg_apply_pipeline(myThickLinePip);
      sg_bindings bind = {};
      bind.vertex_buffers[0] = pgpu->legendVbuf;
      sg_apply_bindings(&bind);
      VsThickLineParams tlParams = {};
      for (int k = 0; k < 16; ++k) tlParams.u_mvp[k] = vsParams.u_mvp[k];
      const int lw = std::clamp(rawLw, 1, 5);
      tlParams.u_line_params[0] = static_cast<float>(std::max(1, params.width));
      tlParams.u_line_params[1] = static_cast<float>(std::max(1, params.height));
      tlParams.u_line_params[2] = (lw <= 1) ? 1.25f : static_cast<float>(lw);
      tlParams.u_line_params[3] = 0.0f;
      sg_apply_uniforms(0, sg_range{&tlParams, sizeof(tlParams)});
      FsTintParams col = {{legCol[0], legCol[1], legCol[2], legCol[3]}};
      sg_apply_uniforms(1, sg_range{&col, sizeof(col)});
      sg_draw(0, pgpu->legendVertCount, 1);
    }
  };

  // 2 & 3. Ordered world-space stack (products, CAPPI slices, shapefiles, polar/grid legends)
  if (params.overlaySteps.empty()) {
    drawProductsAndCappi();
    for (size_t mi = 0; mi < params.maps.size(); ++mi) {
      drawShapefileAt(mi);
    }
    drawLegends(RgProductData::Kind::LatLonGrid);
    drawLegends(RgProductData::Kind::Radial);
  } else {
    for (const auto& step : params.overlaySteps) {
      switch (step.kind) {
        case RenderOverlayKind::Products:
          drawProductsAndCappi();
          break;
        case RenderOverlayKind::Shapefile:
          drawShapefileAt(step.mapIndex);
          break;
        case RenderOverlayKind::PolarLegend:
          drawLegends(RgProductData::Kind::Radial);
          break;
        case RenderOverlayKind::GridLegend:
          drawLegends(RgProductData::Kind::LatLonGrid);
          break;
      }
    }
  }

  // 3a. Opaque 3D Isosurfaces (drawn before VSlice curtains for clean depth intersection)
  const Vec3d camEye = params.camera->eyePos();
  auto drawIsoSurfacePass = [&](const RenderIsoSurface& iso, sg_pipeline pip,
                                float alphaScale, float fresnelBoost) {
    if (!iso.gpu || !iso.gpu->valid || iso.gpu->indexCount <= 0) return;
    sg_apply_pipeline(pip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = iso.gpu->vbuf;
    bind.index_buffer = iso.gpu->ibuf;
    sg_apply_bindings(&bind);
    VsIsoParams isoVs;
    std::memcpy(isoVs.u_mvp, vsParams.u_mvp, sizeof(isoVs.u_mvp));
    sg_apply_uniforms(0, sg_range{&isoVs, sizeof(isoVs)});
    FsIsoParams isoFs = {};
    isoFs.u_color[0] = iso.color[0];
    isoFs.u_color[1] = iso.color[1];
    isoFs.u_color[2] = iso.color[2];
    isoFs.u_color[3] = std::clamp(iso.color[3] * alphaScale, 0.0f, 1.0f);
    isoFs.u_eye_pos[0] = static_cast<float>(camEye.x);
    isoFs.u_eye_pos[1] = static_cast<float>(camEye.y);
    isoFs.u_eye_pos[2] = static_cast<float>(camEye.z);
    isoFs.u_eye_pos[3] = fresnelBoost;
    isoFs.u_up_dir[0] = 0.0f;
    isoFs.u_up_dir[1] = 0.0f;
    isoFs.u_up_dir[2] = 0.0f;
    isoFs.u_up_dir[3] = 0.0f;
    sg_apply_uniforms(1, sg_range{&isoFs, sizeof(isoFs)});
    sg_draw(0, iso.gpu->indexCount, 1);
  };

  for (const auto& iso : params.isoSurfaces) {
    if (iso.color[3] >= 0.98f) {
      drawIsoSurfacePass(iso, myIsoOpaquePip, 1.0f, 0.0f);
    }
  }

  // 3b. 3D Vertical Slice curtains
  for (const auto& sl : params.vsliceSlices) {
    drawSliceLayer(sl);
  }

  // 3c. Translucent 3D Isosurfaces (sorted high-threshold/inner to low-threshold/outer, glass backface attenuation)
  if (!params.isoSurfaces.empty()) {
    std::vector<const RenderIsoSurface*> transIsos;
    transIsos.reserve(params.isoSurfaces.size());
    for (const auto& iso : params.isoSurfaces) {
      if (iso.color[3] > 0.01f && iso.color[3] < 0.98f && iso.gpu && iso.gpu->valid) {
        transIsos.push_back(&iso);
      }
    }
    std::sort(transIsos.begin(), transIsos.end(),
              [](const RenderIsoSurface* a, const RenderIsoSurface* b) {
                if (std::abs(a->color[3] - b->color[3]) > 1e-3f) return a->color[3] > b->color[3];
                return std::abs(a->isoValue) > std::abs(b->isoValue);
              });
    for (const RenderIsoSurface* iso : transIsos) {
      drawIsoSurfacePass(*iso, myIsoTransBackPip, 0.35f, 0.12f);
      drawIsoSurfacePass(*iso, myIsoTransFrontPip, 1.0f, 0.42f);
    }
  }

  // 3d. 3D Isosurface bounding box wireframe
  if (params.isoBox.gpu && params.isoBox.gpu->boxVbuf.id != SG_INVALID_ID &&
      params.isoBox.gpu->boxVertCount > 0) {
    sg_apply_pipeline(myLinePip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = params.isoBox.gpu->boxVbuf;
    sg_apply_bindings(&bind);
    sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
    FsTintParams bcol = {{
      params.isoBox.color[0], params.isoBox.color[1],
      params.isoBox.color[2], std::clamp(params.isoBox.color[3], 0.0f, 1.0f)
    }};
    sg_apply_uniforms(1, sg_range{&bcol, sizeof(bcol)});
    sg_draw(0, params.isoBox.gpu->boxVertCount, 1);
  }

  // 4. 2D Table bounding box outline (animated white/blue stipple)
  if (!outlineVerts.empty() && fbo.overlayVbuf.id != SG_INVALID_ID) {
    sg_apply_pipeline(myStipplePip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = fbo.overlayVbuf;
    sg_apply_bindings(&bind);
    sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
    FsTintParams stipple = {{ params.stipplePhasePx, 16.0f, std::clamp(params.tableOutlineOpacity, 0.1f, 1.0f), 0.0f }};
    sg_apply_uniforms(1, sg_range{&stipple, sizeof(stipple)});
    sg_draw(0, static_cast<int>(outlineVerts.size()), 1);
  }

  // 5. Optional 3D Space Satellites, Tracks, & Blinking Beacons
  if (!params.flatProjection && params.showSpaceSatellites) {
    renderSpaceSatellites(params, vpMat);
  }

  // 6. Center North Compass (Earth-tangent 3D overlay, depth test disabled)
  if (params.showCompass) {
    renderCompass(params, vpMat);
  }

  sg_end_pass();
}

void wg_Renderer::renderIsoChart(PaneFBO& fbo, const RenderIsoChartParams& params)
{
  if (!myInitialized) return;
  const int w = std::max(params.width, 1);
  const int h = std::max(params.height, 1);
  fbo.ensureSize(w, h);

  const float hx = std::max(0.05f, params.hx);
  const float hy = std::max(0.05f, params.hy);
  const float hz = std::max(0.05f, params.hz);

  const Mat4f mvp = params.vpMat.toFloat();
  VsParams vsParams;
  std::memcpy(vsParams.u_mvp, mvp.m, sizeof(vsParams.u_mvp));

  // Build transient geometry BEFORE sg_begin_pass()
  const VertexPos floorBgVerts[6] = {
    { -hx, -hy, -0.002f }, {  hx, -hy, -0.002f }, {  hx,  hy, -0.002f },
    { -hx, -hy, -0.002f }, {  hx,  hy, -0.002f }, { -hx,  hy, -0.002f }
  };
  if (myIsoChartFloorBgVbuf.id != SG_INVALID_ID) {
    sg_write_buffer_desc wbd = {};
    wbd.src.data = sg_range{floorBgVerts, sizeof(floorBgVerts)};
    wbd.dst.buffer = myIsoChartFloorBgVbuf;
    sg_write_buffer_transient(&wbd);
  }

  const VertexPosUV floorTexVerts[6] = {
    { -hx, -hy, 0.002f, 0.0f, 0.0f }, {  hx, -hy, 0.002f, 1.0f, 0.0f }, {  hx,  hy, 0.002f, 1.0f, 1.0f },
    { -hx, -hy, 0.002f, 0.0f, 0.0f }, {  hx,  hy, 0.002f, 1.0f, 1.0f }, { -hx,  hy, 0.002f, 0.0f, 1.0f }
  };
  if (myIsoChartFloorVbuf.id != SG_INVALID_ID) {
    sg_write_buffer_desc wbd = {};
    wbd.src.data = sg_range{floorTexVerts, sizeof(floorTexVerts)};
    wbd.dst.buffer = myIsoChartFloorVbuf;
    sg_write_buffer_transient(&wbd);
  }

  std::vector<VertexPos> lineVerts;
  lineVerts.reserve(256);
  auto pushSeg = [&](float x0, float y0, float z0, float x1, float y1, float z1) {
    if (lineVerts.size() + 2 > kMaxIsoChartLineVerts) return;
    lineVerts.push_back({ x0, y0, z0 });
    lineVerts.push_back({ x1, y1, z1 });
  };

  int gridStart = 0;
  int gridCount = 0;
  if (params.showGrid) {
    const float backX = (params.eyePos.x >= 0.0) ? -hx : hx;
    const float backY = (params.eyePos.y >= 0.0) ? -hy : hy;
    const float backZ = (params.eyePos.z >= static_cast<double>(hz) * 0.5) ? 0.0f : hz;

    constexpr int kDiv = 4;
    for (int i = 1; i < kDiv; ++i) {
      const float t = static_cast<float>(i) / static_cast<float>(kDiv);
      const float vx = -hx + 2.0f * hx * t;
      const float vy = -hy + 2.0f * hy * t;
      const float vz = hz * t;

      // Floor / ceiling back face
      pushSeg(vx, -hy, backZ, vx,  hy, backZ);
      pushSeg(-hx, vy, backZ,  hx, vy, backZ);
      // X back wall
      pushSeg(backX, vy, 0.0f, backX, vy, hz);
      pushSeg(backX, -hy, vz,  backX,  hy, vz);
      // Y back wall
      pushSeg(vx, backY, 0.0f, vx, backY, hz);
      pushSeg(-hx, backY, vz,   hx, backY, vz);
    }
    gridCount = static_cast<int>(lineVerts.size()) - gridStart;
  }

  const int edgeStart = static_cast<int>(lineVerts.size());
  // Bottom rectangle
  pushSeg(-hx, -hy, 0.0f,  hx, -hy, 0.0f);
  pushSeg( hx, -hy, 0.0f,  hx,  hy, 0.0f);
  pushSeg( hx,  hy, 0.0f, -hx,  hy, 0.0f);
  pushSeg(-hx,  hy, 0.0f, -hx, -hy, 0.0f);
  // Top rectangle
  pushSeg(-hx, -hy, hz,  hx, -hy, hz);
  pushSeg( hx, -hy, hz,  hx,  hy, hz);
  pushSeg( hx,  hy, hz, -hx,  hy, hz);
  pushSeg(-hx,  hy, hz, -hx, -hy, hz);
  // 4 vertical edges
  pushSeg(-hx, -hy, 0.0f, -hx, -hy, hz);
  pushSeg( hx, -hy, 0.0f,  hx, -hy, hz);
  pushSeg( hx,  hy, 0.0f,  hx,  hy, hz);
  pushSeg(-hx,  hy, 0.0f, -hx,  hy, hz);
  const int edgeCount = static_cast<int>(lineVerts.size()) - edgeStart;

  if (!lineVerts.empty() && myIsoChartLineVbuf.id != SG_INVALID_ID) {
    sg_write_buffer_desc wbd = {};
    wbd.src.data = sg_range{lineVerts.data(), lineVerts.size() * sizeof(VertexPos)};
    wbd.dst.buffer = myIsoChartLineVbuf;
    sg_write_buffer_transient(&wbd);
  }

  sg_pass pass = {};
  pass.action.colors[0].load_action = SG_LOADACTION_CLEAR;
  pass.action.colors[0].store_action = SG_STOREACTION_STORE;
  if (params.lightTheme) {
    pass.action.colors[0].clear_value = { 0.97f, 0.975f, 0.985f, 1.0f };
  } else {
    pass.action.colors[0].clear_value = { 0.075f, 0.095f, 0.125f, 1.0f };
  }
  pass.action.depth.load_action = SG_LOADACTION_CLEAR;
  pass.action.depth.store_action = SG_STOREACTION_DONTCARE;
  pass.action.depth.clear_value = 1.0f;
  pass.attachments.colors[0] = fbo.colorAttView;
  pass.attachments.depth_stencil = fbo.depthAttView;

  sg_begin_pass(&pass);

  // 1. Subtle floor backing quad
  if (myIsoChartFloorBgVbuf.id != SG_INVALID_ID) {
    sg_apply_pipeline(myIsoChartFillPip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = myIsoChartFloorBgVbuf;
    sg_apply_bindings(&bind);
    sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
    FsTintParams bgCol = params.lightTheme
      ? FsTintParams{{ 0.90f, 0.92f, 0.95f, 0.95f }}
      : FsTintParams{{ 0.11f, 0.14f, 0.18f, 0.92f }};
    sg_apply_uniforms(1, sg_range{&bgCol, sizeof(bgCol)});
    sg_draw(0, 6, 1);
  }

  // 2. Back-wall gridlines & outer cube edges
  if (myIsoChartLineVbuf.id != SG_INVALID_ID) {
    sg_apply_pipeline(myLinePip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = myIsoChartLineVbuf;
    sg_apply_bindings(&bind);
    sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
    if (gridCount > 0) {
      FsTintParams gCol = params.lightTheme
        ? FsTintParams{{ 0.46f, 0.50f, 0.56f, 0.58f }}
        : FsTintParams{{ 0.78f, 0.85f, 0.94f, 0.48f }};
      sg_apply_uniforms(1, sg_range{&gCol, sizeof(gCol)});
      sg_draw(gridStart, gridCount, 1);
    }
    if (edgeCount > 0) {
      FsTintParams eCol = params.lightTheme
        ? FsTintParams{{ 0.28f, 0.32f, 0.38f, 0.85f }}
        : FsTintParams{{ 0.74f, 0.84f, 0.95f, 0.80f }};
      sg_apply_uniforms(1, sg_range{&eCol, sizeof(eCol)});
      sg_draw(edgeStart, edgeCount, 1);
    }
  }

  // 3. Optional 2D Floor Composite map
  if (params.showFloorMap && params.floorGpu &&
      params.floorGpu->floorTexView.id != SG_INVALID_ID &&
      myIsoChartFloorVbuf.id != SG_INVALID_ID &&
      myIsoChartFloorIbuf.id != SG_INVALID_ID) {
    sg_apply_pipeline(myProdPip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = myIsoChartFloorVbuf;
    bind.index_buffer = myIsoChartFloorIbuf;
    bind.views[0] = params.floorGpu->floorTexView;
    bind.samplers[0] = myNearestClampSampler;
    sg_apply_bindings(&bind);
    sg_apply_uniforms(0, sg_range{&vsParams, sizeof(vsParams)});
    FsTintParams tint = {{ 1.0f, 1.0f, 1.0f, 0.88f }};
    sg_apply_uniforms(1, sg_range{&tint, sizeof(tint)});
    sg_draw(0, 6, 1);
  }

  // 4 & 5. Opaque then sorted translucent 3D isosurfaces (glass backface attenuation)
  auto drawSurface = [&](const RenderIsoSurface& iso, sg_pipeline pip,
                         float alphaScale, float fresnelBoost) {
    if (!iso.gpu || !iso.gpu->valid || iso.gpu->indexCount <= 0) return;
    sg_apply_pipeline(pip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = iso.gpu->vbuf;
    bind.index_buffer = iso.gpu->ibuf;
    sg_apply_bindings(&bind);
    VsIsoParams isoVs;
    std::memcpy(isoVs.u_mvp, vsParams.u_mvp, sizeof(isoVs.u_mvp));
    sg_apply_uniforms(0, sg_range{&isoVs, sizeof(isoVs)});
    FsIsoParams isoFs = {};
    isoFs.u_color[0] = iso.color[0];
    isoFs.u_color[1] = iso.color[1];
    isoFs.u_color[2] = iso.color[2];
    isoFs.u_color[3] = std::clamp(iso.color[3] * alphaScale, 0.0f, 1.0f);
    isoFs.u_eye_pos[0] = static_cast<float>(params.eyePos.x);
    isoFs.u_eye_pos[1] = static_cast<float>(params.eyePos.y);
    isoFs.u_eye_pos[2] = static_cast<float>(params.eyePos.z);
    isoFs.u_eye_pos[3] = fresnelBoost;
    isoFs.u_up_dir[0] = 0.0f;
    isoFs.u_up_dir[1] = 0.0f;
    isoFs.u_up_dir[2] = 1.0f;
    isoFs.u_up_dir[3] = 1.0f;
    sg_apply_uniforms(1, sg_range{&isoFs, sizeof(isoFs)});
    sg_draw(0, iso.gpu->indexCount, 1);
  };

  for (const auto& iso : params.surfaces) {
    if (iso.color[3] >= 0.98f) {
      drawSurface(iso, myIsoOpaquePip, 1.0f, 0.0f);
    }
  }

  std::vector<const RenderIsoSurface*> trans;
  trans.reserve(params.surfaces.size());
  for (const auto& iso : params.surfaces) {
    if (iso.color[3] > 0.01f && iso.color[3] < 0.98f && iso.gpu && iso.gpu->valid) {
      trans.push_back(&iso);
    }
  }
  std::sort(trans.begin(), trans.end(),
            [](const RenderIsoSurface* a, const RenderIsoSurface* b) {
              if (std::abs(a->color[3] - b->color[3]) > 1e-3f) return a->color[3] > b->color[3];
              return std::abs(a->isoValue) > std::abs(b->isoValue);
            });
  for (const RenderIsoSurface* iso : trans) {
    drawSurface(*iso, myIsoTransBackPip, 0.35f, 0.12f);
    drawSurface(*iso, myIsoTransFrontPip, 1.0f, 0.42f);
  }

  sg_end_pass();
}

void wg_Renderer::initSpaceAssets()
{
  // 1. Star / Beacon Shader & Pipelines
  sg_shader_desc stsd = {};
  stsd.vertex_func.source = kStarVS;
  stsd.fragment_func.source = kStarFS;
  stsd.attrs[0].glsl_name = "a_pos";
  stsd.attrs[0].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  stsd.attrs[1].glsl_name = "a_corner_size";
  stsd.attrs[1].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  stsd.attrs[2].glsl_name = "a_color";
  stsd.attrs[2].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  stsd.attrs[3].glsl_name = "a_twinkle";
  stsd.attrs[3].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  stsd.uniform_blocks[0].stage = SG_SHADERSTAGE_VERTEX;
  stsd.uniform_blocks[0].size = sizeof(VsStarParams);
  stsd.uniform_blocks[0].glsl_uniforms[0] = { SG_UNIFORMTYPE_MAT4, 1, "u_mvp" };
  stsd.uniform_blocks[0].glsl_uniforms[1] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_params" };
  stsd.uniform_blocks[1].stage = SG_SHADERSTAGE_FRAGMENT;
  stsd.uniform_blocks[1].size = sizeof(FsTintParams);
  stsd.uniform_blocks[1].glsl_uniforms[0] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_tint" };
  stsd.label = "wg_star_shader";
  myStarShader = sg_make_shader(&stsd);

  sg_pipeline_desc stpd = {};
  stpd.shader = myStarShader;
  stpd.layout.buffers[0].stride = sizeof(VertexStarBillboard);
  stpd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  stpd.layout.attrs[0].offset = offsetof(VertexStarBillboard, x);
  stpd.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT3;
  stpd.layout.attrs[1].offset = offsetof(VertexStarBillboard, cx);
  stpd.layout.attrs[2].format = SG_VERTEXFORMAT_FLOAT3;
  stpd.layout.attrs[2].offset = offsetof(VertexStarBillboard, r);
  stpd.layout.attrs[3].format = SG_VERTEXFORMAT_FLOAT2;
  stpd.layout.attrs[3].offset = offsetof(VertexStarBillboard, phase);
  stpd.primitive_type = SG_PRIMITIVETYPE_TRIANGLES;
  stpd.cull_mode = SG_CULLMODE_NONE;
  stpd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  stpd.depth.compare = SG_COMPAREFUNC_ALWAYS;
  stpd.depth.write_enabled = false;
  stpd.color_count = 1;
  stpd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  stpd.colors[0].blend.enabled = true;
  stpd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  stpd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE;
  stpd.colors[0].blend.src_factor_alpha = SG_BLENDFACTOR_ONE;
  stpd.colors[0].blend.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  stpd.sample_count = 1;
  stpd.label = "wg_star_pip";
  myStarPip = sg_make_pipeline(&stpd);

  stpd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  stpd.label = "wg_beacon_pip";
  myBeaconPip = sg_make_pipeline(&stpd);

  // 2. Atmosphere Limb Glow Shader & Pipeline
  sg_shader_desc asd = {};
  asd.vertex_func.source = kAtmoVS;
  asd.fragment_func.source = kAtmoFS;
  asd.attrs[0].glsl_name = "a_pos";
  asd.attrs[0].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  asd.uniform_blocks[0].stage = SG_SHADERSTAGE_VERTEX;
  asd.uniform_blocks[0].size = sizeof(VsAtmoParams);
  asd.uniform_blocks[0].glsl_uniforms[0] = { SG_UNIFORMTYPE_MAT4, 1, "u_mvp" };
  asd.uniform_blocks[0].glsl_uniforms[1] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_eye" };
  asd.label = "wg_atmo_shader";
  myAtmoShader = sg_make_shader(&asd);

  sg_pipeline_desc apd = {};
  apd.shader = myAtmoShader;
  apd.layout.buffers[0].stride = sizeof(VertexPos);
  apd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  apd.layout.attrs[0].offset = 0;
  apd.index_type = SG_INDEXTYPE_UINT32;
  apd.cull_mode = SG_CULLMODE_NONE;
  apd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  apd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  apd.depth.write_enabled = false;
  apd.color_count = 1;
  apd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  apd.colors[0].blend.enabled = true;
  apd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  apd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE;
  apd.colors[0].blend.src_factor_alpha = SG_BLENDFACTOR_ONE;
  apd.colors[0].blend.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  apd.sample_count = 1;
  apd.label = "wg_atmo_pip";
  myAtmoPip = sg_make_pipeline(&apd);

  // 3. Satellite Lit Mesh Shader & Pipeline
  sg_shader_desc ssd = {};
  ssd.vertex_func.source = kSatVS;
  ssd.fragment_func.source = kSatFS;
  ssd.attrs[0].glsl_name = "a_pos";
  ssd.attrs[0].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  ssd.attrs[1].glsl_name = "a_norm";
  ssd.attrs[1].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  ssd.attrs[2].glsl_name = "a_color";
  ssd.attrs[2].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  ssd.uniform_blocks[0].stage = SG_SHADERSTAGE_VERTEX;
  ssd.uniform_blocks[0].size = sizeof(VsSatParams);
  ssd.uniform_blocks[0].glsl_uniforms[0] = { SG_UNIFORMTYPE_MAT4, 1, "u_mvp" };
  ssd.uniform_blocks[0].glsl_uniforms[1] = { SG_UNIFORMTYPE_MAT4, 1, "u_model" };
  ssd.uniform_blocks[0].glsl_uniforms[2] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_sun_dir" };
  ssd.label = "wg_sat_shader";
  mySatShader = sg_make_shader(&ssd);

  sg_pipeline_desc spd = {};
  spd.shader = mySatShader;
  spd.layout.buffers[0].stride = sizeof(VertexPosNormCol);
  spd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  spd.layout.attrs[0].offset = offsetof(VertexPosNormCol, x);
  spd.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT3;
  spd.layout.attrs[1].offset = offsetof(VertexPosNormCol, nx);
  spd.layout.attrs[2].format = SG_VERTEXFORMAT_FLOAT3;
  spd.layout.attrs[2].offset = offsetof(VertexPosNormCol, r);
  spd.primitive_type = SG_PRIMITIVETYPE_TRIANGLES;
  spd.cull_mode = SG_CULLMODE_NONE;
  spd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  spd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  spd.depth.write_enabled = true;
  spd.color_count = 1;
  spd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  spd.sample_count = 1;
  spd.label = "wg_sat_pip";
  mySatPip = sg_make_pipeline(&spd);

  // 4. Orbital Trail Shader & Pipeline
  sg_shader_desc osd = {};
  osd.vertex_func.source = kOrbitVS;
  osd.fragment_func.source = kOrbitFS;
  osd.attrs[0].glsl_name = "a_pos";
  osd.attrs[0].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  osd.attrs[1].glsl_name = "a_dist";
  osd.attrs[1].base_type = SG_SHADERATTRBASETYPE_FLOAT;
  osd.uniform_blocks[0].stage = SG_SHADERSTAGE_VERTEX;
  osd.uniform_blocks[0].size = sizeof(VsParams);
  osd.uniform_blocks[0].glsl_uniforms[0] = { SG_UNIFORMTYPE_MAT4, 1, "u_mvp" };
  osd.uniform_blocks[1].stage = SG_SHADERSTAGE_FRAGMENT;
  osd.uniform_blocks[1].size = sizeof(FsOrbitParams);
  osd.uniform_blocks[1].glsl_uniforms[0] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_color" };
  osd.uniform_blocks[1].glsl_uniforms[1] = { SG_UNIFORMTYPE_FLOAT4, 1, "u_phase" };
  osd.label = "wg_orbit_shader";
  myOrbitShader = sg_make_shader(&osd);

  sg_pipeline_desc opd = {};
  opd.shader = myOrbitShader;
  opd.layout.buffers[0].stride = sizeof(VertexPosDist);
  opd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  opd.layout.attrs[0].offset = offsetof(VertexPosDist, x);
  opd.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT;
  opd.layout.attrs[1].offset = offsetof(VertexPosDist, dist);
  opd.primitive_type = SG_PRIMITIVETYPE_LINES;
  opd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  opd.depth.compare = SG_COMPAREFUNC_LESS_EQUAL;
  opd.depth.write_enabled = false;
  opd.color_count = 1;
  opd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  opd.colors[0].blend.enabled = true;
  opd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  opd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  opd.sample_count = 1;
  opd.label = "wg_orbit_pip";
  myOrbitPip = sg_make_pipeline(&opd);

  // --- Static Geometry Buffers ---

  // A. Procedural Starfield (1700 uniform + 700 Milky Way band stars)
  {
    uint32_t rng = 0x51A7F00Du;
    auto nextFloat = [&]() -> float {
      rng ^= rng << 13;
      rng ^= rng >> 17;
      rng ^= rng << 5;
      return static_cast<float>(rng & 0xFFFFFFu) / static_cast<float>(0x1000000u);
    };

    const Vec3d galN = Vec3d(0.45, -0.62, 0.64).unit();
    const Vec3d galU = Vec3d(0.0, 0.0, 1.0).cross(galN).unit();
    const Vec3d galV = galN.cross(galU);

    constexpr int kTotalStars = 2400;
    std::vector<VertexStarBillboard> verts;
    verts.reserve(kTotalStars * 6);

    for (int i = 0; i < kTotalStars; ++i) {
      Vec3d dir;
      const bool inBand = (i >= 1700);
      if (!inBand) {
        const double z = 2.0 * nextFloat() - 1.0;
        const double phi = 2.0 * M_PI * nextFloat();
        const double r = std::sqrt(std::max(0.0, 1.0 - z * z));
        dir = Vec3d(r * std::cos(phi), r * std::sin(phi), z);
      } else {
        const double phi = 2.0 * M_PI * nextFloat();
        const double u1 = nextFloat();
        const double u2 = nextFloat();
        const double lat = (u1 + u2 - 1.0) * 0.24; // triangular concentration near galactic plane
        const double c = std::cos(lat);
        dir = (galU * (c * std::cos(phi)) + galV * (c * std::sin(phi)) + galN * std::sin(lat)).unit();
      }

      const double dist = 5.0;
      const float sx = static_cast<float>(dir.x * dist);
      const float sy = static_cast<float>(dir.y * dist);
      const float sz = static_cast<float>(dir.z * dist);

      // Realistic blackbody-inspired star colors
      const float tempPick = nextFloat();
      float cr = 1.0f, cg = 1.0f, cb = 1.0f;
      if (tempPick < 0.22f) {
        cr = 0.72f; cg = 0.85f; cb = 1.00f; // blue-white O/B/A
      } else if (tempPick < 0.62f) {
        cr = 0.96f; cg = 0.97f; cb = 1.00f; // crisp white F
      } else if (tempPick < 0.85f) {
        cr = 1.00f; cg = 0.92f; cb = 0.78f; // warm yellow-white G
      } else {
        cr = 1.00f; cg = 0.78f; cb = 0.56f; // orange-amber K
      }

      const float lum = nextFloat();
      const float brightness = inBand
        ? (0.45f + 0.50f * lum)
        : (0.45f + 0.55f * lum);
      cr *= brightness;
      cg *= brightness;
      cb *= brightness;

      float sizePx = 1.25f + std::pow(nextFloat(), 3.2f) * 3.15f;
      if (!inBand && i < 38) {
        sizePx = 3.2f + nextFloat() * 1.6f; // bright hero stars with subtle 4-point sparkle
      }
      const float phase = nextFloat() * 6.2831853f;
      const float speed = 1.2f + nextFloat() * 3.3f;

      static constexpr float kCorners[6][2] = {
        { -1.0f, -1.0f }, {  1.0f, -1.0f }, {  1.0f,  1.0f },
        { -1.0f, -1.0f }, {  1.0f,  1.0f }, { -1.0f,  1.0f }
      };
      for (int k = 0; k < 6; ++k) {
        verts.push_back({ sx, sy, sz, kCorners[k][0], kCorners[k][1], sizePx, cr, cg, cb, phase, speed });
      }
    }

    sg_buffer_desc vbd = {};
    vbd.usage.vertex_buffer = true;
    vbd.data = sg_range{verts.data(), verts.size() * sizeof(VertexStarBillboard)};
    vbd.label = "wg_star_vb";
    myStarVbuf = sg_make_buffer(&vbd);
    if (myStarVbuf.id != SG_INVALID_ID) {
      myStarVertCount = static_cast<int>(verts.size());
    }
  }

  // B. Unit Billboard Quad for Sat Beacons
  {
    static constexpr VertexStarBillboard kBeaconVerts[6] = {
      { 0.0f, 0.0f, 0.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f },
      { 0.0f, 0.0f, 0.0f,  1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f },
      { 0.0f, 0.0f, 0.0f,  1.0f,  1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f },
      { 0.0f, 0.0f, 0.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f },
      { 0.0f, 0.0f, 0.0f,  1.0f,  1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f },
      { 0.0f, 0.0f, 0.0f, -1.0f,  1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f }
    };
    sg_buffer_desc vbd = {};
    vbd.usage.vertex_buffer = true;
    vbd.data = sg_range{kBeaconVerts, sizeof(kBeaconVerts)};
    vbd.label = "wg_beacon_vb";
    myBeaconVbuf = sg_make_buffer(&vbd);
  }

  // C. Atmosphere Limb Shell Sphere
  {
    constexpr int kLatSegs = 48;
    constexpr int kLonSegs = 96;
    const double atmoR = earthRadiusKm() * 1.032;
    std::vector<VertexPos> verts;
    std::vector<uint32_t> indices;
    verts.reserve((kLatSegs + 1) * (kLonSegs + 1));
    indices.reserve(kLatSegs * kLonSegs * 6);

    for (int i = 0; i <= kLatSegs; ++i) {
      const double phi = M_PI * (static_cast<double>(i) / kLatSegs);
      const double sinP = std::sin(phi);
      const double cosP = std::cos(phi);
      for (int j = 0; j <= kLonSegs; ++j) {
        const double theta = 2.0 * M_PI * (static_cast<double>(j) / kLonSegs);
        verts.push_back({
          static_cast<float>(atmoR * sinP * std::cos(theta)),
          static_cast<float>(atmoR * sinP * std::sin(theta)),
          static_cast<float>(atmoR * cosP)
        });
      }
    }
    for (int i = 0; i < kLatSegs; ++i) {
      for (int j = 0; j < kLonSegs; ++j) {
        const uint32_t a = static_cast<uint32_t>(i * (kLonSegs + 1) + j);
        const uint32_t b = a + static_cast<uint32_t>(kLonSegs + 1);
        indices.push_back(a);
        indices.push_back(b);
        indices.push_back(a + 1);
        indices.push_back(a + 1);
        indices.push_back(b);
        indices.push_back(b + 1);
      }
    }

    sg_buffer_desc vbd = {};
    vbd.usage.vertex_buffer = true;
    vbd.data = sg_range{verts.data(), verts.size() * sizeof(VertexPos)};
    vbd.label = "wg_atmo_vb";
    myAtmoVbuf = sg_make_buffer(&vbd);

    sg_buffer_desc ibd = {};
    ibd.usage.index_buffer = true;
    ibd.data = sg_range{indices.data(), indices.size() * sizeof(uint32_t)};
    ibd.label = "wg_atmo_ib";
    myAtmoIbuf = sg_make_buffer(&ibd);
    if (myAtmoVbuf.id != SG_INVALID_ID && myAtmoIbuf.id != SG_INVALID_ID) {
      myAtmoIndexCount = static_cast<int>(indices.size());
    }
  }

  // D. Procedural Weather Satellite Mesh (Local frame: +X=wing, +Y=velocity, +Z=zenith / -Z=nadir)
  {
    std::vector<VertexPosNormCol> verts;
    auto pushBox = [&](float cx, float cy, float cz, float hx, float hy, float hz,
                       float r, float g, float b) {
      const float x0 = cx - hx, x1 = cx + hx;
      const float y0 = cy - hy, y1 = cy + hy;
      const float z0 = cz - hz, z1 = cz + hz;
      auto emitQuad = [&](float ax, float ay, float az,
                          float bx, float by, float bz,
                          float px, float py, float pz,
                          float dx, float dy, float dz,
                          float nx, float ny, float nz) {
        verts.push_back({ ax, ay, az, nx, ny, nz, r, g, b });
        verts.push_back({ bx, by, bz, nx, ny, nz, r, g, b });
        verts.push_back({ px, py, pz, nx, ny, nz, r, g, b });
        verts.push_back({ ax, ay, az, nx, ny, nz, r, g, b });
        verts.push_back({ px, py, pz, nx, ny, nz, r, g, b });
        verts.push_back({ dx, dy, dz, nx, ny, nz, r, g, b });
      };
      emitQuad(x1, y0, z0, x1, y1, z0, x1, y1, z1, x1, y0, z1,  1,  0,  0);
      emitQuad(x0, y1, z0, x0, y0, z0, x0, y0, z1, x0, y1, z1, -1,  0,  0);
      emitQuad(x0, y1, z0, x1, y1, z0, x1, y1, z1, x0, y1, z1,  0,  1,  0);
      emitQuad(x1, y0, z0, x0, y0, z0, x0, y0, z1, x1, y0, z1,  0, -1,  0);
      emitQuad(x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1,  0,  0,  1);
      emitQuad(x0, y1, z0, x1, y1, z0, x1, y0, z0, x0, y0, z0,  0,  0, -1);
    };

    // Gold MLI thermal-blanketed spacecraft bus
    pushBox(0.0f, 0.0f, 0.0f, 0.52f, 0.62f, 0.50f, 0.90f, 0.72f, 0.26f);
    // Silver instrument deck
    pushBox(0.0f, 0.0f, 0.54f, 0.46f, 0.54f, 0.08f, 0.80f, 0.84f, 0.90f);
    // Nadir Earth-observing scanner collar, dish, and feed horn (-Z)
    pushBox(0.0f, 0.0f, -0.58f, 0.34f, 0.34f, 0.10f, 0.22f, 0.25f, 0.30f);
    pushBox(0.0f, 0.0f, -0.72f, 0.46f, 0.46f, 0.05f, 0.88f, 0.90f, 0.94f);
    pushBox(0.0f, 0.0f, -0.86f, 0.09f, 0.09f, 0.14f, 0.85f, 0.70f, 0.28f);
    // Twin solar wing truss booms & silver hinges
    pushBox(-0.95f, 0.0f, 0.0f, 0.45f, 0.07f, 0.07f, 0.75f, 0.78f, 0.82f);
    pushBox( 0.95f, 0.0f, 0.0f, 0.45f, 0.07f, 0.07f, 0.75f, 0.78f, 0.82f);
    // Segmented photovoltaic solar array wings (-X and +X)
    for (int side = -1; side <= 1; side += 2) {
      const float s = static_cast<float>(side);
      pushBox(s * 1.72f, 0.0f, 0.0f, 0.55f, 0.72f, 0.04f, 0.12f, 0.32f, 0.72f);
      pushBox(s * 2.95f, 0.0f, 0.0f, 0.55f, 0.72f, 0.04f, 0.12f, 0.32f, 0.72f);
      // Silver frame bars & inter-panel hinge
      pushBox(s * 2.33f,  0.00f, 0.0f, 0.04f, 0.76f, 0.055f, 0.78f, 0.82f, 0.88f);
      pushBox(s * 2.33f,  0.74f, 0.0f, 1.20f, 0.03f, 0.055f, 0.78f, 0.82f, 0.88f);
      pushBox(s * 2.33f, -0.74f, 0.0f, 1.20f, 0.03f, 0.055f, 0.78f, 0.82f, 0.88f);
    }
    // Aft telemetry boom & zenith beacon mast
    pushBox(0.0f, -0.95f, 0.18f, 0.05f, 0.38f, 0.05f, 0.82f, 0.85f, 0.90f);
    pushBox(0.0f,  0.00f, 0.74f, 0.05f, 0.05f, 0.18f, 0.85f, 0.88f, 0.92f);

    sg_buffer_desc vbd = {};
    vbd.usage.vertex_buffer = true;
    vbd.data = sg_range{verts.data(), verts.size() * sizeof(VertexPosNormCol)};
    vbd.label = "wg_sat_vb";
    mySatVbuf = sg_make_buffer(&vbd);
    if (mySatVbuf.id != SG_INVALID_ID) {
      mySatVertCount = static_cast<int>(verts.size());
    }
  }

  // E. Unit Orbital Ring (180 segments in XY)
  {
    constexpr int kSegs = 180;
    std::vector<VertexPosDist> verts;
    verts.reserve(kSegs * 2);
    for (int i = 0; i < kSegs; ++i) {
      const float t0 = static_cast<float>(i) / static_cast<float>(kSegs);
      const float t1 = static_cast<float>(i + 1) / static_cast<float>(kSegs);
      const double a0 = t0 * 2.0 * M_PI;
      const double a1 = t1 * 2.0 * M_PI;
      verts.push_back({ static_cast<float>(std::cos(a0)), static_cast<float>(std::sin(a0)), 0.0f, t0 });
      verts.push_back({ static_cast<float>(std::cos(a1)), static_cast<float>(std::sin(a1)), 0.0f, t1 });
    }

    sg_buffer_desc vbd = {};
    vbd.usage.vertex_buffer = true;
    vbd.data = sg_range{verts.data(), verts.size() * sizeof(VertexPosDist)};
    vbd.label = "wg_orbit_vb";
    myOrbitVbuf = sg_make_buffer(&vbd);
    if (myOrbitVbuf.id != SG_INVALID_ID) {
      myOrbitVertCount = static_cast<int>(verts.size());
    }
  }
}

void wg_Renderer::destroySpaceAssets()
{
  auto destroyBuf = [](sg_buffer& b) {
    if (b.id != SG_INVALID_ID) { sg_destroy_buffer(b); b.id = SG_INVALID_ID; }
  };
  auto destroyPip = [](sg_pipeline& p) {
    if (p.id != SG_INVALID_ID) { sg_destroy_pipeline(p); p.id = SG_INVALID_ID; }
  };
  auto destroyShd = [](sg_shader& s) {
    if (s.id != SG_INVALID_ID) { sg_destroy_shader(s); s.id = SG_INVALID_ID; }
  };

  destroyBuf(myStarVbuf);
  myStarVertCount = 0;
  destroyBuf(myBeaconVbuf);
  destroyBuf(myAtmoVbuf);
  destroyBuf(myAtmoIbuf);
  myAtmoIndexCount = 0;
  destroyBuf(mySatVbuf);
  mySatVertCount = 0;
  destroyBuf(myOrbitVbuf);
  myOrbitVertCount = 0;

  destroyPip(myStarPip);
  destroyPip(myBeaconPip);
  destroyPip(myAtmoPip);
  destroyPip(mySatPip);
  destroyPip(myOrbitPip);

  destroyShd(myStarShader);
  destroyShd(myAtmoShader);
  destroyShd(mySatShader);
  destroyShd(myOrbitShader);
}

void wg_Renderer::renderSpaceStars(const RenderPaneParams& params, double aspect)
{
  if (myStarVbuf.id == SG_INVALID_ID || myStarVertCount <= 0) return;

  const Vec3d lookDir = (params.camera->refPos() - params.camera->eyePos()).unit();
  const Mat4d starView = Mat4d::lookAt(Vec3d(0.0, 0.0, 0.0), lookDir, params.camera->upVec());
  const Mat4d starProj = Mat4d::perspective(params.camera->fovDeg(), aspect, 0.1, 20.0);
  const Mat4f starMvp = starProj.multiply(starView).toFloat();

  sg_apply_pipeline(myStarPip);
  sg_bindings bind = {};
  bind.vertex_buffers[0] = myStarVbuf;
  sg_apply_bindings(&bind);

  VsStarParams vp = {};
  std::memcpy(vp.u_mvp, starMvp.m, sizeof(vp.u_mvp));
  vp.u_params[0] = static_cast<float>(std::max(1, params.width));
  vp.u_params[1] = static_cast<float>(std::max(1, params.height));
  vp.u_params[2] = static_cast<float>(myElapsedSec);
  vp.u_params[3] = 1.0f;
  sg_apply_uniforms(0, sg_range{&vp, sizeof(vp)});

  FsTintParams tint = {{ 1.0f, 1.0f, 1.0f, 1.0f }};
  sg_apply_uniforms(1, sg_range{&tint, sizeof(tint)});
  sg_draw(0, myStarVertCount, 1);
}

void wg_Renderer::renderSpaceAtmosphere(const RenderPaneParams& params, const Mat4f& mvp)
{
  if (myAtmoVbuf.id == SG_INVALID_ID || myAtmoIbuf.id == SG_INVALID_ID || myAtmoIndexCount <= 0) return;

  const double camH = params.camera->heightKm();
  const float zoomT = static_cast<float>(std::clamp((camH - 400.0) / 5000.0, 0.0, 1.0));
  const float intensity = 0.55f + 0.60f * zoomT;
  const Vec3d eye = params.camera->eyePos();

  sg_apply_pipeline(myAtmoPip);
  sg_bindings bind = {};
  bind.vertex_buffers[0] = myAtmoVbuf;
  bind.index_buffer = myAtmoIbuf;
  sg_apply_bindings(&bind);

  VsAtmoParams ap = {};
  std::memcpy(ap.u_mvp, mvp.m, sizeof(ap.u_mvp));
  ap.u_eye[0] = static_cast<float>(eye.x);
  ap.u_eye[1] = static_cast<float>(eye.y);
  ap.u_eye[2] = static_cast<float>(eye.z);
  ap.u_eye[3] = intensity;
  sg_apply_uniforms(0, sg_range{&ap, sizeof(ap)});
  sg_draw(0, myAtmoIndexCount, 1);
}

void wg_Renderer::renderSpaceSatellites(const RenderPaneParams& params, const Mat4d& vpMat)
{
  if (mySatVbuf.id == SG_INVALID_ID || mySatVertCount <= 0 ||
      myOrbitVbuf.id == SG_INVALID_ID || myOrbitVertCount <= 0 ||
      myBeaconVbuf.id == SG_INVALID_ID) {
    return;
  }

  const double camH = params.camera->heightKm();
  const float satFade = static_cast<float>(std::clamp((camH - 550.0) / 1450.0, 0.0, 1.0));
  if (satFade <= 0.01f) return;

  const double er = earthRadiusKm();
  const float scaleKm = static_cast<float>(std::clamp(camH * 0.022, 24.0, 220.0));
  const Mat4f vpFloat = vpMat.toFloat();
  const Vec3d sunDir = Vec3d(0.62, -0.58, 0.53).unit();

  struct SatSpec
  {
    double altKm;
    double incDeg;
    double raanDeg;
    double periodSec;
    double phase0;
    float trackR, trackG, trackB;
    float strobeR, strobeG, strobeB;
    double strobePeriodSec;
  };
  static constexpr SatSpec kSats[2] = {
    {  950.0, 82.0,  28.0, 56.0, 0.12, 0.25f, 0.85f, 1.00f, 0.45f, 0.95f, 1.00f, 1.8 },
    { 1650.0, 48.0, 145.0, 84.0, 0.62, 1.00f, 0.72f, 0.25f, 1.00f, 0.40f, 0.20f, 2.3 }
  };

  auto makeBasisMatrix = [](const Vec3d& origin, const Vec3d& bx, const Vec3d& by, const Vec3d& bz, double s) -> Mat4d {
    Mat4d M = Mat4d::identity();
    M.m[0] = bx.x * s; M.m[1] = bx.y * s; M.m[2]  = bx.z * s;
    M.m[4] = by.x * s; M.m[5] = by.y * s; M.m[6]  = by.z * s;
    M.m[8] = bz.x * s; M.m[9] = bz.y * s; M.m[10] = bz.z * s;
    M.m[12] = origin.x; M.m[13] = origin.y; M.m[14] = origin.z;
    return M;
  };

  auto drawBeacon = [&](const Vec3d& pos, float cr, float cg, float cb, float alpha, float sizePx) {
    if (alpha <= 0.01f) return;
    sg_apply_pipeline(myBeaconPip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = myBeaconVbuf;
    sg_apply_bindings(&bind);

    Mat4d T = Mat4d::identity();
    T.m[12] = pos.x; T.m[13] = pos.y; T.m[14] = pos.z;
    const Mat4f mvp = vpMat.multiply(T).toFloat();

    VsStarParams bp = {};
    std::memcpy(bp.u_mvp, mvp.m, sizeof(bp.u_mvp));
    bp.u_params[0] = static_cast<float>(std::max(1, params.width));
    bp.u_params[1] = static_cast<float>(std::max(1, params.height));
    bp.u_params[2] = static_cast<float>(myElapsedSec);
    bp.u_params[3] = sizePx;
    sg_apply_uniforms(0, sg_range{&bp, sizeof(bp)});

    FsTintParams tint = {{ cr, cg, cb, alpha }};
    sg_apply_uniforms(1, sg_range{&tint, sizeof(tint)});
    sg_draw(0, 6, 1);
  };

  for (const auto& sat : kSats) {
    const double inc = degToRad(sat.incDeg);
    const double raan = degToRad(sat.raanDeg);
    const Vec3d orbitX(std::cos(raan), std::sin(raan), 0.0);
    const Vec3d orbitY(-std::sin(raan) * std::cos(inc), std::cos(raan) * std::cos(inc), std::sin(inc));
    const Vec3d orbitZ = orbitX.cross(orbitY).unit();

    const double orbitR = er + sat.altKm;
    double phase01 = std::fmod(sat.phase0 + myElapsedSec / sat.periodSec, 1.0);
    if (phase01 < 0.0) phase01 += 1.0;
    const double theta = phase01 * 2.0 * M_PI;

    // 1. Orbital track with comet-like trailing glow + subtle dashed full ring
    {
      const Mat4d orbModel = makeBasisMatrix(Vec3d(0.0, 0.0, 0.0), orbitX, orbitY, orbitZ, orbitR);
      const Mat4f orbMvp = vpMat.multiply(orbModel).toFloat();
      sg_apply_pipeline(myOrbitPip);
      sg_bindings bind = {};
      bind.vertex_buffers[0] = myOrbitVbuf;
      sg_apply_bindings(&bind);
      VsParams vp = {};
      std::memcpy(vp.u_mvp, orbMvp.m, sizeof(vp.u_mvp));
      sg_apply_uniforms(0, sg_range{&vp, sizeof(vp)});
      FsOrbitParams fp = {};
      fp.u_color[0] = sat.trackR;
      fp.u_color[1] = sat.trackG;
      fp.u_color[2] = sat.trackB;
      fp.u_color[3] = satFade;
      fp.u_phase[0] = static_cast<float>(phase01);
      fp.u_phase[1] = 0.28f;
      fp.u_phase[2] = 72.0f;
      fp.u_phase[3] = 0.0f;
      sg_apply_uniforms(1, sg_range{&fp, sizeof(fp)});
      sg_draw(0, myOrbitVertCount, 1);
    }

    // 2. 3D Satellite mesh (nadir -Z toward Earth, +X solar wings along orbit normal, +Y velocity tangent)
    const Vec3d radial = (orbitX * std::cos(theta) + orbitY * std::sin(theta)).unit();
    const Vec3d tangent = (-orbitX * std::sin(theta) + orbitY * std::cos(theta)).unit();
    const Vec3d wingAxis = orbitZ;
    const Vec3d satPos = radial * orbitR;

    {
      const Mat4d satModel = makeBasisMatrix(satPos, wingAxis, tangent, radial, static_cast<double>(scaleKm));
      const Mat4f satModelF = satModel.toFloat();
      const Mat4f satMvp = vpMat.multiply(satModel).toFloat();
      sg_apply_pipeline(mySatPip);
      sg_bindings bind = {};
      bind.vertex_buffers[0] = mySatVbuf;
      sg_apply_bindings(&bind);
      VsSatParams sp = {};
      std::memcpy(sp.u_mvp, satMvp.m, sizeof(sp.u_mvp));
      std::memcpy(sp.u_model, satModelF.m, sizeof(sp.u_model));
      sp.u_sun_dir[0] = static_cast<float>(sunDir.x);
      sp.u_sun_dir[1] = static_cast<float>(sunDir.y);
      sp.u_sun_dir[2] = static_cast<float>(sunDir.z);
      sp.u_sun_dir[3] = 0.0f;
      sg_apply_uniforms(0, sg_range{&sp, sizeof(sp)});
      sg_draw(0, mySatVertCount, 1);
    }
    (void)vpFloat;

    // 3. Double-pulse strobe beacon on zenith mast + subtle wingtip navigation lights
    const double cyc = std::fmod(myElapsedSec + sat.phase0 * 3.0, sat.strobePeriodSec) / sat.strobePeriodSec;
    float pulse = 0.25f;
    if (cyc < 0.09 || (cyc > 0.16 && cyc < 0.25)) {
      pulse = 1.0f;
    }
    drawBeacon(satPos + radial * (0.95 * scaleKm),
               sat.strobeR, sat.strobeG, sat.strobeB,
               satFade * pulse, 6.0f + 9.0f * pulse);
    drawBeacon(satPos - wingAxis * (3.55 * scaleKm), 1.0f, 0.25f, 0.20f, satFade * 0.72f, 4.5f);
    drawBeacon(satPos + wingAxis * (3.55 * scaleKm), 0.25f, 1.0f, 0.45f, satFade * 0.72f, 4.5f);
  }
}

void wg_Renderer::initCompassAssets()
{
  sg_pipeline_desc fpd = {};
  fpd.shader = myLineShader;
  fpd.layout.buffers[0].stride = sizeof(VertexPos);
  fpd.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
  fpd.layout.attrs[0].offset = 0;
  fpd.primitive_type = SG_PRIMITIVETYPE_TRIANGLES;
  fpd.cull_mode = SG_CULLMODE_NONE;
  fpd.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
  fpd.depth.compare = SG_COMPAREFUNC_ALWAYS;
  fpd.depth.write_enabled = false;
  fpd.color_count = 1;
  fpd.colors[0].pixel_format = SG_PIXELFORMAT_RGBA8;
  fpd.colors[0].blend.enabled = true;
  fpd.colors[0].blend.src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA;
  fpd.colors[0].blend.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  fpd.colors[0].blend.src_factor_alpha = SG_BLENDFACTOR_ONE;
  fpd.colors[0].blend.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  fpd.sample_count = 1;
  fpd.label = "wg_compass_fill_pip";
  myCompassFillPip = sg_make_pipeline(&fpd);

  sg_pipeline_desc opd = fpd;
  opd.primitive_type = SG_PRIMITIVETYPE_LINES;
  opd.label = "wg_compass_outline_pip";
  myCompassOutlinePip = sg_make_pipeline(&opd);

  // Exact polygon vertices from wxDisplay wd_Compass.cpp
  static constexpr VertexPos A[7] = {
    {   0.0f, 12.0f, 0.0f }, // A0
    { -10.0f,  5.0f, 0.0f }, // A1
    {  -3.0f,  5.0f, 0.0f }, // A2
    {  -3.0f,  2.0f, 0.0f }, // A3
    {   3.0f,  2.0f, 0.0f }, // A4
    {   3.0f,  5.0f, 0.0f }, // A5
    {  10.0f,  5.0f, 0.0f }  // A6
  };
  static constexpr VertexPos N[10] = {
    { -4.0f,   0.0f, 0.0f }, // N0
    { -9.0f,   0.0f, 0.0f }, // N1
    { -9.0f, -15.0f, 0.0f }, // N2
    { -4.0f, -15.0f, 0.0f }, // N3
    { -4.0f,  -7.0f, 0.0f }, // N4
    {  4.0f, -15.0f, 0.0f }, // N5
    {  9.0f, -15.0f, 0.0f }, // N6
    {  9.0f,   0.0f, 0.0f }, // N7
    {  4.0f,   0.0f, 0.0f }, // N8
    {  4.0f,  -8.0f, 0.0f }  // N9
  };

  static constexpr VertexPos kFillVerts[] = {
    // Arrow (5 CCW triangles)
    A[0], A[1], A[2],
    A[0], A[2], A[5],
    A[0], A[5], A[6],
    A[2], A[3], A[4],
    A[2], A[4], A[5],
    // Letter 'N' (8 CCW triangles)
    N[1], N[2], N[3],
    N[1], N[3], N[4],
    N[1], N[4], N[0],
    N[0], N[4], N[5],
    N[0], N[5], N[9],
    N[8], N[9], N[7],
    N[9], N[5], N[7],
    N[5], N[6], N[7]
  };
  static constexpr VertexPos kOutlineVerts[] = {
    // Arrow boundary (7 segments)
    A[0], A[1], A[1], A[2], A[2], A[3], A[3], A[4], A[4], A[5], A[5], A[6], A[6], A[0],
    // Letter 'N' boundary (10 segments)
    N[0], N[1], N[1], N[2], N[2], N[3], N[3], N[4], N[4], N[5],
    N[5], N[6], N[6], N[7], N[7], N[8], N[8], N[9], N[9], N[0]
  };

  sg_buffer_desc fbd = {};
  fbd.usage.vertex_buffer = true;
  fbd.data = sg_range{kFillVerts, sizeof(kFillVerts)};
  fbd.label = "wg_compass_fill_vb";
  myCompassFillVbuf = sg_make_buffer(&fbd);
  if (myCompassFillVbuf.id != SG_INVALID_ID) {
    myCompassFillVertCount = static_cast<int>(sizeof(kFillVerts) / sizeof(kFillVerts[0]));
  }

  sg_buffer_desc obd = {};
  obd.usage.vertex_buffer = true;
  obd.data = sg_range{kOutlineVerts, sizeof(kOutlineVerts)};
  obd.label = "wg_compass_outline_vb";
  myCompassOutlineVbuf = sg_make_buffer(&obd);
  if (myCompassOutlineVbuf.id != SG_INVALID_ID) {
    myCompassOutlineVertCount = static_cast<int>(sizeof(kOutlineVerts) / sizeof(kOutlineVerts[0]));
  }
}

void wg_Renderer::destroyCompassAssets()
{
  if (myCompassFillVbuf.id != SG_INVALID_ID) {
    sg_destroy_buffer(myCompassFillVbuf);
    myCompassFillVbuf.id = SG_INVALID_ID;
  }
  myCompassFillVertCount = 0;
  if (myCompassOutlineVbuf.id != SG_INVALID_ID) {
    sg_destroy_buffer(myCompassOutlineVbuf);
    myCompassOutlineVbuf.id = SG_INVALID_ID;
  }
  myCompassOutlineVertCount = 0;
  if (myCompassFillPip.id != SG_INVALID_ID) {
    sg_destroy_pipeline(myCompassFillPip);
    myCompassFillPip.id = SG_INVALID_ID;
  }
  if (myCompassOutlinePip.id != SG_INVALID_ID) {
    sg_destroy_pipeline(myCompassOutlinePip);
    myCompassOutlinePip.id = SG_INVALID_ID;
  }
}

void wg_Renderer::renderCompass(const RenderPaneParams& params, const Mat4d& vpMat)
{
  if (!params.camera ||
      myCompassFillPip.id == SG_INVALID_ID || myCompassOutlinePip.id == SG_INVALID_ID ||
      myCompassFillVbuf.id == SG_INVALID_ID || myCompassOutlineVbuf.id == SG_INVALID_ID ||
      myCompassFillVertCount <= 0 || myCompassOutlineVertCount <= 0) {
    return;
  }

  Vec3d compassPos = params.camera->refPos();
  if (compassPos.norm() < 5.0) {
    compassPos = params.camera->eyePos().unit() * earthRadiusKm();
  }

  const Vec3d OC = compassPos.unit();
  const Vec3d oxRaw = Vec3d(0.0, 0.0, 1.0).cross(OC);
  const Vec3d ox = (oxRaw.norm2() > 1e-12) ? oxRaw.unit() : Vec3d(1.0, 0.0, 0.0);
  const Vec3d oy = OC.cross(ox).unit();

  const double d = (compassPos - params.camera->eyePos()).norm();
  const double fovRad = degToRad(params.camera->fovDeg());
  const double kmPerPx = (2.0 * d * std::tan(fovRad * 0.5)) /
                         std::max(static_cast<double>(params.height), 1.0);
  const double scale = kmPerPx * std::clamp(static_cast<double>(params.compassScale), 0.5, 2.5);
  if (scale <= 1e-9 || !std::isfinite(scale)) return;

  Mat4d modelMat = Mat4d::identity();
  modelMat.m[0] = ox.x * scale;  modelMat.m[1] = ox.y * scale;  modelMat.m[2]  = ox.z * scale;
  modelMat.m[4] = oy.x * scale;  modelMat.m[5] = oy.y * scale;  modelMat.m[6]  = oy.z * scale;
  modelMat.m[8] = OC.x * scale;  modelMat.m[9] = OC.y * scale;  modelMat.m[10] = OC.z * scale;
  modelMat.m[12] = compassPos.x; modelMat.m[13] = compassPos.y; modelMat.m[14] = compassPos.z;

  // Multiply in double precision before converting to float32 to avoid jitter near Earth surface
  const Mat4f mvp = vpMat.multiply(modelMat).toFloat();
  VsParams compassVs;
  std::memcpy(compassVs.u_mvp, mvp.m, sizeof(compassVs.u_mvp));

  {
    sg_apply_pipeline(myCompassFillPip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = myCompassFillVbuf;
    sg_apply_bindings(&bind);
    sg_apply_uniforms(0, sg_range{&compassVs, sizeof(compassVs)});
    const FsTintParams white = {{ 1.0f, 1.0f, 1.0f, 1.0f }};
    sg_apply_uniforms(1, sg_range{&white, sizeof(white)});
    sg_draw(0, myCompassFillVertCount, 1);
  }

  {
    sg_apply_pipeline(myCompassOutlinePip);
    sg_bindings bind = {};
    bind.vertex_buffers[0] = myCompassOutlineVbuf;
    sg_apply_bindings(&bind);
    sg_apply_uniforms(0, sg_range{&compassVs, sizeof(compassVs)});
    const FsTintParams black = {{ 0.0f, 0.0f, 0.0f, 1.0f }};
    sg_apply_uniforms(1, sg_range{&black, sizeof(black)});
    sg_draw(0, myCompassOutlineVertCount, 1);
  }
}

} // namespace w2sdl
