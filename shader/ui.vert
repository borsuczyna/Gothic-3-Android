#version 450

// One element of the touch controls: a square around a circle, in pixels.
layout(push_constant, std140) uniform Push {
  vec4 rect;    // x, y: centre, z: radius (pixels), w: kind
  vec4 screen;  // x, y: size of the screen, z: 1 = active
  vec4 color;
  } push;

layout(location = 0) out vec2 outP;   // -1..1 over the square

void main() {
  const vec2 corner[6] = vec2[](vec2(-1,-1), vec2(1,-1), vec2(1,1), vec2(-1,-1), vec2(1,1), vec2(-1,1));
  vec2 c   = corner[gl_VertexIndex];
  vec2 pix = push.rect.xy + c * push.rect.z;
  gl_Position = vec4(pix / push.screen.xy * 2.0 - 1.0, 0.0, 1.0);   // Vulkan: y down, as the pixels
  outP = c;
  }
