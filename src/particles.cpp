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

float Particles::range(const float* r, int axis, int stride) {
  const float a = r[axis], b = r[axis+stride];
  return a+(b-a)*rnd();
  }

int Particles::spawn(const g3::ParticleTemplate& t, int texture, const V3& p, uint32_t seed, float delay) {
  rng ^= seed*2654435761u;
  const int count = std::clamp(t.maxParticles,0,int(kMax));
  const int frames = std::max(1,t.numU)*std::max(1,t.numV);
  for(int i=0; i<count; ++i) {
    if(list.size()>=kMax)
      list.erase(list.begin());
    Particle q;
    q.t = &t;
    q.texture = texture;
    // where: a box (StartBoxLocation) or a sphere (StartSphereRadius) about the point, moved by StartLocationOffset
    V3 at = p+V3{t.startOffset[0],t.startOffset[1],t.startOffset[2]};
    if(t.startLocationShape==1) {
      const V3 dir = normalize(V3{rnd()*2.f-1.f,rnd()*2.f-1.f,rnd()*2.f-1.f});
      at = at+dir*range(t.startSphere,0,1);
      }
    else
      at = at+V3{range(t.startBox,0,3),range(t.startBox,1,3),range(t.startBox,2,3)};
    q.pos  = at;
    q.vel  = {range(t.startVelocity,0,3),range(t.startVelocity,1,3),range(t.startVelocity,2,3)};
    q.loss = {range(t.velocityLoss,0,3),range(t.velocityLoss,1,3),range(t.velocityLoss,2,3)};
    q.life = std::max(0.01f,range(t.lifetime,0,1));
    q.age  = std::max(0.f,range(t.initialAge,0,1));
    // a burst of MaxNumParticles at ParticlesPerSecond: each a little later than the one before
    if(t.particlesPerSecond>0.f) q.age -= float(i)/t.particlesPerSecond;
    q.age -= std::max(0.f,range(t.initialDelay,0,1))+std::max(0.f,delay);
    q.size[0] = range(t.startSize,0,3);
    q.size[1] = t.uniformSize ? q.size[0] : range(t.startSize,1,3);
    if(t.spin) {
      q.spin     = range(t.startSpin,0,3)*6.2831853f;
      q.spinRate = range(t.spinsPerSecond,0,3)*6.2831853f*(rnd()<0.5f ? -1.f : 1.f);
      }
    // the frame of the texture: at random between SubdivisionStart and SubdivisionEnd (its last one, at most the
    // frames there are), else the first
    const int lo = std::clamp(t.subStart,0,frames-1);
    const int hi = std::clamp(t.subEnd>t.subStart ? t.subEnd-1 : frames-1,lo,frames-1);
    q.frame = t.randomSubdivision ? lo+int(rnd()*float(hi-lo+1))%(hi-lo+1) : lo;
    q.maxCollisions = int(range(t.maxCollisions,0,1)+0.5f);
    list.push_back(q);
    }
  return count;
  }

void Particles::update(float dt, const Ground& ground) {
  if(dt<=0.f)
    return;
  for(auto& p:list) {
    if(p.dead)
      continue;
    const float before = p.age;
    p.age += dt;
    if(p.age<=0.f)
      continue;                        // not out yet
    const float step = before<0.f ? p.age : dt;
    if(p.age>=p.life) { p.dead = true; continue; }
    const auto& t = *p.t;
    p.vel = p.vel+V3{t.acceleration[0],t.acceleration[1],t.acceleration[2]}*step;
    p.vel = p.vel-V3{p.vel.x*p.loss.x,p.vel.y*p.loss.y,p.vel.z*p.loss.z}*step;
    p.vel.x = std::clamp(p.vel.x,-t.maxVelocity[0],t.maxVelocity[0]);
    p.vel.y = std::clamp(p.vel.y,-t.maxVelocity[1],t.maxVelocity[1]);
    p.vel.z = std::clamp(p.vel.z,-t.maxVelocity[2],t.maxVelocity[2]);
    V3 v = p.vel;
    if(t.useVelocityScale && !t.velocityScale.empty()) {
      const float u = p.age/p.life;
      v = {v.x*t.velocityScale.at(u,0),v.y*t.velocityScale.at(u,1),v.z*t.velocityScale.at(u,2)};
      }
    const V3 next = p.pos+v*step;
    p.spin += p.spinRate*step;
    float gy = 0;
    if(t.useCollision && ground && v.y<0.f && ground(next.x,next.z,p.pos.y+5.f,gy) && next.y<=gy) {
      // on the ground: UseMaxCollisions ends it after MaxCollisions, else it bounces by DampingFactor
      ++p.collisions;
      if(t.useMaxCollisions && p.collisions>=std::max(1,p.maxCollisions)) { p.dead = true; continue; }
      p.pos = {next.x,gy,next.z};
      p.vel = {p.vel.x*t.damping[0],-p.vel.y*t.damping[1],p.vel.z*t.damping[2]};
      continue;
      }
    p.pos = next;
    }
  list.erase(std::remove_if(list.begin(),list.end(),[](const Particle& p) { return p.dead; }),list.end());
  }

