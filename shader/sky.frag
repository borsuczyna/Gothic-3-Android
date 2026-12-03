#version 450

layout(push_constant, std140) uniform Push {
  vec4 right;
  vec4 up;
  vec4 fwd;
  vec4 sun;
  } push;

layout(location = 0) in vec3 inDir;
layout(location = 0) out vec4 outColor;

// the horizon colour is the colour of the fog of the world (shader/mesh.frag)
const vec3 horizon = vec3(0.62, 0.72, 0.85);
const vec3 zenith  = vec3(0.24, 0.42, 0.74);
const vec3 ground  = vec3(0.50, 0.56, 0.62);


// clouds: value noise layered (fbm) on a plane high above, drifting with the time
float hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
  }
float vnoise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash12(i), hash12(i + vec2(1, 0)), u.x), mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), u.x), u.y);
  }
float fbm(vec2 p) {
  float v = 0.0, a = 0.5;
  // each layer turned: the grid of the noise does not line up into straight creases
  const mat2 r = mat2(1.6, 1.2, -1.2, 1.6);
  for(int i = 0; i < 5; ++i) { v += a * vnoise(p); p = r * p + vec2(1.7, 9.2); a *= 0.5; }
  return v;
  }
// coverage 0..1 of the clouds in the direction d (d.y > 0)
float cloudCover(vec3 d, float time) {
  vec2  p = d.xz / max(d.y, 0.05) * 0.9 + vec2(time * 0.006, time * 0.002);
  float n = fbm(p);
  return smoothstep(0.45, 0.80, n) * smoothstep(0.02, 0.25, d.y);
  }
vec3 withClouds(vec3 sky, vec3 d, vec3 sunD, float time) {
  if(d.y <= 0.0)
    return sky;
  float c  = cloudCover(d, time);
  float lit = 0.75 + 0.25 * max(dot(d, sunD), 0.0);
  vec3  col = mix(vec3(0.70, 0.73, 0.78), vec3(1.0, 0.98, 0.95), lit);
  return mix(sky, col, c * 0.9);
  }

void main() {
  vec3  d = normalize(inDir);
  float h = d.y;
  vec3  c = h > 0.0 ? mix(horizon, zenith, pow(clamp(h, 0.0, 1.0), 0.55)) : mix(horizon, ground, clamp(-h * 4.0, 0.0, 1.0));
  float s = max(dot(d, normalize(push.sun.xyz)), 0.0);
  c += vec3(1.0, 0.9, 0.7) * (pow(s, 900.0) * 4.0 + pow(s, 24.0) * 0.25);   // sun disc and glow
  c  = withClouds(c, d, normalize(push.sun.xyz), push.sun.w);
  outColor = vec4(c, 1.0);
  }
