#pragma once
// The weather of the game: Library/WeatherStates.g3ws as Engine.dll reads it (eCWeatherAdmin::LoadWeatherStates
// 0x1028c870, eCWeatherStates::Read 0x102918a0, eCWeatherEnvironment::Read 0x1028fdf0) and plays it
// (eCWeatherStates::SetCurrentDayTime 0x102915c0, eCWeatherEnvironment::Process 0x1028f780). See docs/formats.md,
// "Pogoda".

#include <cstdint>
#include <string>
#include <vector>

namespace g3 {

// eCFloatScale / eCColorScale: keys over the day (0 midnight .. 1), linear between them, the end ones held
// (CalcValue 0x1015f750 / 0x1015f2b0)
struct FloatScale {
  std::vector<float> key, val;
  float at(float t) const;
  };
struct ColorScale {
  std::vector<float> key;
  std::vector<float> rgba;   // 4 per key
  void at(float t, float out[4]) const;
  };

// eCWeatherState: the values of one moment (what SetCurrentDayTime fills, then blended between states)
struct WeatherState {
  float lightDiffuse[4] = {}, lightSpecular[4] = {}, lightIntensity = 0, shadowDensity = 0;
  float ambientBackLight[4] = {}, ambientGeneral[4] = {}, ambientIntensity = 0;
  float fogColor[4] = {}, fogStart = 0, fogEnd = 0;
  float skyColor[4] = {}, hazeColor[4] = {};
  float cloudThickness = 0, cloudColor[4] = {};
  float glowIntensity = 0, temperature = 0;
  void blend(const WeatherState& o, float w);     // this*(1-w) + o*w
  void addScaled(const WeatherState& o, float w); // this + o*w (eCWeatherAdmin::Process sums the zones so)
  };

// eCWeatherZone_PS (Engine.dll, gothic3sdk ge_weatherzone_ps.h): a place of the world with its own weather - a
// WeatherEnvironment of its own (Cave) and/or values of the state overwritten (eEWeatherZoneOverwrite: 0 None,
// 1 Overwrite, 2 Modulate, 3 Add - DoOverwrite 0x10296e20/0x10296e70). Shape (eEWeatherZoneShape): 0 2D_Circle,
// 1 2D_Rect, 2 3D_Sphere, 3 3D_Box; full inside the inner radius / extends, fading out to the outer ones.
struct WeatherZone {
  enum Field { LightIntensity, LightDiffuse, LightSpecular, AmbientBackLight, AmbientGeneral, AmbientIntensity,
               FogColor, FogStart, FogEnd, SkyColor, HazeColor, CloudColor, CloudThickness, FieldCount };
  int         shape = 0;
  float       innerRadius = 0, outerRadius = 0;
  float       innerExtends[3] = {}, outerExtends[3] = {};
  std::string environment, musicLocation;
  int         mode[FieldCount] = {};       // eEWeatherZoneOverwrite of each value
  float       value[FieldCount][3] = {};   // its value (colours r g b; the others in [0])
  bool        any = false;                 // a block of eCWeatherZone_PS was found
  float       fade = 1.f;                  // 0..1: a zone that fades in or out (the spawned Wth_Hailstorm), multiplies its blend factor
  // GetBlendFactor (0x10296db0): p in the world, m: the matrix of its entity (row vectors, translation in m[12..14])
  float blendFactor(const float p[3], const float m[16]) const;
  // DoOverwrites (0x10296ed0)
  void  overwrite(WeatherState& s) const;
  // the size, for the order of the zones (eCWeatherAdmin: sorted by the volume of the entity's box, the smallest
  // first - 0x1028cff0); the port: from the outer radius / extends
  float volume() const;
  static const char* fieldName(int f);
  };

// the eCWeatherZone_PS of a template file (Wth_Hailstorm: spawned by ZS_Hailstorm_FadeIn 0x1005a700); false: it has none
bool loadWeatherZoneTemplate(const std::vector<uint8_t>& data, WeatherZone& out);

// eCWeatherStates (version 7): offsets of Engine.dll in the comments
struct WeatherStates {
  std::string name;
  ColorScale  lightDiffuse;      // +0x50
  ColorScale  lightSpecular;     // +0x5c
  FloatScale  lightIntensity;    // +0x68
  FloatScale  shadowDensity;     // +0x74 (version >= 6)
  ColorScale  ambientBackLight;  // +0x80
  ColorScale  ambientGeneral;    // +0x8c
  FloatScale  ambientIntensity;  // +0x98
  ColorScale  fogColor;          // +0xa4
  FloatScale  fogStart;          // +0xb0
  FloatScale  fogEnd;            // +0xbc (version >= 2)
  ColorScale  skyColor;          // +0xc8
  ColorScale  hazeColor;         // +0xd4
  FloatScale  cloudThickness;    // +0xe0 (version >= 3)
  ColorScale  cloudColor;        // +0xec (version >= 3)
  FloatScale  glowIntensity;     // +0xf8 (version >= 4)
  FloatScale  temperature;       // +0x104 (version >= 7)
  // its properties (the class's own, before Read): what eCWeatherAdmin::Process (0x1028d070) gives the world's
  // eCPrecipitation_PS while the state's blend is over 0.5 - rain, snow and their splashes. The state's offset in
  // Engine.dll in the comments.
  int         particlesPerSecond = 0;        // +0x0c (times (blend-0.5)*2)
  float       speedMin = 800, speedMax = 1000; // +0x10 SpeedMinMax, cm/s
  float       size[2] = {0.2f,0.2f};         // +0x18 Size: the half width and half length of a drop, cm
  float       directionScale = 0;            // +0x20 the drop drawn longer by its speed on the screen
  int         currentTextureTile = 0;        // +0x24 the tile of the precipitation's texture
  float       spawnPointDizzer = 20;         // +0x28 spread round a spawn point, cm
  float       jitterPower = 0, jitterSpeed = 0; // +0x2c, +0x30 the sway of snowflakes
  float       splashDuration = 0;            // +0x34 s on the ground
  int         splashTextureTile = 0;         // +0x38
  float       splashSizeScale[2] = {1,1};    // +0x3c
  std::string loopSample;        // property LoopSample (rain, wind)
  float       loopVolume = 0;                // +0x48
  WeatherState at(float dayTime) const;
  };

// eCWeatherEnvironment: Myrtana, Varant, Nordmar, Cave...: the chance of each state and how long it lasts (in days)
struct WeatherEnvironment {
  struct Probability { std::string states; float chance = 0, minTime = 0, maxTime = 0; };
  std::string name, musicLocation;
  int         climate = 0;       // eEAmbientClimate: 0 Mediterranean, 1 Arctic, 2 Desert, 3 Cave
  std::vector<Probability> probabilities;
  };

struct WeatherLibrary {
  std::vector<WeatherStates>      states;
  std::vector<WeatherEnvironment> environments;
  const WeatherStates*      find(const std::string& name) const;
  const WeatherEnvironment* environment(const std::string& name) const;
  };

bool loadWeatherLibrary(const std::vector<uint8_t>& data, WeatherLibrary& out, std::string& log);

// eCPrecipitation_PS: the world's precipitation entity (what eCWeatherAdmin::Process fills from the states). The
// values of PostInitializeProperties (0x102946c0) unless the entity is found in the world's files.
struct PrecipitationSetup {
  std::string texture;                 // Texture (an atlas of tiles: CurrentTextureTile, SplashTextureTile)
  float cubeSize       = 1000;         // PrecipitationCubeSize: the box round the camera, half its side, cm
  int   maxParticles   = 3000;         // MaxParticles
  int   maxSpawnPoints = 500;          // MaxSpawnPoints
  float direction[3]   = {0,-1,0};     // Direction (normalized)
  int   tilesU = 1, tilesV = 1;        // TextureTileCountU / V
  bool  found = false;                 // read from a file (else the defaults above)
  };
// looks for a property block of eCPrecipitation_PS (PrecipitationCubeSize with TextureTileCountU) in a GENOMFLE file
bool findPrecipitationSetup(const std::vector<uint8_t>& data, PrecipitationSetup& out);

// eCWeatherEnvironment::Process (0x1028f780): the state going on, the next one and the blend between them. time:
// the absolute day time of the game (days + seconds/86400). rand01: a random number 0..1 (rand()/32767 of the game).
class WeatherSequencer {
  public:
    // returns true when a new state was chosen (for the log)
    template<class Rand>
    bool process(const WeatherLibrary& lib, const WeatherEnvironment& env, double time, Rand&& rand01);
    const WeatherStates* current = nullptr;
    const WeatherStates* next    = nullptr;
    double start = 0;
    float  duration = 0, blend = 0;
    const WeatherEnvironment* env = nullptr;
  };

template<class Rand>
bool WeatherSequencer::process(const WeatherLibrary& lib, const WeatherEnvironment& e, double time, Rand&& rand01) {
  bool changed = false;
  if(env!=&e) { env = &e; current = next = nullptr; blend = 1.f; }
  if(blend>=1.f || time<start) {
    start = time;
    current = next;
    if(current==nullptr) {
      // the beginning: the most probable state, for its longest time
      float best = 0;
      for(auto& p:e.probabilities)
        if(p.chance>best) { if(auto* s = lib.find(p.states)) { current = s; duration = p.maxTime; best = p.chance; } }
      }
    // the next one: each other state of a chance > 0 draws rand; taken when rand <= chance, the one of the highest
    // rand/chance wins; its time random between min and max
    const WeatherStates* pick = nullptr;
    float score = 0;
    for(auto& p:e.probabilities) {
      if(p.chance<=0.f) continue;
      const WeatherStates* s = lib.find(p.states);
      if(s==nullptr || s==current) continue;
      const float r = rand01();
      if(r<=p.chance && r/p.chance>score) {
        pick = s; score = r/p.chance;
        duration = rand01()*(p.maxTime-p.minTime)+p.minTime;
        }
      }
    next = pick!=nullptr ? pick : current;
    changed = true;
    }
  blend = duration>0.f ? float((time-start)/double(duration)) : 1.f;
  blend = blend<0.f ? 0.f : blend>1.f ? 1.f : blend;
  return changed;
  }

}
