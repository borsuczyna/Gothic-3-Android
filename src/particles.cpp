#include "particles.h"

#include <algorithm>
#include <cmath>

namespace fx {

float dot(const V3& a, const V3& b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
V3    cross(const V3& a, const V3& b) { return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
float length(const V3& a) { return std::sqrt(dot(a,a)); }
V3    normalize(const V3& a, const V3& fallback) {
  const float l = length(a);
  return l>1e-5f ? a*(1.f/l) : fallback;
  }

float Particles::rnd() {
  rng = rng*1664525u+1013904223u;
  return float(rng>>8)/float(1u<<24);
  }

void Particles::add(const Particle& p) {
  if(list.size()>=kMax)
    list.erase(list.begin());       // the oldest (the list is in the order they were thrown)
  list.push_back(p);
  }

int Particles::sparks(const V3& p, const V3& n, const V3& swing, float strength, uint32_t seed) {
  rng ^= seed*2654435761u;
  strength = std::clamp(strength,0.f,1.f);
  const V3   nn = normalize(n);
  const V3   sw = normalize(swing,{0,0,0});
  const int  count = 10+int(22.f*strength);
  for(int i=0; i<count; ++i) {
    // out of the surface and on along the blade, scattered wide
    const V3 r{rnd()*2.f-1.f,rnd()*2.f-1.f,rnd()*2.f-1.f};
    V3 d = normalize(nn+sw*0.8f+r*0.9f+V3{0,0.25f,0},nn);
    if(dot(d,nn)<0.f) d = d-nn*(2.f*dot(d,nn));
    Particle s;
    s.kind    = Kind::Spark;
    s.pos     = p;
    s.vel     = d*((250.f+550.f*rnd())*(0.5f+0.5f*strength));
    s.maxLife = s.life = 0.18f+0.27f*rnd();
    s.size    = 0.6f+0.6f*rnd();
    s.color[0] = 1.f; s.color[1] = 0.75f+0.15f*rnd(); s.color[2] = 0.35f+0.15f*rnd();
    add(s);
    }
  return count;
  }

int Particles::blood(const V3& p, const V3& n, const V3& swing, float amount, uint32_t seed) {
  rng ^= seed*2246822519u;
  amount = std::clamp(amount,0.f,1.5f);
  const V3  nn = normalize(n);
  const V3  sw = normalize(swing,{0,0,0});
  const int drops = 6+int(20.f*amount);
  for(int i=0; i<drops; ++i) {
    const V3 r{rnd()*2.f-1.f,rnd()*2.f-1.f,rnd()*2.f-1.f};
    const V3 d = normalize(sw+nn*0.6f+V3{0,0.5f,0}+r*0.6f,nn);
    Particle b;
    b.kind    = Kind::Drop;
    b.pos     = p+r*2.f;
    b.vel     = d*(120.f+300.f*rnd());
    b.maxLife = b.life = 0.6f+0.5f*rnd();
    b.size    = 0.8f+1.2f*rnd();
    b.color[0] = 0.35f+0.15f*rnd(); b.color[1] = 0.02f; b.color[2] = 0.02f;
    add(b);
    }
  const int puffs = 2+int(3.f*amount);
  for(int i=0; i<puffs; ++i) {
    const V3 r{rnd()*2.f-1.f,rnd()*2.f-1.f,rnd()*2.f-1.f};
    Particle m;
    m.kind    = Kind::Mist;
    m.pos     = p+r*3.f;
    m.vel     = normalize(sw+nn*0.5f+r*0.5f,nn)*(40.f+50.f*rnd());
    m.maxLife = m.life = 0.3f+0.2f*rnd();
    m.size    = 4.f+3.f*rnd();
    m.color[0] = 0.45f; m.color[1] = 0.03f; m.color[2] = 0.03f;
    add(m);
    }
  return drops+puffs;
  }

void Particles::update(float dt, const Ground& ground) {
  if(dt<=0.f)
    return;
  const float g = 980.f;                  // cm/s^2
  for(auto& p:list) {
    p.life -= dt;
    if(p.life<=0.f || p.landed)
      continue;
    if(p.kind==Kind::Mist) {
      p.vel = p.vel*std::exp(-dt*4.f);
      p.pos = p.pos+p.vel*dt;
      continue;
      }
    p.vel.y -= g*dt*(p.kind==Kind::Spark ? 0.7f : 1.f);
    p.vel = p.vel*std::exp(-dt*(p.kind==Kind::Spark ? 1.5f : 0.6f));
    const V3 next = p.pos+p.vel*dt;
    float gy = 0;
    if(ground && p.vel.y<0.f && ground(next.x,next.z,p.pos.y+5.f,gy) && next.y<=gy) {
      if(p.kind==Kind::Spark && p.bounces==0) {
        // a spark skips once off the ground, slower
        p.pos = {next.x,gy+0.5f,next.z};
        p.vel = {p.vel.x*0.4f,-p.vel.y*0.3f,p.vel.z*0.4f};
        p.life = std::min(p.life,0.15f);
        ++p.bounces;
        }
      else {
        // a drop stays where it fell a moment (a small dark spot), a spark dies
        p.pos = {next.x,gy+0.3f,next.z};
        p.vel = {};
        p.landed = true;
        p.life = std::min(p.life,p.kind==Kind::Drop ? 0.35f : 0.05f);
        }
      continue;
      }
    p.pos = next;
    }
  list.erase(std::remove_if(list.begin(),list.end(),[](const Particle& p) { return p.life<=0.f; }),list.end());
  }

void Particles::build(const V3& camPos, std::vector<g3::Vertex>& blended, std::vector<g3::Vertex>& additive) const {
  blended.clear();
  additive.clear();
  auto vert = [](std::vector<g3::Vertex>& out, const V3& p, const Particle& s, float u, float v, float a) {
    g3::Vertex x = {};
    x.pos[0] = p.x; x.pos[1] = p.y; x.pos[2] = p.z;
    x.nrm[0] = s.color[0]; x.nrm[1] = s.color[1]; x.nrm[2] = s.color[2];
    x.uv[0] = u; x.uv[1] = v;
    x.ao = a;
    x.blend = float(int(s.kind));
    out.push_back(x);
    };
  auto quad = [&](std::vector<g3::Vertex>& out, const Particle& s, const V3 c[4], float a) {
    // corners: 0 (-1,0) 1 (1,0) 2 (1,1) 3 (-1,1)
    const float uv[4][2] = {{-1,0},{1,0},{1,1},{-1,1}};
    const int   ix[6] = {0,1,2,0,2,3};
    for(int k:ix) vert(out,c[k],s,uv[k][0],uv[k][1],a);
    };
  for(auto& s:list) {
    const float age = 1.f-std::clamp(s.life/std::max(1e-3f,s.maxLife),0.f,1.f);
    const V3 toCam = normalize(camPos-s.pos,{0,0,1});
    if(s.kind==Kind::Mist) {
      const V3 right = normalize(cross({0,1,0},toCam),{1,0,0});
      const V3 up    = cross(toCam,right);
      const float r  = s.size*(1.f+1.5f*age);
      // (the v of the quad goes 0..1: the shader of the mist maps it to -1..1 and reads a disc)
      const V3 c[4] = {s.pos-right*r-up*r, s.pos+right*r-up*r, s.pos+right*r+up*r, s.pos-right*r+up*r};
      quad(blended,s,c,0.45f*(1.f-age));
      continue;
      }
    // a streak along the flight: the head at pos, the tail back along the velocity
    const float sp  = length(s.vel);
    const V3    ax  = s.landed ? normalize(cross(toCam,{1,0,0}),{0,0,1}) : normalize(s.vel,{0,1,0});
    float len = s.kind==Kind::Spark ? std::clamp(sp*0.025f,3.f,25.f) : std::max(s.size*2.f,std::min(sp*0.012f,8.f));
    if(s.landed) len = s.size*2.f;
    const V3 side = normalize(cross(ax,toCam),{1,0,0})*s.size;
    const V3 tail = s.pos-ax*len;
    const V3 c[4] = {tail-side, tail+side, s.pos+side, s.pos-side};
    if(s.kind==Kind::Spark) {
      const float a = std::sqrt(std::max(0.f,1.f-age));
      Particle hot = s;
      // cooling: from yellow-white to orange-red
      hot.color[1] = s.color[1]*(1.f-0.5f*age);
      hot.color[2] = s.color[2]*(1.f-0.8f*age);
      quad(additive,hot,c,a);
      }
    else {
      const float a = 0.9f*std::min(1.f,s.life/0.25f);
      quad(blended,s,c,a);
      }
    }
  }

}
