#pragma once

// The particles of the effects of the game (Fix 494, in place of the guessed sparks and blood of Fix 492): an emitter
// made from a template's eCParticle_PS (g3/effects.h) throws its particles where the effect is started, they fly,
// fall, collide with the ground and fade as the template says. Engine-free: the simulation and the quads; the caller
// uploads and draws them in batches (one texture and way of blending each, shader/particle.*).
//
// The meaning of the properties follows the particle emitters of the Unreal engine, which eCParticle_PS copies name
// for name (StartVelocity, VelocityLoss, UseMaxCollisions, DrawStyle, FacingDirection...): an interpretation, the
// engine code of Gothic 3 (Engine.dll eCParticle_PS) not read. See docs/formats.md.

#include "g3/effects.h"
#include "g3/mesh.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace fx {

struct V3 {
  float x = 0, y = 0, z = 0;
  V3() = default;
  V3(float x, float y, float z) : x(x), y(y), z(z) {}
  V3 operator+(const V3& o) const { return {x+o.x,y+o.y,z+o.z}; }
  V3 operator-(const V3& o) const { return {x-o.x,y-o.y,z-o.z}; }
  V3 operator*(float k) const { return {x*k,y*k,z*k}; }
  };
float dot(const V3& a, const V3& b);
V3    cross(const V3& a, const V3& b);
float length(const V3& a);
V3    normalize(const V3& a, const V3& fallback = {0,1,0});

struct Particle {
  const g3::ParticleTemplate* t = nullptr;
  int   texture = 0;                 // the caller's slot of its texture
  V3    pos, vel, loss;
  float age = 0, life = 1;
  float size[2] = {1,1};
  float spin = 0, spinRate = 0;
  int   frame = 0;
  int   collisions = 0, maxCollisions = 0;
  bool  dead = false;
  };

class Particles {
  public:
    // ground under a point (x, z, from height y down): false where none is known
    using Ground = std::function<bool(float x, float z, float fromY, float& y)>;

    static constexpr size_t kMax = 1500;     // live at once (the oldest go first)

    // an emitter of template t at p: its particles at once (AutomaticSpawning off: MaxNumParticles at
    // ParticlesPerSecond, all within a few milliseconds - thrown together); returns how many
    int  spawn(const g3::ParticleTemplate& t, int texture, const V3& p, uint32_t seed, float delay = 0.f);

    void update(float dt, const Ground& ground);

    // one batch: a texture and a way of drawing (DrawStyle 6 added, else blended; DepthTest)
    struct Batch { int texture = 0; bool added = false; bool depthTest = true; size_t first = 0, count = 0; };
    // the quads (six corners each) by batch, the blended ones first: pos = corner, nrm = colour, uv = texture
    // coordinates (the frame of its subdivision), ao = alpha
    void build(const V3& camPos, std::vector<g3::Vertex>& out, std::vector<Batch>& batches) const;

    size_t size() const { return list.size(); }
    const std::vector<Particle>& all() const { return list; }
    void clear() { list.clear(); }

  private:
    std::vector<Particle> list;
    uint32_t rng = 0x9e3779b9u;
    float rnd();                       // 0..1
    float range(const float* r, int axis, int stride);   // a value of bCRange (min at r[axis], max at r[axis+stride])
  };

}
