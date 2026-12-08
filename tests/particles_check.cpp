// The particles of the effects (src/particles.h, Fix 494) without the engine: emitters made from templates like the
// blood and sparks of the fight (the kind of values those templates hold, written here by hand), thrown, falling,
// dying on the ground, their quads and batches. Prints what happened; exit 1 on failure.
#include "particles.h"

#include <cmath>
#include <cstdio>

static int failed = 0;
static void expect(bool ok, const char* what) {
  std::printf("%s %s\n",ok ? "[ok]  " : "[FAIL]",what);
  if(!ok) ++failed;
  }

static g3::ParticleTemplate drops() {
  g3::ParticleTemplate t;
  t.name = "drops";
  t.maxParticles = 60; t.particlesPerSecond = 8000;
  t.lifetime[0] = t.lifetime[1] = 3;
  const float v[6] = {-15,-350,-15,15,-250,15};
  for(int i=0; i<6; ++i) t.startVelocity[i] = v[i];
  t.acceleration[1] = -400;
  const float sz[6] = {1.5f,4,0,3,6,0};
  for(int i=0; i<6; ++i) t.startSize[i] = sz[i];
  t.texture = "drop.tga"; t.drawStyle = 1; t.numU = 3; t.randomSubdivision = true; t.subEnd = 3;
  t.depthTest = false; t.useCollision = true; t.useMaxCollisions = true; t.maxCollisions[0] = t.maxCollisions[1] = 1;
  t.facing = 1;
  return t;
  }

static g3::ParticleTemplate sparks() {
  g3::ParticleTemplate t;
  t.name = "sparks";
  t.maxParticles = 5; t.particlesPerSecond = 5000;
  t.lifetime[0] = t.lifetime[1] = 0.5f;
  const float v[6] = {-250,-250,-250,250,250,250};
  for(int i=0; i<6; ++i) t.startVelocity[i] = v[i];
  t.acceleration[1] = -120;
  t.useSizeScale = true;
  t.sizeScale.dims = 3;
  t.sizeScale.keys = {0,1,1,1, 0.5f,1,1,1, 1,0,0,0};
  const float sz[6] = {5,10,0,5,10,0};
  for(int i=0; i<6; ++i) t.startSize[i] = sz[i];
  t.texture = "spark.tga"; t.drawStyle = 6; t.depthTest = true; t.facing = 1;
  return t;
  }

int main() {
  using namespace fx;
  const Particles::Ground flat = [](float, float, float, float& y) { y = 0.f; return true; };
  const auto b = drops();
  const auto s = sparks();
  {
    Particles ps;
    const int n = ps.spawn(b,0,{0,120,0},3);
    expect(n==60 && ps.size()==60,"a burst of MaxNumParticles");
    bool down = true;
    for(auto& p:ps.all()) if(p.vel.y>-250.f || p.vel.y<-350.f) down = false;
    expect(down,"StartVelocity within its range");
    bool below = false;
    for(int i=0; i<60; ++i) {
      ps.update(1.f/60.f,flat);
      for(auto& p:ps.all()) if(p.pos.y<-0.01f) below = true;
      }
    expect(!below,"none under the ground");
    expect(ps.size()==0,"UseMaxCollisions 1: the drops end on the ground (within a second)");
  }
  {
    Particles ps;
    ps.spawn(s,1,{0,120,0},5);
    ps.spawn(b,0,{0,120,0},6);
    ps.update(0.02f,flat);
    std::vector<g3::Vertex> v;
    std::vector<Particles::Batch> batches;
    ps.build({0,150,-300},v,batches);
    expect(batches.size()==2 && !batches[0].added && batches[1].added,"blended batch first, then the added one");
    expect(batches.size()==2 && batches[0].depthTest && batches[1].depthTest,"all tested against the depth (Fix 496)");
    expect(v.size()==size_t(65)*6,"six corners each");
    bool frames = true;
    for(size_t i=0; i<batches[0].count; ++i) if(v[i].uv[0]<0.f || v[i].uv[0]>1.f || v[i].uv[1]<0.f || v[i].uv[1]>1.f) frames = false;
    expect(frames,"frames within the texture");
    for(int i=0; i<20; ++i) ps.update(1.f/60.f,flat);
    for(int i=0; i<3; ++i) ps.update(1.f/60.f,flat);
    expect(ps.size()>0,"the sparks still alive at 0.4 s");
    for(int i=0; i<8; ++i) ps.update(1.f/60.f,flat);
    bool gone = true;
    for(auto& p:ps.all()) if(p.t==&s) gone = false;
    expect(gone,"the sparks gone after their lifetime (0.5 s)");
  }
  {
    g3::ParticleCurve c;
    c.dims = 1; c.keys = {0,1, 0.5f,1, 1,0};
    expect(c.at(0.25f,0)>0.99f && std::fabs(c.at(0.75f,0)-0.5f)<1e-3f,"curve linear between keys");
  }
  std::printf(failed ? "%d failed\n" : "all passed\n",failed);
  return failed ? 1 : 0;
  }
