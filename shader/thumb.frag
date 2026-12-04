#version 450

layout(binding = 0) uniform sampler2D tex;

layout(location = 0) in  vec2 inUv;
layout(location = 1) in  vec3 inNormal;
layout(location = 0) out vec4 outColor;

void main() {
  vec4 t = texture(tex, inUv);
  if(t.a < 0.3)
    discard;
  vec3  n = normalize(inNormal);
  float l = max(dot(n, normalize(vec3(-0.4, 0.8, 0.6))), 0.0) * 0.8 + 0.35 + max(-n.z, 0.0) * 0.1;
  vec3  c = t.rgb * l * 1.25;
  outColor = vec4(clamp(c, 0.0, 1.0), 1.0);
  }
