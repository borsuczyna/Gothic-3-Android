#include "g3/weather.h"
#include "g3/genome.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

using namespace g3;

namespace {

struct Reader {
  const std::vector<uint8_t>& d;
  size_t p = 0;
  bool   bad = false;
  bool need(size_t n) { if(p+n>d.size()) { bad = true; return false; } return true; }
  uint8_t  u8()  { if(!need(1)) return 0; return d[p++]; }
  uint16_t u16() { if(!need(2)) return 0; uint16_t v; std::memcpy(&v,&d[p],2); p+=2; return v; }
  uint32_t u32() { if(!need(4)) return 0; uint32_t v; std::memcpy(&v,&d[p],4); p+=4; return v; }
  float    f32() { if(!need(4)) return 0; float v; std::memcpy(&v,&d[p],4); p+=4; return v; }
  };

// eCFloatScale::Read (0x1015f850) / eCColorScale::Read (0x1015f470): u32 version 1, u32 size of the rest, then
// (when size) u32 count and count records: the key and the value (float, or r g b a)
template<class Scale>
void readScale(Reader& r, Scale& s, int values) {
  const uint32_t ver = r.u32(), size = r.u32();
  if(ver!=1) { r.p += size; return; }          // "Detected unknown version ... Skipping content"
  if(size==0) return;
  const uint32_t n = r.u32();
  for(uint32_t i=0; i<n && !r.bad; ++i) {
    s.key.push_back(r.f32());
    for(int k=0; k<values; ++k) {
      if constexpr(std::is_same_v<Scale,FloatScale>) s.val.push_back(r.f32());
      else s.rgba.push_back(r.f32());
      }
    }
  }

// the records of CalcValue: the first key >= t; an equal key -> its value; a greater one -> between it and the one
// before (the first key: its value); none -> the last value
void segment(const std::vector<float>& key, float t, size_t& a, size_t& b, float& w) {
  const size_t n = key.size();
  size_t i = 0;
  while(i<n && !(key[i]==t || t<key[i])) ++i;
  if(i==n)          { a = b = n-1; }
  else if(key[i]==t){ a = b = i; }
  else              { b = i; a = i>0 ? i-1 : 0; }
  const float span = key[b]-key[a];
  w = (a!=b && span!=0.f) ? (t-key[a])/span : 0.f;
}

}

float FloatScale::at(float t) const {
  if(key.empty()) return 1.f;                      // DAT_1042612c: 1 with no keys
  size_t a, b; float w;
  segment(key,t,a,b,w);
  return val[a]+(val[b]-val[a])*w;
  }

void ColorScale::at(float t, float out[4]) const {
  if(key.empty()) { for(int k=0; k<4; ++k) out[k] = 1.f; return; }
  size_t a, b; float w;
  segment(key,t,a,b,w);
  for(int k=0; k<4; ++k) out[k] = rgba[a*4+k]+(rgba[b*4+k]-rgba[a*4+k])*w;
  }

void WeatherState::blend(const WeatherState& o, float w) {
  auto c = [w](float* x, const float* y) { for(int k=0; k<4; ++k) x[k] += (y[k]-x[k])*w; };
  auto f = [w](float& x, float y) { x += (y-x)*w; };
  c(lightDiffuse,o.lightDiffuse); c(lightSpecular,o.lightSpecular); f(lightIntensity,o.lightIntensity);
  f(shadowDensity,o.shadowDensity); c(ambientBackLight,o.ambientBackLight); c(ambientGeneral,o.ambientGeneral);
  f(ambientIntensity,o.ambientIntensity); c(fogColor,o.fogColor); f(fogStart,o.fogStart); f(fogEnd,o.fogEnd);
  c(skyColor,o.skyColor); c(hazeColor,o.hazeColor); f(cloudThickness,o.cloudThickness); c(cloudColor,o.cloudColor);
  f(glowIntensity,o.glowIntensity); f(temperature,o.temperature);
  }

