// The sparks and blood of the fight (src/particles.h, Fix 492) without the engine: thrown, falling, landing, dying,
// their quads. Prints what happened; exit 1 on failure.
#include "particles.h"

#include <cstdio>

static int failed = 0;
static void expect(bool ok, const char* what) {
  std::printf("%s %s\n",ok ? "[ok]  " : "[FAIL]",what);
  if(!ok) ++failed;
  }

int main() {
  using namespace fx;
  const Particles::Ground flat = [](float, float, float, float& y) { y = 0.f; return true; };
  {
    Particles ps;
    const int n = ps.sparks({0,120,0},{0,0,-1},{600,0,0},1.f,7);
    expect(n>=30 && ps.size()==size_t(n),"a fast blade throws many sparks");
    bool outward = true;
    for(auto& p:ps.all()) if(p.vel.z>1e-3f) outward = false;
    expect(outward,"they fly out of the surface met");
    std::vector<g3::Vertex> bl, add;
    ps.build({0,150,-300},bl,add);
    expect(bl.empty() && add.size()==size_t(n)*6,"sparks are added, six corners each");
    for(int i=0; i<60; ++i) ps.update(1.f/60.f,flat);
    expect(ps.size()==0,"all sparks gone within a second");
  }
  {
    Particles ps;
    const int n = ps.blood({0,120,0},{0,0,-1},{0,0,-300},1.f,3);
    expect(n>=20,"a heavy wound throws blood");
    bool below = false, landed = false;
    for(int i=0; i<45; ++i) {
      ps.update(1.f/60.f,flat);
      for(auto& p:ps.all()) { if(p.pos.y<-0.01f) below = true; if(p.landed) landed = true; }
    }
    expect(landed && !below,"drops land on the ground, none under it");
    std::vector<g3::Vertex> bl, add;
    ps.build({0,150,-300},bl,add);
    expect(add.empty() && !bl.empty(),"blood is blended, not added");
    for(int i=0; i<120; ++i) ps.update(1.f/60.f,flat);
    expect(ps.size()==0,"the blood is gone after two seconds");
  }
  {
    Particles ps;
    for(int i=0; i<40; ++i) ps.sparks({0,100,0},{0,1,0},{},1.f,uint32_t(i));
    expect(ps.size()<=Particles::kMax,"no more than kMax live");
  }
  std::printf(failed ? "%d failed\n" : "all passed\n",failed);
  return failed ? 1 : 0;
  }
