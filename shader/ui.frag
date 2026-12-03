#version 450

layout(push_constant, std140) uniform Push {
  vec4 rect;
  vec4 screen;
  vec4 color;
  } push;

layout(location = 0) in vec2 inP;
layout(location = 0) out vec4 outColor;

float segment(vec2 p, vec2 a, vec2 b) {
  vec2 pa = p - a, ba = b - a;
  float h = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
  return length(pa - ba * h);
  }

// kinds: 0 stick base, 1 stick knob, 2 jump, 3 run, 4 walk/fly
void main() {
  vec2  p    = inP;
  float r    = length(p);
  float px   = 1.5 / max(push.rect.z, 1.0);          // one pixel in these units (anti-aliasing)
  int   kind = int(push.rect.w + 0.5);
  float a    = 0.0;
  vec3  col  = push.color.rgb;

  if(kind == 0) {
    float ring = abs(r - 0.92) - 0.045;
    a = max(1.0 - smoothstep(0.0, px, ring), (1.0 - smoothstep(0.92 - px, 0.92, r)) * 0.18);
    }
  else if(kind == 1) {
    a = 1.0 - smoothstep(0.9 - px, 0.9, r);
    }
  else {
    // round button: dark disc, a light ring, the symbol
    float disc = 1.0 - smoothstep(0.95 - px, 0.95, r);
    float ring = 1.0 - smoothstep(0.0, px, abs(r - 0.9) - 0.035);
    float d    = 1e3;
    vec2  q    = vec2(p.x, -p.y);                      // y up for the symbols
    if(kind == 2) {          // jump: an arrow up
      d = min(segment(q, vec2(0.0, -0.45), vec2(0.0, 0.42)),
              min(segment(q, vec2(0.0, 0.45), vec2(-0.3, 0.12)), segment(q, vec2(0.0, 0.45), vec2(0.3, 0.12))));
      }
    else if(kind == 3) {     // run: two chevrons
      for(int i = 0; i < 2; ++i) {
        float o = float(i) * 0.36 - 0.25;
        d = min(d, min(segment(q, vec2(o - 0.12, 0.35), vec2(o + 0.18, 0.0)), segment(q, vec2(o + 0.18, 0.0), vec2(o - 0.12, -0.35))));
        }
      }
    else {                   // walk/fly: arrows up and down
      d = min(segment(q, vec2(0.0, -0.45), vec2(0.0, 0.45)),
          min(min(segment(q, vec2(0.0, 0.48), vec2(-0.25, 0.22)), segment(q, vec2(0.0, 0.48), vec2(0.25, 0.22))),
              min(segment(q, vec2(0.0, -0.48), vec2(-0.25, -0.22)), segment(q, vec2(0.0, -0.48), vec2(0.25, -0.22)))));
      }
    float sym  = 1.0 - smoothstep(0.07 - px, 0.07, d);
    vec3  hi   = push.screen.z > 0.5 ? vec3(0.95, 0.78, 0.38) : vec3(0.92, 0.88, 0.80);
    vec3  bg   = vec3(0.16, 0.13, 0.10);
    col = mix(bg, hi, max(sym, ring));
    a   = disc * mix(0.55, 0.95, max(sym, ring));
    }
  if(a <= 0.003)
    discard;
  outColor = vec4(col, a * push.color.a);
  }
