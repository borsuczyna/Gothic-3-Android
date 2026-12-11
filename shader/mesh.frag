#version 450
#extension GL_GOOGLE_include_directive : enable

layout(binding = 0) uniform sampler2D diffuse;
layout(binding = 1) uniform sampler2D diffuse2;   // blended terrain: second texture
layout(binding = 4) uniform sampler2D normalMap;  // relief of the picture (flat when it has none)

layout(location = 0) in vec3  inNormal;
layout(location = 1) in vec2  inUV;
layout(location = 2) in float inCutoff;
layout(location = 3) in float inFog;
layout(location = 4) in float inAO;
layout(location = 5) in float inWater;
layout(location = 6) in float inBlend;
layout(location = 7) in vec3  inWorld;
layout(location = 8) in float inGhost;   // >= 0: a ghost of that alpha (a screen pattern, no blending)

layout(location = 0) out vec4 outColor;

#include "common.glsl"

void main() {
  if(inGhost >= 0.0) {
    float gd = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    if(gd > inGhost)
      discard;
    }
  // the eyes (cutoff -1): three mip levels sharper. The iris is a few dozen texels of a large picture; from a few
  // metres on the smaller levels melt it into the white of the eye and the picture around it
  vec4 tex = inCutoff < 0.0 ? texture(diffuse, inUV, -3.0) : texture(diffuse, inUV);
  if(inWater > 1.5 && inWater < 2.5)   // terrain transition: the second texture by the weight of the vertex
    tex.rgb = mix(tex.rgb, texture(diffuse2, inUV).rgb, clamp(inBlend, 0.0, 1.0));
  if(inWater > 6.5)
    tex.a = max(tex.r, max(tex.g, tex.b));   // blended by brightness (a picture without alpha: cobwebs)
  else if(inWater > 5.5) {
    // added light (BlendMode 7 of the material: waterfalls, crystals, the magic barrier): the picture as light,
    // weaker in the fog
    outColor = vec4(tex.rgb * tex.a * (1.0 - inFog), 1.0);
    return;
    }
  if(inCutoff > 2.0) {
    // the eye openings of a face (cutoff + 2): the alpha of the full picture (at most one mip level down). Smaller
    // levels average the light, transparent texels of the openings into the skin around them, and the lift of the
    // leaves closed the openings with light patches: white eyes from a few metres on
    float lod = textureQueryLod(diffuse, inUV).x;
    if(textureLod(diffuse, inUV, min(lod, 1.0)).a < inCutoff - 2.0)
      discard;
    }
  else if(inCutoff > 1.0) {
    // hair, beards, lashes (cutoff + 1): the transparent texels are light, not black, so no lift of the alpha in
    // the distance and no undoing of a black fringe (both turned the lashes into white patches over the eyes)
    if(tex.a < inCutoff - 1.0)
      discard;
    }
  else if(inCutoff > 0.0) {
    // leaves, fences and other cut-out cards right before the camera (it has no collision with them: plants are
    // not solid) thin out in a pattern of the screen and are gone under 60 cm, so a bush between the camera and the
    // hero does not fill the picture - ours, how the game handles it is not read
    float camDist = length(inWorld - scene.camera.xyz);
    if(camDist < 170.0) {
      float fade = 1.0 - smoothstep(60.0, 170.0, camDist);
      float dither = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
      if(dither < fade)
        discard;
      }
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
  float cavity = 1.0;     // the relief also in the shade: where the normal map leans away, darker
  // the normal map of the game (no tangents in our vertices: the frame comes from the derivatives of the position
  // and of the texture coordinates). DXT5 normal maps keep x in the alpha; DirectX y points down the picture
  if(inCutoff >= 0.0 && inWater < 2.5) {
    vec4  nm = texture(normalMap, inUV);
    // Explicit DXT5 actor maps carry X in alpha even where that channel is close to 1.
    vec2  xy = (inWater < -0.5 || nm.a < 0.98 ? vec2(nm.a, nm.g) : nm.rg) * 2.0 - 1.0;
    xy.y = -xy.y;
    vec3  tn = vec3(xy * 1.6, sqrt(max(0.0, 1.0 - dot(xy, xy))));
    vec3  dp1 = dFdx(inWorld), dp2 = dFdy(inWorld);
    vec2  du1 = dFdx(inUV),    du2 = dFdy(inUV);
    vec3  p2  = cross(dp2, n), p1 = cross(n, dp1);
    vec3  T   = p2 * du1.x + p1 * du2.x;
    vec3  B   = p2 * du1.y + p1 * du2.y;
    float m   = max(dot(T, T), dot(B, B));
    if(m > 1e-12) {
      vec3 ng = n;
      n = normalize(mat3(T * inversesqrt(m), B * inversesqrt(m), n) * tn);
      float c = clamp(dot(n, ng), 0.0, 1.0);
      cavity = mix(1.0, c * c, 0.7);
      }
    }
  // ge_default.fx PS: the hemisphere (SH) x the vertex AO x VDAScale(N.E) = 0.75 + 0.25 N.E; the sun x N.L x the
  // shadow scaled by vecShadowDensity (x density, y 1 - density); the point lights; texture x the sum; fog; then the
  // HDR picture of IP_HDRI.fx
  float nl     = max(dot(n, sunDir), 0.0);
  float ne     = max(dot(n, normalize(scene.camera.xyz - inWorld)), 0.0);
  float shadow = sunShadow(inWorld, n);
  float dens   = clamp(scene.backLight.w, 0.0, 1.0);
  float lit    = max(0.0, shadow * dens + (1.0 - dens));
  vec3  light  = hemisphere(n) * (inAO * (ne * 0.25 + 0.75)) + sunColor * (nl * lit) + pointLights(inWorld, n);
  vec3  color  = mix(tex.rgb * light, skyColor, inFog);
  color = toneMapFrag(color);
  color = gammaRamp(color);   // the options Jasność / Kontrast
  // alpha blended (BlendMode 2 of the material: cobwebs, flags): the alpha of the picture
  outColor = vec4(color, (inWater > 4.5 && inWater < 5.5) || inWater > 6.5 ? tex.a : 1.0);
  }
