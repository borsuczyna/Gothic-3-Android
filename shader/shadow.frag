#version 450

// Shadow map: depth only; alpha-tested surfaces (leaves, grass, fences) cut their holes into the shadow too.
layout(binding = 0) uniform sampler2D diffuse;

layout(location = 1) in vec2  inUV;
layout(location = 2) in float inCutoff;

void main() {
  if(inCutoff > 0.0 && texture(diffuse, inUV).a < (inCutoff > 2.0 ? inCutoff - 2.0 : inCutoff > 1.0 ? inCutoff - 1.0 : inCutoff))
    discard;
  }