void WeatherState::addScaled(const WeatherState& o, float w) {
  auto c = [w](float* x, const float* y) { for(int k=0; k<4; ++k) x[k] += y[k]*w; };
  auto f = [w](float& x, float y) { x += y*w; };
  c(lightDiffuse,o.lightDiffuse); c(lightSpecular,o.lightSpecular); f(lightIntensity,o.lightIntensity);
  f(shadowDensity,o.shadowDensity); c(ambientBackLight,o.ambientBackLight); c(ambientGeneral,o.ambientGeneral);
  f(ambientIntensity,o.ambientIntensity); c(fogColor,o.fogColor); f(fogStart,o.fogStart); f(fogEnd,o.fogEnd);
  c(skyColor,o.skyColor); c(hazeColor,o.hazeColor); f(cloudThickness,o.cloudThickness); c(cloudColor,o.cloudColor);
  f(glowIntensity,o.glowIntensity); f(temperature,o.temperature);
  }

const char* WeatherZone::fieldName(int f) {
  static const char* n[FieldCount] = {"LightIntensity","LightDiffuse","LightSpecular","AmbientBackLight",
    "AmbientGeneral","AmbientIntensity","FogColor","FogStart","FogEnd","SkyColor","HazeColor","CloudColor",
    "CloudThickness"};
  return f>=0 && f<FieldCount ? n[f] : "?";
  }

// p in the space of the entity: (p - t) solved for the rows of the matrix (bCMatrix::Invert, then p x M^-1)
static void toLocal(const float p[3], const float m[16], float out[3]) {
  const float d[3] = {p[0]-m[12],p[1]-m[13],p[2]-m[14]};
  const float a=m[0],b=m[1],c=m[2], e=m[4],f=m[5],g=m[6], h=m[8],i=m[9],j=m[10];
  const float det = a*(f*j-g*i) - b*(e*j-g*h) + c*(e*i-f*h);
  if(std::fabs(det)<1e-12f) { out[0]=d[0]; out[1]=d[1]; out[2]=d[2]; return; }
  // d = l0*row0 + l1*row1 + l2*row2: Cramer's rule
  out[0] = (d[0]*(f*j-g*i) - d[1]*(e*j-g*h) + d[2]*(e*i-f*h))/det;
  out[1] = (a*(d[1]*j-d[2]*i) - b*(d[0]*j-d[2]*h) + c*(d[0]*i-d[1]*h))/det;
  out[2] = (a*(f*d[2]-g*d[1]) - b*(e*d[2]-g*d[0]) + c*(e*d[1]-f*d[0]))/det;
  }

float WeatherZone::blendFactor(const float p[3], const float m[16]) const {
  if(shape==0 || shape==2) {
    // GetCircleBlendFactor (0x102967f0, the height left out) / GetSphereBlendFactor (0x10296a80): 1 inside
    // InnerRadius, 0 beyond OuterRadius, linear between
    const float dx = p[0]-m[12], dy = shape==2 ? p[1]-m[13] : 0.f, dz = p[2]-m[14];
    const float d2 = dx*dx+dy*dy+dz*dz;
    if(outerRadius<=0.f || d2>outerRadius*outerRadius) return 0.f;
    if(d2<innerRadius*innerRadius) return 1.f;
    if(outerRadius<=innerRadius) return 1.f;
    return 1.f - (std::sqrt(d2)-innerRadius)/(outerRadius-innerRadius);
    }
  // GetRectBlendFactor (0x102968e0, x and z) / GetBoxBlendFactor (0x10296b60, x, y, z): the point in the space of
  // the entity, by its absolute values: 0 beyond OuterExtends, 1 inside InnerExtends, else 1 - the length of
  // ((|p| - inner) / (outer - inner)) over the axes where both are above epsilon
  float l[3];
  toLocal(p,m,l);
  for(float& v:l) v = std::fabs(v);
  const bool box = shape==3;
  if(l[0]>outerExtends[0] || l[2]>outerExtends[2] || (box && l[1]>outerExtends[1])) return 0.f;
  if(l[0]<innerExtends[0] && l[2]<innerExtends[2] && (!box || l[1]<innerExtends[1])) return 1.f;
  float sum = 0;
  for(int k=0; k<3; ++k) {
    if(k==1 && !box) continue;
    const float v = l[k]-innerExtends[k], w = outerExtends[k]-innerExtends[k];
    if(v>1e-5f && w>1e-5f) sum += (v/w)*(v/w);
    }
  return sum>0.f ? 1.f-std::sqrt(sum) : 0.f;
  }

