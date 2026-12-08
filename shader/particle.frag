#version 450

// The texture of the template (eCParticle_PS ImageOrMaterialFileName) times its colour and alpha. How it is put over
// what is behind it is the pipeline's (DrawStyle: blended or added, src/viewer.cpp).
layout(binding = 0) uniform sampler2D tex;

layout(location = 0) in vec3  inColor;
layout(location = 1) in vec2  inUV;
layout(location = 2) in float inAlpha;

layout(location = 0) out vec4 outColor;

void main() {
  vec4 t = texture(tex, inUV);
  float a = t.a * inAlpha;
  if(a < 0.01)
    discard;
  outColor = vec4(t.rgb * inColor, a);
  }
