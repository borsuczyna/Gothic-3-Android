#version 450

// A flame: a quad facing the camera, made from the vertex index (no vertex buffer)
layout(push_constant, std140) uniform Push {
  mat4 viewProj;   // row vectors, uploaded raw like the other matrices
  vec4 pos;        // xyz: foot of the flame, w: height (cm)
  vec4 color;      // rgb, w: seed
  vec4 right;      // xyz: camera right, w: time (s)
  vec4 up;         // xyz: world up for the flame
  } push;

layout(location = 0) out vec2 outUv;

void main() {
  const vec2 c[6] = vec2[](vec2(-1,0),vec2(1,0),vec2(1,1),vec2(-1,0),vec2(1,1),vec2(-1,1));
  vec2  q = c[gl_VertexIndex];
  float h = push.pos.w;
  vec3  w = push.pos.xyz + push.right.xyz * (q.x * h * 0.32) + push.up.xyz * (q.y * h);
  gl_Position = push.viewProj * vec4(w, 1.0);
  outUv = q;
  }