void WeatherZone::overwrite(WeatherState& s) const {
  auto one = [&](int f, float& x) {
    if(mode[f]==1) x = value[f][0]; else if(mode[f]==2) x *= value[f][0]; else if(mode[f]==3) x += value[f][0];
    };
  // the colours: r, g, b (alpha kept)
  auto colv = [&](int f, float* x) {
    for(int k=0; k<3; ++k) {
      if(mode[f]==1) x[k] = value[f][k]; else if(mode[f]==2) x[k] *= value[f][k]; else if(mode[f]==3) x[k] += value[f][k];
      }
    };
  one(LightIntensity,s.lightIntensity);   colv(LightDiffuse,s.lightDiffuse);  colv(LightSpecular,s.lightSpecular);
  colv(AmbientBackLight,s.ambientBackLight); colv(AmbientGeneral,s.ambientGeneral);
  one(AmbientIntensity,s.ambientIntensity); colv(FogColor,s.fogColor); one(FogStart,s.fogStart); one(FogEnd,s.fogEnd);
  colv(SkyColor,s.skyColor); colv(HazeColor,s.hazeColor); colv(CloudColor,s.cloudColor);
  one(CloudThickness,s.cloudThickness);
  }

// eCWeatherZone_PS::GetBoundary (Engine.dll 0x10295f80): circle and sphere a box of half size OuterRadius, rect and
// box one of OuterExtends; the 2D shapes (circle, rect) reach from -g_fHuge to +g_fHuge in height. The admin sorts
// by bCBox::GetVolume of that box (FUN_1028cff0), so a flat zone always comes after every 3D one. (The box of the
// entity is in world space - its rotation and scale - the port takes the local one.)
float WeatherZone::volume() const {
  const float huge = 1e18f;   // stands for g_fHuge: only the order matters
  const float r = 2.f*outerRadius;
  if(shape==0) return r*r*huge;
  if(shape==2) return r*r*r;
  if(shape==1) return 4.f*outerExtends[0]*outerExtends[2]*huge;
  return 8.f*outerExtends[0]*outerExtends[1]*outerExtends[2];
  }

WeatherState WeatherStates::at(float t) const {
  WeatherState s;
  lightDiffuse.at(t,s.lightDiffuse);   lightSpecular.at(t,s.lightSpecular);
  s.lightIntensity = lightIntensity.at(t); s.shadowDensity = shadowDensity.at(t);
  ambientBackLight.at(t,s.ambientBackLight); ambientGeneral.at(t,s.ambientGeneral);
  s.ambientIntensity = ambientIntensity.at(t);
  fogColor.at(t,s.fogColor); s.fogStart = fogStart.at(t); s.fogEnd = fogEnd.at(t);
  skyColor.at(t,s.skyColor); hazeColor.at(t,s.hazeColor);
  s.cloudThickness = cloudThickness.at(t); cloudColor.at(t,s.cloudColor);
  s.glowIntensity = glowIntensity.at(t); s.temperature = temperature.at(t);
  return s;
  }

const WeatherStates* WeatherLibrary::find(const std::string& name) const {
  for(auto& s:states) if(s.name==name) return &s;
  return nullptr;
  }

const WeatherEnvironment* WeatherLibrary::environment(const std::string& name) const {
  for(auto& e:environments) if(e.name==name) return &e;
  return nullptr;
  }

