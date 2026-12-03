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

void main() {
  vec3  d = normalize(inDir);
  float h = d.y;
  vec3  c = h > 0.0 ? mix(horizon, zenith, pow(clamp(h, 0.0, 1.0), 0.55)) : mix(horizon, ground, clamp(-h * 4.0, 0.0, 1.0));
  float s = max(dot(d, normalize(push.sun.xyz)), 0.0);
  c += vec3(1.0, 0.9, 0.7) * (pow(s, 900.0) * 4.0 + pow(s, 24.0) * 0.25);   // sun disc and glow
  outColor = vec4(c, 1.0);
  }
