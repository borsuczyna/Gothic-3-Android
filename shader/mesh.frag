#version 450

layout(binding = 0) uniform sampler2D diffuse;
layout(binding = 1) uniform sampler2D diffuse2;   // blended terrain: second texture

layout(location = 0) in vec3  inNormal;
layout(location = 1) in vec2  inUV;
layout(location = 2) in float inCutoff;
layout(location = 3) in float inFog;
layout(location = 4) in float inAO;
layout(location = 5) in float inWater;
layout(location = 6) in float inBlend;

layout(location = 0) out vec4 outColor;

const vec3 sunDir   = normalize(vec3(0.4, 0.8, 0.3));
const vec3 sunColor = vec3(1.20, 1.06, 0.88);   // warm sun of a summer day, as in the game
const vec3 ambient  = vec3(0.46, 0.50, 0.56);
const vec3 skyColor = vec3(0.62, 0.72, 0.85);

void main() {
  if(inWater > 0.5 && inWater < 1.5) {
    // water: dark blue-green, the texture of the material (if any) as ripples, a bit of sky towards the distance
    vec4  t     = texture(diffuse, inUV);
    float rip   = dot(t.rgb, vec3(0.333));
    vec3  deep  = vec3(0.05, 0.13, 0.20);   // dark blue of the lakes of Myrtana
    vec3  color = mix(deep, skyColor, 0.12 + 0.45*inFog) + (rip - 0.5) * 0.10;
    // only a hint of the ground below the surface, opaque further away
    outColor = vec4(color, mix(0.90, 1.0, inFog));
    return;
    }
  vec4 tex = texture(diffuse, inUV);
  if(inWater > 1.5)   // terrain transition: the second texture by the weight of the vertex
    tex.rgb = mix(tex.rgb, texture(diffuse2, inUV).rgb, clamp(inBlend, 0.0, 1.0));
  if(inCutoff > 0.0) {
    // smaller mip levels average the alpha away: leaves and fences would thin out in the distance
    float lod = textureQueryLod(diffuse, inUV).x;
    // (a mild lift only: too much turns the dark fringes of grass blades into black strokes)
    if(tex.a * (1.0 + clamp(lod, 0.0, 4.0) * 0.12) < inCutoff)
      discard;
    }
  vec3  n     = normalize(inNormal);
  // wrapped (half-Lambert) light: slopes turned away from the sun stay readable instead of black
  float light = dot(n, sunDir) * 0.5 + 0.5;
  light = light * light;
  // a little more light from the sky above than from below
  float sky   = 0.75 + 0.25 * n.y;
  // baked ambient occlusion of the game darkens corners; the textures of Gothic 3 are dark, lift them a bit
  float ao    = mix(0.45, 1.0, inAO);
  vec3  color = tex.rgb * (ambient * ao * sky + sunColor * light * mix(0.7, 1.0, inAO));
  // the game looks saturated and contrasty: lift saturation, a gentle S-curve
  float lum = dot(color, vec3(0.299, 0.587, 0.114));
  color = mix(vec3(lum), color, 1.35) * 1.1;
  color = clamp(color, 0.0, 1.0);
  color = color * color * (3.0 - 2.0 * color) * 0.35 + color * 0.65;
  outColor = vec4(mix(color, skyColor, inFog), 1.0);
  }