// GENOMFLE, then "GEWS", u16 version (2), u32 count and as many property objects eCWeatherStates (the header of the
// object, its properties - the particles and the loop sound of rain and snow - then eCWeatherStates::Read), then u32
// count and as many eCWeatherEnvironment (u16 version 3, name, the map of probabilities: u8 1, u32 count, name +
// chance, min, max; the music location; u32 climate). Strings are u16 indices into the table at the end.
bool g3::loadWeatherLibrary(const std::vector<uint8_t>& d, WeatherLibrary& out, std::string& log) {
  std::vector<std::string> S;
  size_t table = 0;
  if(!readStringTable(d,S,table)) { log = "not a GENOMFLE file"; return false; }
  // the strings of the table may carry garbage after a NUL: cut there
  for(auto& s:S) { const auto z = s.find('\0'); if(z!=std::string::npos) s.resize(z); }
  auto str = [&](uint16_t i) { return i<S.size() ? S[i] : std::string(); };
  Reader r{d};
  r.p = 14;
  if(r.u32()!=0x53574547) { log = "no GEWS"; return false; }          // 'GEWS'
  const uint16_t ver = r.u16();
  if(ver<2) { log = "GEWS version " + std::to_string(ver) + " (old, not read)"; return false; }
  const uint32_t n = r.u32();
  for(uint32_t k=0; k<n && !r.bad; ++k) {
    // the property object: u16 1, u8 1, u16 class name, u16 1, u16 0, u16 1, u8 0, u16 version, u16 version,
    // u32 size of the rest
    r.p += 15;
    const uint32_t size = r.u32();
    const size_t end = r.p+size;
    if(end>table) { r.bad = true; break; }
    WeatherStates ws;
    // its properties: u16 0x1E, u32 count, then name, type, u16 0x1E, u32 size, value
    r.u16();
    const uint32_t np = r.u32();
    for(uint32_t i=0; i<np && !r.bad; ++i) {
      const std::string nm = str(r.u16()), ty = str(r.u16());
      r.u16();
      const uint32_t sz = r.u32();
      const size_t at = r.p;
      if(nm=="LoopSample" && ty=="bCString" && sz>=2) { Reader q{d,at}; ws.loopSample = str(q.u16()); }
      if(nm=="LoopVolume" && sz==4) { Reader q{d,at}; ws.loopVolume = q.f32(); }
      Reader q{d,at};
      if(nm=="ParticlesPerSecond" && sz==4) ws.particlesPerSecond = int(q.u32());
      if(nm=="SpeedMinMax" && sz==8)        { ws.speedMin = q.f32(); ws.speedMax = q.f32(); }
      if(nm=="Size" && sz==8)               { ws.size[0] = q.f32(); ws.size[1] = q.f32(); }
      if(nm=="DirectionScale" && sz==4)     ws.directionScale = q.f32();
      if(nm=="CurrentTextureTile" && sz==4) ws.currentTextureTile = int(q.u32());
      if(nm=="SpawnPointDizzer" && sz==4)   ws.spawnPointDizzer = q.f32();
      if(nm=="JitterPower" && sz==4)        ws.jitterPower = q.f32();
      if(nm=="JitterSpeed" && sz==4)        ws.jitterSpeed = q.f32();
      if(nm=="SplashDuration" && sz==4)     ws.splashDuration = q.f32();
      if(nm=="SplashTextureTile" && sz==4)  ws.splashTextureTile = int(q.u32());
      if(nm=="SplashSizeScale" && sz==8)    { ws.splashSizeScale[0] = q.f32(); ws.splashSizeScale[1] = q.f32(); }
      r.p = at+sz;
      }
    // eCWeatherStates::Read
    const uint16_t sv = r.u16();
    ws.name = str(r.u16());
    readScale(r,ws.lightDiffuse,4);
    readScale(r,ws.lightSpecular,4);
    readScale(r,ws.lightIntensity,1);
    readScale(r,ws.ambientBackLight,4);
    readScale(r,ws.ambientGeneral,4);
    readScale(r,ws.ambientIntensity,1);
    readScale(r,ws.fogColor,4);
    readScale(r,ws.fogStart,1);
    readScale(r,ws.skyColor,4);
    readScale(r,ws.hazeColor,4);
    if(sv>1) readScale(r,ws.fogEnd,1);
    if(sv>2) {
      if(sv<5) { FloatScale dummy; readScale(r,dummy,1); }
      readScale(r,ws.cloudThickness,1);
      readScale(r,ws.cloudColor,4);
      }
    if(sv>=4) readScale(r,ws.glowIntensity,1); else { ws.glowIntensity.key = {0.f}; ws.glowIntensity.val = {0.f}; }
    if(sv>=6) readScale(r,ws.shadowDensity,1);
    if(sv>6)  readScale(r,ws.temperature,1);
    if(r.bad) break;
    r.p = end;
    out.states.push_back(std::move(ws));
    }
  const uint32_t ne = r.u32();
  for(uint32_t k=0; k<ne && !r.bad; ++k) {
    WeatherEnvironment e;
    const uint16_t ev = r.u16();
    if(ev!=0) {
      e.name = str(r.u16());
      r.u8();
      const uint32_t c = r.u32();
      for(uint32_t i=0; i<c && !r.bad; ++i) {
        WeatherEnvironment::Probability p;
        p.states = str(r.u16());
        p.chance = r.f32(); p.minTime = r.f32(); p.maxTime = r.f32();
        e.probabilities.push_back(p);
        }
      }
    if(ev>1) e.musicLocation = str(r.u16());
    if(ev>2) e.climate = int(r.u32());
    out.environments.push_back(std::move(e));
    }
  if(r.bad) { log = "cut short"; return false; }
  log = std::to_string(out.states.size()) + " weather states (";
  for(size_t i=0; i<out.states.size(); ++i) {
    const auto& w = out.states[i];
    log += (i ? ", " : "") + w.name;
    if(w.particlesPerSecond>0)
      log += " [" + std::to_string(w.particlesPerSecond) + "/s tile " + std::to_string(w.currentTextureTile) +
             (w.splashDuration>0.f ? " splash " + std::to_string(w.splashTextureTile) : std::string()) + "]";
    if(!w.loopSample.empty()) log += " [" + w.loopSample + "]";
    }
  log += "), " + std::to_string(out.environments.size()) + " environments (";
  for(size_t i=0; i<out.environments.size(); ++i)
    log += (i ? ", " : "") + out.environments[i].name + " climate " + std::to_string(out.environments[i].climate);
  log += ")";
  return !out.states.empty();
  }

