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

vec3 skyAt(vec3 d) {
  float h = clamp(d.y, 0.0, 1.0);
  return mix(skyColor, vec3(0.24, 0.42, 0.74), pow(h, 0.6));
  }

void main() {
  if(inWater > 0.5 && inWater < 1.5) {
    // water: small moving waves bend the normal; the sky is reflected more the flatter one looks (Fresnel),
    // the sun leaves a glint, the deep colour shows from above
    float t  = scene.params.x;
    vec2  w  = inWorld.xz * 0.004;
    vec2  g  = vec2(cos(w.x*1.7 + t*0.9) + 0.6*cos(w.x*3.1 - w.y*2.3 + t*1.4),
                    sin(w.y*1.9 + t*0.8) + 0.6*sin(w.y*2.7 + w.x*1.3 - t*1.2));
    vec4  tx = texture(diffuse, inUV + vec2(t*0.01, t*0.006));
    g += (tx.rg - 0.5) * 0.6;
    vec3  n  = normalize(vec3(g.x*0.025, 1.0, g.y*0.025));   // gentle: lakes, not the open sea
    vec3  v  = normalize(scene.camera.xyz - inWorld);
    float f  = 0.02 + 0.98 * pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 5.0);
    vec3  r  = reflect(-v, n);
    float sh = sunShadow(vec3(0.0, 1.0, 0.0));
    vec3  deep  = vec3(0.03, 0.09, 0.14);
    // the reflection darker than the sky itself (the game's lakes stay dark blue even when seen flat)
    vec3  color = mix(deep, skyAt(r) * vec3(0.55, 0.62, 0.72), clamp(f, 0.0, 0.75));
    color += vec3(1.0, 0.92, 0.75) * pow(max(dot(r, sunDir), 0.0), 180.0) * 1.6 * sh;
    color  = mix(color, skyColor, inFog);
    outColor = vec4(color, mix(0.80, 0.97, max(f, inFog)));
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
  float shadow = sunShadow(n);
  vec3  color = tex.rgb * (ambient * ao * sky + sunColor * light * mix(0.7, 1.0, inAO) * mix(0.35, 1.0, shadow));
  // the game looks saturated and contrasty: lift saturation, a gentle S-curve
  float lum = dot(color, vec3(0.299, 0.587, 0.114));
  color = mix(vec3(lum), color, 1.35) * 1.1;
  color = clamp(color, 0.0, 1.0);
  color = color * color * (3.0 - 2.0 * color) * 0.35 + color * 0.65;
  outColor = vec4(mix(color, skyColor, inFog), 1.0);
  }
