#version 450

// A procedural flame, added to what is behind it: hot white-yellow at its root, orange to red at its tips,
// licking and flickering with the time; a soft glow around it.
layout(push_constant, std140) uniform Push {
  mat4 viewProj;
  vec4 pos;
  vec4 color;
  vec4 right;
  vec4 up;
  } push;

layout(location = 0) in  vec2 inUv;
layout(location = 0) out vec4 outColor;

float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
  }

void main() {
  float t    = push.right.w + push.color.w;
  float y    = inUv.y;
  // the flame rises: noise scrolls up, stronger towards the tip
  float n    = noise(vec2(inUv.x * 3.0, y * 4.0 - t * 3.5)) * 0.6 + noise(vec2(inUv.x * 7.0, y * 9.0 - t * 6.0)) * 0.4;
  float wob  = (n - 0.5) * 0.55 * y;
  float x    = inUv.x + wob;
  // tongue shape: wide at the base, a point at the top
  float width = (1.0 - y) * (0.55 + 0.45 * (1.0 - y)) * 0.9;
  float body  = clamp(1.0 - abs(x) / max(width, 0.01), 0.0, 1.0);
  body *= clamp((1.0 - y) * 1.6 - (1.0 - n) * 0.5, 0.0, 1.0);
  body  = pow(body, 0.7);
  float core = pow(body, 3.0);
  vec3  col  = mix(vec3(0.9, 0.18, 0.02), vec3(1.0, 0.6, 0.15), body);
  col = mix(col, vec3(1.0, 0.95, 0.75), core);
  col *= push.color.rgb * 1.2;
  // a soft glow around the base
  float glow = exp(-length(vec2(inUv.x * 1.4, (y - 0.2) * 1.8)) * 3.0) * 0.25;
  float a    = clamp(body + glow, 0.0, 1.0);
  if(a < 0.01)
    discard;
  outColor = vec4(col * (body * 1.4) + push.color.rgb * vec3(1.0, 0.55, 0.2) * glow, a);
  }