bool g3::findPrecipitationSetup(const std::vector<uint8_t>& d, PrecipitationSetup& out) {
  std::vector<std::string> S;
  size_t table = 0;
  if(!readStringTable(d,S,table)) return false;
  bool has = false;
  for(auto& s:S) if(s=="PrecipitationCubeSize") { has = true; break; }
  if(!has) return false;
  bool found = false;
  scanPropertyBlocks(d,S,0,table,[&](size_t, const std::vector<Property>& props) {
    if(found) return;
    bool cube = false, tiles = false;
    for(auto& p:props) { cube |= p.name=="PrecipitationCubeSize"; tiles |= p.name=="TextureTileCountU"; }
    if(!cube || !tiles) return;
    found = true;
    for(auto& p:props) {
      auto f32 = [&](size_t k) { float v = 0; if(p.size>=4*(k+1)) std::memcpy(&v,p.data+4*k,4); return v; };
      auto i32 = [&]() { int32_t v = 0; if(p.size>=4) std::memcpy(&v,p.data,4); return int(v); };
      if(p.name=="Texture" && p.size>=2) {
        uint16_t i = 0; std::memcpy(&i,p.data,2);
        if(i<S.size()) out.texture = S[i];
        }
      else if(p.name=="PrecipitationCubeSize") out.cubeSize = f32(0);
      else if(p.name=="MaxParticles")          out.maxParticles = i32();
      else if(p.name=="MaxSpawnPoints")        out.maxSpawnPoints = i32();
      else if(p.name=="TextureTileCountU")     out.tilesU = std::max(1,i32());
      else if(p.name=="TextureTileCountV")     out.tilesV = std::max(1,i32());
      else if(p.name=="Direction" && p.size>=12) for(int k=0; k<3; ++k) out.direction[k] = f32(size_t(k));
      }
    });
  out.found = found;
  return found;
  }
