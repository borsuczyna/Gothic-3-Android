#pragma once

// Sparks and blood where a blade meets (Fix 492). NOT the game's: Gothic 3 plays its effects (gCEffect, the
// compiled effect files of the archives) for a hit; the port reads none of them yet. Ours is a small CPU system:
// points thrown out of the contact point, falling, fading, drawn as quads facing the camera (sparks as streaks
// along their flight). All numbers are GUESSED, chosen to look like the PC recordings at a glance.
//
// Engine-free: the simulation and the quads; the caller uploads the quads (g3::Vertex: pos = corner, nrm = colour,
// uv = corner of the quad -1..1, ao = alpha, blend = kind) and draws them (shader/particle.*).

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

enum class Kind : uint8_t {
  Spark = 0,     // metal on metal: hot, quick, streaks, bounce once off the ground (additive)
  Drop  = 1,     // blood: dark red drops falling (alpha blended)
  Mist  = 2,     // blood: a short puff at the wound, growing and fading (alpha blended)
  };

struct Particle {
  V3    pos, vel;
  float life = 0, maxLife = 1;   // s left, s in all
  float size = 1;                // cm (half the side of its quad; a spark: its width)
  float color[3] = {1,1,1};
  Kind  kind = Kind::Spark;
  bool  landed = false;
  uint8_t bounces = 0;
  };

class Particles {
  public:
    // ground under a point (x, z, from height y down): false where none is known
    using Ground = std::function<bool(float x, float z, float fromY, float& y)>;

    static constexpr size_t kMax = 600;     // live at once (the oldest go first)

    // metal on metal at p: n out of the surface met (the sparks fly back into the half space of n and along the
    // blade), strength 0..1 (the speed of the blade)
    int  sparks(const V3& p, const V3& n, const V3& swing, float strength, uint32_t seed);
    // a wound at p: blood thrown along the swing and out of the body (n), amount by the damage (0..1), a kill more
    int  blood(const V3& p, const V3& n, const V3& swing, float amount, uint32_t seed);

    void update(float dt, const Ground& ground);
    // the quads of the live ones, back to front is not needed: two passes (blended blood, then additive sparks)
    void build(const V3& camPos, std::vector<g3::Vertex>& blended, std::vector<g3::Vertex>& additive) const;

    size_t size() const { return list.size(); }
    const std::vector<Particle>& all() const { return list; }
    void clear() { list.clear(); }

  private:
    void add(const Particle& p);
    std::vector<Particle> list;
    uint32_t rng = 0x9e3779b9u;
    float rnd();        // 0..1
  };

}
