// Shared by shader/mesh.frag and shader/water.frag (#include)

layout(binding = 2, std140) uniform Scene {
  mat4 shadowVP;   // world -> shadow map (row vectors, uploaded raw like the other matrices)
  vec4 camera;     // xyz: camera position, w: near plane
  vec4 sun;        // xyz: direction to the sun
  vec4 params;     // x: time (s), y: 1 = shadows on, z: size of a texel of the shadow map (world units), w: far plane
  vec4 sunColor;   // colour of the light of the sun (by day) or the moon (at night)
  vec4 ambient;
  vec4 horizon;    // rgb: sky at the horizon (also the fog), w: 1 by day, 0 at night
  vec4 zenith;
  vec4 backLight;  // rgb: BackLight of the hemisphere (from the side away from the light), w: ShadowDensity
  vec4 sunLight;   // rgb: SunLight of the hemisphere (from the side of the light)
  vec4 lightPos[16];  // xyz position, w radius
  vec4 lightCol[16];  // rgb colour, w seed of the flicker
  vec4 lightInfo;    // x: count
  } scene;
layout(binding = 3) uniform sampler2D shadowMap;

// the options Jasność / Kontrast (w of ambient and of the sun). Functions declared before the macros below: those
// replace every token 'ambient' / 'sunColor', also after 'scene.'
float brightScale()   { return scene.ambient.w; }
float contrastScale() { return scene.sunColor.w; }

// the time of day comes from the program (src/viewer.cpp, lighting)
#define sunDir   normalize(scene.sun.xyz)
#define sunColor scene.sunColor.rgb
#define ambient  scene.ambient.rgb
#define skyColor scene.horizon.rgb

// the ambient light of the hemisphere (eCHemisphere_PS::UpdateSHHemisphere, Engine.dll 0x100ecf50): spherical
// harmonics of 2 bands; GeneralAmbient goes in as the constant (x 0.282095), BackLight and SunLight as directional
// lights (x 0.282095 constant, x 0.488603 along their axis), so a light adds (1 + 2 cos) for 1 of GeneralAmbient
// (the irradiance of the clamped cosine). BackLight along the light's travel (from the side away from the sun),
// SunLight towards it (its axis bCVector::Invert). The evaluation in the game's shader is not read: the port keeps
// GeneralAmbient as before and the lights in the read proportion.
vec3 hemisphere(vec3 n) {
  vec3 c = ambient + scene.backLight.rgb * (1.0 - 2.0 * dot(n, sunDir)) + scene.sunLight.rgb * (1.0 + 2.0 * dot(n, sunDir));
  return max(c, vec3(0.0));
  }

// 1 = in the sun, 0 = in the shadow (2x2 samples, faded out at the border of the shadow map)
float sunShadow(vec3 world, vec3 n) {
  if(scene.params.y < 0.5)
    return 1.0;
  // pushed a little along the normal against self-shadowing (acne)
  vec3 p  = world + n * (scene.params.z * 1.5);
  vec4 lc = scene.shadowVP * vec4(p, 1.0);
  vec2 uv = lc.xy * 0.5 + 0.5;
  if(uv.x <= 0.0 || uv.y <= 0.0 || uv.x >= 1.0 || uv.y >= 1.0 || lc.z >= 1.0)
    return 1.0;
  vec2  ts   = 1.0 / vec2(textureSize(shadowMap, 0));
  float bias = 0.00025;
  float lit  = 0.0;
  for(int y = 0; y < 2; ++y)
    for(int x = 0; x < 2; ++x)
      lit += (lc.z - bias <= texture(shadowMap, uv + (vec2(x, y) - 0.5) * ts).r) ? 1.0 : 0.0;
  lit *= 0.25;
  vec2  e    = min(uv, 1.0 - uv);
  float edge = clamp(min(e.x, e.y) * 12.0, 0.0, 1.0);
  return mix(1.0, lit, edge);
  }


// clouds: value noise layered (fbm) on a plane high above, drifting with the time
float hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
  }
float vnoise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash12(i), hash12(i + vec2(1, 0)), u.x), mix(hash12(i + vec2(0, 1)), hash12(i + vec2(1, 1)), u.x), u.y);
  }
float fbm(vec2 p) {
  float v = 0.0, a = 0.5;
  // each layer turned: the grid of the noise does not line up into straight creases
  const mat2 r = mat2(1.6, 1.2, -1.2, 1.6);
  for(int i = 0; i < 5; ++i) { v += a * vnoise(p); p = r * p + vec2(1.7, 9.2); a *= 0.5; }
  return v;
  }
// coverage 0..1 of the clouds in the direction d (d.y > 0)
float cloudCover(vec3 d, float time) {
  vec2  p = d.xz / max(d.y, 0.05) * 0.9 + vec2(time * 0.006, time * 0.002);
  float n = fbm(p);
  return smoothstep(0.45, 0.80, n) * smoothstep(0.02, 0.25, d.y);
  }
vec3 withClouds(vec3 sky, vec3 d, vec3 sunD, float time, vec3 tint, float day) {
  if(d.y <= 0.0)
    return sky;
  float c  = cloudCover(d, time);
  float lit = 0.75 + 0.25 * max(dot(d, sunD), 0.0);
  vec3  col = mix(vec3(0.70, 0.73, 0.78), vec3(1.0, 0.98, 0.95), lit) * mix(vec3(0.10, 0.12, 0.18), tint, day);
  return mix(sky, col, c * mix(0.6, 0.9, day));
  }

vec3 skyAt(vec3 d) {
  float h = clamp(d.y, 0.0, 1.0);
  vec3  c = mix(skyColor, scene.zenith.rgb, pow(h, 0.55));
  return withClouds(c, d, sunDir, scene.params.x, normalize(sunColor + 0.001) * 1.6, scene.horizon.w);
  }


// warm light of fires, torches and candles nearby (flickering), smooth falloff to 0 at the radius
vec3 pointLights(vec3 world, vec3 n) {
  vec3 sum = vec3(0.0);
  int  cnt = int(scene.lightInfo.x);
  for(int i = 0; i < 16; ++i) {
    if(i >= cnt)
      break;
    vec3  d    = scene.lightPos[i].xyz - world;
    float dist = length(d);
    float r    = scene.lightPos[i].w;
    if(dist >= r)
      continue;
    float s    = scene.lightCol[i].w;
    float t    = scene.params.x;
    float flick = 0.85 + 0.1 * sin(t * 9.0 + s) + 0.05 * sin(t * 23.0 + s * 3.7);
    float fall = 1.0 - dist / r;
    fall = fall * fall;
    float lam  = max(dot(n, d / max(dist, 1.0)), 0.0) * 0.75 + 0.25;
    sum += scene.lightCol[i].rgb * (fall * lam * flick);
    }
  return sum;
  }
