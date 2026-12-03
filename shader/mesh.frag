#version 450

layout(binding = 0) uniform sampler2D diffuse;

layout(location = 0) in vec3  inNormal;
layout(location = 1) in vec2  inUV;
layout(location = 2) in float inCutoff;
layout(location = 3) in float inFog;

layout(location = 0) out vec4 outColor;

const vec3 sunDir   = normalize(vec3(0.4, 0.8, 0.3));
const vec3 sunColor = vec3(1.0, 0.95, 0.85);
const vec3 ambient  = vec3(0.42, 0.45, 0.5);
const vec3 skyColor = vec3(0.62, 0.72, 0.85);

void main() {
  vec4 tex = texture(diffuse, inUV);
  if(inCutoff > 0.0 && tex.a < inCutoff)
    discard;
  vec3  n     = normalize(inNormal);
  float light = max(dot(n, sunDir), 0.0);
  vec3  color = tex.rgb * (ambient + sunColor * light);
  outColor = vec4(mix(color, skyColor, inFog), 1.0);
  }
