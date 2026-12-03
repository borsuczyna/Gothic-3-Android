#version 450

// Matrices are the game's row-major matrices uploaded unchanged (see src/mat.h).
layout(push_constant, std140) uniform Push {
  mat4 mvp;
  mat4 model;   // model[0][3] = alpha cutoff, model[1][3] = fog distance, model[2][3] = uv scale
  } push;

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in float inAO;
layout(location = 4) in float inBlend;

layout(location = 0) out vec3  outNormal;
layout(location = 1) out vec2  outUV;
layout(location = 2) out float outCutoff;
layout(location = 3) out float outFog;
layout(location = 4) out float outAO;
layout(location = 5) out float outWater;
layout(location = 6) out float outBlend;
layout(location = 7) out vec3  outWorld;

void main() {
  gl_Position = push.mvp * vec4(inPos, 1.0);
  outNormal   = mat3(push.model) * inNormal;
  outUV       = inUV * push.model[2][3];
  outAO       = inAO;
  outWater    = push.model[3][3];
  outBlend    = inBlend;
  // the game matrix read as a GLSL matrix gives the world position in xyz (w holds flags, see src/world.cpp)
  outWorld    = (push.model * vec4(inPos, 1.0)).xyz;
  outCutoff   = push.model[0][3];
  float fogDist = max(push.model[1][3], 1.0);
  outFog      = clamp((gl_Position.w - fogDist*0.6) / (fogDist*0.4), 0.0, 1.0);
  }
