// The particles of the effects (src/particles.h, Fix 494, emitters as Engine.dll plays them since Fix 500) without the engine: emitters made from templates like the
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
  t.depthTest = false; t.useCollision = true; t.useMaxCollisions = true; t.maxCollisions[0] = t.maxCollisions[1] = 0;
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

static g3::ParticleTemplate torch() {
  g3::ParticleTemplate t;
  t.name = "torch";
  t.maxParticles = 25; t.particlesPerSecond = 5; t.respawnDead = true;
  t.lifetime[0] = t.lifetime[1] = 2;
  t.startVelocity[1] = t.startVelocity[4] = 20;
  t.texture = "flame.tga"; t.drawStyle = 6; t.numU = 3; t.numV = 3; t.subStart = 0; t.subEnd = 15;
  t.fadeOut = true; t.fadeOutStart = 1; t.faceOut[3] = 1;
  return t;
  }

int main() {
  using namespace fx;
  const Particles::Ground flat = [](float, float, float, float& y) { y = 0.f; return true; };
  const auto b = drops();
  const auto s = sparks();
  const auto f = torch();
  {
    Particles ps;
    expect(ps.start(b,0,{0,120,0},3)!=0 && ps.size()==0,"an emitter started, its particles come with the frames");
    ps.update(1.f/60.f,flat);
    expect(ps.size()==60,"8000 a second: all MaxNumParticles in the first frame");
    bool down = true;
    for(auto& p:ps.emitters()[0].slots) if(p.vel.y>-250.f || p.vel.y<-350.f-400.f/60.f) down = false;
    expect(down,"StartVelocity within its range");
    bool below = false;
    for(int i=0; i<60; ++i) {
      ps.update(1.f/60.f,flat);
      for(auto& e:ps.emitters()) for(auto& p:e.slots) if(!p.dead && p.pos.y<-0.01f) below = true;
      }
    expect(!below,"none under the ground");
    expect(ps.size()==0 && ps.emitterCount()==0,"MaxCollisions 0: the drops end on the first touch of the ground, the emitter with them");
  }
  {
    Particles ps;
    ps.start(s,1,{0,120,0},5);
    ps.start(b,0,{0,120,0},6);
    ps.update(0.02f,flat);
    std::vector<g3::Vertex> v;
    std::vector<Particles::Batch> batches;
    ps.build({0,150,-300},v,batches);
    expect(batches.size()==2 && !batches[0].added && batches[1].added,"blended batch first, then the added one");
    expect(batches.size()==2 && batches[0].depthTest && batches[1].depthTest,"all tested against the depth (Fix 496)");
    expect(v.size()==size_t(65)*6,"six corners each");
    bool frames = true;
    for(size_t i=0; i<batches[0].count; ++i) if(v[i].uv[0]<0.f || v[i].uv[0]>1.f || v[i].uv[1]<0.f || v[i].uv[1]>1.f) frames = false;
    expect(frames,"frames within the texture ((NumU+1) columns)");
    for(int i=0; i<23; ++i) ps.update(1.f/60.f,flat);
    expect(ps.size()>0,"the sparks still alive at 0.4 s");
    for(int i=0; i<8; ++i) ps.update(1.f/60.f,flat);
    bool gone = true;
    for(auto& e:ps.emitters()) if(e.t==&s) gone = false;
    expect(gone,"the sparks gone after their lifetime (0.5 s), their emitter too");
  }
  {
    Particles ps;
    const uint32_t id = ps.start(f,0,{0,0,0},7,0.f,true);
    for(int i=0; i<600; ++i) ps.update(1.f/60.f,flat);
    const size_t n = ps.size();
    expect(n>=9 && n<=11,"a torch: 5 a second living 2 s - about 10 at once after 10 s");
    expect(ps.emitterCount()==1,"the world's emitter stays");
    std::vector<g3::Vertex> v;
    std::vector<Particles::Batch> batches;
    ps.build({0,0,-300},v,batches);
    float du = 0;
    if(!v.empty()) du = std::fabs(v[1].uv[0]-v[0].uv[0]);
    expect(std::fabs(du-0.25f)<1e-4f,"NumU 3: four frames across");
    float side = v.empty() ? 0 : std::fabs(v[1].pos[0]-v[0].pos[0]);
    expect(std::fabs(side-2.f)<1e-3f,"StartSize 1: a quad 2 across (corners at ±size)");
    ps.stop(id);
    expect(ps.emitterCount()==0 && ps.size()==0,"stopped: gone");
    g3::ParticleTemplate haze = f; haze.texture.clear();
    expect(ps.start(haze,0,{0,0,0},1)==0,"no texture (heat haze): not started");
  }
  {
    g3::ParticleCurve c;
    c.dims = 1; c.keys = {0,1, 0.5f,1, 1,0};
    expect(c.at(0.25f,0)>0.99f && std::fabs(c.at(0.75f,0)-0.5f)<1e-3f,"curve linear between keys");
  }
  std::printf(failed ? "%d failed\n" : "all passed\n",failed);
  return failed ? 1 : 0;
  }
