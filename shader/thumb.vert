#version 450

// An item in the inventory: its model, lit by a lamp from the front left (no world, no shadows)
layout(push_constant, std140) uniform Push {
  mat4 mvp;
  mat4 model;
  } push;

layout(location = 0) in vec3  inPos;
layout(location = 1) in vec3  inNormal;
layout(location = 2) in vec2  inUv;
layout(location = 3) in float inAO;
layout(location = 4) in float inBlend;

layout(location = 0) out vec2 outUv;
layout(location = 1) out vec3 outNormal;

void main() {
  gl_Position = push.mvp * vec4(inPos, 1.0);
  outUv       = inUv + vec2(inAO, inBlend) * 0.0;   // all inputs used: the layout of g3::Vertex
  outNormal   = (vec4(inNormal, 0.0) * push.model).xyz;
  }
