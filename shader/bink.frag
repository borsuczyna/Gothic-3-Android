#version 450

// The YUV planes of a Bink frame to RGB (as OpenGothic's shader/bink/bink.frag, MIT)
layout(push_constant, std430) uniform UboPush {
  uint strideY;
  uint strideU;
  uint strideV;
  };
layout(binding = 0, std430) readonly buffer CBY { uint planeY[]; };
layout(binding = 1, std430) readonly buffer CBU { uint planeU[]; };
layout(binding = 2, std430) readonly buffer CBV { uint planeV[]; };

layout(location = 0) out vec4 outColor;

uint readPlaneY(ivec2 at) { uint i = at.x + at.y*strideY; return (planeY[i/4] >> (i%4)*8) & 0xFF; }
uint readPlaneU(ivec2 at) { uint i = at.x + at.y*strideU; return (planeU[i/4] >> (i%4)*8) & 0xFF; }
uint readPlaneV(ivec2 at) { uint i = at.x + at.y*strideV; return (planeV[i/4] >> (i%4)*8) & 0xFF; }

void main() {
  ivec2 fragCoord = ivec2(gl_FragCoord.xy);
  float Y = readPlaneY(fragCoord);
  float U = readPlaneU(fragCoord/2);
  float V = readPlaneV(fragCoord/2);
  float r = 1.164 * (Y - 16.0) + 1.596 * (V - 128.0);
  float g = 1.164 * (Y - 16.0) - 0.813 * (V - 128.0) - 0.391 * (U - 128.0);
  float b = 1.164 * (Y - 16.0) + 2.018 * (U - 128.0);
  outColor = vec4(clamp(vec3(r,g,b), vec3(0), vec3(255))/255.0, 1.0);
  }
