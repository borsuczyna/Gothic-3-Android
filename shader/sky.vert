#version 450

// Full screen triangle; the direction of view of each pixel comes from the camera basis.
layout(push_constant, std140) uniform Push {
  vec4 right;   // xyz: right vector * tan(fov x / 2)
  vec4 up;      // xyz: up vector * tan(fov y / 2)
  vec4 fwd;     // xyz: forward vector
  vec4 sun;     // xyz: direction to the sun
  } push;

layout(location = 0) out vec3 outDir;

void main() {
  vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2)) * 2.0 - 1.0;
  gl_Position = vec4(p, 0.0, 1.0);
  // Vulkan: y of the clip space points down
  outDir = push.fwd.xyz + push.right.xyz * p.x - push.up.xyz * p.y;
  }
