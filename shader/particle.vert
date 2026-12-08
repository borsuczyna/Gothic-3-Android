#version 450

// The particles of the effects of the game (src/particles.cpp, Fix 494): quads built on the CPU in world space,
// g3::Vertex reused: normal = colour (ColorScale), uv = the frame of the texture, ao = alpha (fades, ColorScale)
layout(push_constant, std140) uniform Push {
  mat4 viewProj;   // row vectors, uploaded raw like the other matrices
  } push;

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inUV;
layout(location = 3) in float inAlpha;
layout(location = 4) in float inUnused;

layout(location = 0) out vec3  outColor;
layout(location = 1) out vec2  outUV;
layout(location = 2) out float outAlpha;

void main() {
  gl_Position = push.viewProj * vec4(inPos, 1.0);
  outColor = inColor;
  outUV    = inUV;
  outAlpha = inAlpha;
  }