void Particles::build(const V3& camPos, std::vector<g3::Vertex>& out, std::vector<Batch>& batches) const {
  out.clear();
  batches.clear();
  // the batches: blended first, then added; by texture and depth test within
  std::vector<const Particle*> order;
  order.reserve(list.size());
  for(auto& p:list) if(!p.dead && p.age>=0.f) order.push_back(&p);
  auto key = [](const Particle* p) {
    return std::make_tuple(p->t->drawStyle==6 ? 1 : 0,p->texture);
    };
  std::stable_sort(order.begin(),order.end(),[&](const Particle* a, const Particle* b) { return key(a)<key(b); });
  for(const Particle* pp:order) {
    const Particle& p = *pp;
    const auto& t = *p.t;
    const bool added = t.drawStyle==6;
    if(batches.empty() || batches.back().texture!=p.texture || batches.back().added!=added ||
       !batches.back().depthTest) {
      // always tested against the depth of the world (Fix 496): DepthTest 0 of the blood taken as "the depth not
      // written" - read as "not tested" (Fix 494) the blood showed through the walls of the houses
      Batch b; b.texture = p.texture; b.added = added; b.depthTest = true; b.first = out.size();
      batches.push_back(b);
      }
    const float u = std::clamp(p.age/p.life,0.f,1.f);
    float sx = p.size[0], sy = p.size[1];
    if(t.useSizeScale && !t.sizeScale.empty()) { sx *= t.sizeScale.at(u,0); sy *= t.sizeScale.at(u,1); }
    if(sx<=0.f || sy<=0.f) continue;
    float col[4] = {1,1,1,1};
    if(t.useColorScale && !t.colorScale.empty())
      for(int c=0; c<4; ++c) col[c] = t.colorScale.at(u,c);
    if(t.fadeIn && t.fadeInEnd>0.f && p.age<t.fadeInEnd) col[3] *= p.age/t.fadeInEnd;
    if(t.fadeOut && p.age>t.fadeOutStart && p.life>t.fadeOutStart)
      col[3] *= std::max(0.f,1.f-(p.age-t.fadeOutStart)/(p.life-t.fadeOutStart));
    // the way it faces: 1 its up along its flight, 4 flat on ProjectionNormal, else turned to the camera
    const V3 toCam = normalize(camPos-p.pos,{0,0,1});
    V3 right, up;
    if(t.facing==1 && length(p.vel)>1e-3f) {
      up    = normalize(p.vel);
      right = normalize(cross(up,toCam),{1,0,0});
      }
    else if(t.facing==4) {
      const V3 n = normalize(V3{t.projectionNormal[0],t.projectionNormal[1],t.projectionNormal[2]});
      right = normalize(cross(n,std::fabs(n.y)<0.9f ? V3{0,1,0} : V3{1,0,0}));
      up    = cross(n,right);
      }
    else {
      right = normalize(cross({0,1,0},toCam),{1,0,0});
      up    = cross(toCam,right);
      }
    if(p.spin!=0.f) {
      const float c = std::cos(p.spin), s = std::sin(p.spin);
      const V3 r2 = right*c+up*s, u2 = up*c-right*s;
      right = r2; up = u2;
      }
    // StartSize as the whole side of the quad (Fix 496; as half of it, Fix 494, every particle was twice as large
    // as on the PC)
    const V3 rx = right*(sx*0.5f), uy = up*(sy*0.5f);
    const V3 c[4] = {p.pos-rx-uy, p.pos+rx-uy, p.pos+rx+uy, p.pos-rx+uy};
    const int nu = std::max(1,t.numU), nv = std::max(1,t.numV);
    const float u0 = float(p.frame%nu)/float(nu), v0 = float((p.frame/nu)%nv)/float(nv);
    const float du = 1.f/float(nu), dv = 1.f/float(nv);
    const float uv[4][2] = {{u0,v0+dv},{u0+du,v0+dv},{u0+du,v0},{u0,v0}};
    const int ix[6] = {0,1,2,0,2,3};
    for(int k:ix) {
      g3::Vertex x = {};
      x.pos[0] = c[k].x; x.pos[1] = c[k].y; x.pos[2] = c[k].z;
      x.nrm[0] = col[0]; x.nrm[1] = col[1]; x.nrm[2] = col[2];
      x.uv[0] = uv[k][0]; x.uv[1] = uv[k][1];
      x.ao = col[3];
      x.blend = 0;
      out.push_back(x);
      }
    batches.back().count = out.size()-batches.back().first;
    }
  while(!batches.empty() && batches.back().count==0) batches.pop_back();
  }

}
