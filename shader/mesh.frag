#version 450

layout(binding = 0) uniform sampler2D diffuse;
layout(binding = 1) uniform sampler2D diffuse2;   // blended terrain: second texture
layout(binding = 2, std140) uniform Scene {
  mat4 shadowVP;   // world -> shadow map (row vectors, uploaded raw like the other matrices)
  vec4 camera;     // xyz: camera position
  vec4 sun;        // xyz: direction to the sun
  vec4 params;     // x: time (s), y: 1 = shadows on, z: size of a texel of the shadow map (world units)
  } scene;
layout(binding = 3) uniform sampler2D shadowMap;

layout(location = 0) in vec3  inNormal;
layout(location = 1) in vec2  inUV;
layout(location = 2) in float inCutoff;
layout(location = 3) in float inFog;
layout(location = 4) in float inAO;
layout(location = 5) in float inWater;
layout(location = 6) in float inBlend;
layout(location = 7) in vec3  inWorld;

layout(location = 0) out vec4 outColor;

const vec3 sunDir   = normalize(vec3(0.4, 0.8, 0.3));
const vec3 sunColor = vec3(1.20, 1.06, 0.88);   // warm sun of a summer day, as in the game
const vec3 ambient  = vec3(0.46, 0.50, 0.56);
const vec3 skyColor = vec3(0.62, 0.72, 0.85);

// 1 = in the sun, 0 = in the shadow (2x2 samples, faded out at the border of the shadow map)
float sunShadow(vec3 n) {
  if(scene.params.y < 0.5)
    return 1.0;
  // pushed a little along the normal against self-shadowing (acne)
  vec3 p  = inWorld + n * (scene.params.z * 1.5);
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
vec3 withClouds(vec3 sky, vec3 d, vec3 sunD, float time) {
  if(d.y <= 0.0)
    return sky;
  float c  = cloudCover(d, time);
  float lit = 0.75 + 0.25 * max(dot(d, sunD), 0.0);
  vec3  col = mix(vec3(0.70, 0.73, 0.78), vec3(1.0, 0.98, 0.95), lit);
  return mix(sky, col, c * 0.9);
  }

vec3 skyAt(vec3 d) {
  float h = clamp(d.y, 0.0, 1.0);
  vec3  c = mix(skyColor, vec3(0.24, 0.42, 0.74), pow(h, 0.55));
  return withClouds(c, d, sunDir, scene.params.x);
  }

void main() {
  if(inWater > 0.5 && inWater < 1.5) {
    // water: ripples of several sizes moving in different directions bend the normal; the sky with its clouds
    // is reflected more the flatter one looks (Fresnel); looking down near the shore it is clear and greenish,
    // in the distance deep blue; the sun sparkles on the ripples
    float t  = scene.params.x;
    vec2  w  = inWorld.xz;
    vec2  g  = vec2(0.0);
    g += vec2(cos(dot(w, vec2( 0.0021,  0.0013)) + t*0.9), sin(dot(w, vec2(-0.0012,  0.0020)) + t*0.8)) * 1.0;
    g += vec2(cos(dot(w, vec2(-0.0057,  0.0031)) - t*1.5), sin(dot(w, vec2( 0.0042,  0.0050)) + t*1.3)) * 0.55;
    g += vec2(cos(dot(w, vec2( 0.0150, -0.0090)) + t*2.6), sin(dot(w, vec2( 0.0110,  0.0160)) - t*2.2)) * 0.30;
    g += (vec2(vnoise(w*0.02 + t*0.35), vnoise(w*0.02 - t*0.31 + 17.0)) - 0.5) * 1.2;
    vec3  v    = normalize(scene.camera.xyz - inWorld);
    float dist = length(scene.camera.xyz - inWorld);
    float amp  = mix(0.05, 0.012, clamp(dist / 8000.0, 0.0, 1.0));   // calmer far away: no glittering noise
    vec3  n    = normalize(vec3(g.x * amp, 1.0, g.y * amp));
    float f    = 0.02 + 0.98 * pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 5.0);
    vec3  r    = reflect(-v, n);
    r.y = abs(r.y);
    float sh   = sunShadow(vec3(0.0, 1.0, 0.0));
    float down = clamp(v.y, 0.0, 1.0);                                // 1: looking straight down
    vec3  deep    = vec3(0.03, 0.10, 0.15);
    vec3  shallow = vec3(0.10, 0.26, 0.25);
    vec3  body    = mix(deep, shallow, down * (1.0 - clamp(dist / 4000.0, 0.0, 1.0)));
    vec3  color   = mix(body, skyAt(r) * 0.85, clamp(f * 1.1, 0.0, 0.85));
    float spec = pow(max(dot(r, sunDir), 0.0), 400.0) * 3.0 + pow(max(dot(r, sunDir), 0.0), 60.0) * 0.25;
    color += vec3(1.0, 0.93, 0.80) * spec * sh;
    color  = mix(color, skyColor, inFog);
    // clear from above (the ground below shows), opaque at grazing angles and far away
    float a = mix(0.55, 0.97, max(max(f * 1.3, 1.0 - down), inFog));
    outColor = vec4(color, clamp(a, 0.0, 0.97));
    return;
    }
  vec4 tex = texture(diffuse, inUV);
  if(inWater > 1.5 && inWater < 2.5)   // terrain transition: the second texture by the weight of the vertex
    tex.rgb = mix(tex.rgb, texture(diffuse2, inUV).rgb, clamp(inBlend, 0.0, 1.0));
  if(inCutoff > 0.0) {
    // smaller mip levels average the alpha away: leaves and fences would thin out in the distance
    float lod = textureQueryLod(diffuse, inUV).x;
    // (a mild lift only: too much turns the dark fringes of grass blades into black strokes)
    if(tex.a * (1.0 + clamp(lod, 0.0, 4.0) * 0.12) < inCutoff)
      discard;
    // the transparent texels of these textures are black: at the edges filtering mixes black into the colour,
    // which gave dark strokes along grass blades; undo that mix
    tex.rgb = clamp(tex.rgb / max(tex.a, 0.3), 0.0, 1.0);
    }
  vec3  n     = normalize(inNormal);
  // wrapped (half-Lambert) light: slopes turned away from the sun stay readable instead of black
  float light = dot(n, sunDir) * 0.5 + 0.5;
  light = light * light;
  // a little more light from the sky above than from below
  float sky   = 0.75 + 0.25 * n.y;
  // baked ambient occlusion of the game darkens corners; the textures of Gothic 3 are dark, lift them a bit
  float ao    = mix(0.45, 1.0, inAO);
  float shadow = sunShadow(n);
  vec3  color = tex.rgb * (ambient * ao * sky + sunColor * light * mix(0.7, 1.0, inAO) * mix(0.35, 1.0, shadow));
  // the game looks saturated and contrasty: lift saturation, a gentle S-curve
  float lum = dot(color, vec3(0.299, 0.587, 0.114));
  color = mix(vec3(lum), color, 1.35) * 1.1;
  color = clamp(color, 0.0, 1.0);
  color = color * color * (3.0 - 2.0 * color) * 0.35 + color * 0.65;
  outColor = vec4(mix(color, skyColor, inFog), 1.0);
  }
