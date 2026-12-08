#version 450

// Sparks: a hot streak, white in its middle and towards its head, added to what is behind it.
// Blood: dark drops with a little shine, and a soft puff (mist), blended over what is behind them.
layout(location = 0) in vec3  inColor;
layout(location = 1) in vec2  inUV;
layout(location = 2) in float inAlpha;
layout(location = 3) flat in int inKind;

layout(location = 0) out vec4 outColor;

void main() {
  float x = inUV.x;            // across: -1..1
  float y = inUV.y;            // along: 0 tail .. 1 head
  if(inKind == 0) {
    float across = max(0.0, 1.0 - x * x);
    float body   = across * mix(0.25, 1.0, y);
    vec3  col    = mix(inColor, vec3(1.0, 1.0, 0.9), pow(across, 4.0) * y);
    float a      = inAlpha * body;
    if(a < 0.01)
      discard;
    outColor = vec4(col * 1.6, a);
    }
  else if(inKind == 1) {
    // a drop: round at its head, thinning to its tail
    float across = max(0.0, 1.0 - x * x);
    float shape  = across * smoothstep(0.0, 0.45, y);
    float a      = inAlpha * smoothstep(0.05, 0.35, shape);
    if(a < 0.01)
      discard;
    vec3 col = inColor * (0.75 + 0.5 * pow(across, 6.0) * y);
    outColor = vec4(col, a);
    }
  else {
    vec2  q = vec2(x, y * 2.0 - 1.0);
    float r = length(q);
    float a = inAlpha * (1.0 - smoothstep(0.15, 1.0, r));
    if(a < 0.01)
      discard;
    outColor = vec4(inColor, a);
    }
  }
