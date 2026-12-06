#include "world.h"

#include <Tempest/Log>
#include <Tempest/MemReader>
#include <Tempest/Pixmap>

#include <algorithm>
#include <chrono>
#include <future>
#include <functional>
#include <cstring>
#include <map>
#include <cstdio>
#include <queue>
#include <regex>
#include <unordered_map>

#include "g3/ini.h"
#include "g3/assets.h"
#include "g3/genome.h"
#include "g3/actor.h"
#include "g3/rules.h"

// the clock of the mouths: real time, as the voice plays (the time of the frames is cut at 0.1 s a frame: after a
// frame held long - a voice decoded, a cell loaded - the mouth was behind its voice for the rest of the line)
static double speechClock() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
  }


using namespace Tempest;

namespace {

// reading at a bookstand: how long he stands at it before he steps back (s; a guess, the game's state Bookstand
// waits for the player)
constexpr float kBookstandRead = 4.f;
constexpr float kVegetationRange = 6000.f;  // grass and other small plants (the game: ViewRange 5000)

struct Push {
  float mvp[16];
  float model[16];   // unused cells of the game matrix: [3] = alpha cutoff, [7] = fog distance, [11] = uv scale,
                     // [15] = 1 for water, 2 for two blended textures, 3 plants and 4 leaves moving in the wind
                     // (the shader uses only the 3x3 part for normals)
  };
static_assert(sizeof(Push)==128, "push constants must fit the 128 bytes every Vulkan device has");

}

namespace {
Texture2d solid(Device& device, uint8_t r, uint8_t g, uint8_t b) {
  Pixmap pm(1,1,TextureFormat::RGBA8);
  auto* px = reinterpret_cast<uint8_t*>(pm.data());
  px[0] = r; px[1] = g; px[2] = b; px[3] = 255;
  return device.texture(pm,false);
  }
}

World::World(Device& device, const g3::Vfs& vfs) : device(device), vfs(vfs) {
  white  = solid(device,128,128,128);
  flatNormal = solid(device,128,128,255);
  bark   = solid(device,92,70,52);
  leaves = solid(device,58,82,38);
  cloth  = solid(device,96,74,52);
  skin   = solid(device,196,156,124);
  heroMesh = makeHero();
  loadHeroMotions();
  }

namespace {

// The luminance of one texel of the top level of a DXT1/3/5 picture (the in-memory DDS of g3::loadImage)
float dxtLuma(const g3::Image& img, uint32_t x, uint32_t y) {
  const bool   dxt1  = std::string(img.fourcc)=="DXT1";
  const size_t bsize = dxt1 ? 8 : 16;
  const size_t bw    = std::max(1u,(img.width+3)/4);
  const size_t off   = 128 + ((y/4)*bw + x/4)*bsize + (dxt1 ? 0 : 8);
  if(off+8>img.dds.size())
    return 0;
  const uint8_t* b = img.dds.data()+off;
  const uint16_t c0 = uint16_t(b[0] | (b[1]<<8)), c1 = uint16_t(b[2] | (b[3]<<8));
  auto lum = [](uint16_t c) {
    return 0.299f*float((c>>11)&31)/31.f + 0.587f*float((c>>5)&63)/63.f + 0.114f*float(c&31)/31.f;
    };
  const float l0 = lum(c0), l1 = lum(c1);
  const uint32_t bits = uint32_t(b[4]) | (uint32_t(b[5])<<8) | (uint32_t(b[6])<<16) | (uint32_t(b[7])<<24);
  const uint32_t code = (bits >> (2*((y%4)*4 + x%4))) & 3;
  if(code==0) return l0;
  if(code==1) return l1;
  if(c0>c1 || !dxt1)
    return code==2 ? (2*l0+l1)/3 : (l0+2*l1)/3;
  return code==2 ? (l0+l1)/2 : 0;
  }

// The centre of the iris in the picture of an eye: the dark texels inside the uv rectangle of the eye,
// without the rows that are dark across (the lashes painted above it). False when nothing stands out.
bool irisCenter(const g3::Image& img, float u0, float u1, float v0, float v1, float& iu, float& iv) {
  if(img.width==0 || img.height==0)
    return false;
  const int x0 = std::clamp(int(u0*float(img.width)), 0,int(img.width)-1);
  const int x1 = std::clamp(int(u1*float(img.width)), 0,int(img.width)-1);
  const int y0 = std::clamp(int(v0*float(img.height)),0,int(img.height)-1);
  const int y1 = std::clamp(int(v1*float(img.height)),0,int(img.height)-1);
  if(x1-x0<4 || y1-y0<4)
    return false;
  float lo = 1, hi = 0;
  for(int y=y0; y<=y1; ++y)
    for(int x=x0; x<=x1; ++x) {
      const float l = dxtLuma(img,uint32_t(x),uint32_t(y));
      lo = std::min(lo,l); hi = std::max(hi,l);
      }
  if(hi-lo<0.2f)
    return false;
  const float thr = lo + (hi-lo)*0.2f;
  double sx = 0, sy = 0, n = 0;
  for(int y=y0; y<=y1; ++y) {
    int dark = 0;
    for(int x=x0; x<=x1; ++x)
      if(dxtLuma(img,uint32_t(x),uint32_t(y))<thr)
        ++dark;
    if(dark>(x1-x0+1)*6/10)
      continue;
    for(int x=x0; x<=x1; ++x)
      if(dxtLuma(img,uint32_t(x),uint32_t(y))<thr) {
        sx += x; sy += y; n += 1;
        }
    }
  if(n<4)
    return false;
  iu = float((sx/n+0.5)/double(img.width));
  iv = float((sy/n+0.5)/double(img.height));
  return true;
  }

// The eyes of a head lie in their bind pose looking aside (the game turns them by moving the uv of the
// picture): move the uv of each eye so that the iris sits on its front-most point, looking ahead.
std::string centerEyes(std::vector<g3::Vertex>& v, const g3::Image& img) {
  if(v.empty())
    return "no vertices";
  float cx = 0;
  for(auto& p:v) cx += p.pos[0];
  cx /= float(v.size());
  float u0=1, u1=0, v0=1, v1=0;
  for(auto& p:v) {
    u0 = std::min(u0,p.uv[0]); u1 = std::max(u1,p.uv[0]);
    v0 = std::min(v0,p.uv[1]); v1 = std::max(v1,p.uv[1]);
    }
  float iu=0, iv=0;
  if(!irisCenter(img,u0,u1,v0,v1,iu,iv))
    return "iris not found";
  std::string log;
  for(int side=0; side<2; ++side) {
    const g3::Vertex* front = nullptr;
    for(auto& p:v)
      if((p.pos[0]<cx)==(side==0) && (front==nullptr || p.pos[2]>front->pos[2]))
        front = &p;
    if(front==nullptr)
      continue;
    const float du = iu-front->uv[0], dv = iv-front->uv[1];
    for(auto& p:v)
      if((p.pos[0]<cx)==(side==0)) {
        p.uv[0] = std::clamp(p.uv[0]+du,u0,u1);
        p.uv[1] = std::clamp(p.uv[1]+dv,v0,v1);
        }
    log += " shift " + std::to_string(du) + "," + std::to_string(dv);
    }
  return "iris at " + std::to_string(iu) + "," + std::to_string(iv) + log;
  }

// The eyes of a head: their own mesh (G3_Animation_Head_Eyes_01 of the people, ..._B of the hero)
bool isEyeMaterial(const std::string& material) {
  const auto l = g3::lowerName(material);
  return l.ends_with("_b") || l.find("_eyes")!=std::string::npos;
  }

// Heads without their own eye mesh (Gorn, Diego...: only face and hair): the eyeballs are two small balls inside
// the face mesh, mirrored left and right, mapping the same rectangle of the face picture. Their vertices, else empty.
std::vector<uint32_t> eyeBalls(const g3::ActorMesh& m) {
  const size_t n = m.vertices.size();
  std::vector<uint32_t> up(n);
  for(size_t i=0; i<n; ++i) up[i] = uint32_t(i);
  std::function<uint32_t(uint32_t)> root = [&](uint32_t x) {
    while(up[x]!=x) { up[x] = up[up[x]]; x = up[x]; }
    return x;
    };
  for(size_t t=0; t+2<m.indices.size(); t+=3) {
    const uint32_t a = m.indices[t], b = m.indices[t+1], c = m.indices[t+2];
    if(a>=n || b>=n || c>=n) continue;
    up[root(a)] = root(b);
    up[root(c)] = root(b);
    }
  struct Ball { uint32_t root; float lo[3] = {1e9f,1e9f,1e9f}, hi[3] = {-1e9f,-1e9f,-1e9f}; std::vector<uint32_t> v; };
  std::map<uint32_t,Ball> parts;
  for(size_t i=0; i<n; ++i) {
    auto& b = parts[root(uint32_t(i))];
    b.v.push_back(uint32_t(i));
    for(int k=0; k<3; ++k) {
      b.lo[k] = std::min(b.lo[k],m.vertices[i].pos[k]);
      b.hi[k] = std::max(b.hi[k],m.vertices[i].pos[k]);
      }
    }
  std::vector<const Ball*> balls;
  for(auto& [r,b]:parts) {
    if(b.v.size()<12 || b.v.size()*4>n)
      continue;
    float lo = 1e9f, hi = 0;
    for(int k=0; k<3; ++k) { const float e = b.hi[k]-b.lo[k]; lo = std::min(lo,e); hi = std::max(hi,e); }
    if(lo>=1.8f && hi<=6.f && hi<lo*1.5f)
      balls.push_back(&b);
    }
  for(size_t i=0; i<balls.size(); ++i)
    for(size_t j=i+1; j<balls.size(); ++j) {
      const Ball& a = *balls[i];
      const Ball& b = *balls[j];
      const float ax = (a.lo[0]+a.hi[0])*0.5f, bx = (b.lo[0]+b.hi[0])*0.5f;
      const float ay = (a.lo[1]+a.hi[1])*0.5f, by = (b.lo[1]+b.hi[1])*0.5f;
      const float az = (a.lo[2]+a.hi[2])*0.5f, bz = (b.lo[2]+b.hi[2])*0.5f;
      if(ax*bx<0 && std::fabs(ax+bx)<1.5f && std::fabs(ay-by)<1.f && std::fabs(az-bz)<1.f) {
        std::vector<uint32_t> out = a.v;
        out.insert(out.end(),b.v.begin(),b.v.end());
        return out;
        }
    }
  return {};
  }

}

// A plain wooden-doll figure 180 cm tall made of boxes: the stand-in of the hero (feet at 0, looking along +z)
std::unique_ptr<World::GpuMesh> World::makeHero(const std::string& bodyFile, int materialSwitch) {
  std::vector<g3::Vertex> vbo;
  std::vector<uint32_t>   ibo;
  auto gm = std::make_unique<GpuMesh>();
  auto anim = std::make_unique<HeroAnim>();
  const bool rebuild = heroAnim!=nullptr;   // another body: on the skeleton he has (its motions are bound to it)
  bool weights = true;          // every part has its bone weights
  // the hero of the game (body and head from _compiledAnimation.pak)
  try {
    // as the template of the hero (Humans_Master_PC_Hero.tple): Slot_Body G3_Hero_Body_Player,
    // Slot_Head G3_Head_Hero_Hero_01 (with the hair); the older G3_Hero_Head_Player only when that one is missing
    bool head = false;
    // the animated head (bones of the face: it can talk) when it has all the meshes of the plain one (the hair)
    std::string animHead;
    {
      auto plain = vfs.read("g3_head_hero_hero_01.xact");
      auto anim1 = vfs.read("g3_head_hero_hero_animated_01.xact");
      const size_t np = plain.empty() ? 0 : g3::loadActor(plain).size();
      const size_t na = anim1.empty() ? 0 : g3::loadActor(anim1).size();
      heroLog += "hero animated head: " + std::to_string(na) + " meshes (plain " + std::to_string(np) + ")\n";
      if(na>0 && na>=np)
        animHead = "g3_head_hero_hero_animated_01.xact";
    }
    for(std::string f:{bodyFile,animHead,std::string("g3_head_hero_hero_01.xact"),
                       std::string("g3_hero_head_player.xact")}) {
      if(f.empty())
        continue;
      const bool isHead = f.find("head")!=std::string::npos;
      if(isHead && head)
        continue;
      auto data = vfs.read(f);
      if(data.empty())
        continue;
      auto parts = g3::loadActor(data);
      heroLog += "hero part " + f + ": " + std::to_string(parts.size()) + " meshes\n";
      if(parts.empty())
        continue;               // not readable yet: the next candidate
      if(isHead) {
        head = true;
        if(f==animHead) {
          auto ld = vfs.read("g3_head_hero_hero_animated_01_lipsync.xmot");
          if(!ld.empty()) {
            anim->lip = std::make_unique<g3::Motion>(g3::loadMotion(ld));
            if(anim->lip->tracks.empty()) anim->lip.reset();
            }
          heroLog += std::string("hero mouth: ") + (anim->lip ? "moves" : "no lip motion") + "\n";
          }
        }
      std::vector<uint16_t> map;
      if(rebuild) {
        // the nodes by name in the skeleton he has (the bodies of the game share G3_Hero_Skeleton)
        for(auto& nd:g3::loadActorNodes(data)) {
          const int j = heroAnim->skeleton.find(nd.name);
          map.push_back(uint16_t(j>=0 ? j : 0));
          }
        }
      else
        map = anim->skeleton.addNodes(g3::loadActorNodes(data));
      for(auto& m:parts) {
        if(m.influences.size()!=m.vertices.size())
          weights = false;
        for(auto in:m.influences) {
          for(auto& b:in.bone)
            b = b<map.size() ? map[b] : uint16_t(0);
          anim->influences.push_back(in);
          }
        Part part;
        part.first = uint32_t(ibo.size());
        part.count = uint32_t(m.indices.size());
        const uint32_t base = uint32_t(vbo.size());
        if(g3::lowerName(m.material).ends_with("_b")) {
          g3::Image img;
          auto td = vfs.read(g3::lowerName(m.texture)+".ximg");
          if(!td.empty() && g3::loadImage(td,img))
            heroLog += "hero eyes: " + centerEyes(m.vertices,img) + "\n";
          }
        vbo.insert(vbo.end(),m.vertices.begin(),m.vertices.end());
        if(g3::lowerName(m.material).ends_with("_b")) {
          // the eyes: their material darkens the picture (a constant of 0.7) and the sockets shade them;
          // lit like the skin they read as white blanks
          for(size_t i=base; i<vbo.size(); ++i)
            vbo[i].ao = 0.55f;
          }
        for(auto i:m.indices)
          ibo.push_back(base+i);
        part.tex = textureIfAny(m.texture);   // (a first guess: its other names below)
        if(!isHead && materialSwitch>0) {
          // the texture variant of the armour (MaterialSwitch): ..._S1 -> ..._S<1+switch>
          auto t = m.texture;
          auto u = t.rfind("_S");
          if(u!=std::string::npos && u+2<t.size() && std::isdigit(static_cast<unsigned char>(t[u+2]))) {
            const std::string alt = t.substr(0,u+2) + std::to_string(1+materialSwitch);
            if(vfs.exists(g3::lowerName(alt)+".ximg")) part.tex = texture(alt);
            heroLog += "hero body texture " + alt + (part.tex==&white ? ": missing" : "") + "\n";
            }
          }
        if(!m.material.empty()) {
          // the alpha of the face picture cuts out the eye openings: the eyes (own submesh) sit behind them.
          // Only with the eyes present, else the head would get holes.
          bool eyes = false;
          for(auto& o:parts)
            if(&o!=&m && !o.material.empty() && g3::lowerName(o.material).ends_with("_b"))
              eyes = true;
          auto md = vfs.read(g3::lowerName(m.material)+".xshmat");
          if(eyes && !md.empty()) {
            auto info = g3::loadMaterial(md);
            part.cutoff = info.alphaCutoff>0 ? 2.f+info.alphaCutoff : 0.f;   // eye openings (mesh.frag)
            if(part.cutoff>0)
              heroLog += "hero material " + m.material + ": cutoff " + std::to_string(part.cutoff) + "\n";
            }
          }
        if(g3::lowerName(m.material).ends_with("_b"))
          part.cutoff = -1.f;        // the eyes: sharper mip levels (mesh.frag)
        if(part.tex==&white) {
          // the name is a material (G3_..._A.xshmat / _B): its diffuse picture
          for(std::string mn:{g3::lowerName(m.material)+".xshmat",g3::lowerName(m.texture)+"_a.xshmat",
                              g3::lowerName(m.texture)+"_b.xshmat",g3::lowerName(m.texture)+".xshmat"}) {
            auto md = vfs.read(mn);
            if(md.empty())
              continue;
            auto info = g3::loadMaterial(md);
            if(!info.diffuse.empty() && texture(info.diffuse)!=&white) {
              // (the alpha of the face picture is not a cut-out: the face would get holes)
              part.tex = texture(info.diffuse);
              heroLog += "hero texture " + m.texture + ": by its material -> " + info.diffuse + "\n";
              break;
              }
            }
          }
        if(part.tex==&white) {
          // not under its exact name: a picture whose name contains it (other edition, other case)
          auto key = g3::lowerName(m.texture);
          for(auto& c:vfs.find(key.substr(0,std::min<size_t>(key.size(),24))))
            if(c.ends_with(".ximg")) { part.tex = texture(c.substr(0,c.size()-5)); break; }
          heroLog += "hero texture " + m.texture + (part.tex==&white ? ": not found; similar: " : ": found by its prefix");
          if(part.tex==&white)
            for(auto& c:vfs.find("face_diffuse"))
              heroLog += c + " ";
          heroLog += "\n";
          }
        gm->parts.push_back(part);
        }
      }
    }
  catch(const std::exception& e) {
    Log::e("hero: ",e.what());
    }
  if(!vbo.empty() && !ibo.empty()) {
    gm->center = {0,90,0};
    gm->radius = 110;
    gm->vbo    = device.vbo(vbo);
    gm->ibo    = device.ibo(ibo);
    if(rebuild) {
      if(!weights || anim->influences.size()!=vbo.size())
        return nullptr;     // that body cannot be worn: he keeps his own
      heroAnim->influences = std::move(anim->influences);
      heroAnim->bind = vbo;
      for(auto& f:heroAnim->frames) {
        f = std::make_unique<GpuMesh>();
        f->parts  = gm->parts;
        f->center = gm->center;
        f->radius = gm->radius;
        f->vbo    = device.vbo(Tempest::BufferHeap::Upload,vbo);
        f->ibo    = device.ibo(ibo);
        }
      return gm;
      }
    if(weights && anim->influences.size()==vbo.size() && anim->skeleton.size()>0) {
      anim->skeleton.finish();
      anim->bind = vbo;
      if(anim->lip)
        anim->lipBound = anim->skeleton.bind(*anim->lip);
      for(auto& f:anim->frames) {
        f = std::make_unique<GpuMesh>();
        f->parts  = gm->parts;
        f->center = gm->center;
        f->radius = gm->radius;
        f->vbo    = device.vbo(Tempest::BufferHeap::Upload,vbo);
        f->ibo    = device.ibo(ibo);
        }
      heroAnim = std::move(anim);
      heroLog += "hero skeleton: " + std::to_string(heroAnim->skeleton.size()) + " nodes\n";
      }
    else
      heroLog += "hero: no bone weights, no animation\n";
    heroLog += "hero: " + std::to_string(gm->parts.size()) + " meshes, " + std::to_string(ibo.size()/3) + " triangles";
    return gm;
    }
  gm->parts.clear();
  auto box = [&](float cx, float y0, float cz, float sx, float sy, float sz) {
    const float x0 = cx-sx*0.5f, x1 = cx+sx*0.5f, y1 = y0+sy, z0 = cz-sz*0.5f, z1 = cz+sz*0.5f;
    const float n[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    const float c[6][4][3] = {
      {{x1,y0,z0},{x1,y1,z0},{x1,y1,z1},{x1,y0,z1}}, {{x0,y0,z1},{x0,y1,z1},{x0,y1,z0},{x0,y0,z0}},
      {{x0,y1,z0},{x0,y1,z1},{x1,y1,z1},{x1,y1,z0}}, {{x0,y0,z1},{x0,y0,z0},{x1,y0,z0},{x1,y0,z1}},
      {{x1,y0,z1},{x1,y1,z1},{x0,y1,z1},{x0,y0,z1}}, {{x0,y0,z0},{x0,y1,z0},{x1,y1,z0},{x1,y0,z0}} };
    for(int f=0; f<6; ++f) {
      const uint32_t b = uint32_t(vbo.size());
      for(int k=0; k<4; ++k) {
        g3::Vertex v = {};
        for(int i=0; i<3; ++i) { v.pos[i] = c[f][k][i]; v.nrm[i] = n[f][i]; }
        v.uv[0] = (k==2||k==3) ? 1.f : 0.f; v.uv[1] = (k==1||k==2) ? 0.f : 1.f;
        v.ao = 1; v.blend = 0;
        vbo.push_back(v);
        }
      for(uint32_t i:{0u,1u,2u,0u,2u,3u})
        ibo.push_back(b+i);
      }
    };
  Part body;
  body.first = 0;
  box(-11, 0,0, 15,88,16);  box(11, 0,0, 15,88,16);   // legs
  box(  0,86,0, 42,58,24);                             // torso
  box(-28,90,0, 11,56,12);  box(28,90,0, 11,56,12);   // arms
  body.count = uint32_t(ibo.size());
  body.tex   = &cloth;
  Part head;
  head.first = uint32_t(ibo.size());
  box(-28,80,0, 10,10,10);  box(28,80,0, 10,10,10);   // hands
  box(  0,148,1, 21,25,22);                            // head
  box(  0,152,12, 5,6,4);                              // nose: shows where the figure looks
  head.count = uint32_t(ibo.size())-head.first;
  head.tex   = &skin;
  gm->parts  = {body,head};
  gm->center = {0,90,0};
  gm->radius = 100;
  gm->vbo    = device.vbo(vbo);
  gm->ibo    = device.ibo(ibo);
  return gm;
  }

bool World::setHeroBody(const std::string& body, int materialSwitch) {
  if(!heroAnim)
    return false;
  std::string f = "g3_hero_body_player.xact";
  if(!body.empty()) {
    f = g3::lowerName(body);
    if(f.ends_with(".fxa")) f.resize(f.size()-4);
    f += ".xact";
    }
  if(!vfs.exists(f)) {
    if(onLog) onLog("armour body " + f + " missing");
    return false;
    }
  device.waitIdle();       // the frames in flight still draw the old mesh
  auto gm = makeHero(f,materialSwitch);
  if(!gm) {
    if(onLog) onLog("armour body " + f + " not worn (no bone weights)");
    return false;
    }
  heroMesh = std::move(gm);
  if(onLog) onLog("hero wears " + f + (materialSwitch ? " variant " + std::to_string(materialSwitch) : std::string()));
  return true;
  }

void World::loadHeroMotions() {
  if(!heroAnim)
    return;
  auto& a = *heroAnim;
  auto add = [&](const std::string& file, float speed, bool once) -> int {
    auto data = vfs.read(file);
    if(data.empty())
      return -1;
    auto m = std::make_unique<g3::Motion>(g3::loadMotion(data));
    m->move = g3::motionMoveOf(file);
    m->side = g3::motionSideOf(file);
    if(m->tracks.empty()) {
      heroLog += "hero motion " + file + ": unreadable\n";
      return -1;
      }
    if(m->duration<=0)
      m->duration = 0.05f;   // a held pose (one key per node), e.g. holding the parade
    a.bound.push_back(a.skeleton.bind(*m));
    a.motions.push_back(std::move(m));
    a.speed.push_back(speed);
    a.once.push_back(once ? 1 : 0);
    a.contacts.emplace_back();
    a.gait.push_back(-1);
    return int(a.motions.size())-1;
    };
  // <base><action>_00_%_00_p0_<speed>.xmot: found by its beginning, the speed (cm/s) from the end of the name
  auto motion = [&](const std::string& prefix, bool once) -> int {
    for(auto& f:vfs.find(prefix)) {
      if(!f.starts_with(prefix) || !f.ends_with(".xmot"))
        continue;
      const auto us = f.rfind('_');
      const float speed = us==std::string::npos ? 0.f : float(std::atof(f.c_str()+us+1));
      return add(f,speed,once);
      }
    return -1;
    };
  const char* dirs[4] = {"fwd","back","left","right"};
  auto loadSet = [&](const std::string& base, World::HeroAnim::Set& set) {
    set.stand = motion(base+"move_stand_n_fwd_",false);
    for(int d=0; d<4; ++d) {
      set.walk[d] = motion(base+"move_walk_n_"+dirs[d]+"_",false);
      set.run[d]  = motion(base+"move_run_n_"+dirs[d]+"_",false);
      }
    set.sprint  = motion(base+"move_sprint_n_fwd_",false);
    set.turn[0] = motion(base+"move_turn90_n_left_",false);
    set.turn[1] = motion(base+"move_turn90_n_right_",false);
    set.jump    = motion(base+"jump_stand_n_fwd_",true);
    set.fall    = motion(base+"fall_loop_n_fwd_",false);
    set.land    = motion(base+"fall_end_n_fwd_",true);
    // the idle motions of standing (scratching, stretching...)
    for(auto& f:vfs.find(base+"ambient_ambient_n_fwd_"))
      if(f.starts_with(base) && f.ends_with(".xmot")) {
        const int i = add(f,0,true);
        if(i>=0)
          set.idles.push_back(i);
        }
    };
  const std::string base = "hero_stand_none_none_p0_";
  const std::string sword = "hero_stand_none_1h_p0_";      // a one-handed weapon in the right hand
  loadSet(base,a.sets[0]);
  loadSet(sword,a.sets[1]);
  // a missing motion of the weapon set: the unarmed one
  {
    auto& s0 = a.sets[0];
    auto& s1 = a.sets[1];
    auto fill = [](int& x, int y) { if(x<0) x = y; };
    fill(s1.stand,s0.stand); fill(s1.sprint,s0.sprint); fill(s1.jump,s0.jump); fill(s1.fall,s0.fall);
    fill(s1.land,s0.land);
    for(int d=0; d<4; ++d) { fill(s1.walk[d],s0.walk[d]); fill(s1.run[d],s0.run[d]); }
    for(int d=0; d<2; ++d) fill(s1.turn[d],s0.turn[d]);
  }
  // fighting: the blows of the combo (forward, from the left, from the right), recovering, the parade.
  // The number after _P<phase>_ in the names of the blows is how far the blow steps forward (cm).
  {
    const char* sides[3] = {"fwd","left","right"};
    for(int k=0; k<3; ++k) {
      a.atkRaise[k] = motion(sword+"attack_raise_n_"+sides[k]+"_",true);
      const std::string hp = sword+"attack_hit_n_"+sides[k]+"_";
      for(auto& f:vfs.find(hp))
        if(f.starts_with(hp) && f.ends_with(".xmot")) {
          a.atkHit[k] = add(f,0,true);
          static const std::regex dist(R"(_p\d_(\d+))");
          std::smatch m;
          if(std::regex_search(f,m,dist))
            a.atkDist[k] = float(std::stoi(m[1].str()));
          break;
          }
      }
    a.atkRecover  = motion(sword+"attack_recover_n_fwd_",true);
    // The speed of the blows, measured on the original (PC, a recording at 30 fps, a combo of three with a sword
    // and a shield): the first from the stance to the end of its sweep 0.63 s (raised over the head 0.22 s in),
    // the second 0.53 s, the third 0.80 s, back into the stance after the last 0.17 s. Each blow (raise + strike)
    // is played so fast that it lasts as long; which recorded blow is which of ours (fwd, left, right) is the
    // order of the combo - a guess. Before, all of them were played at 0.8 of their keys.
    {
      // (the player found them a little too fast on the phone: 15% longer than measured)
      const float want[3] = {0.63f*1.15f,0.53f*1.15f,0.80f*1.15f};
      std::string line = "hero blows played at:";
      for(int k=0; k<3; ++k) {
        const int r = a.atkRaise[k]>=0 ? a.atkRaise[k] : a.atkRaise[0];
        const int h = a.atkHit[k]>=0 ? a.atkHit[k] : a.atkHit[0];
        const float d = (r>=0 ? a.motions[size_t(r)]->duration : 0.f) + (h>=0 ? a.motions[size_t(h)]->duration : 0.f);
        a.atkRate[k] = d>0 ? std::clamp(d/want[k],0.5f,3.f) : 0.8f;
        line += " x" + std::to_string(a.atkRate[k]) + " (" + std::to_string(d) + " s -> " + std::to_string(d/a.atkRate[k]) + " s)";
        }
      if(a.atkRecover>=0)
        a.recoverRate = std::clamp(a.motions[size_t(a.atkRecover)]->duration/0.25f,0.5f,3.f);
      line += ", recover x" + std::to_string(a.recoverRate) + "; PC: 0.63 / 0.53 / 0.80 s, back in the stance 0.17 s";
      heroLog += line + "\n";
    }
    // into the parade (the weapon raised, knees bent), holding it (a single pose), out of it again
    a.paradeBegin = motion(sword+"parade_begin_n_fwd_",true);
    a.paradeStand = motion("hero_parade_none_1h_p0_move_stand_n_fwd_",false);
    a.paradeEnd   = motion("hero_parade_none_1h_p0_stand_begin_n_fwd_",true);
    // stepping while the weapon is held up (Hero_Parade_None_1H_P0_Move_Walk_N_Fwd/Back/Left/Right)
    a.paradeWalk[0] = motion("hero_parade_none_1h_p0_move_walk_n_fwd_",false);
    a.paradeWalk[1] = motion("hero_parade_none_1h_p0_move_walk_n_back_",false);
    a.paradeWalk[2] = motion("hero_parade_none_1h_p0_move_walk_n_left_",false);
    a.paradeWalk[3] = motion("hero_parade_none_1h_p0_move_walk_n_right_",false);
  }
  // hit and beaten: staggering (with the weapon, else without), falling down, lying, getting up, dying
  a.stumble[0] = motion(sword+"stumblel_hit_n_fwd_",true);
  if(a.stumble[0]<0) a.stumble[0] = motion(base+"stumblel_hit_n_fwd_",true);
  a.stumble[1] = motion(sword+"stumbler_hit_n_fwd_",true);
  if(a.stumble[1]<0) a.stumble[1] = motion(base+"stumbler_hit_n_fwd_",true);
  a.quick = motion(sword+"quickstumble_hit_n_fwd_",true);
  if(a.stumble[0]<0) a.stumble[0] = a.quick;
  // a blow from behind: reeling forward (..._StumbleL/R_Hit_N_Back: 90 cm)
  a.stumbleBack[0] = motion(sword+"stumblel_hit_n_back_",true);
  if(a.stumbleBack[0]<0) a.stumbleBack[0] = motion(base+"stumblel_hit_n_back_",true);
  a.stumbleBack[1] = motion(sword+"stumbler_hit_n_back_",true);
  if(a.stumbleBack[1]<0) a.stumbleBack[1] = motion(base+"stumbler_hit_n_back_",true);
  // knocked to sitting (ZS_SitKnockDown: from standing down, then from sitting up), with the weapon first
  {
    auto sit = [&](bool down) -> int {
      for(const char* w:{"_1h_","_none_"})
        for(auto& f:vfs.find("sitknockdown")) {
          if(!f.ends_with(".xmot") || !f.starts_with("hero_") || f.find(w)==std::string::npos) continue;
          const bool fromStand = f.starts_with("hero_stand_");
          const bool toStand   = f.starts_with("hero_sitknockdown_") && f.find("_stand_")!=std::string::npos;
          if(down ? fromStand : toStand) {
            const auto us = f.rfind('_');
            return add(f,us==std::string::npos ? 0.f : float(std::atof(f.c_str()+us+1)),true);
            }
          }
      return -1;
      };
    a.sitDown = sit(true);
    a.sitUp   = sit(false);
  }
  // knocked down with the weapon in hand (Hero_Stand_None_1H_P0_LieKnockDown_Begin: 150 cm back in 1.2 s), else
  // without one
  // The whole of it of one weapon and one side: the fall (Stand_None_<w>_P0_LieKnockDown_Begin), the lying, the
  // getting up and the dying on the ground (LieKnockDown_None_<w>_P0_Ambient_Loop / Stand_Begin / Die_Begin) go on
  // one into the other without a jump only within the same <w> and the same side (_N_Fwd: a blow from before, down
  // on the back; _N_Back: from behind, down forward). Before, the fall was with the weapon and the rest without:
  // the body jumped from one pose to the other.
  for(int b=0; b<2; ++b) {
    const std::string side = b==0 ? "_n_fwd_" : "_n_back_";
    for(const char* w : {"1h","none"}) {
      const int k = motion(std::string("hero_stand_none_")+w+"_p0_lieknockdown_begin"+side,true);
      if(k<0) continue;
      const std::string ly = std::string("hero_lieknockdown_none_")+w+"_p0_";
      (b==0 ? a.knock : a.knockB) = k;
      (b==0 ? a.lie   : a.lieB)   = motion(ly+"ambient_loop"+side,false);
      (b==0 ? a.getUp : a.getUpB) = motion(ly+"stand_begin"+side,true);
      (b==0 ? a.die   : a.dieB)   = motion(ly+"die_begin"+side,true);
      break;
      }
    }
  heroLog += "hero hit motions: stumble " + std::to_string(a.stumble[0]) + "/" + std::to_string(a.stumble[1]) +
             ", from behind " + std::to_string(a.stumbleBack[0]) + "/" + std::to_string(a.stumbleBack[1]) +
             ", to sitting " + std::to_string(a.sitDown) + "/" + std::to_string(a.sitUp) +
             ", down " + std::to_string(a.knock) + ", lying " + std::to_string(a.lie) + ", up " + std::to_string(a.getUp) +
             ", death " + std::to_string(a.die) + "; from behind down " + std::to_string(a.knockB) + ", lying " +
             std::to_string(a.lieB) + ", up " + std::to_string(a.getUpB) + ", death " + std::to_string(a.dieB) + "\n";
  a.drawBegin  = motion(sword+"holdright_begin_n_fwd_",true);
  a.drawEnd    = motion(sword+"holdright_end_n_fwd_",true);
  a.drawBeginS = motion("hero_stand_shield_1h_p0_hold_begin_n_fwd_",true);
  a.drawEndS   = motion("hero_stand_shield_1h_p0_hold_end_n_fwd_",true);
  // taking an item: from the ground and low places bending down, higher (tables, shelves) reaching with the
  // right hand
  a.bendBegin  = motion(base+"take_begin_n_fwd_",true);
  a.bendEnd    = motion(base+"take_end_n_fwd_",true);
  a.reachBegin = motion(base+"reach_begin_n_fwd_",true);
  a.reachEnd   = motion(base+"reach_end_n_fwd_",true);
  a.eatBegin   = motion("hero_stand_none_meat_p0_use_begin_n_fwd_",true);
  a.eatEnd     = motion("hero_stand_none_meat_p0_use_end_n_fwd_",true);
  a.drinkBegin = motion("hero_stand_none_potion_p0_use_begin_n_fwd_",true);
  a.drinkEnd   = motion("hero_stand_none_potion_p0_use_end_n_fwd_",true);
  a.chestBegin = motion("hero_kneel_none_none_p0_openchest_begin_n_fwd_",true);
  a.chestLoop  = motion("hero_kneel_none_none_p0_openchest_loop_n_fwd_",false);
  a.chestEnd   = motion("hero_kneel_none_none_p0_openchest_end_n_fwd_",true);
  heroLog += "hero chest motions (OpenChest _N_): " + std::to_string(a.chestBegin) + "/" + std::to_string(a.chestLoop) +
             "/" + std::to_string(a.chestEnd) + "\n";
  // the motions of a use by its action (Hero_<state>_None_None_P0_<Action>_<Phase>_N_Fwd): kneeling first, then
  // standing, then any state; the files found go to the log
  {
    std::string names;
    auto useMotion = [&](const std::string& action, const std::string& phase, bool once) -> int {
      const std::string key = "_p0_" + action + "_" + phase + "_n_fwd_";
      std::string best;
      int rank = 9;
      for(auto& f:vfs.find(key)) {
        if(!f.starts_with("hero_") || !f.ends_with(".xmot") || f.find(key)==std::string::npos)
          continue;
        const int r = f.starts_with("hero_kneel_none_none_") ? 0 : f.starts_with("hero_stand_none_none_") ? 1 : 2;
        if(r<rank) { rank = r; best = f; }
        }
      if(best.empty())
        return -1;
      names += " " + best;
      return motion(best.substr(0,best.find(key)+key.size()),once);
      };
    // (PickGround of the hero is only Hero_Stand_2H_None_..._PickGround_Begin/Loop: digging with a tool held in both
    // hands, ZS_Digger_PickGround - not for plants, which he takes bending down as any item)
    a.bookBegin = useMotion("bookstand","begin",true);
    a.bookLoop  = useMotion("bookstand","loop",false);
    a.bookEnd   = useMotion("bookstand","end",true);
    // (Transfer of the hero is only with a two-handed weapon or a staff, Begin/End: not the searching of a body,
    // where he kneels as at a chest)
    // praying at a statue: Hero_Stand_None_None_P0_Kneel_Begin (down on the knees; the game has no Kneel_End), then
    // kneeling and getting up as at a chest (a guess: the action the statue gives _AI_AniStateAction is not read)
    a.prayBegin = useMotion("kneel","begin",true);
    heroLog += "hero use motions (bookstand, praying):" + (names.empty() ? std::string(" none") : names) + "\n";
  }
  // the moments a foot is set down in the gaits (for the steps): where a foot is lowest, once per foot and cycle
  {
    const int feet[2] = {a.skeleton.find("Hero_Left_Foot_Foot_1"),a.skeleton.find("Hero_Right_Foot_Foot_1")};
    auto gaitOf = [&](int m, int g) {
      if(m<0 || feet[0]<0 || feet[1]<0 || a.gait[size_t(m)]>=0)
        return;
      a.gait[size_t(m)] = g;
      const float d = a.motions[size_t(m)]->duration;
      constexpr int N = 48;
      for(int f:feet) {
        float lo = 1e9f, at = 0;
        for(int i=0; i<N; ++i) {
          const float t = d*float(i)/float(N);
          a.skeleton.pose(a.bound[size_t(m)],t,nullptr,0,0,a.mats);
          const float y = a.skeleton.position(a.mats,f).y;
          if(y<lo) { lo = y; at = t; }
          }
        a.contacts[size_t(m)].push_back(at);
        }
      std::sort(a.contacts[size_t(m)].begin(),a.contacts[size_t(m)].end());
      };
    for(auto& set:a.sets) {
      for(int d=0; d<4; ++d) {
        gaitOf(set.walk[d],0);
        gaitOf(set.run[d],1);
        }
      gaitOf(set.sprint,2);
      }
  }
  // the slots of the weapon; the moment the hand holds the hilt when drawing and putting away: where the right
  // hand comes nearest to the slot on the back (that slot of the two is the one used)
  a.handSlot = a.skeleton.find("Slot_RightHand_Weapon");
  {
    const int hand = a.skeleton.find("Hero_Right_Hand_Hand_1");
    auto nearest = [&](int m, int slot, float& at) {
      float best = 1e9f;
      if(m<0 || hand<0 || slot<0)
        return best;
      const float d = a.motions[size_t(m)]->duration;
      for(int i=0; i<=48; ++i) {
        const float t = d*float(i)/48.f;
        a.skeleton.pose(a.bound[size_t(m)],t,nullptr,0,0,a.mats);
        const auto h = a.skeleton.position(a.mats,hand), s = a.skeleton.position(a.mats,slot);
        const float dist = std::sqrt((h.x-s.x)*(h.x-s.x)+(h.y-s.y)*(h.y-s.y)+(h.z-s.z)*(h.z-s.z));
        if(dist<best) { best = dist; at = t; }
        }
      return best;
      };
    float best = 1e9f;
    for(const char* n:{"Slot_MeleeBackRight","Slot_MeleeBackLeft"}) {
      const int slot = a.skeleton.find(n);
      float t = 0;
      const float d = nearest(a.drawBegin,slot,t);
      if(d<best) { best = d; a.backSlot = slot; a.swapDraw = t; }
      }
    if(a.backSlot>=0) backSlotName = a.skeleton.nodeName(a.backSlot);
    // (the hand is at the hilt at the end of Begin and at the start of End: there the weapon changes over)
    heroLog += "hero weapon: back slot " + std::to_string(a.backSlot) + "\n";
    // the distance of the hand to the slot through both motions (cm, 9 samples)
    for(int m:{a.drawBegin,a.drawEnd,a.drawBeginS,a.drawEndS}) {
      if(m<0 || hand<0 || a.backSlot<0) continue;
      const float d = a.motions[size_t(m)]->duration;
      std::string line = std::string("hero hold") + (m==a.drawBegin || m==a.drawEnd ? "right" : " (shield)") +
                         (m==a.drawBegin || m==a.drawBeginS ? " begin " : " end ") + std::to_string(d) + " s, hand to slot:";
      for(int i=0; i<=8; ++i) {
        a.skeleton.pose(a.bound[size_t(m)],d*float(i)/8.f,nullptr,0,0,a.mats);
        const auto h = a.skeleton.position(a.mats,hand), s = a.skeleton.position(a.mats,a.backSlot);
        line += " " + std::to_string(int(std::sqrt((h.x-s.x)*(h.x-s.x)+(h.y-s.y)*(h.y-s.y)+(h.z-s.z)*(h.z-s.z))));
        }
      heroLog += line + "\n";
      }
  }
  // The speed of drawing and putting away, measured on the original (PC, a recording at 30 fps, sword and
  // shield): the hand up to the hilt 0.17 s, the weapon out to the fighting stance 0.40 s; putting away the
  // weapon round over the shoulder into its sheath 0.30 s, the hand down 0.20 s. Each part is played so fast that
  // it lasts as long (the motions of the sword alone the same). Fitted to the recording, not read from the game.
  {
    auto rateFor = [&](int m, float want) {
      if(m<0) return 1.f;
      return std::clamp(a.motions[size_t(m)]->duration/want,0.5f,3.f);
      };
    a.rateReach = rateFor(a.drawBegin,0.17f);
    a.rateOut   = rateFor(a.drawEnd,0.40f);
    a.rateIn    = rateFor(a.drawEnd,0.30f);
    a.rateDown  = rateFor(a.drawBegin,0.20f);
    heroLog += "hero draw: reach x" + std::to_string(a.rateReach) + ", out x" + std::to_string(a.rateOut) +
               "; put away: in x" + std::to_string(a.rateIn) + ", down x" + std::to_string(a.rateDown) +
               " (PC: 0.17 + 0.40 s, 0.30 + 0.20 s); with a shield " + std::to_string(a.drawBeginS) + "/" + std::to_string(a.drawEndS) + "\n";
  }
  // the shield: its slots on the skeleton (by name: the back, the left forearm); all the slots are logged
  {
    std::string slots;
    for(size_t i=0; i<a.skeleton.size(); ++i) {
      const std::string n = a.skeleton.nodeName(int(i));
      std::string l = n;
      for(auto& ch:l) ch = char(std::tolower(uint8_t(ch)));
      if(l.starts_with("slot")) slots += " " + n;
      if(l.find("shield")==std::string::npos) continue;
      if(l.find("back")!=std::string::npos) { if(a.shieldBack<0) a.shieldBack = int(i); }
      else if(a.shieldHand<0) a.shieldHand = int(i);
      }
    if(a.shieldHand<0) a.shieldHand = a.skeleton.find("Slot_LeftHand_Shield");
    if(a.shieldHand<0) a.shieldHand = a.skeleton.find("Slot_LeftHand_Weapon");
    // no slot of its own on the back: over the sword on the other back slot (guess)
    if(a.shieldBack<0)
      for(const char* n:{"Slot_MeleeBackLeft","Slot_MeleeBackRight"})
        if(int k = a.skeleton.find(n); k>=0 && k!=a.backSlot) { a.shieldBack = k; break; }
    heroLog += "hero slots:" + slots + "\n";
    heroLog += "hero shield: forearm " + a.skeleton.nodeName(a.shieldHand) + ", back " + a.skeleton.nodeName(a.shieldBack) + "\n";
    // the motions of holding with the left hand (the shield): their names and lengths, for the next step
    std::string hl;
    for(auto& f:vfs.find("_hold"))
      if(f.starts_with("hero_stand_") && f.ends_with(".xmot") && f.find("_n_fwd_")!=std::string::npos)
        hl += " " + f;
    heroLog += "hero hold motions:" + hl + "\n";
  }
  auto has = [](int i) { return std::to_string(i>=0 ? 1 : 0); };
  for(int k=0; k<2; ++k) {
    const auto& set = a.sets[k];
    heroLog += std::string("hero motions ") + (k==0 ? "unarmed" : "1h") + ": stand " + has(set.stand) +
               ", walk " + has(set.walk[0]) + has(set.walk[1]) + has(set.walk[2]) + has(set.walk[3]) +
               ", run " + has(set.run[0]) + has(set.run[1]) + has(set.run[2]) + has(set.run[3]) +
               ", sprint " + has(set.sprint) + ", turn " + has(set.turn[0]) + has(set.turn[1]) +
               ", jump " + has(set.jump) + ", fall " + has(set.fall) + ", land " + has(set.land) +
               ", idle " + std::to_string(set.idles.size()) + "\n";
    }
  heroLog += "hero motions: take " + has(a.bendBegin) + has(a.bendEnd) + has(a.reachBegin) + has(a.reachEnd) +
             ", draw " + has(a.drawBegin) + has(a.drawEnd) + ", blows " + has(a.atkRaise[0]) + has(a.atkHit[0]) +
             has(a.atkRaise[1]) + has(a.atkHit[1]) + has(a.atkRaise[2]) + has(a.atkHit[2]) + has(a.atkRecover) +
             " (" + std::to_string(int(a.atkDist[0])) + "/" + std::to_string(int(a.atkDist[1])) + "/" +
             std::to_string(int(a.atkDist[2])) + " cm), parade " + has(a.paradeBegin) + has(a.paradeStand) + has(a.paradeEnd) + "\n";
  useSet(a,0);
  if(a.stand<0 && a.walk[0]<0)
    heroAnim.reset();     // nothing to play: the bind pose
  }

void World::useSet(HeroAnim& a, int k) {
  const auto& s = a.sets[k];
  a.stance = k;
  a.stand = s.stand; a.sprint = s.sprint; a.jump = s.jump; a.fall = s.fall; a.land = s.land;
  for(int d=0; d<4; ++d) { a.walk[d] = s.walk[d]; a.run[d] = s.run[d]; }
  a.turn[0] = s.turn[0]; a.turn[1] = s.turn[1];
  a.idles = s.idles;
  }

bool World::startHeroKneel(int kind) {
  if(!heroAnim)
    return false;
  auto& a = *heroAnim;
  int b = a.chestBegin, l = a.chestLoop, e = a.chestEnd;
  // a bookstand: Begin and Loop only (no BookStand_End in the game: from the loop straight to standing)
  if(kind==2) { b = a.bookBegin; l = a.bookLoop; e = a.bookEnd; }
  if(kind==3 && a.prayBegin>=0) b = a.prayBegin;
  // (not with the weapon in his hand: a guess, the game puts it away first)
  if(b<0 || l<0 || (e<0 && kind!=2) || a.stance!=0 || a.inHand || a.react!=0 || a.taking!=0 || a.drawing!=0 || a.attack!=0 ||
     a.kneel!=0)
    return false;
  a.kB = b; a.kL = l; a.kE = e;
  a.kneelKind = kind;
  a.kneelTime = 0;
  a.kneel     = 1;
  return true;
  }

void World::endHeroKneel(int onlyKind) {
  if(heroAnim && (onlyKind<0 || heroAnim->kneelKind==onlyKind) && (heroAnim->kneel==1 || heroAnim->kneel==2))
    heroAnim->kneel = 3;
  }

bool World::focusIsPlant(const Focus& f) const {
  if(!f.valid || f.talk || f.corpse || f.chest || f.bookstand || f.shrine)
    return false;
  auto ci = cells.find(f.cell);
  if(ci==cells.end() || f.item>=ci->second.items.size() || ci->second.items[f.item].tmpl==nullptr)
    return false;
  // herbs and mushrooms (It_Plant_*, It_Mushroom_*: gEUseType_Plant of their templates, by the name - a guess)
  const std::string n = g3::lowerName(ci->second.items[f.item].tmpl->name);
  return n.starts_with("it_plant") || n.find("mushroom")!=std::string::npos;
  }

bool World::startHeroTake(float height, bool plant) {
  if(!heroAnim)
    return false;
  auto& a = *heroAnim;
  if(a.taking!=0 || a.kneel!=0)
    return true;
  // a plant: picked from the ground (no such motion of the hero for now: pickBegin stays -1, he bends down)
  if(plant && a.pickBegin>=0 && a.pickEnd>=0 && a.stance==0 && !a.inHand) {
    a.takeBegin  = a.pickBegin;
    a.takeEnd    = a.pickEnd;
    a.takeMirror = false;
    a.taking     = 1;
    return true;
    }
  // the hand of the bending motion goes down to ~30 cm, the reach is at the height of the chest (~1.4 m):
  // below 60 cm he bends down
  const bool low   = height<60.f;
  const bool bend  = a.bendBegin>=0 && a.bendEnd>=0;
  const bool reach = a.reachBegin>=0 && a.reachEnd>=0;
  if((low && bend) || (!reach && bend)) {
    a.takeBegin = a.bendBegin;
    a.takeEnd   = a.bendEnd;
    }
  else if(reach) {
    a.takeBegin = a.reachBegin;
    a.takeEnd   = a.reachEnd;
    }
  else
    return false;
  // the weapon in the right hand: he takes it with the left one (the motion mirrored)
  a.takeMirror = a.stance==1 || a.inHand;
  a.taking = 1;
  return true;
  }

bool World::startHeroUse(bool drink) {
  if(!heroAnim)
    return false;
  auto& a = *heroAnim;
  if(a.taking!=0 || a.drawing!=0 || a.attack!=0 || a.stance!=0 || a.inHand || a.react!=0)
    return false;
  const int b = drink ? a.drinkBegin : a.eatBegin, e = drink ? a.drinkEnd : a.eatEnd;
  if(b<0 || e<0)
    return false;
  a.takeBegin  = b;
  a.takeEnd    = e;
  a.takeMirror = false;
  a.taking     = 1;
  ++a.uses;          // (the hand at the mouth counts no grab: nothing is taken)
  return true;
  }

const World::GpuMesh* World::heroDraw() const {
  if(heroAnim && heroAnim->drawFrame>=0 && heroAnim->frames[size_t(heroAnim->drawFrame)])
    return heroAnim->frames[size_t(heroAnim->drawFrame)].get();
  return heroMesh.get();
  }

void World::animateHero(float dt, const HeroState& st, uint8_t frame) {
  if(!heroAnim || !heroVisible)
    return;
  auto& a = *heroAnim;
  dt = std::clamp(dt,0.f,0.1f);
  auto rnd  = [&]() { a.rng = a.rng*1664525u+1013904223u; return float(a.rng>>8)/float(1u<<24); };
  auto dur  = [&](int m) { return a.motions[size_t(m)]->duration; };
  auto done = [&]() { return a.cur>=0 && a.t>=dur(a.cur); };
  auto pick = [](int m, int fallback) { return m>=0 ? m : fallback; };

  int  want    = -1;
  bool restart = false;
  a.lunge = 0;
  if(a.react!=0 && !st.air) {
    // hit or beaten: these motions come before everything else
    a.attack = 0; a.combo = 0; a.queued = false; a.parrying = false;
    auto play = [&](int m, int next) {
      if(m<0) { a.react = next; return; }
      if(a.cur!=m) { want = m; restart = true; }
      else if(done()) { a.react = next; want = a.cur; }
      else want = a.cur;
      };
    switch(a.react) {
      case 1: {
        // reeling (OnHit: every blow that is not parried): the motion chosen with the blow; hit again, from its start
        const int m = a.reactMotion>=0 ? a.reactMotion : (a.stumble[a.rng&1]>=0 ? a.stumble[a.rng&1] : a.stumble[0]);
        if(a.reactAgain) { a.reactAgain = false; want = m; restart = true; }
        else if(a.cur==m) { if(done()) { a.react = 0; want = a.stand; } else want = a.cur; }
        else play(m,0);
        break;
        }
      // (the motions of the side he went down on: a.downBack)
      case 2: play(a.downBack ? a.knockB : a.knock,3); break;
      case 3: { const int l = a.downBack ? a.lieB : a.lie; want = l>=0 ? l : a.cur; break; }
      case 4: play(a.downBack ? a.getUpB : a.getUp,0); if(a.react==0) want = a.stand; break;
      // killed: first the fall from standing, then the dying on the ground (it begins lying: played at once from
      // standing the body jumped flat onto the ground), then he lies as it ends
      case 5: play(a.downBack ? a.knockB : a.knock,9); break;
      case 9: play(a.downBack ? a.dieB : a.die,6); break;
      case 6: want = a.cur; break;
      case 7: play(a.sitDown,8); break;                                // knocked to sitting
      case 8: play(a.sitUp,0); if(a.react==0) want = a.stand; break;  // up from sitting
      }
    }
  else if(a.attack!=0 && a.stance==1 && !st.air) {
    // a blow: raise, strike (stepping forward), then the next blow of the combo when asked for, else recover
    const int k = a.combo%3;
    const int raise = a.atkRaise[k]>=0 ? a.atkRaise[k] : a.atkRaise[0];
    const int hit   = a.atkHit[k]>=0 ? a.atkHit[k] : a.atkHit[0];
    if(a.attack==1) {
      if(a.cur!=raise || raise<0) { want = raise>=0 ? raise : hit; restart = true; if(raise<0) a.attack = 2; }
      else if(done()) { a.attack = 2; want = hit; restart = true; }
      else want = a.cur;
      }
    else if(a.attack==2) {
      if(a.cur!=hit) { want = hit; restart = true; }
      else if(done() || (a.bouncing && a.bounceT<=0)) {
        a.bouncing = false; a.bounceT = 0;
        // the next blow when asked for; else back into the stance. (The game's Recover_L begins on the left
        // side, where none of these blows ends: played after them it jumped, so the stance is faded to)
        if(a.queued) { a.queued = false; ++a.combo; a.attack = 1; want = a.cur; }
        else { a.attack = 0; a.combo = 0; want = a.stand; }
        }
      else if(a.bouncing) { want = a.cur; a.lunge = 0; }   // the blade sprung back from a weapon: no step on
      else {
        want = a.cur;
        const float d = dur(hit);
        a.lunge = d>0 ? a.atkDist[a.atkHit[k]>=0 ? k : 0]/d : 0.f;
        // the one he goes for is further than the blade reaches (it reeled back from the blow before): the step
        // of the blow carries him on to it, at most twice as far - a blow lands where the blade meets the body
        if(a.lunge>0 && !heroStrikeDone && blowTarget>=0 && size_t(blowTarget)<npcs.size()) {
          const auto& tg = npcs[size_t(blowTarget)];
          if(tg.ch && !tg.down()) {
            const float dist = std::hypot(tg.pos.x-heroModel.m[12],tg.pos.z-heroModel.m[14]);
            const float reach = personRadius(tg)+70.f;
            const float left  = std::max(0.06f,(d-a.t)/a.atkRate[k]);   // seconds of the blow left (at its speed)
            if(dist>reach && dist<reach+300.f)
              a.lunge = std::max(a.lunge,std::min((dist-reach)/left,a.lunge*2.2f));
            }
          }
        }
      }
    else {
      if(a.queued && a.cur==a.atkRecover && a.t>=dur(a.cur)*0.4f) {
        a.queued = false; ++a.combo; a.attack = 1; want = a.cur;     // the recovery cut short, past its start
        }
      else if(a.cur!=a.atkRecover) { want = a.atkRecover; restart = true; }
      else if(done()) { a.attack = 0; a.combo = 0; want = a.stand; }
      else want = a.cur;
      }
    }
  else if(a.stance==1 && a.attack==0 && (a.parryHeld || a.parrying) && !st.air && a.paradeStand>=0) {
    // the parade: raise the weapon, hold it while the button is held
    if(!a.parryHeld) {
      // let go: out of the parade, then standing
      if(a.paradeEnd>=0 && a.cur!=a.paradeEnd) { want = a.paradeEnd; restart = true; }
      else if(a.paradeEnd>=0 && !done()) want = a.cur;
      else { a.parrying = false; want = a.stand; }
      }
    else if(!a.parrying) { a.parrying = true; want = a.paradeBegin>=0 ? a.paradeBegin : a.paradeStand; restart = true; }
    else if(a.cur==a.paradeBegin && !done()) want = a.cur;
    else if(st.speed>20.f && a.paradeWalk[std::clamp(st.dir,0,3)]>=0) want = a.paradeWalk[std::clamp(st.dir,0,3)];
    else want = a.paradeStand;
    }
  else if(a.drawing!=0) {
    // drawing: reach for the hilt (Begin), pull the weapon out (End); putting away: End backwards (the weapon
    // round into its sheath), then Begin backwards (the hand down). The weapon (and the shield) change over
    // between the two, where the hand is at the hilt.
    const bool sh = a.shieldWorn && a.drawBeginS>=0 && a.drawEndS>=0;
    const int  mb = sh ? a.drawBeginS : a.drawBegin, me = sh ? a.drawEndS : a.drawEnd;
    const int  m  = a.drawing==1 ? (a.drawPhase==0 ? mb : me) : (a.drawPhase==0 ? me : mb);
    const bool rev = a.drawing==2;
    if(a.cur!=m || a.reverse!=rev) {
      want    = m;
      restart = true;
      }
    else if(done()) {
      if(a.drawPhase==0) {
        a.drawPhase = 1;
        a.inHand    = a.drawing==1;
        want        = a.drawing==1 ? me : mb;
        restart     = true;
        }
      else {
        useSet(a,a.drawing==1 ? 1 : 0);
        a.inHand    = a.drawing==1;
        a.drawing   = 0;
        a.drawPhase = 0;
        want        = a.stand;
        }
      }
    else
      want = m;
    }
  else if(a.kneel!=0 && !st.air) {
    // at a chest: kneeling down, kneeling while its window is open, getting up when it is closed
    // (the same for a body searched and a bookstand, with their motions; reading ends by itself after a while)
    if(a.kneel==2) a.kneelTime += dt;
    if(a.kneel==2 && a.kneelKind==2 && a.kneelTime>kBookstandRead) a.kneel = 3;
    if(a.kneel==1 && a.cur==a.kB && done())          { a.kneel = 2; a.kneelTime = 0; want = a.kL; restart = true; }
    else if(a.kneel==1 && a.cur!=a.kB)               { want = a.kB; restart = true; }
    else if(a.kneel==3 && a.kE<0)                    { a.kneel = 0; want = a.stand; }
    else if(a.kneel==3 && a.cur!=a.kE)               { want = a.kE; restart = true; }
    else if(a.kneel==3 && done())                    { a.kneel = 0; want = a.stand; }
    else if(a.kneel==2 && a.cur!=a.kL)               { want = a.kL; restart = true; }
    else want = a.cur;
    }
  else if(a.taking!=0 && !st.air) {
    // taking: down to the item, the hand closes on it, up again
    if(a.taking==1 && a.cur==a.takeBegin && done()) {
      if(a.takeBegin!=a.eatBegin && a.takeBegin!=a.drinkBegin) ++a.grabs;
      a.taking = 2;
      want     = a.takeEnd;
      restart  = true;
      }
    else if(a.taking==2 && a.cur==a.takeEnd && done()) {
      a.taking = 0;
      want     = a.stand;
      }
    else if(a.taking==1 && a.cur!=a.takeBegin) {
      want    = a.takeBegin;
      restart = true;
      }
    else
      want = a.cur;
    }
  else if(st.air) {
    if(a.taking==1)
      ++a.grabs;              // jumped away: he takes it anyway
    a.taking = 0;
    a.airTime += dt;
    if(st.jumped && a.jump>=0) {
      want    = a.jump;
      restart = true;
      }
    else if(a.cur==a.jump && !done())
      want = a.jump;
    else if(a.airTime>0.6f)
      want = pick(a.fall,a.cur);   // falling, not the short flight of a jump
    else
      want = a.cur;
    }
  else {
    const bool landed = a.airTime>0.8f;   // a real fall, not a jump
    a.airTime = 0;
    if(st.speed>20.f) {
      // moving: the motion made for his way and speed
      const int d = std::clamp(st.dir,0,3);
      if(d==0 && st.sprint && a.sprint>=0)
        want = a.sprint;
      else if(st.speed<(d>=2 ? 200.f : 250.f) && a.walk[d]>=0)
        want = a.walk[d];
      else
        want = pick(a.run[d],pick(a.run[0],a.walk[0]));
      }
    else if(landed && a.land>=0) {
      want    = a.land;
      restart = true;
      }
    else if(a.cur>=0 && a.once[size_t(a.cur)] && a.cur!=a.jump && !done())
      want = a.cur;           // the landing or an idle motion plays to its end
    else if(st.turn!=0 && a.turn[st.turn>0 ? 1 : 0]>=0)
      want = a.turn[st.turn>0 ? 1 : 0];
    else {
      want = a.stand;
      if(a.cur==a.stand && !a.idles.empty()) {
        a.idleWait -= dt;
        if(a.idleWait<=0) {
          want       = a.idles[size_t(rnd()*float(a.idles.size()))%a.idles.size()];
          a.idleWait = 8.f + rnd()*10.f;
          }
        }
      }
    }
  if(want<0)
    want = a.stand>=0 ? a.stand : a.walk[0];
  if(want<0)
    return;
  if(want!=a.cur || restart) {
    // cross-fade from the motion playing now; the gaits keep the phase of the steps
    const bool gait = a.cur>=0 && a.speed[size_t(a.cur)]>0 && a.speed[size_t(want)]>0;
    a.prevReverse = a.reverse;
    a.reverse     = a.drawing==2 && want>=0 && (want==a.drawBegin || want==a.drawEnd || want==a.drawBeginS || want==a.drawEndS);
    // the two parts of drawing go on one into the other (the hand at the hilt in both): only the barest fade
    a.joinFade    = a.drawing!=0 && a.drawPhase==1 && a.cur>=0 && (a.cur==a.drawBegin || a.cur==a.drawEnd ||
                                                                    a.cur==a.drawBeginS || a.cur==a.drawEndS);
    a.prev  = a.cur;
    a.tPrev = a.t;
    a.fade  = a.cur>=0 ? 0.f : 1.f;
    a.t     = gait ? a.t/dur(a.cur)*dur(want) : 0.f;
    if(want==a.jump)
      a.t = std::min(0.2f,dur(want));   // the crouch before the take-off: he is already in the air
    a.cur   = want;
    if(want==a.stand)
      a.idleWait = std::max(a.idleWait,4.f);
    }

  // the steps follow the speed: feet do not slide
  const float ms   = a.speed[size_t(a.cur)];
  auto combat = [&](int m) {
    if(m<0) return false;
    for(int k=0; k<3; ++k) if(m==a.atkRaise[k] || m==a.atkHit[k]) return true;
    return m==a.atkRecover || m==a.paradeBegin || m==a.paradeStand || m==a.paradeEnd;
    };
  float rate = ms>0 ? std::clamp(st.speed/ms,0.5f,1.6f) : 1.f;
  if(a.cur==a.jump)
    rate = 0.65f;     // the flight of a jump lasts ~0.55 s: the motion past its crouch fills it
  if(combat(a.cur))
    rate = 0.8f;      // the parade a little slower than its keys
  // the blows as fast as on PC (atkRate: measured on a recording); the one of the combo playing now
  for(int k=0; k<3; ++k)
    if(a.cur>=0 && (a.cur==a.atkRaise[k] || a.cur==a.atkHit[k]))
      rate = a.atkRate[a.attack!=0 ? a.combo%3 : k];
  if(a.cur>=0 && a.cur==a.atkRecover) rate = a.recoverRate;
  if(a.drawing!=0 && a.cur>=0) {
    const bool begin = a.cur==a.drawBegin || a.cur==a.drawBeginS;
    const bool end   = a.cur==a.drawEnd || a.cur==a.drawEndS;
    if(begin) rate = a.drawing==1 ? a.rateReach : a.rateDown;
    if(end)   rate = a.drawing==1 ? a.rateOut : a.rateIn;
    }
  // the blade met a body (or a weapon): the blow halts there a moment, it is felt (it passed through as if air)
  if(a.hitStop>0) { a.hitStop -= dt; if(combat(a.cur)) rate *= 0.08f; }
  if(a.bouncing && a.attack==2) {
    // the blade on a weapon: still a moment, then back a little
    a.bounceT -= dt;
    rate = a.bounceT>0.12f ? 0.f : -0.6f;
    }
  if(a.bagT>0) {
    const float u = 1.f-a.bagT/0.2f;              // 0 at the meeting, 1 when through
    if(combat(a.cur)) rate *= 0.3f+0.7f*u*u;
    a.bagT -= dt;
    }
  const float tOld = a.t;
  a.t = std::max(0.f,a.t+dt*rate);
  for(float c:a.contacts[size_t(a.cur)]) {
    // crossed the moment (also over the end of the loop)
    const float d = dur(a.cur);
    if((tOld<c && a.t>=c) || (a.t>=d && c<a.t-d)) {
      ++a.steps;
      a.stepGait = a.gait[size_t(a.cur)];
      }
    }
  if(!a.once[size_t(a.cur)] && dur(a.cur)>0)
    a.t = std::fmod(a.t,dur(a.cur));
  if(a.prev>=0) {
    a.tPrev += dt*std::max(rate,0.f);
    if(!a.once[size_t(a.prev)] && dur(a.prev)>0)
      a.tPrev = std::fmod(a.tPrev,dur(a.prev));
    a.tPrev = std::min(a.tPrev,dur(a.prev));
    }
  // the phases of a blow and of the parade follow each other directly (each begins where the last ended);
  // other changes fade
  // raise -> blow continue each other (short); a blow -> the next raise or back to the stance: longer, the
  // sword comes round
  auto isHit = [&](int m) { for(int k=0; k<3; ++k) if(m>=0 && m==a.atkHit[k]) return true; return false; };
  float fadeTime = 0.2f;
  if(combat(a.cur) && combat(a.prev))
    fadeTime = isHit(a.prev) ? 0.18f : 0.06f;
  else if(combat(a.cur))
    fadeTime = 0.12f;
  else if(isHit(a.prev))
    fadeTime = 0.2f;   // after the last blow back in the stance: on PC 0.17 s (was 0.4)
  if(a.joinFade) fadeTime = 0.05f;
  a.fade = std::min(1.f,a.fade+dt/fadeTime);

  // (played backwards: the time from the end)
  const float tc = a.reverse ? std::max(0.f,dur(a.cur)-a.t) : std::min(a.t,dur(a.cur));
  const float tp = a.prevReverse && a.prev>=0 ? std::max(0.f,dur(a.prev)-a.tPrev) : a.tPrev;
  // taking with the left hand: the motion of the right hand mirrored (whole pose: M' = S * M(other side) * S,
  // S the mirror across the middle plane x = 0 of the body)
  auto isTake  = [&](int m) { return m>=0 && (m==a.bendBegin || m==a.bendEnd || m==a.reachBegin || m==a.reachEnd); };
  const bool mirCur  = a.takeMirror && isTake(a.cur);
  const bool mirPrev = a.takeMirror && isTake(a.prev);
  auto mirror = [&](std::vector<g3::Affine>& m) {
    if(a.mirrorOf.size()!=m.size()) {
      // the pairs of nodes: names with Left and Right exchanged
      a.mirrorOf.assign(m.size(),-1);
      for(size_t i=0; i<m.size(); ++i) {
        std::string n = a.skeleton.nodeName(int(i));
        auto swap = [&](const char* x, const char* y) {
          auto p = n.find(x);
          if(p!=std::string::npos) { n.replace(p,std::strlen(x),y); return true; }
          return false;
          };
        if(!swap("_Left_","_Right_") && !swap("_Right_","_Left_") && !swap("LeftHand","RightHand"))
          swap("RightHand","LeftHand");
        const int k = a.skeleton.find(n);
        a.mirrorOf[i] = k>=0 ? k : int(i);
        }
      }
    std::vector<g3::Affine> src = m;
    for(size_t i=0; i<m.size(); ++i) {
      const g3::Affine& o = src[size_t(a.mirrorOf[i])];
      g3::Affine& r = m[i];
      r = o;
      r.r[0][1] = -o.r[0][1]; r.r[0][2] = -o.r[0][2];
      r.r[1][0] = -o.r[1][0]; r.r[2][0] = -o.r[2][0];
      r.t[0]    = -o.t[0];
      }
    };
  if(mirCur || mirPrev) {
    // each pose on its own, mirrored where needed; the fade between them on the matrices
    a.skeleton.pose(a.bound[size_t(a.cur)],tc,nullptr,0,0,a.mats);
    if(mirCur) mirror(a.mats);
    if(a.prev>=0 && a.fade<1.f) {
      a.skeleton.pose(a.bound[size_t(a.prev)],tp,nullptr,0,0,a.mats2);
      if(mirPrev) mirror(a.mats2);
      const float k = 1.f-a.fade;
      for(size_t i=0; i<a.mats.size() && i<a.mats2.size(); ++i) {
        for(int r=0; r<3; ++r) {
          for(int c=0; c<3; ++c)
            a.mats[i].r[r][c] += (a.mats2[i].r[r][c]-a.mats[i].r[r][c])*k;
          a.mats[i].t[r] += (a.mats2[i].t[r]-a.mats[i].t[r])*k;
          }
        }
      }
    }
  else if(a.prev>=0 && a.fade<1.f)
    a.skeleton.pose(a.bound[size_t(a.cur)],tc,&a.bound[size_t(a.prev)],tp,1.f-a.fade,a.mats);
  else
    a.skeleton.pose(a.bound[size_t(a.cur)],tc,nullptr,0,0,a.mats);
  if(a.speaking && a.lip) {
    a.lipT = float(speechClock()-a.lipStart);
    const auto& k = a.lipKeys;
    size_t i = 0;
    while(i+1<k.size() && k[i+1].first<=a.lipT) ++i;
    if(a.lipT>k.back().first+0.15f)
      a.speaking = false;
    else {
      const size_t j = std::min(i+1,k.size()-1);
      const float span = k[j].first-k[i].first;
      const float w    = span>1e-4f ? std::clamp((a.lipT-k[i].first)/span,0.f,1.f) : 0.f;
      a.skeleton.overlay(a.lipBound,float(k[i].second)*0.04f,float(k[j].second)*0.04f,w,a.mats);
      }
    }
  g3::skin(a.bind,a.influences,a.mats,a.out);
  // where the weapon is: the slot in the hand or on the back (column vectors -> the row vectors of Mat4)
  {
    const int slot = a.inHand ? a.handSlot : a.backSlot;
    if(slot>=0) {
      const g3::Affine g = a.skeleton.global(a.mats,slot);
      Mat4 m;
      for(int r=0; r<3; ++r)
        for(int c=0; c<3; ++c)
          m.m[r*4+c] = g.r[c][r];
      m.m[12] = g.t[0]; m.m[13] = g.t[1]; m.m[14] = g.t[2];
      a.weaponLocal = m;
      }
    // the shield changes over with the sword: on the forearm while the weapon is in the hand
    const int ss = a.inHand ? a.shieldHand : a.shieldBack;
    a.shieldBackOk = ss>=0;
    if(ss>=0) {
      const g3::Affine g = a.skeleton.global(a.mats,ss);
      Mat4 m;
      for(int r=0; r<3; ++r)
        for(int c=0; c<3; ++c)
          m.m[r*4+c] = g.r[c][r];
      m.m[12] = g.t[0]; m.m[13] = g.t[1]; m.m[14] = g.t[2];
      a.shieldLocal = m;
      }
  }

  auto& f = a.frames[frame%a.frames.size()];
  if(f) {
    f->vbo.update(a.out);
    a.drawFrame = int(frame%a.frames.size());
    }
  }

void World::nearLights(const Float3& p, float night, SceneUbo& ubo) const {
  struct Near { float d; const Cell::Fire* f; };
  std::vector<Near> near;
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    for(auto& f:c.fires) {
      const float d = (f.pos-p).length();
      if(d<f.radius+4000.f)
        near.push_back({d-f.radius,&f});
      }
    }
  std::sort(near.begin(),near.end(),[](const Near& a, const Near& b){ return a.d<b.d; });
  const size_t n = std::min<size_t>(near.size(),8);
  // by day the sun drowns them; candles and glow only show in the dark
  for(size_t i=0; i<n; ++i) {
    const auto& f = *near[i].f;
    const float strength = (f.flame>=30 ? 1.6f : 1.0f) * (0.15f + 0.85f*night);
    ubo.lightPos[i][0] = f.pos.x; ubo.lightPos[i][1] = f.pos.y; ubo.lightPos[i][2] = f.pos.z;
    ubo.lightPos[i][3] = f.radius;
    for(int c=0; c<3; ++c)
      ubo.lightCol[i][c] = f.color[c]*strength;
    ubo.lightCol[i][3] = f.pos.x*0.013f + f.pos.z*0.007f;   // seed of the flicker
    }
  ubo.lightInfo[0] = float(n);
  }

bool World::nearestFire(const Float3& p, Float3& at, float& dist, float minFlame, bool noTorch) const {
  bool found = false;
  dist = 1e9f;
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    for(auto& f:c.fires)
      if(f.flame>=minFlame && !(noTorch && f.flame==38.f)) {
        const float d = (f.pos-p).length();
        if(d<dist) { dist = d; at = f.pos; found = true; }
        }
    }
  return found;
  }

void World::drawFires(Encoder<CommandBuffer>& enc, const RenderPipeline& pso, const Mat4& viewProj,
                      const Float3& camPos, const Float3& camRight, float time) {
  struct { float vp[16]; float pos[4]; float color[4]; float right[4]; float up[4]; } push = {};
  static_assert(sizeof(push)<=128, "push constants");
  std::memcpy(push.vp,viewProj.m,64);
  push.right[0] = camRight.x; push.right[1] = camRight.y; push.right[2] = camRight.z; push.right[3] = time;
  push.up[1] = 1;
  enc.setPipeline(pso);
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    for(auto& f:c.fires) {
      if(f.flame<=0)
        continue;
      const float d = (f.pos-camPos).length();
      if(d>6000.f)
        continue;
      push.pos[0] = f.pos.x; push.pos[1] = f.pos.y - f.flame*0.1f; push.pos[2] = f.pos.z; push.pos[3] = f.flame;
      for(int i=0; i<3; ++i)
        push.color[i] = f.color[i];
      push.color[3] = f.pos.x*0.013f + f.pos.z*0.007f;
      enc.setPushData(push);
      enc.draw(nullptr,0,6);
      }
    }
  }

void World::loadItems() {
  // the item templates: model -> item. A model can serve several templates (story copies, fakes): those of
  // the world first
  size_t n = 0;
  std::unordered_map<std::string,int> rankOf;
  for(auto& f:vfs.find(".tple")) {
    if(f.find("_it_")==std::string::npos)
      continue;
    auto data = vfs.read(f);
    g3::ItemTemplate t;
    if(!g3::loadItemTemplate(data,f,t))
      continue;
    if(t.map && g3::lowerName(t.name)=="it_map_world" && t.mapArea[0]!=t.mapArea[2] && t.mapArea[1]!=t.mapArea[3]) {
      std::memcpy(worldMapArea,t.mapArea,sizeof(worldMapArea));
      hasWorldMap = true;
      }
    for(auto& g:t.guids)
      itemsByGuid.emplace(g,t);
    const std::string key = g3::lowerName(t.mesh);
    auto rank = [](const std::string& file) {
      if(file.find("fake")!=std::string::npos)  return 0;
      if(file.find("story")!=std::string::npos) return 1;
      return 2;
      };
    auto r = rankOf.find(key);
    if(r==rankOf.end() || rank(f)>r->second) {
      rankOf[key]      = rank(f);
      itemsByMesh[key] = t;
      }
    ++n;
    }
  // the armours: the body part templates (HumanBodyParts_Body_*) carry protection, price and body; the items
  // It_Armor_* of the story share their picture and get them
  size_t armours = 0;
  {
    std::unordered_map<std::string,g3::ItemTemplate> byIcon;
    for(auto& f:vfs.find("humanbodyparts_body")) {
      if(!f.ends_with(".tple"))
        continue;
      g3::ItemTemplate t;
      if(!g3::loadItemTemplate(vfs.read(f),f,t) || !t.armor || t.icon.empty())
        continue;
      std::string b = g3::lowerName(t.body);
      if(b.ends_with(".fxa")) b.resize(b.size()-4);
      if(!vfs.exists(b+".xact"))
        continue;          // a body that is not there (GFG_Hero_Body_King)
      auto& cur = byIcon[g3::lowerName(t.icon)];
      if(cur.icon.empty() || t.gold>cur.gold)   // the item of the armour, not a person's copy (no price)
        cur = t;
      }
    auto fill = [&](g3::ItemTemplate& it) {
      if(it.armor || it.icon.empty()) return;
      auto a = byIcon.find(g3::lowerName(it.icon));
      if(a==byIcon.end()) return;
      it.armor = true;
      it.robe  = a->second.robe;
      std::memcpy(it.prot,a->second.prot,sizeof(it.prot));
      it.body  = a->second.body;
      it.materialSwitch = a->second.materialSwitch;
      if(it.gold<=0) it.gold = a->second.gold;
      ++armours;
      };
    for(auto& [k,it]:itemsByMesh) fill(it);
    for(auto& [k,it]:itemsByGuid) fill(it);
  }
  auto data = vfs.read("stringtable.ini");
  if(!data.empty())
    strings.load(data,language);
  if(onLog)
    onLog("items: " + std::to_string(n) + " templates, " + std::to_string(itemsByMesh.size()) + " models, " +
          std::to_string(armours) + " armours, " +
          std::to_string(strings.size()) + " texts (" + language + ")" +
          (hasWorldMap ? ", world map " + std::to_string(int(worldMapArea[0])) + "," + std::to_string(int(worldMapArea[1])) +
                         " - " + std::to_string(int(worldMapArea[2])) + "," + std::to_string(int(worldMapArea[3])) : std::string()));
  }

bool World::worldMap(float area[4]) const {
  if(!hasWorldMap)
    return false;
  std::memcpy(area,worldMapArea,sizeof(worldMapArea));
  return true;
  }

float World::bodyReach(const std::string& kind) const {
  if(kind=="orc")                                                     return 60.f;
  if(kind=="ogre" || kind=="troll" || kind=="trex" || kind=="dragon") return 140.f;
  if(kind=="shadowbeast" || kind=="rhino" || kind=="golem" || kind=="bison" || kind=="demon") return 90.f;
  return 0.f;
  }

float World::personRadius(const Npc& n) const {
  if(n.e.kind.empty()) return 42.f;
  if(n.e.kind=="orc")  return 62.f;
  return std::max(40.f,(30.f+bodyReach(n.e.kind))*n.scale);
  }

// the blade of the hero meets the body of one. As in the game: the bones of a character have collision shapes
// that move with its motion (eCVisualAnimation_PS SkeletonCollisionEnabled), the weapon has its own
// (eCCollisionShape_PS, group Weapon), and its touch is the blow (gCTouchDamage_PS OnTouchDamage). Here: each bone
// from its parent a capsule (the trunk thicker), the blade a segment, swept from the last frame to this one (a
// blow moves the tip half a metre in a frame: it would jump over an arm).
static float segSegDist2(const Float3& a0, const Float3& a1, const Float3& b0, const Float3& b1) {
  auto dot = [](const Float3& a, const Float3& b) { return a.x*b.x+a.y*b.y+a.z*b.z; };
  const Float3 d1{a1.x-a0.x,a1.y-a0.y,a1.z-a0.z}, d2{b1.x-b0.x,b1.y-b0.y,b1.z-b0.z}, r{a0.x-b0.x,a0.y-b0.y,a0.z-b0.z};
  const float a = dot(d1,d1), e = dot(d2,d2), f = dot(d2,r), c = dot(d1,r), b = dot(d1,d2);
  const float den = a*e-b*b;
  float s = den>1e-4f ? std::clamp((b*f-c*e)/den,0.f,1.f) : 0.f;
  float t = e>1e-4f ? (b*s+f)/e : 0.f;
  if(t<0.f) { t = 0.f; s = a>1e-4f ? std::clamp(-c/a,0.f,1.f) : 0.f; }
  else if(t>1.f) { t = 1.f; s = a>1e-4f ? std::clamp((b-c)/a,0.f,1.f) : 0.f; }
  const Float3 dd{a0.x+d1.x*s-b0.x-d2.x*t,a0.y+d1.y*s-b0.y-d2.y*t,a0.z+d1.z*s-b0.z-d2.z*t};
  return dot(dd,dd);
  }

// The collision shapes of the bones are not in the files of the skeleton: the game makes them at run time from the
// mesh (PhysX). Here the same in the bind pose: each vertex belongs to the bone that moves it most; the bone's shape
// is a capsule from its node to the middle of its children (a node with none: a ball at it), as thick as holds four
// of five of its vertices (the far ones are cloth, a beard, a shoulder plate). Bones with few vertices get none.
void World::boneShapes(NpcChar& c) {
  const size_t nb = c.skeleton.size();
  c.boneR.assign(nb,0.f);
  c.boneTo.assign(nb,{});
  if(nb==0) return;
  std::vector<g3::Affine> id(nb);
  std::vector<g3::Vec3> P(nb);
  for(size_t i=0; i<nb; ++i) P[i] = c.skeleton.position(id,int(i));
  auto skip = [&](int i) {
    const std::string nm = c.skeleton.nodeName(i);
    return nm.find("Slot")!=std::string::npos || nm.find("Weapon")!=std::string::npos || nm.find("Nub")!=std::string::npos;
    };
  for(size_t i=0; i<nb; ++i) {
    const int p = c.skeleton.parentOf(int(i));
    if(p>=0 && !skip(int(i))) c.boneTo[size_t(p)].push_back(int(i));
    }
  auto endOf = [&](size_t b) {
    if(c.boneTo[b].empty()) return P[b];
    g3::Vec3 e;
    for(int k:c.boneTo[b]) { e.x += P[size_t(k)].x; e.y += P[size_t(k)].y; e.z += P[size_t(k)].z; }
    const float w = 1.f/float(c.boneTo[b].size());
    return g3::Vec3{e.x*w,e.y*w,e.z*w};
    };
  std::vector<std::vector<float>> dist(nb);
  const size_t nv = std::min(c.bind.size(),c.influences.size());
  for(size_t v=0; v<nv; ++v) {
    const auto& in = c.influences[v];
    int b = in.bone[0]; float bw = in.weight[0];
    for(int k=1; k<g3::Influence::kMax; ++k) if(in.weight[k]>bw) { bw = in.weight[k]; b = in.bone[k]; }
    if(b<0 || size_t(b)>=nb) continue;
    const g3::Vec3 a = P[size_t(b)], e = endOf(size_t(b));
    const float px = c.bind[v].pos[0], py = c.bind[v].pos[1], pz = c.bind[v].pos[2];
    const float dx = e.x-a.x, dy = e.y-a.y, dz = e.z-a.z, l2 = dx*dx+dy*dy+dz*dz;
    float t = l2>1e-4f ? ((px-a.x)*dx+(py-a.y)*dy+(pz-a.z)*dz)/l2 : 0.f;
    t = std::clamp(t,0.f,1.f);
    const float qx = px-(a.x+dx*t), qy = py-(a.y+dy*t), qz = pz-(a.z+dz*t);
    dist[size_t(b)].push_back(std::sqrt(qx*qx+qy*qy+qz*qz));
    }
  for(size_t b=0; b<nb; ++b) {
    auto& d = dist[b];
    if(d.size()<6 || skip(int(b))) continue;
    std::nth_element(d.begin(),d.begin()+long(d.size()*4/5),d.end());
    c.boneR[b] = std::clamp(d[d.size()*4/5],3.f,60.f);
    }
  }

// How near the blade of the hero (now and at three moments since the last frame) comes to the body of n: the gap to
// its bone shapes (boneShapes, posed as it is now; 1e9 when it has none) and the gap to its body taken whole - an
// upright from its feet to its head, as thick as it is (cm; under 0: they touch).
void World::bladeGaps(const Npc& n, float& boneGap, float& bodyGap) const {
  boneGap = bodyGap = 1e9f;
  if(!bladeOk) return;
  Float3 A[4], B[4];
  int steps = 1;
  A[0] = bladeA; B[0] = bladeB;
  if(bladePrevOk)
    for(int k=1; k<4; ++k) {
      const float w = float(k)/4.f;
      auto mix = [w](const Float3& p, const Float3& q) { return Float3{q.x+(p.x-q.x)*w,q.y+(p.y-q.y)*w,q.z+(p.z-q.z)*w}; };
      A[k] = mix(bladePrevA,bladeA); B[k] = mix(bladePrevB,bladeB); steps = 4;
      }
  auto gapTo = [&](const Float3& p0, const Float3& p1, float r) {
    float g = 1e9f;
    for(int k=0; k<steps; ++k) g = std::min(g,std::sqrt(segSegDist2(A[k],B[k],p0,p1))-r);
    return g;
    };
  const bool orc = n.e.kind=="orc";
  float lo = n.pos.y+20.f, hi = n.pos.y+(n.e.kind.empty() ? 180.f : orc ? 200.f : 60.f+2.f*bodyReach(n.e.kind)*n.scale);
  if(n.ch && !n.ch->mats.empty()) {
    const auto& c = *n.ch;
    const bool shapes = c.boneR.size()==c.skeleton.size();
    float top = -1e9f, bottom = 1e9f;
    for(int i=0; size_t(i)<c.skeleton.size(); ++i) {
      const g3::Affine gi = c.skeleton.global(c.mats,i);
      const Float3 b0 = n.model.transformPoint({gi.t[0],gi.t[1],gi.t[2]});
      top = std::max(top,b0.y); bottom = std::min(bottom,b0.y);
      const float r = shapes ? c.boneR[size_t(i)]*n.scale : 0.f;
      if(r<=0) continue;
      Float3 b1 = b0;
      if(!c.boneTo[size_t(i)].empty()) {
        float x = 0, y = 0, z = 0;
        for(int k:c.boneTo[size_t(i)]) { const g3::Affine gk = c.skeleton.global(c.mats,k); x += gk.t[0]; y += gk.t[1]; z += gk.t[2]; }
        const float w = 1.f/float(c.boneTo[size_t(i)].size());
        b1 = n.model.transformPoint({x*w,y*w,z*w});
        }
      boneGap = std::min(boneGap,gapTo(b0,b1,r));
      }
    // the upright from the bones as they stand now (only where they lie about its place: not a pose gone astray)
    if(top>bottom && bottom>n.pos.y-80.f && top<n.pos.y+400.f) { lo = bottom; hi = std::max(top,bottom+40.f); }
    }
  bodyGap = gapTo(Float3{n.pos.x,lo,n.pos.z},Float3{n.pos.x,hi,n.pos.z},personRadius(n)*0.8f);
  }

bool World::bladeMeets(const Npc& n) const {
  // the bone shapes (as PhysX in the game) or, where they miss, the body taken whole: a blade through the middle
  // of an orc between its bones is not let through (the orc looked like a ghost, the blow passing in it)
  // (ours: the blade is looked at once a frame and goes 10 to 20 cm between two of them in the swing; blows that
  // passed 1 to 10 cm from the body were misses - the log showed several - so the body counts 10 cm thicker)
  float bone = 0, body = 0;
  bladeGaps(n,bone,body);
  return bone<0.f || body<10.f;
  }

bool World::blowTargetAt(Float3& at) const {
  if(blowTarget<0 || size_t(blowTarget)>=npcs.size()) return false;
  const auto& n = npcs[size_t(blowTarget)];
  if(!n.ch || n.down()) return false;
  at = n.pos;
  return true;
  }

bool World::blowFocus(const Float3& hero, float yaw, Float3& at) {
  // the focus of the game: the enemy once taken stays the one his blows are for while it lives and is near
  // (not lost when he turns or it steps round him); another only when it is down, far or gone
  auto fit = [&](const Npc& n) { return n.ch && !n.off && !n.down() && (n.hostile || n.battle>=0); };
  if(focusNpc>=0 && size_t(focusNpc)<npcs.size()) {
    const auto& n = npcs[size_t(focusNpc)];
    const float dx = n.pos.x-hero.x, dz = n.pos.z-hero.z;
    if(fit(n) && dx*dx+dz*dz<std::pow(800.f+bodyReach(n.e.kind),2.f) && std::fabs(n.pos.y-hero.y)<250.f) {
      at = n.pos; blowTarget = focusNpc;
      return true;
      }
    }
  focusNpc = -1;
  const float fx = std::sin(yaw), fz = std::cos(yaw);
  float best = 1e30f;
  bool found = false;
  for(const auto& n:npcs) {
    if(!fit(n)) continue;
    const float dx = n.pos.x-hero.x, dz = n.pos.z-hero.z, d = std::sqrt(dx*dx+dz*dz);
    if(d>500.f+bodyReach(n.e.kind) || d<1.f || std::fabs(n.pos.y-hero.y)>200.f) continue;
    const float c = (dx*fx+dz*fz)/d;
    // before him (to ±75°) first; right beside or behind him only when close
    if(c<0.26f && d>220.f+bodyReach(n.e.kind)) continue;
    const float score = d*(2.f-c)+(c<0.26f ? 400.f : 0.f);
    if(score<best) { best = score; at = n.pos; found = true; blowTarget = int(&n-npcs.data()); }
    }
  if(!found) blowTarget = -1;
  else       focusNpc = blowTarget;
  if(found && onLog) onLog("focus: " + npcs[size_t(blowTarget)].e.name + " (new)");
  return found;
  }

std::vector<World::LifeBar> World::lifeBars(const Float3& hero) const {
  std::vector<LifeBar> out;
  for(const auto& n:npcs) {
    if(!n.ch || n.off || n.hpMax<=0 || n.down()) continue;
    const bool fighting = n.fighting();
    if(!fighting && n.hp>=n.hpMax) continue;
    const float dx = n.pos.x-hero.x, dz = n.pos.z-hero.z;
    if(dx*dx+dz*dz>2500.f*2500.f) continue;
    const float top = n.e.kind.empty() ? 215.f : n.e.kind=="orc" ? 265.f : 120.f+bodyReach(n.e.kind)*1.2f;
    out.push_back({n.pos+Float3{0,top,0},std::clamp(n.hp/n.hpMax,0.f,1.f),n.ally && !n.hostile});
    }
  return out;
  }

// IsDeadlyDamage of Script_Game.dll (0x1002db80), asked by OnHit when a blow takes the last life (0x1002cd22):
// deadly -> ZS_RagDollDead, else ZS_PiercedKO (a pierce on a man or an orc) / ZS_Unconscious / ZS_LieKnockDown, and
// it gets up later. Deadly when CanBeKilled (0x1002da00: not Immortal; the hero spared at levels 1-2 on the easy
// difficulties) and one of: IsBoss, the name Xardas, a spell, or a weapon whose gCDamage_PS DamageType is not Impact
// (gEDamageType 1) or the one struck not a man nor an orc (IsHumanoid). So a sword or an axe (Blade) kills a man, a
// club or a staff (Impact) only knocks him out; beasts die of every blow. (A blow neither of a weapon nor a spell -
// an arrow, a fire - goes by the attitude of its owner: not done.) Ours: Immortal is set by the scripts, not read;
// the friends of the hero and those following him are taken as immortal (they were only beaten before too), and
// the fists (no weapon: -1) as a blunt blow - both guesses.
bool World::blowIsDeadly(const Npc& n, int damageType, bool spell) const {
  if(n.ally || n.follow!=0) return false;                      // (Immortal: a guess, see above)
  if(spell) return true;
  if(g3::lowerName(n.e.name)=="xardas") return true;
  const bool humanoid = n.species==0 || n.species==5 || (n.species<0 && (n.e.kind.empty() || n.e.kind=="orc"));
  const int dt = damageType<0 ? 1 : damageType;
  return dt!=1 || !humanoid;
  }

std::string World::templateNameByGuid(const std::string& guid, const std::string& hint) const {
  if(guid.empty()) return {};
  auto scan = [&](bool all) {
    for(auto& f:vfs.find(".tple")) {
      if(!f.ends_with(".tple")) continue;
      const std::string l = g3::lowerName(f);
      const bool hinted = l.find(hint)!=std::string::npos;
      if(all ? hinted : !hinted) continue;
      auto d = vfs.read(f);
      std::string base = f;
      if(auto sl = base.find_last_of("/\\"); sl!=std::string::npos) base = base.substr(sl+1);
      base.resize(base.size()-5);
      for(auto& g:g3::templateGuids(d,0,std::min<size_t>(d.size(),400))) tmplNameGuid.emplace(g,base);
      }
    };
  auto it = tmplNameGuid.find(guid);
  if(it==tmplNameGuid.end() && tmplNameScan<1) { scan(false); tmplNameScan = 1; it = tmplNameGuid.find(guid); }
  if(it==tmplNameGuid.end() && tmplNameScan<2) { scan(true);  tmplNameScan = 2; it = tmplNameGuid.find(guid); }
  return it==tmplNameGuid.end() ? std::string() : it->second;
  }

std::string World::itemTitle(const g3::ItemTemplate& t) const {
  auto s = strings.get("FO_"+t.name);
  return s.empty() ? t.name : s;
  }

void World::loadSkills(bool all) const {
  const int want = all ? 2 : 1;
  if(skillsLoaded>=want) return;
  const auto t0 = std::chrono::steady_clock::now();
  size_t files = 0;
  for(auto& f:vfs.find(".tple")) {
    if(!f.ends_with(".tple")) continue;
    const std::string l = g3::lowerName(f);
    const bool likely = l.find("perk")!=std::string::npos || l.find("spell")!=std::string::npos || l.find("skill")!=std::string::npos ||
                        l.find("magic")!=std::string::npos;
    if(likely ? skillsLoaded>=1 : !all) continue;
    ++files;
    g3::SkillTemplate t;
    if(!g3::loadSkillTemplate(vfs.read(f),f,t)) continue;
    const size_t k = skillTemplates.size();
    for(auto& g:t.guids) skillGuid.emplace(g,k);
    skillTemplates.push_back(std::move(t));
    }
  skillsLoaded = want;
  if(onLog) onLog("skills: " + std::to_string(skillTemplates.size()) + " perks and spells to learn (" + std::to_string(files) +
                  " templates read" + (all ? ", all" : "") + ", " +
                  std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count()) + " ms)");
  }

const g3::SkillTemplate* World::skillByGuid(const std::string& guid) const {
  if(guid.empty()) return nullptr;
  loadSkills(false);
  auto it = skillGuid.find(guid);
  if(it==skillGuid.end() && skillsLoaded<2) { loadSkills(true); it = skillGuid.find(guid); }
  return it==skillGuid.end() ? nullptr : &skillTemplates[it->second];
  }

const g3::SkillTemplate* World::skillByName(const std::string& name) const {
  loadSkills(false);
  for(auto& t:skillTemplates) if(g3::lowerName(t.name)==g3::lowerName(name)) return &t;
  return nullptr;
  }

bool World::teacher(size_t i, bool& enabled, std::vector<std::string>& attribs, std::vector<std::string>& skills) const {
  if(i>=npcs.size()) return false;
  auto& n = npcs[i];
  enabled = n.e.teach; attribs = n.e.teachAttribs; skills = n.e.teachSkills;
  if(attribs.empty() && skills.empty()) {
    // (its template: <folder>_<name>.tple, as armNpc finds it)
    const std::string me = "_" + g3::lowerName(n.e.name) + ".tple";
    for(auto& f:vfs.find(me)) {
      if(!f.ends_with(me) || f.find("_ts_")!=std::string::npos) continue;
      auto d = vfs.read(f);
      if(g3::npcTemplateLevel(d)<0) continue;
      g3::templateTeach(d,enabled,attribs,skills);
      break;
      }
    }
  return enabled || !attribs.empty() || !skills.empty();
  }

bool World::entityPos(const std::string& name, const std::string& town, Float3& out) const {
  const std::string ck = g3::lowerName(name);
  if(auto it = entityPosCache.find(ck); it!=entityPosCache.end()) { out = it->second.second; return it->second.first; }
  const bool ok = entityPosFind(name,town,out);
  entityPosCache[ck] = {ok,out};
  return ok;
  }

bool World::entityPosFind(const std::string& name, const std::string& town, Float3& out) const {
  std::vector<std::string> files;
  for(auto& f:vfs.find(town)) if(f.ends_with(".node") && f.find("navzone")==std::string::npos) files.push_back(f);
  for(auto& f:files) {
    auto found = g3::findNamed(vfs.read(f),name);
    if(found.empty()) continue;
    out = Float3{found[0].m[12],found[0].m[13],found[0].m[14]};
    if(onLog) onLog("entity " + name + " at " + std::to_string(int(out.x)) + "," + std::to_string(int(out.y)) + "," +
                    std::to_string(int(out.z)) + " (" + f + (found.size()>1 ? ", " + std::to_string(found.size()) + " of that name" : "") + ")");
    return true;
    }
  // (not in the files of the town: the other world files once - a freepoint of the story may lie in the land round)
  const auto t0 = std::chrono::steady_clock::now();
  size_t more = 0;
  for(auto& f:vfs.find("_shyb.node")) {
    if(f.find("navzone")!=std::string::npos || f.find("_nav")!=std::string::npos || std::find(files.begin(),files.end(),f)!=files.end()) continue;
    ++more;
    auto found = g3::findNamed(vfs.read(f),name);
    if(found.empty()) continue;
    out = Float3{found[0].m[12],found[0].m[13],found[0].m[14]};
    if(onLog) onLog("entity " + name + " at " + std::to_string(int(out.x)) + "," + std::to_string(int(out.y)) + "," +
                    std::to_string(int(out.z)) + " (" + f + ", looked through " + std::to_string(more) + " more files, " +
                    std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count()) + " ms)");
    return true;
    }
  // nor there: the dynamic entities (sysdyn first: the places of the story lie there, Fix 373-374)
  {
    std::vector<std::string> dyn;
    for(auto& f:vfs.find("sysdyn_")) if(f.ends_with(".lrentdat")) dyn.push_back(f);
    for(auto& f:vfs.find(".lrentdat")) {
      if(f.starts_with("sysdyn_") || f.find("_lights_")!=std::string::npos || f.find("_vfx")!=std::string::npos) continue;
      dyn.push_back(f);
      }
    for(auto& f:dyn) {
      ++more;
      auto found = g3::findNamed(vfs.read(f),name);
      if(found.empty()) continue;
      out = Float3{found[0].m[12],found[0].m[13],found[0].m[14]};
      if(onLog) onLog("entity " + name + " at " + std::to_string(int(out.x)) + "," + std::to_string(int(out.y)) + "," +
                      std::to_string(int(out.z)) + " (" + f + ", a dynamic entity)");
      return true;
      }
  }
  if(onLog) onLog("entity " + name + ": not in the " + std::to_string(files.size()) + " files of " + town + " nor in " +
                  std::to_string(more) + " others");
  return false;
  }

std::string World::npcRoutines(size_t i) const {
  if(i>=npcs.size()) return {};
  std::string r;
  for(size_t k=0; k<npcs[i].e.routines.size(); ++k)
    r += (r.empty() ? "" : " ") + std::string(int(k)==npcs[i].routine ? "*" : "") + npcs[i].e.routines[k];
  return r.empty() ? "none" : r;
  }

std::string World::npcEntity(size_t i) const {
  return i<npcs.size() ? npcs[i].e.name : std::string();
  }

std::string World::npcTitle(size_t i) const {
  return i<npcs.size() ? npcs[i].title : std::string();
  }

Float3 World::npcPos(size_t i) const {
  return i<npcs.size() ? npcs[i].pos : Float3{};
  }

void World::npcSpeak(size_t i, std::vector<std::pair<float,int>> keys) {
  if(i>=npcs.size() || !npcs[i].ch)
    return;
  auto& c = *npcs[i].ch;
  c.lipKeys  = std::move(keys);
  c.lipT     = 0;
  c.lipStart = speechClock();
  c.speaking = !c.lipKeys.empty() && c.lip!=nullptr;
  c.talkLeft = c.lipKeys.empty() ? 0.f : c.lipKeys.back().first;
  if(onLog && !c.lipKeys.empty())
    onLog("mouth of " + npcs[i].e.name + ": " + std::to_string(c.lipKeys.size()) + " poses" +
          (c.lip ? std::string() : " (its head has no bones of the face)"));
  }

void World::heroSpeak(std::vector<std::pair<float,int>> keys) {
  if(!heroAnim)
    return;
  auto& a = *heroAnim;
  a.lipKeys  = std::move(keys);
  a.lipT     = 0;
  a.lipStart = speechClock();
  a.speaking = !a.lipKeys.empty() && a.lip!=nullptr;
  if(onLog && !a.lipKeys.empty())
    onLog("mouth of the hero: " + std::to_string(a.lipKeys.size()) + " poses" +
          (a.lip ? std::string() : " (no animated head)"));
  }

void World::npcFace(size_t i, const Float3& at) {
  if(i>=npcs.size())
    return;
  auto& n = npcs[i];
  if(n.walk==2 && seatedMotion(n.action)) return;     // sitting or lying: it does not turn with the bench
  n.yawTarget = std::atan2(at.x-n.pos.x,at.z-n.pos.z);
  n.turning   = true;
  }

std::string World::gameText(const std::string& key) const {
  return strings.get(key);
  }

std::string World::itemDescription(const g3::ItemTemplate& t) const {
  return strings.get("ITEMDESC_"+t.name);
  }

World::Focus World::focusItem(const Float3& feet, const Float3& dir) const {
  Focus f;
  float best = 1e9f;
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    for(size_t i=0; i<c.items.size(); ++i) {
      const auto& it = c.items[i];
      Float3 d = it.pos-feet;
      if(d.y<-60.f || d.y>200.f)
        continue;
      d.y = 0;
      const float dist = d.length();
      if(dist>230.f)
        continue;
      // in front of him, or right at his feet
      const float ahead = dist>1.f ? dot(d*(1.f/dist),dir) : 1.f;
      if(dist>90.f && ahead<0.35f)
        continue;
      const float score = dist*(1.6f-ahead);
      if(score<best) {
        best    = score;
        f.valid = true;
        f.cell  = k;
        f.item  = i;
        f.title = itemTitle(*it.tmpl);
        f.pos   = it.pos;
        }
      }
    }
  // chests: as an item, a little farther (the hero stands before it, not on it)
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    for(size_t i=0; i<c.chests.size(); ++i) {
      Float3 d = c.chests[i].pos-feet;
      if(d.y<-80.f || d.y>200.f)
        continue;
      d.y = 0;
      const float dist = d.length();
      if(dist>260.f)
        continue;
      const float ahead = dist>1.f ? dot(d*(1.f/dist),dir) : 1.f;
      if(ahead<0.3f)
        continue;
      const float score = dist*(1.6f-ahead);
      if(score<best) {
        best = score;
        f = Focus{};
        f.valid = true;
        f.chest = true;
        f.cell  = k;
        f.item  = i;
        // its name in the language of the game (a guess of the key: FO_Chest), else Polish
        f.title = strings.get("FO_Chest");
        if(f.title.empty()) f.title = "Skrzynia";
        f.pos   = c.chests[i].pos+Float3{0,60.f,0};
        }
      }
    }
  // statues of the gods: as a chest, a little farther (a big model)
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    for(size_t i=0; i<c.shrines.size(); ++i) {
      Float3 d = c.shrines[i].pos-feet;
      if(d.y<-150.f || d.y>300.f)
        continue;
      d.y = 0;
      const float dist = d.length();
      if(dist>320.f)
        continue;
      const float ahead = dist>1.f ? dot(d*(1.f/dist),dir) : 1.f;
      if(ahead<0.3f)
        continue;
      const float score = dist*(1.6f-ahead);
      if(score<best) {
        best = score;
        f = Focus{};
        f.valid  = true;
        f.shrine = true;
        f.cell   = k;
        f.item   = i;
        f.owner  = c.shrines[i].owner;
        f.title  = strings.get("FO_" + f.owner);
        if(f.title.empty())
          f.title = g3::lowerName(f.owner).find("beliar")!=std::string::npos ? "Posąg Beliara" : "Posąg Innosa";
        f.pos    = c.shrines[i].pos+Float3{0,150.f,0};
        }
      }
    }
  // bookstands: as a chest
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    for(size_t i=0; i<c.bookstands.size(); ++i) {
      Float3 d = c.bookstands[i].pos-feet;
      if(d.y<-80.f || d.y>200.f)
        continue;
      d.y = 0;
      const float dist = d.length();
      if(dist>240.f)
        continue;
      const float ahead = dist>1.f ? dot(d*(1.f/dist),dir) : 1.f;
      if(ahead<0.3f)
        continue;
      const float score = dist*(1.6f-ahead);
      if(score<best) {
        best = score;
        f = Focus{};
        f.valid     = true;
        f.bookstand = true;
        f.cell      = k;
        f.item      = i;
        f.title     = strings.get("FO_Bookstand");   // (a guess of the key)
        if(f.title.empty()) f.title = "Pulpit";
        f.pos       = c.bookstands[i].pos+Float3{0,100.f,0};
        }
      }
    }
  // the people (gCFocus_PS of the game: characters up to 5 m ahead); their name floats over the head
  // (FocusNameBone Head_Head_End). An item right before him still comes first.
  for(size_t i=0; i<npcs.size(); ++i) {
    const auto& n = npcs[i];
    if(n.ch && n.down() && !n.looted && !n.ally) {
      // a fallen enemy: searched like an item lying there
      Float3 d = n.pos-feet;
      if(std::fabs(d.y)>200.f) continue;
      d.y = 0;
      const float dist = d.length();
      // a big body lies long (an orc is 2.5 m from feet to head): reached farther
      const float reach = 230.f+bodyReach(n.e.kind)*1.5f;
      if(dist>reach) continue;
      const float ahead = dist>1.f ? dot(d*(1.f/dist),dir) : 1.f;
      if(dist>90.f+bodyReach(n.e.kind) && ahead<0.2f) continue;
      const float score = dist*(1.6f-ahead);
      if(score<best) {
        best = score;
        f = Focus{};
        f.valid  = true;
        f.corpse = true;
        f.npc    = i;
        f.title  = n.title.empty() ? std::string("Zwłoki") : n.title;
        f.pos    = n.pos;
        }
      continue;
      }
    if(!n.ch || n.title.empty() || n.down() || n.undead)      // (the undead do not talk)
      continue;
    Float3 d = n.pos-feet;
    if(std::fabs(d.y)>200.f)
      continue;
    d.y = 0;
    const float dist = d.length();
    if(dist>500.f || dist<1.f)
      continue;
    const float ahead = dot(d*(1.f/dist),dir);
    if(ahead<0.6f)
      continue;
    const float score = dist*(1.6f-ahead)*1.3f;
    if(score<best) {
      best    = score;
      f       = Focus{};
      f.valid = true;
      f.talk  = true;
      f.npc   = i;
      f.title = n.title;
      f.pos   = n.pos+Float3{0,205.f,0};
      }
    }
  return f;
  }

bool World::openChest(const Focus& f, const std::function<int(const std::string&)>& count,
                      std::vector<std::pair<std::string,int>>& out, std::string& msg, uint64_t& id) {
  out.clear();
  msg.clear();
  auto ci = cells.find(f.cell);
  if(!f.valid || !f.chest || ci==cells.end() || !ci->second.loaded || f.item>=ci->second.chests.size())
    return false;
  const auto& ch = ci->second.chests[f.item];
  const auto& o  = ci->second.locations[ch.loc];
  id = ch.id;
  auto opened = chestLoot.find(ch.id);
  if(opened!=chestLoot.end()) {        // opened before: the lock stays open (Status set to unlocked)
    out = opened->second;
    startChestAnim(ci->second,ch,o);
    return true;
    }
  // the texts of the game: HUD_MissingItem_Interact followed by the name of the thing (the order a guess),
  // HUD_MissingSkill with $(name) replaced by the name of the skill
  auto text = [&](const char* key, const char* polish) { auto t = strings.get(key); return t.empty() ? std::string(polish) : t; };
  auto missing = [&](const std::string& what) {
    std::string t = text("HUD_MissingItem_Interact","Potrzebujesz:");
    while(!t.empty() && t.back()==' ') t.pop_back();
    return t + " " + what;
    };
  auto missingSkill = [&](const char* perk, const char* polish) {
    std::string t = text("HUD_MissingSkill","Brakuje umiejętności: $(name)");
    const std::string name = text(perk,polish);
    const auto at = t.find("$(name)");
    return at==std::string::npos ? t + " " + name : t.replace(at,7,name);
    };
  auto has = [&](const char* name) { return count(name)>0 || count(std::string("It_")+name)>0; };
  bool canOpen = o.lockStatus!=0;
  std::string how = canOpen ? "no lock" : "";
  if(!canOpen && !o.key.empty()) {
    auto k = itemsByGuid.find(o.key);
    if(k!=itemsByGuid.end() && count(k->second.name)>=std::max(1,o.keyAmount)) { canOpen = true; how = "key " + k->second.name; }
    else if(o.lockDifficulty<=0 || o.lockDifficulty>3) {
      msg = missing(text("FO_It_Key","Klucz"));
      }
    }
  if(!canOpen && msg.empty()) {
    if(o.lockDifficulty>3)
      msg = text("HUD_ChestLocked","Zamknięte");          // "Impossible": no lockpick opens it
    else if(count("It_Key_Lockpick")<=0)
      msg = missing(o.key.empty() ? text("FO_It_Key_Lockpick","Wytrych")
                                  : text("FO_It_Key","Klucz") + " / " + text("FO_It_Key_Lockpick","Wytrych"));
    else if(!has("Perk_LockPick_1"))
      msg = missingSkill("FO_It_Perk_LockPick_1","Otwieranie zamków");
    else if(o.lockDifficulty==2 && !has("Perk_LockPick_2"))
      msg = missingSkill("FO_It_Perk_LockPick_2","Otwieranie zamków 2");
    else if(o.lockDifficulty==3 && !has("Perk_LockPick_3"))
      msg = missingSkill("FO_It_Perk_LockPick_3","Otwieranie zamków 3");
    else {
      // the game plays its lockpicking (the lockpick breaks when it fails: PickBroke); here it opens at once
      canOpen = true;
      how = "lockpick";
      }
    }
  if(onLog)
    onLog("chest " + o.mesh + ": lock " + std::to_string(o.lockStatus) + ", difficulty " + std::to_string(o.lockDifficulty) +
          (canOpen ? ", opened (" + how + ")" : ", stays shut: " + msg));
  if(!canOpen)
    return false;
  // its things: its treasure sets (drawn as for a body: MinTransferStacks..MaxTransferStacks of the stacks) and the
  // stacks it holds itself
  uint32_t rng = uint32_t(ch.id ^ (ch.id>>32))|1u;
  auto rnd = [&]() { rng = rng*1664525u+1013904223u; return rng>>8; };
  auto add = [&](const std::string& name, int n) {
    for(auto& e:out) if(e.first==name) { e.second += n; return; }
    out.emplace_back(name,n);
    };
  for(auto& ts:o.treasure) {
    const std::string want = "_" + g3::lowerName(ts) + ".tple";
    for(auto& file:vfs.find(want)) {
      if(!file.ends_with(want)) continue;
      auto set = g3::loadTreasureSet(vfs.read(file));
      auto st = set.stacks;
      size_t take = st.size();
      if(set.maxStacks>0) {
        const int lo = std::max(0,set.minStacks), hi = std::max(lo,set.maxStacks);
        take = std::min(st.size(),size_t(lo+int(rnd()%uint32_t(hi-lo+1))));
        for(size_t k=st.size(); k>1; --k) std::swap(st[k-1],st[rnd()%k]);
        }
      for(size_t k=0; k<take; ++k) {
        auto it = itemsByGuid.find(st[k].first);
        if(it!=itemsByGuid.end()) add(it->second.name,st[k].second);
        }
      break;
      }
    }
  for(auto& [g,n]:o.stacks) {
    auto it = itemsByGuid.find(g);
    if(it!=itemsByGuid.end()) add(it->second.name,n);
    }
  chestLoot[ch.id] = out;
  if(onLog) {
    std::string l;
    for(auto& [name,n]:out) l += " " + std::to_string(n) + " " + name;
    onLog("chest " + o.mesh + " holds:" + (l.empty() ? std::string(" nothing") : l));
    }
  startChestAnim(ci->second,ch,o);
  return true;
  }

void World::stopChestAnim() {
  // its still model back in its place
  auto ci = cells.find(chestAnim.cell);
  if(ci!=cells.end() && chestAnim.inst<ci->second.instances.size() && chestAnim.still) {
    auto& in = ci->second.instances[chestAnim.inst];
    if(chestAnim.ch)
      for(auto& fr:chestAnim.ch->frames)
        if(in.mesh==fr.get()) in.mesh = chestAnim.still;
    }
  device.waitIdle();       // the frames in flight still draw its skinned model
  chestAnim = ChestAnim();
  }

void World::startChestAnim(Cell& c, const Cell::Chest& chest, const g3::PlacedObject& o) {
  // the hero kneels at it (not with the weapon in his hand: a guess, the game puts it away first)
  if(heroAnim) {
    auto& a = *heroAnim;
    (void)a;
    startHeroKneel(0);
    }
  if(chestAnim.phase>=0 || chestAnim.ch)
    stopChestAnim();          // (the frames of the one before: dropped only now, after the frames in flight)
  if(chest.inst>=c.instances.size())
    return;
  // the motions of the lid: those of the item (_I_) in the use of a chest by the hero kneeling (the same for all
  // chests of the game; the _N_ ones are of the one opening it)
  if(!chestMotionsTried) {
    chestMotionsTried = true;
    std::string l;
    for(const char* ph:{"begin","loop","end"}) {
      const std::string prefix = std::string("hero_kneel_none_none_p0_openchest_") + ph + "_i_";
      std::unique_ptr<g3::Motion> m;
      for(auto& f:vfs.find(prefix)) {
        if(!f.starts_with(prefix) || !f.ends_with(".xmot")) continue;
        auto d = vfs.read(f);
        if(d.empty()) continue;
        m = std::make_unique<g3::Motion>(g3::loadMotion(d));
        if(m->tracks.empty()) { m.reset(); continue; }
        if(m->duration<=0) m->duration = 0.05f;
        break;
        }
      l += std::string(" ") + ph + (m ? " " + std::to_string(m->tracks.size()) + " tracks " +
                                        std::to_string(int(m->duration*1000.f)) + " ms" : std::string(" missing"));
      chestMotions.push_back(std::move(m));
      }
    if(onLog) onLog("motions of the chest lid (OpenChest _I_):" + l);
    }
  if(chestMotions.size()<3 || !chestMotions[0] || !chestMotions[1] || !chestMotions[2])
    return;
  // its model skinned: the meshes of its actor on the bones of its own skeleton
  std::string f = g3::lowerName(o.mesh);
  if(f.ends_with(".fxa")) f = f.substr(0,f.size()-4) + ".xact";
  if(!f.ends_with(".xact"))
    return;                // a chest of a still model: no lid to move
  auto data = vfs.read(f);
  if(data.empty())
    return;
  auto ch = std::make_unique<NpcChar>();
  ch->person  = false;
  ch->motions = &chestMotions;
  auto meshes = g3::loadActor(data);
  const auto map = ch->skeleton.addNodes(g3::loadActorNodes(data));
  std::vector<g3::Vertex> vbo;
  std::vector<uint32_t>   ibo;
  std::vector<Part>       parts;
  std::string             log;
  for(auto& m:meshes) {
    if(m.indices.empty())
      continue;
    if(m.influences.size()!=m.vertices.size()) {
      if(onLog) onLog("chest " + f + ": a mesh without bone weights, the lid does not move");
      return;
      }
    for(auto in:m.influences) {
      for(auto& b:in.bone) b = b<map.size() ? map[b] : uint16_t(0);
      ch->influences.push_back(in);
      }
    Part part;
    part.first = uint32_t(ibo.size());
    part.count = uint32_t(m.indices.size());
    const uint32_t base = uint32_t(vbo.size());
    vbo.insert(vbo.end(),m.vertices.begin(),m.vertices.end());
    for(auto i:m.indices) ibo.push_back(base+i);
    part.tex = actorTexture(m,meshes,part.cutoff,log);
    parts.push_back(part);
    }
  if(vbo.empty() || ch->influences.size()!=vbo.size())
    return;
  ch->skeleton.finish();
  ch->bind = vbo;
  size_t matched = 0;
  for(auto& m:chestMotions) {
    ch->bound.push_back(ch->skeleton.bind(*m));
    for(int n:ch->bound.back().node) if(n>=0) ++matched;
    }
  const auto& still = c.instances[chest.inst];
  for(auto& fr:ch->frames) {
    fr = std::make_unique<GpuMesh>();
    fr->parts  = parts;
    fr->center = still.mesh->center;
    fr->radius = still.mesh->radius;
    fr->top    = still.mesh->top;
    fr->vbo    = device.vbo(Tempest::BufferHeap::Upload,vbo);
    fr->ibo    = device.ibo(ibo);
    }
  if(onLog)
    onLog("chest " + f + " opens: " + std::to_string(ch->skeleton.size()) + " bones, " + std::to_string(matched) +
          " tracks of the motions on them" + (log.empty() ? std::string() : "; " + log));
  if(matched==0)
    return;                // the motions move none of its bones: it stays still
  chestAnim.id    = chest.id;
  for(auto& [k,cc]:cells) if(&cc==&c) chestAnim.cell = k;
  chestAnim.inst  = chest.inst;
  chestAnim.still = still.mesh;
  chestAnim.ch    = std::move(ch);
  chestAnim.phase = 0;
  chestAnim.ch->cur = 0;
  chestAnim.ch->t   = 0;
  }

bool World::chestOpened() const {
  return (!heroAnim || heroAnim->kneelKind!=0 || heroAnim->kneel!=1) && (chestAnim.phase<0 || !chestAnim.ch || chestAnim.phase>=1);
  }

void World::updateChest(float dt, uint8_t frame, bool open) {
  // the order of the game: he kneels, then the lid opens (Begin), then the window; the window closed: the lid goes
  // down (End), then he gets up
  auto getUp = [&]() {
    if(heroAnim && heroAnim->kneelKind==0 && (heroAnim->kneel==1 || heroAnim->kneel==2))
      heroAnim->kneel = 3;
    };
  if(chestAnim.phase<0 || !chestAnim.ch) {
    if(!open) getUp();
    return;
    }
  auto& c = *chestAnim.ch;
  auto ci = cells.find(chestAnim.cell);
  if(ci==cells.end() || chestAnim.inst>=ci->second.instances.size()) { chestAnim = ChestAnim(); return; }
  auto& in = ci->second.instances[chestAnim.inst];
  // the window closed: the lid goes down (End); after it the still model again
  if(!open && chestAnim.phase<2) { chestAnim.phase = 2; c.cur = 2; c.t = 0; }
  // the lid waits while he is still going down on his knees
  const bool kneeling = heroAnim && heroAnim->kneelKind==0 && heroAnim->kneel==1;
  if(!(chestAnim.phase==0 && kneeling)) c.t += dt;
  const float dur = (*c.motions)[size_t(c.cur)]->duration;
  if(chestAnim.phase==0 && c.t>=dur) { chestAnim.phase = 1; c.cur = 1; c.t = 0; }
  else if(chestAnim.phase==1)        c.t = std::fmod(c.t,std::max(dur,0.05f));
  else if(chestAnim.phase==2 && c.t>=dur) {
    getUp();
    in.mesh = chestAnim.still;
    chestAnim.phase = -1;          // its frames are dropped with the next chest (still drawn in flight now)
    return;
    }
  c.skeleton.pose(c.bound[size_t(c.cur)],std::min(c.t,(*c.motions)[size_t(c.cur)]->duration),nullptr,0,0,c.mats);
  g3::skin(c.bind,c.influences,c.mats,c.out);
  auto& f = c.frames[frame%c.frames.size()];
  if(f) {
    f->vbo.update(c.out);
    in.mesh = f.get();
    }
  }

void World::takeChestLoot(uint64_t id, std::vector<std::pair<std::string,int>> left) {
  chestLoot[id] = std::move(left);
  }

bool World::takeItem(const Focus& f, g3::ItemTemplate& out) {
  if(!f.valid || f.talk || f.corpse || f.chest || f.bookstand || f.shrine)
    return false;
  auto ci = cells.find(f.cell);
  if(ci==cells.end() || !ci->second.loaded || f.item>=ci->second.items.size())
    return false;
  auto& c  = ci->second;
  auto  it = c.items[f.item];
  out = *it.tmpl;
  taken.insert(it.id);
  if(it.instance<c.instances.size())
    c.instances.erase(c.instances.begin()+std::ptrdiff_t(it.instance));
  c.items.erase(c.items.begin()+std::ptrdiff_t(f.item));
  for(auto& o:c.items)
    if(o.instance>it.instance)
      --o.instance;
  for(auto& o:c.chests)
    if(o.inst!=SIZE_MAX && o.inst>it.instance)
      --o.inst;
  if(chestAnim.phase>=0 && chestAnim.cell==f.cell && chestAnim.inst!=SIZE_MAX && chestAnim.inst>it.instance)
    --chestAnim.inst;
  collisionDirty = true;
  return true;
  }

void World::drawThumbnail(Encoder<CommandBuffer>& enc, const RenderPipeline& pso, const std::string& meshName,
                          float aspect) {
  const GpuMesh* gm = mesh(meshName);
  if(gm==nullptr || gm->radius<=0)
    return;
  // from the front, a little from above and turned: the whole bounding sphere in view
  const float  r    = gm->radius;
  const Float3 dir  = normalize(Float3{0.55f,-0.45f,0.7f});
  const float  fov  = 0.5f;
  const float  dist = r/std::sin(fov*0.5f)*1.02f;
  const Float3 eye  = gm->center - dir*dist;
  Mat4 view = Mat4::lookTo(eye,dir,Float3{0,1,0});
  Mat4 proj = Mat4::perspective(fov,aspect,std::max(1.f,dist-r*1.5f),dist+r*1.5f);
  Mat4 model;
  Mat4 mvp  = model*view*proj;
  struct { float mvp[16]; float model[16]; } push = {};
  std::memcpy(push.mvp,mvp.m,64);
  std::memcpy(push.model,model.m,64);
  enc.setPipeline(pso);
  for(auto& part:gm->parts) {
    if(part.water || part.tex==nullptr || part.count==0)
      continue;
    enc.setBinding(0,*part.tex);
    enc.setPushData(push);
    enc.draw(gm->vbo,gm->ibo,part.first,part.count);
    }
  }

void World::setTakenItems(const std::unordered_set<uint64_t>& t) {
  taken = t;
  // every loaded cell again, so that items come back or go away as the save has them
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    st.objects -= c.instances.size();
    if(chestAnim.phase>=0 && chestAnim.cell==k) stopChestAnim();
    c.instances.clear();
    c.fires.clear();
    c.items.clear();
    c.chests.clear();      // registered again with the cell (else each reload added them once more)
    c.loaded = false;
    --st.cells;
    }
  collisionDirty = true;
  col.valid      = false;
  }

const g3::ItemTemplate* World::itemByName(const std::string& name) const {
  const std::string n = g3::lowerName(name);
  for(auto& [k,it]:itemsByMesh)
    if(g3::lowerName(it.name)==n)
      return &it;
  for(auto& [k,it]:itemsByGuid)       // templates sharing a model with another one (gold, plants, meat...)
    if(g3::lowerName(it.name)==n)
      return &it;
  return nullptr;
  }

std::vector<std::pair<std::string,int>> World::lootNpc(size_t i) {
  std::vector<std::pair<std::string,int>> out;
  if(i>=npcs.size() || npcs[i].looted)
    return out;
  auto& n = npcs[i];
  if(n.lootMade)
    return n.loot;
  n.lootMade = true;
  // its template (the treasure sets) is read when it is armed; a body of a loaded game never was (it lay dead from
  // the start): without it an orc had only its trophies, of which only meat is taken - empty
  if(!n.armed) { armNpc(n); n.weapon = nullptr; }
  if(n.treasure.empty() && !n.e.kind.empty()) {
    // no template found for it (beasts of the whole world have names of their own): the trophies of its kind
    std::string k = n.e.kind;
    k[0] = char(std::toupper(uint8_t(k[0])));
    n.treasure.push_back("TS_Trophy_" + k);
    }
  // drawn from where it stood at first (not where it fell: the same body carried other things after loading)
  uint32_t rng = uint32_t(std::lround(std::fabs(n.start.x*3.f+n.start.z*7.f)))|1u;
  auto rnd = [&]() { rng = rng*1664525u+1013904223u; return rng>>8; };
  for(auto& ts:n.treasure) {
    // the goods of a trader and what is picked from its pockets are not on its body
    const std::string lts = g3::lowerName(ts);
    if(lts.rfind("ts_trader",0)==0 || lts.rfind("ts_refresh",0)==0 || lts.rfind("ts_pickpocket",0)==0) continue;
    const std::string want = "_" + g3::lowerName(ts) + ".tple";
    for(auto& f:vfs.find(want)) {
      if(!f.ends_with(want)) continue;
      auto set = g3::loadTreasureSet(vfs.read(f));
      std::vector<std::pair<std::string,int>> st = set.stacks;
      const bool trophy = g3::lowerName(ts).find("trophy")!=std::string::npos;
      size_t take = st.size();
      if(set.maxStacks>0) {
        const int lo = std::max(0,set.minStacks), hi = std::max(lo,set.maxStacks);
        take = std::min(st.size(),size_t(lo+int(rnd()%uint32_t(hi-lo+1))));
        for(size_t k=st.size(); k>1; --k) std::swap(st[k-1],st[rnd()%k]);
        }
      for(size_t k=0; k<take; ++k) {
        auto it = itemsByGuid.find(st[k].first);
        if(it==itemsByGuid.end()) continue;
        if(trophy && g3::lowerName(it->second.name).find("meat")==std::string::npos) continue;
        out.emplace_back(it->second.name,st[k].second);
        }
      break;
      }
    }
  // what it carries itself (the map of the world on the leader of the orcs of Ardea...): added, the same thing once
  for(auto& [g,amount]:n.e.inventory) {
    auto it = itemsByGuid.find(g);
    if(it==itemsByGuid.end()) continue;
    const auto& t = it->second;
    if(t.mesh.empty() && g3::lowerName(t.name)!="it_gold") continue;
    bool have = false;
    for(auto& o:out) if(g3::lowerName(o.first)==g3::lowerName(t.name)) { o.second = std::max(o.second,amount); have = true; }
    if(!have) out.emplace_back(t.name,amount);
    }
  n.loot = out;
  if(onLog) {
    std::string t;
    for(auto& x:n.treasure) t += " " + x;
    onLog("searched " + n.e.name + " (" + n.e.kind + "," + t + "): " + std::to_string(out.size()) + " stacks");
    }
  return out;
  }

std::vector<std::pair<std::string,int>>& World::tradeGoods(size_t i) {
  static std::vector<std::pair<std::string,int>> none;
  if(i>=npcs.size()) { none.clear(); return none; }
  auto& n = npcs[i];
  if(n.goodsMade)
    return n.goods;
  n.goodsMade = true;
  if(!n.armed)
    armNpc(n);                     // reads its template: the treasure sets
  for(auto& ts:n.treasure) {
    const std::string lts = g3::lowerName(ts);
    if(lts.rfind("ts_trader",0)!=0 && lts.rfind("ts_refresh",0)!=0) continue;
    const std::string want = "_" + lts + ".tple";
    for(auto& f:vfs.find(want)) {
      if(!f.ends_with(want)) continue;
      auto set = g3::loadTreasureSet(vfs.read(f));
      // a part of the set, as the game draws it (Min/MaxTransferStacks: 4..6 of 18 kinds), the same each time
      auto st = set.stacks;
      if(set.maxStacks>0) {
        uint32_t rng = uint32_t(std::lround(std::fabs(n.pos.x*5.f+n.pos.z*11.f)))|1u;
        auto rnd = [&]() { rng = rng*1664525u+1013904223u; return rng>>8; };
        const int lo = std::max(0,set.minStacks), hi = std::max(lo,set.maxStacks);
        for(size_t k=st.size(); k>1; --k) std::swap(st[k-1],st[rnd()%k]);
        st.resize(std::min(st.size(),size_t(lo+int(rnd()%uint32_t(hi-lo+1)))));
        }
      for(auto& [g,amount]:st) {
        auto it = itemsByGuid.find(g);
        if(it==itemsByGuid.end()) continue;
        bool have = false;
        for(auto& o:n.goods) if(o.first==it->second.name) { o.second += std::max(1,amount); have = true; }
        if(!have) n.goods.emplace_back(it->second.name,std::max(1,amount));
        }
      break;
      }
    }
  if(onLog) {
    std::string t;
    for(auto& x:n.treasure) t += " " + x;
    onLog("goods of " + n.e.name + " (" + t + "): " + std::to_string(n.goods.size()) + " kinds");
    }
  return n.goods;
  }

void World::takeLoot(size_t i) {
  if(i>=npcs.size()) return;
  npcs[i].loot.clear();
  npcs[i].looted = true;
  npcs[i].weapon = nullptr;           // taken with the rest
  }

const g3::ItemTemplate* World::findItem(std::initializer_list<const char*> words, bool weapon) const {
  const g3::ItemTemplate* best = nullptr;
  auto scan = [&](const g3::ItemTemplate& t) {
    if(t.mesh.empty() || (weapon && t.damage<=0)) return;
    const std::string n = g3::lowerName(t.name);
    for(auto w:words) if(n.find(w)==std::string::npos) return;
    if(best==nullptr || t.damage>best->damage || (t.damage==best->damage && t.gold>best->gold)) best = &t;
    };
  for(auto& [k,t]:itemsByGuid) scan(t);
  for(auto& [k,t]:itemsByMesh) scan(t);
  return best;
  }

bool World::heroAttack() {
  if(!combatOn) return false;     // (fighting switched off: a new sword fight is being made)
  if(!heroAnim || heroAnim->stance!=1 || heroAnim->atkHit[0]<0 || heroAnim->drawing!=0 || heroAnim->taking!=0)
    return false;
  auto& a = *heroAnim;
  a.parrying = false;
  if(a.attack==0) { a.attack = 1; a.combo = 0; a.queued = false; a.bouncing = false; a.bounceT = 0; }
  else            a.queued = true;     // the next blow follows this one
  return true;
  }

void World::heroParry(bool held) {
  if(heroAnim)
    heroAnim->parryHeld = held && heroAnim->stance==1;
  }

void World::setHeroWeapon(const std::string& meshName, const float* from, const float* to) {
  heroWeapon = meshName.empty() ? nullptr : mesh(meshName);
  bladeKnown = from!=nullptr && to!=nullptr;
  if(bladeKnown) { bladeFrom = {from[0],from[1],from[2]}; bladeTo = {to[0],to[1],to[2]}; }
  if(heroWeapon==nullptr && heroAnim) {
    // no weapon: back to the unarmed motions at once
    useSet(*heroAnim,0);
    heroAnim->inHand  = false;
    heroAnim->drawing = 0;
    heroAnim->drawPhase = 0;
    heroAnim->attack  = 0;
    heroAnim->parrying = heroAnim->parryHeld = false;
    }
  }

bool World::heroToggleWeapon() {
  if(heroWeapon==nullptr || !heroAnim || heroAnim->drawBegin<0 || heroAnim->drawEnd<0 || heroAnim->backSlot<0 ||
     heroAnim->taking!=0 || heroAnim->drawing!=0)
    return false;
  heroAnim->attack   = 0;
  heroAnim->parrying = false;
  heroAnim->drawing   = heroAnim->stance==1 ? 2 : 1;
  heroAnim->drawPhase = 0;
  return true;
  }

void World::setHeroShield(const std::string& meshName) {
  heroShield = meshName.empty() ? nullptr : mesh(meshName);
  if(heroAnim) heroAnim->shieldWorn = heroShield!=nullptr;
  if(onLog && !meshName.empty())
    onLog("hero shield " + meshName + (heroShield ? "" : ": model missing"));
  }

bool World::heroShieldInstance(Instance& out) const {
  if(heroShield==nullptr || !heroVisible || !heroAnim || !heroAnim->shieldBackOk)
    return false;
  out.mesh   = heroShield;
  out.model  = heroAnim->shieldLocal*heroModel;
  out.center = out.model.transformPoint(heroShield->center);
  out.radius = heroShield->radius;
  return true;
  }

bool World::heroWeaponInstance(Instance& out) const {
  if(heroWeapon==nullptr || !heroVisible || !heroAnim)
    return false;
  out.mesh   = heroWeapon;
  out.model  = heroAnim->weaponLocal*heroModel;
  out.center = out.model.transformPoint(heroWeapon->center);
  out.radius = heroWeapon->radius;
  return true;
  }

// The picture of a part of an actor: under its own name, by its material (.xshmat), by a name beginning like it
const Tempest::Texture2d* World::actorTexture(const g3::ActorMesh& m, const std::vector<g3::ActorMesh>& all,
                                              float& cutoff, std::string& log) {
  cutoff = 0;
  const Tempest::Texture2d* tex = textureIfAny(m.texture);   // a first guess: its material and its prefix below
  if(!m.material.empty()) {
    bool eyes = false;
    for(auto& o:all)
      if(&o!=&m && !o.material.empty() && isEyeMaterial(o.material))
        eyes = true;
    auto md = vfs.read(g3::lowerName(m.material)+".xshmat");
    if(eyes && !isEyeMaterial(m.material) && !md.empty()) {
      const float c = g3::loadMaterial(md).alphaCutoff;
      cutoff = c>0 ? 2.f+c : 0.f;    // the eye openings of the face: own mode of cutting (mesh.frag)
      }
    }
  // hair and lashes inside a head (Gorn, Diego, ...): strands on cards, cut out by the alpha of the picture
  {
    const auto ln = g3::lowerName(m.material) + " " + g3::lowerName(m.texture);
    if(ln.find("hair")!=std::string::npos || ln.find("beard")!=std::string::npos ||
       ln.find("eyelash")!=std::string::npos)
      cutoff = 1.5f;     // 1 + the threshold: strands (mesh.frag)
  }
  if(tex==&white)
    for(std::string mn:{g3::lowerName(m.material)+".xshmat",g3::lowerName(m.texture)+"_a.xshmat",
                        g3::lowerName(m.texture)+"_b.xshmat",g3::lowerName(m.texture)+".xshmat"}) {
      auto md = vfs.read(mn);
      if(md.empty())
        continue;
      auto info = g3::loadMaterial(md);
      if(!info.diffuse.empty() && texture(info.diffuse)!=&white) { tex = texture(info.diffuse); break; }
      }
  if(tex==&white) {
    auto key = g3::lowerName(m.texture);
    for(auto& c:vfs.find(key.substr(0,std::min<size_t>(key.size(),24))))
      if(c.ends_with(".ximg")) { tex = texture(c.substr(0,c.size()-5)); break; }
    if(tex==&white)
      log += "texture " + m.texture + " not found; ";
    }
  return tex;
  }

void World::loadNpcs() {
  // the people: every *_npc_*.lrentdat of the locations
  // the people: every *_npc_*.lrentdat of the locations, and the dynamic entities of the whole world (sysdyn:
  // the people of the story, e.g. those of the beginning in Ardea)
  std::vector<std::string> files;
  for(auto& f:vfs.find("_npc_"))
    if(f.ends_with(".lrentdat")) files.push_back(f);
  for(auto& f:vfs.find("sysdyn_"))
    if(f.ends_with(".lrentdat")) files.push_back(f);
  // the files of creatures of the locations (orc camps, story monsters, birds); not the objects, lights, maps
  for(auto& f:vfs.find(".lrentdat")) {
    if(f.starts_with("{") || f.starts_with("sysdyn_") || f.find("_npc_")!=std::string::npos)
      continue;
    bool skip = false;
    for(const char* w:{"dynamic_objects","_lights_","_vfx","levelmesh","_border_","_map","maps","firemagecups","chronicles"})
      if(f.find(w)!=std::string::npos) skip = true;
    if(!skip) files.push_back(f);
    }
  size_t fromSys = 0, hidden = 0, creatures = 0, noBody = 0;
  std::map<std::string,int> offSectors, gothaBodies;
  size_t undeadN = 0, corpsesN = 0;
  std::map<std::string,size_t> notPeople;     // entities read as people by their strings, but effects or objects
  std::map<std::string,int> noBodyWords;
  std::string noBodyNames;
  std::map<std::string,int> kinds;
  for(auto& f:files) {
    const bool sys = f.starts_with("sysdyn_");
    // the sector of the file: G3_Myrtana_01_Ardea_NPC_02.lrentdat belongs to G3_Myrtana_01_Ardea_NPC_02.sec
    const std::string sector = sys ? std::string() : f.substr(0,f.size()-9);
    const bool on = sector.empty() || sectorOn(sector);
    for(auto& e:g3::loadNpcEntities(vfs.read(f),!sys)) {
      // the hero himself: where the world has him at the beginning of the game (not a person of the world)
      if(g3::lowerName(e.name)=="pc_hero") {
        if(onLog) onLog("hero entity PC_Hero in " + f + " at " + std::to_string(int(e.m[12])) + "," + std::to_string(int(e.m[13])) + "," +
                        std::to_string(int(e.m[14])));
        if(!heroStartFound && e.m[13]>-30000.f && e.m[13]<60000.f && std::fabs(e.m[12])<400000.f && std::fabs(e.m[14])<400000.f) {
          heroStartFound = true;
          heroStart      = Float3{e.m[12],e.m[13],e.m[14]};
          heroStartYaw   = std::atan2(e.m[8],e.m[10]);
          }
        continue;
        }
      // items of the world (It_GoldRing in SysDyn) are no people: read as one, strings of its neighbours gave it a
      // body and a head (a man standing in Gotha)
      // (nor are the effects and objects: VFX_Env_Fire_Vangard_01, VFX_Env_Smoke_Torch_01, G3_Object_Interact_Animated_BBQ_01
      // got the body of a mummy and the head of a man from their neighbours - mummies standing in the fires of Vengard)
      {
        const std::string ln = g3::lowerName(e.name);
        if(ln.starts_with("it_") || ln.starts_with("vfx_") || ln.starts_with("sfx_") || ln.starts_with("g3_")) {
          ++notPeople[ln.substr(0,ln.find('_'))];
          continue;
          }
      }
      // kept out of the world (templates, the dead of other chapters): far below or outside
      if(e.m[13]<-30000.f || e.m[13]>60000.f || std::fabs(e.m[12])>400000.f || std::fabs(e.m[14])>400000.f)
        continue;
      if(sys) ++fromSys;
      Npc n;
      n.e     = e;
      n.model = Mat4::fromRaw(e.m);
      n.scale = std::max(0.01f,n.model.maxScale());
      n.yaw   = std::atan2(e.m[8],e.m[10]);   // the z axis of the person (its front)
      n.yawTarget = n.yaw;
      n.pos   = Float3{e.m[12],e.m[13],e.m[14]};
      n.title = strings.get("FO_"+e.name);
      n.sector = sector;
      n.home   = n.pos;
      n.start  = n.pos;
      n.task   = e.task;     // CurrentTask of the world file (until its routine gives another)
      {
        const auto a = sector.find("_01_"), b = sector.find("_npc");
        if(a!=std::string::npos && b!=std::string::npos && b>a+4) {
          n.town = sector.substr(a+4,b-a-4);
          auto& cc = cityCentres[n.town];
          cc.first = cc.first+n.pos; ++cc.second;
          }
      }
      n.homeYaw = n.yaw;
      n.off   = !on;
      // a creature that keeps its files in its template (Deer: NPC/_Monster/Deer.lrtpl), not in the entity: read
      // as a person it got strings that matched by chance (a woman with the head of Lee). Its kind from its name,
      // where the game has the body of that kind (G3_Deer_Body_01.xact)
      if(e.kind.empty()) {
        // the first word of the name (Deer_04); with no body of a person also the other words (the undead of a
        // place: <Place>_Zombie_02 - a guess of how they are named, the log lists those still without a body)
        std::vector<std::string> words;
        for(size_t a=0; a<=e.name.size();) {
          const size_t b = std::min(e.name.find('_',a),e.name.size());
          if(b>a) words.push_back(e.name.substr(a,b-a));
          a = b+1;
          if(!e.body.empty()) break;
          }
        for(auto& w:words) {
          const std::string tok = g3::lowerName(w);
          if(tok.empty() || tok=="pc" || tok=="hero" || std::isdigit(uint8_t(tok[0])) || !vfs.exists("g3_"+tok+"_body_01.xact"))
            continue;
          for(auto* x : {&e,&n.e}) {
            x->kind = tok;
            x->body = "G3_" + w + "_Body_01.fxa";
            x->head.clear(); x->headAnim.clear(); x->hair.clear(); x->beard.clear(); x->headVariant.clear(); x->motion.clear();
            }
          if(onLog && kindByName.insert(tok).second)
            onLog("creature by its name: " + e.name + " -> " + tok + " (G3_" + w + "_Body_01)");
          break;
          }
        }
      if(e.kind.empty() && e.body.empty()) {
        // neither a person nor a creature (the log names them, by the first word of the name)
        ++noBody;
        const std::string w = g3::lowerName(e.name.substr(0,e.name.find('_')));
        if(++noBodyWords[w]==1 && noBodyNames.size()<1500) noBodyNames += " " + e.name + (n.off ? "(off)" : "");
        }
      if(!e.kind.empty()) { ++creatures; ++kinds[e.kind]; }
      // the friends of the hero at the beginning: they fight the enemies with him
      if(e.kind.empty()) {
        const std::string ln = g3::lowerName(e.name);
        n.ally = ln=="gorn" || ln=="diego" || ln=="milten" || ln=="lester";
        // the people of Ardea (the smith Hamlar, the slaves...) defend their village against the raid too: the
        // original does it in its code (Script_Game.dll), here they are allies until the raiders are dead
        n.defender = ln=="hamlar";      // the smith of Ardea fights the raid too, whatever his template or sector
        if(!n.ally && (sector.find("ardea")!=std::string::npos || n.defender)) { n.militia = true; n.ally = true; }
        // the undead on the human skeleton (zombies, skeletons, mummies, undead priests of Gotha and the tombs):
        // enemies of everyone (Script_Game.dll IsUndead; their templates have no party of the hero)
        // (not the dead put there: Gotha_Patrol_Down in a mummy's body, the hanged Gotha_Hang - by the name, a guess)
        const std::string lb = g3::lowerName(e.body);
        const bool corpse = ln.find("_down")!=std::string::npos || ln.find("hang")!=std::string::npos;
        const bool mummy  = lb.find("_body_mummy")!=std::string::npos;
        const bool whole  = lb.find("_body_slavezombie")!=std::string::npos || lb.find("_body_skeleton")!=std::string::npos;
        // their heads: the game has one head of the undead, G3_Head_Hero_AncientMummy_01 (that of the mummies); the
        // bodies of the zombies and skeletons have their skull in them (no head of theirs among the files). A head
        // read with them came from the strings of a neighbour (a mummy with the head of a man, a zombie with that of
        // a mummy): the mummy gets its own, the others none (from the names of the files, a guess)
        if(whole || mummy) {
          std::string h;
          if(mummy && vfs.exists("g3_head_hero_ancientmummy_01.xact")) h = "G3_Head_Hero_AncientMummy_01.fxa";
          if(onLog && g3::lowerName(n.e.head)!=g3::lowerName(h))
            onLog("undead " + e.name + " (" + e.body + "): head " + (n.e.head.empty() ? std::string("none") : n.e.head) +
                  " -> " + (h.empty() ? std::string("none") : h));
          n.e.head = h; n.e.headAnim.clear(); n.e.hair.clear(); n.e.beard.clear(); n.e.headVariant.clear();
          }
        if(!corpse && (whole || mummy || lb.find("_body_undeadpriest")!=std::string::npos)) {
          n.ally = n.militia = false;
          n.hostile = true;
          n.undead = true;
          ++undeadN;
          }
        // the dead put in the world (Gotha_Patrol_Down, the hanged Gotha_Hang without their gallows, whose model
        // is not read yet): lying dead from the start, not standing about (by the name, a guess)
        if(corpse && sys) {
          n.ally = n.militia = false;
          n.hostile = true;       // (an enemy lying: it does not get up again)
          n.hp = 0; n.hpMax = 1;
          n.fight = 6;
          ++corpsesN;
          }
        }
      // enemies: the creatures, but of the orcs only the raiders of Ardea at the beginning (the others are at peace)
      if(!e.kind.empty()) {
        const std::string ln = g3::lowerName(e.name);
        // (the raiders of Ardea held back for now: orcsHostile, until the beginning of the story is played out)
        // peaceful animals never attack (birds, sheep, deer, rabbits, chickens, meatbugs...)
        bool peaceful = false;
        for(const char* w:{"bird","gull","seagull","chicken","hen","sheep","rabbit","hare","deer","pig","cow","meatbug",
                           "ostrich","fish","crow","eagle","butterfly","turtle","whale"})
          if(e.kind.find(w)!=std::string::npos) peaceful = true;
        n.hostile = !peaceful &&
                    (e.kind!="orc" || (orcsHostile && (ln.find("gamestartraider")!=std::string::npos || ln.find("orkboss")!=std::string::npos)));
        }
      if(n.off) { ++hidden; ++offSectors[sector]; }
      // the people of Gotha (the undead: mummies have the human body G3_Hero_Body_Mummy): who is read, with what
      if(sector.find("gotha")!=std::string::npos || g3::lowerName(sector).find("gotha")!=std::string::npos) {
        auto& g = gothaBodies[(n.off ? "off " : "") + (e.kind.empty() ? e.body : e.kind)];
        ++g;
        }
      npcs.push_back(std::move(n));
      }
    }
  // the towns held by the orcs: each a battle of its orcs (Ardea has its raid, played on its own)
  {
    std::map<std::string,int> byTown;
    for(size_t i=0; i<npcs.size(); ++i) {
      auto& n = npcs[i];
      if(n.e.kind!="orc" || n.town.empty() || n.town=="ardea" || n.hostile)
        continue;
      auto it = byTown.find(n.town);
      if(it==byTown.end()) { it = byTown.emplace(n.town,int(battles.size())).first; battles.push_back({n.town,{},0}); }
      n.battle = it->second;
      battles[size_t(it->second)].orcs.push_back(i);
      }
    if(onLog && !battles.empty()) {
      std::string l = "towns held by orcs:";
      for(auto& b:battles) l += " " + b.town + " " + std::to_string(b.orcs.size());
      onLog(l);
      }
  }
  // their motions (the hero's skeleton is theirs too): standing, the idle ones
  auto add = [&](const std::string& f) {
    auto data = vfs.read(f);
    if(data.empty()) return;
    auto m = std::make_unique<g3::Motion>(g3::loadMotion(data));
    m->move = g3::motionMoveOf(f);
    m->side = g3::motionSideOf(f);
    if(m->tracks.empty()) return;
    if(m->duration<=0) m->duration = 0.05f;
    npcMotions.push_back(std::move(m));
    };
  add("hero_stand_none_none_p0_move_stand_n_fwd_00_%_00_p0_0.xmot");
  for(auto& f:vfs.find("hero_stand_none_none_p0_ambient_ambient_n_fwd_"))
    if(f.ends_with(".xmot")) add(f);
  npcIdleEnd = npcMotions.size();
  // the gestures of talks (hands moving while speaking): the standing motions named for talking
  std::string gest;
  // (all motions of people, not only those standing unarmed: none of these had the gestures of talks)
  for(auto& f:vfs.find("hero_stand_none_none_p0_say_")) {
    if(!f.ends_with(".xmot") || f.find("lipsync")!=std::string::npos || f.find("_none_none_")==std::string::npos)
      continue;
    // the gestures of talking are the Say motions (Say_Ambient, _Angry, _Approve, _Beg, _Nervous, _Point, _Preach,
    // _Proud, _Sad, _Thoughtful, _Threaten); standing unarmed
    if(f.find("_say_")==std::string::npos || f.find("hero_stand_none_none_p0_")!=0)
      continue;
    const size_t before = npcMotions.size();
    add(f);
    if(npcMotions.size()>before) {
      // its kind: the word after _say_ (ambient, angry, approve, beg, nervous, point, preach, proud, sad...)
      const size_t a = f.find("_say_")+5, b = f.find('_',a);
      npcGestureKind.push_back(f.substr(a,b-a));
      if(gest.size()<600) gest += " " + f;
      }
    }
  npcGestureEnd = npcMotions.size();
  // the motions of the day: walking to a place, sitting on a bench or the ground, sleeping
  auto day = [&](const std::string& pre) {
    for(auto& f:vfs.find(pre))
      if(f.starts_with(pre) && f.ends_with(".xmot")) {
        const size_t before = npcMotions.size();
        add(f);
        return npcMotions.size()>before ? int(before) : -1;
        }
    return -1;
    };
  npcWalk        = day("hero_stand_none_none_p0_move_walk_n_fwd_");
  npcRun         = day("hero_stand_none_none_p0_move_run_n_fwd_");
  npcSitBench    = day("hero_sitbench_none_none_p0_ambient_loop_n_fwd_");
  npcSitGround   = day("hero_sitground_none_none_p0_ambient_loop_n_fwd_");
  npcSleepBed    = day("hero_sleepbed_none_none_p0_ambient_loop_n_right_");
  npcSleepGround = day("hero_sleepground_none_none_p0_ambient_loop_n_fwd_");
  // the motions of the states at their points (ZS_Smith_Anvil, ZS_Digger_PickOre, ZS_HangAround_Stool ...): per
  // action word the looped one of a man (hero_*), unarmed and facing forward where there are several (which file
  // the game's interaction takes is not read: the loop of the action is our choice)
  {
    static const char* acts[] = {"anvil","forge","grindstone","coolweapon","cauldron","barbecue","fry","alchemy",
                                 "bookstand","fieldwork","rakefield","digground","pickore","pickground","sawlog",
                                 "repair","lumberjack","cleanfloor","fan","dance","waterpipe","drinkwaterbarrel",
                                 "pee","stoneplate","orcdrum","orcdance","listen","handsonhips","armscrossed","think",
                                 "lute","openchest","sitstool","sitthrone","kneel"};
    std::string got, miss;
    for(const char* a:acts) {
      const std::string w = std::string("_")+a+"_";
      std::string best;
      int bestScore = -100;
      for(auto& f:vfs.find(w)) {
        if(!f.starts_with("hero_") || !f.ends_with(".xmot") || f.find("lipsync")!=std::string::npos) continue;
        int sc = 0;
        if(f.find("_loop")!=std::string::npos)      sc += 4;
        if(f.find("_none_none_")!=std::string::npos) sc += 2;
        if(f.find("_n_fwd_")!=std::string::npos)     sc += 1;
        if(f.find("_begin")!=std::string::npos || f.find("_end_")!=std::string::npos) sc -= 5;
        if(sc>bestScore || (sc==bestScore && f<best)) { bestScore = sc; best = f; }
        }
      const int k = best.empty() ? -1 : day(best);
      if(k>=0) { npcTaskMotion[a] = k; got += std::string(" ") + a + "=" + best; }
      else     miss += std::string(" ") + a;
      }
    if(onLog)
      onLog("task motions: " + std::to_string(npcTaskMotion.size()) + got + (miss.empty() ? "" : "; missing:" + miss));
  }
  // fighting (the allies of the hero): with a one-handed weapon as the hero, knocked down and getting up
  personFight.stand2 = day("hero_stand_none_1h_p0_move_stand_n_fwd_");
  personFight.run    = day("hero_stand_none_1h_p0_move_run_n_fwd_");
  personFight.run2   = personFight.run;
  personFight.raise  = day("hero_stand_none_1h_p0_attack_raise_n_fwd_");
  personFight.hit    = day("hero_stand_none_1h_p0_attack_hit_n_fwd_");
  personFight.raise2 = personFight.raise;
  personFight.hit2   = personFight.hit;
  personFight.stumble[0] = day("hero_stand_none_1h_p0_stumblel_hit_n_fwd_");
  personFight.stumble[1] = day("hero_stand_none_1h_p0_stumbler_hit_n_fwd_");
  personFight.quick      = day("hero_stand_none_1h_p0_quickstumble_hit_n_fwd_");
  personFight.paradeStumble = day("hero_parade_none_1h_p0_paradestumblel_hit_n_fwd_");
  // from behind (reeling forward) and knocked to sitting (strength 4 and more), up again
  personFight.stumbleBack[0] = day("hero_stand_none_1h_p0_stumblel_hit_n_back_");
  personFight.stumbleBack[1] = day("hero_stand_none_1h_p0_stumbler_hit_n_back_");
  for(int down=1; down>=0; --down) {
    int found = -1;
    for(const char* w:{"_1h_","_none_"}) {
      for(auto& f:vfs.find("sitknockdown"))
        if(f.ends_with(".xmot") && f.find(w)!=std::string::npos &&
           (down ? f.starts_with("hero_stand_") : (f.starts_with("hero_sitknockdown_") && f.find("_stand_")!=std::string::npos))) {
          found = day(f.substr(0,f.size()-5)); break;
          }
      if(found>=0) break;
      }
    (down ? personFight.sitDown : personFight.sitUp) = found;
    }
  // down from the stance with the weapon (Hero_Stand_None_1H_P0_LieKnockDown_Begin), lying with it, up again;
  // the unarmed ones of the game only where those are missing
  // All of one weapon and one side, as with the hero: the fall (Stand_None_<w>_P0_LieKnockDown_Begin), then lying,
  // getting up, the dying on the ground (LieKnockDown_None_<w>_P0_Ambient_Loop / Stand_Begin / Die_Begin) - they go
  // on one into the other only within the same <w> and side. Before, the fall itself stood for the dying: a man
  // killed fell and lay, without the dying on the ground.
  for(int b=0; b<2; ++b) {
    const std::string side = b==0 ? "_n_fwd_" : "_n_back_";
    for(const char* w : {"1h","none"}) {
      const int k = day(std::string("hero_stand_none_")+w+"_p0_lieknockdown_begin"+side);
      if(k<0) continue;
      const std::string ly = std::string("hero_lieknockdown_none_")+w+"_p0_";
      (b==0 ? personFight.fall  : personFight.fallB)  = k;
      (b==0 ? personFight.dead  : personFight.deadB)  = day(ly+"ambient_loop"+side);
      (b==0 ? personFight.getUp : personFight.getUpB) = day(ly+"stand_begin"+side);
      (b==0 ? personFight.die   : personFight.dieB)   = day(ly+"die_begin"+side);
      break;
      }
    }
  // the power attack and the quick attack of a man with a one-handed weapon (SelectCombatMove: 2, 3)
  personFight.powerRaise = day("hero_stand_none_1h_p0_powerattack_raise_n_fwd_");
  personFight.powerHit   = day("hero_stand_none_1h_p0_powerattack_hit_n_fwd_");
  personFight.quickRaise  = day("hero_stand_none_1h_p0_quickattackr_raise_n_fwd_");     // (none in the game: the blow at once)
  personFight.quickHit    = day("hero_stand_none_1h_p0_quickattackr_hit_n_fwd_");
  personFight.quickRaiseL = day("hero_stand_none_1h_p0_quickattackl_raise_n_fwd_");
  personFight.quickHitL   = day("hero_stand_none_1h_p0_quickattackl_hit_n_fwd_");
  // each blow ends with its recovery (_Recover_ for _Hit_), as in the game
  int peopleRecovers = 0;
  {
    const std::pair<const char*,int> blows[] = {{"attack",personFight.hit},{"powerattack",personFight.powerHit},
                                                {"quickattackr",personFight.quickHit},{"quickattackl",personFight.quickHitL}};
    for(auto& [b,h] : blows) {
      const int r = h>=0 ? day(std::string("hero_stand_none_1h_p0_")+b+"_recover_n_fwd_") : -1;
      if(r>=0) { personFight.recover[h] = r; ++peopleRecovers; }
      }
  }
  if(onLog)
    onLog("blows of people: recover " + std::to_string(peopleRecovers));
  if(onLog)
    onLog("blows of people: power " + std::to_string(personFight.powerRaise) + "/" + std::to_string(personFight.powerHit) +
          ", quick " + std::to_string(personFight.quickRaise) + "/" + std::to_string(personFight.quickHit) +
          " L " + std::to_string(personFight.quickRaiseL) + "/" + std::to_string(personFight.quickHitL));
  // stepping aside with the weapon ready (as the hero walks left and right with it)
  personFight.strafe[0] = day("hero_stand_none_1h_p0_move_walk_n_left_");
  personFight.strafe[1] = day("hero_stand_none_1h_p0_move_walk_n_right_");
  if(onLog)
    onLog("talk gestures: " + std::to_string(npcGestureEnd-npcIdleEnd) + gest + "; day motions: walk " +
          std::to_string(npcWalk) + ", run " + std::to_string(npcRun) + ", bench " + std::to_string(npcSitBench) + ", ground " + std::to_string(npcSitGround) +
          ", bed " + std::to_string(npcSleepBed));
  {
    std::set<std::string> towns;
    for(auto& [c,v]:cityCentres) if(v.second>0) towns.insert(c);
    talks.setTowns(std::move(towns));
  }
  if(onLog)
    onLog("people: " + std::to_string(npcs.size()) + " (" + std::to_string(fromSys) + " of the story, " +
          std::to_string(hidden) + " in sectors switched off, " + std::to_string(creatures) + " creatures:" +
          [&]{ std::string k; for(auto& [n,c]:kinds) k += " " + n + " " + std::to_string(c); return k; }() + "), motions " +
          std::to_string(npcMotions.size()));
  if(onLog) {
    std::map<std::string,int> tasks;
    for(auto& n:npcs) if(!n.e.task.empty()) ++tasks[n.e.task];
    std::string l = "states from the world file (CurrentTask):";
    for(auto& [t,c]:tasks) l += " " + t + " " + std::to_string(c);
    onLog(l);
    }
  if(onLog)
    onLog("undead on the human skeleton (enemies): " + std::to_string(undeadN) + ", the dead lying from the start: " + std::to_string(corpsesN));
  if(onLog && !notPeople.empty()) {
    std::string l;
    for(auto& [k,c]:notPeople) l += " " + k + "_ " + std::to_string(c);
    onLog("entities with the strings of a person left out (items, effects, objects):" + l);
    }
  if(onLog && !offSectors.empty()) {
    std::string l;
    for(auto& [k,c]:offSectors) l += " " + k + " " + std::to_string(c);
    onLog("sectors of people switched off at the start:" + l);
    }
  if(onLog) {
    std::string l;
    for(auto& [k,c]:gothaBodies) l += " " + (k.empty() ? std::string("(no body)") : k) + " " + std::to_string(c);
    onLog("people of Gotha by body:" + (l.empty() ? std::string(" none read") : l));
    }
  if(onLog && noBody>0) {
    std::string w;
    for(auto& [k,c]:noBodyWords) w += " " + k + " " + std::to_string(c);
    onLog("people without a body found (neither a person nor a creature): " + std::to_string(noBody) + ", by the first word:" + w);
    onLog("people without a body, one of each word:" + noBodyNames);
    }
  }

// Hair_Head_07_Myrtana_01_S06 (beard alike): the mesh G3_Animation_Head_Hair_Myrtana_07_01.xcmsh, the colour 06.
// The template HumanBodyParts_FacialStuff_<name>.tple names them, when it is there; otherwise by the name.
void World::addHeadPart(NpcChar& ch, const std::string& name, uint16_t headBone, std::vector<g3::Vertex>& vbo,
                        std::vector<uint32_t>& ibo, std::vector<Part>& parts, std::string& log) {
  static const std::regex re(R"(^(Hair|Beard)_Head_(\d+)_([A-Za-z]+)_(\d+)_S(\d+)$)");
  std::smatch mt;
  if(!std::regex_match(name,mt,re)) { log += "hair " + name + "?; "; return; }
  const std::string kind = mt[1], group = mt[3], num = mt[2], style = mt[4];
  const int colour = std::stoi(mt[5].str());
  std::string meshName, texName;
  // the template: the names in it beginning with G3_Animation_Head_
  {
    auto td = vfs.read(g3::lowerName("HumanBodyParts_FacialStuff_" + name) + ".tple");
    std::string run;
    auto take = [&]() {
      auto p = run.find("G3_Animation_Head_");
      if(p!=std::string::npos) {
        std::string n = run.substr(p);
        if(n.ends_with(".xcmsh") || n.ends_with(".xlmsh")) { if(meshName.empty()) meshName = n; }
        else if(n.find('.')==std::string::npos && texName.empty()) texName = n;
        }
      run.clear();
      };
    for(auto c:td) {
      if(c>=32 && c<127) run.push_back(char(c)); else take();
      }
    take();
  }
  if(meshName.empty())
    meshName = "G3_Animation_Head_" + kind + "_" + group + "_" + num + "_" + style + ".xcmsh";
  auto data = vfs.read(g3::lowerName(meshName));
  if(data.empty()) { log += meshName + " missing; "; return; }
  g3::Mesh m;
  try { m = g3::loadMesh(data); } catch(...) { log += meshName + " not read; "; return; }
  // in the space of the model (about the height of the head) or of the bone of the head
  const bool local = m.bboxMax[1]<100.f;
  g3::Affine at;
  if(local) {
    int slot = ch.skeleton.find(kind=="Hair" ? "Slot_Hair" : "Slot_Beard");
    at = ch.skeleton.global(std::vector<g3::Affine>(ch.skeleton.size()),slot>=0 ? slot : int(headBone));
    }
  // the colour: the picture of the template, or G3_Animation_Head_Hair_<group>_01_S<colour+1>
  const Tempest::Texture2d* colourTex = nullptr;
  for(std::string t:{texName,"G3_Animation_Head_Hair_" + group + "_" + style + "_S" + std::to_string(colour+1),
                     "G3_Animation_Head_Hair_" + group + "_01_S" + std::to_string(colour+1)})
    if(!t.empty() && vfs.exists(g3::lowerName(t)+".ximg")) { colourTex = texture(t); break; }
  for(auto& sm:m.subMeshes) {
    Part part;
    part.first = uint32_t(ibo.size());
    part.count = uint32_t(sm.indices.size());
    const uint32_t base = uint32_t(vbo.size());
    for(auto v:sm.vertices) {
      if(local) {
        float p[3], n[3];
        for(int r=0; r<3; ++r) {
          p[r] = at.r[r][0]*v.pos[0]+at.r[r][1]*v.pos[1]+at.r[r][2]*v.pos[2]+at.t[r];
          n[r] = at.r[r][0]*v.nrm[0]+at.r[r][1]*v.nrm[1]+at.r[r][2]*v.nrm[2];
          }
        std::memcpy(v.pos,p,sizeof(p));
        std::memcpy(v.nrm,n,sizeof(n));
        }
      vbo.push_back(v);
      g3::Influence in;
      in.bone[0] = headBone;
      ch.influences.push_back(in);
      }
    for(auto i:sm.indices) ibo.push_back(base+i);
    g3::MaterialInfo info;
    auto md = vfs.read(g3::lowerName(sm.material));
    if(!md.empty()) info = g3::loadMaterial(md);
    part.tex    = colourTex!=nullptr ? colourTex : texture(info.diffuse);
    part.cutoff = 1.f + (info.alphaCutoff>0 ? info.alphaCutoff : 0.5f);   // strands: cut out by the alpha (mesh.frag)
    parts.push_back(part);
    }
  if(onLog)
    onLog("  " + name + ": " + meshName + (local ? " (bone)" : "") + " y " + std::to_string(int(m.bboxMin[1])) + ".." +
          std::to_string(int(m.bboxMax[1])) + (colourTex ? " colour" : ""));
  }

const World::MotionSet* World::motionsOf(const std::string& kind) {
  auto it = kindMotions.find(kind);
  if(it!=kindMotions.end())
    return it->second.list.empty() ? nullptr : &it->second;
  MotionSet& set = kindMotions[kind];
  auto add = [&](const std::string& f) {
    auto data = vfs.read(f);
    if(data.empty()) return;
    auto m = std::make_unique<g3::Motion>(g3::loadMotion(data));
    m->move = g3::motionMoveOf(f);
    m->side = g3::motionSideOf(f);
    if(m->tracks.empty()) return;
    if(m->duration<=0) m->duration = 0.05f;
    set.list.push_back(std::move(m));
    };
  const std::string pre = kind + "_stand_none_none_p0_";
  add(pre + "move_stand_n_fwd_00_%_00_p0_0.xmot");
  if(!set.list.empty())
    for(auto& f:vfs.find(pre + "ambient_"))
      if(f.starts_with(pre) && f.ends_with(".xmot")) add(f);
  set.idleEnd = set.list.size();
  // fighting: the first motion found by each of the beginnings of names
  std::string lastFound;                  // the file the last role was found in (the log)
  auto role = [&](std::initializer_list<std::string> starts) {
    lastFound = "-";
    for(auto& st:starts)
      for(auto& f:vfs.find(st))
        if(f.starts_with(st) && f.ends_with(".xmot")) {
          const size_t before = set.list.size();
          add(f);
          if(set.list.size()>before) { lastFound = f; return int(before); }
          }
    return -1;
    };
  // the recovery of the blow just found (role): the same name with _Recover_ for _Hit_
  int recovers = 0;
  auto recoverOf = [&](int hit) {
    if(hit<0) return;
    const std::string f = lastFound;
    const size_t p = f.find("_hit_n_fwd_");
    if(p==std::string::npos) return;
    const int r = role({f.substr(0,p)+"_recover_n_fwd_"});
    if(r>=0) { set.recover[hit] = r; ++recovers; }
    };
  if(!set.list.empty()) {
    const std::string k = kind;
    set.run        = role({pre+"move_run_n_fwd_",pre+"move_walk_n_fwd_"});
    set.raise      = role({k+"_stand_none_fist_p0_attack_raise_n_fwd_",k+"_stand_none_1h_p0_attack_raise_n_fwd_",
                           k+"_stand_none_2h_p0_attack_raise_n_fwd_"});
    set.hit        = role({k+"_stand_none_fist_p0_attack_hit_n_fwd_",k+"_stand_none_1h_p0_attack_hit_n_fwd_",
                           k+"_stand_none_2h_p0_attack_hit_n_fwd_"}); recoverOf(set.hit);
    set.stumble[0] = role({pre+"stumblel_hit_n_fwd_"});
    set.stumble[1] = role({pre+"stumbler_hit_n_fwd_"});
    set.stand2     = role({k+"_stand_none_2h_p0_move_stand_n_fwd_"});
    set.stumble2[0] = role({k+"_stand_none_2h_p0_stumblel_hit_n_fwd_"});
    set.stumble2[1] = role({k+"_stand_none_2h_p0_stumbler_hit_n_fwd_"});
    set.quick      = role({pre+"quickstumble_hit_n_fwd_",k+"_stand_none_fist_p0_quickstumble_hit_n_fwd_",
                           k+"_stand_none_1h_p0_quickstumble_hit_n_fwd_"});
    set.quick2     = role({k+"_stand_none_2h_p0_quickstumble_hit_n_fwd_"});
    set.paradeStumble = role({k+"_parade_none_2h_p0_paradestumblel_hit_n_fwd_",k+"_parade_none_1h_p0_paradestumblel_hit_n_fwd_",
                              k+"_parade_none_fist_p0_paradestumblel_hit_n_fwd_"});
    // a blow from behind: reeling forward (_Hit_N_Back, 90 cm); with the two-handed weapon its own
    set.stumbleBack[0]  = role({pre+"stumblel_hit_n_back_",k+"_stand_none_1h_p0_stumblel_hit_n_back_",
                                k+"_stand_none_fist_p0_stumblel_hit_n_back_"});
    set.stumbleBack[1]  = role({pre+"stumbler_hit_n_back_",k+"_stand_none_1h_p0_stumbler_hit_n_back_",
                                k+"_stand_none_fist_p0_stumbler_hit_n_back_"});
    set.stumbleBack2[0] = role({k+"_stand_none_2h_p0_stumblel_hit_n_back_"});
    set.stumbleBack2[1] = role({k+"_stand_none_2h_p0_stumbler_hit_n_back_"});
    // knocked to sitting (ZS_SitKnockDown): from standing down, from sitting up; with the two-handed weapon its own
    {
      auto sit = [&](bool down, bool twoH) -> int {
        for(auto& f:vfs.find(k+"_"))
          if(f.starts_with(k+"_") && f.ends_with(".xmot") && f.find("sitknockdown")!=std::string::npos &&
             (f.find("_2h_")!=std::string::npos)==twoH &&
             (down ? f.starts_with(k+"_stand_") : (f.starts_with(k+"_sitknockdown_") && f.find("_stand_")!=std::string::npos))) {
            const size_t before = set.list.size();
            add(f);
            if(set.list.size()>before) return int(before);
            }
        return -1;
        };
      set.sitDown = sit(true,false);  set.sitUp = sit(false,false);
      set.sitDown2 = sit(true,true);  set.sitUp2 = sit(false,true);
    }
    // the power attack and the quick attack (SelectCombatMove chooses them: 2, 3), with a weapon in one hand or
    // the fist, and with the 2h weapon
    set.powerRaise  = role({k+"_stand_none_1h_p0_powerattack_raise_n_fwd_",k+"_stand_none_fist_p0_powerattack_raise_n_fwd_"});
    set.powerHit    = role({k+"_stand_none_1h_p0_powerattack_hit_n_fwd_",k+"_stand_none_fist_p0_powerattack_hit_n_fwd_"}); recoverOf(set.powerHit);
    // the quick attack is QuickAttackR and QuickAttackL (from the right, from the left; some have no raising)
    auto quick = [&](const char* side, const char* part) {
      return role({k+"_stand_none_1h_p0_quickattack"+side+"_"+part+"_n_fwd_",k+"_stand_none_fist_p0_quickattack"+side+"_"+part+"_n_fwd_"}); };
    set.quickRaise  = quick("r","raise");  set.quickHit  = quick("r","hit"); recoverOf(set.quickHit);
    set.quickRaiseL = quick("l","raise");  set.quickHitL = quick("l","hit"); recoverOf(set.quickHitL);
    set.powerRaise2 = role({k+"_stand_none_2h_p0_powerattack_raise_n_fwd_"});
    set.powerHit2   = role({k+"_stand_none_2h_p0_powerattack_hit_n_fwd_"}); recoverOf(set.powerHit2);
    set.quickRaise2  = role({k+"_stand_none_2h_p0_quickattackr_raise_n_fwd_"});
    set.quickHit2    = role({k+"_stand_none_2h_p0_quickattackr_hit_n_fwd_"}); recoverOf(set.quickHit2);
    set.quickRaiseL2 = role({k+"_stand_none_2h_p0_quickattackl_raise_n_fwd_"});
    set.quickHitL2   = role({k+"_stand_none_2h_p0_quickattackl_hit_n_fwd_"}); recoverOf(set.quickHitL2);
    if(onLog)
      onLog("blows of " + kind + ": power " + std::to_string(set.powerRaise) + "/" + std::to_string(set.powerHit) + " 2h " +
            std::to_string(set.powerRaise2) + "/" + std::to_string(set.powerHit2) + ", quick " + std::to_string(set.quickRaise) + "/" +
            std::to_string(set.quickHit) + " L " + std::to_string(set.quickRaiseL) + "/" + std::to_string(set.quickHitL) + " 2h " +
            std::to_string(set.quickRaise2) + "/" + std::to_string(set.quickHit2) + " L " + std::to_string(set.quickRaiseL2) + "/" +
            std::to_string(set.quickHitL2) + ", recover " + std::to_string(recovers));
    set.run2       = role({k+"_stand_none_2h_p0_move_run_n_fwd_"});
    set.raise2     = role({k+"_stand_none_2h_p0_attack_raise_n_fwd_"});
    set.hit2       = role({k+"_stand_none_2h_p0_attack_hit_n_fwd_"}); recoverOf(set.hit2);
    // stepping aside (left, right): with the two-handed weapon, without, of the kind at all
    set.strafe[0]  = role({k+"_stand_none_2h_p0_move_walk_n_left_",k+"_stand_none_1h_p0_move_walk_n_left_",
                           k+"_stand_none_none_p0_move_walk_n_left_",pre+"move_walk_n_left_"});
    set.strafe[1]  = role({k+"_stand_none_2h_p0_move_walk_n_right_",k+"_stand_none_1h_p0_move_walk_n_right_",
                           k+"_stand_none_none_p0_move_walk_n_right_",pre+"move_walk_n_right_"});
    // the parade: into it from standing, else the pose of holding it
    set.parade     = role({k+"_stand_none_1h_p0_parade_begin_n_fwd_",k+"_stand_none_fist_p0_parade_begin_n_fwd_",
                           k+"_parade_none_1h_p0_move_stand_n_fwd_",k+"_parade_none_fist_p0_move_stand_n_fwd_"});
    set.parade2    = role({k+"_stand_none_2h_p0_parade_begin_n_fwd_",k+"_parade_none_2h_p0_move_stand_n_fwd_"});
    // dying (ZS_Dead of the scripts, the motions of the game): first the fall from standing to the ground
    // (LieKnockDown/LieKnockOut/LieDead _Begin from _Stand_), then, where the kind has it, the dying on the ground
    // (_LieKnockDown_..._Die_Begin). Before, a kind without the first of the names of the fall got the dying on the
    // ground alone: it was lying at once when killed (the orcs).
    set.fall       = role({k+"_stand_none_none_p0_lieknockdown_begin_n_fwd_",k+"_stand_none_2h_p0_lieknockdown_begin_n_fwd_",
                           k+"_stand_none_1h_p0_lieknockdown_begin_n_fwd_",k+"_stand_none_2h_p0_lieknockout_begin_n_fwd_",
                           k+"_stand_none_none_p0_lieknockout_begin_n_fwd_",k+"_stand_none_1h_p0_lieknockout_begin_n_fwd_",
                           k+"_stand_none_none_p0_liedead_begin_n_fwd_",k+"_stand_none_none_p0_die_"});
    std::string fallName = lastFound;
    if(set.fall<0) {
      // any fall of the kind: from standing into lying or dead
      for(auto& f:vfs.find(k+"_stand_"))
        if(f.starts_with(k+"_stand_") && f.ends_with(".xmot") &&
           (f.find("lieknockdown_begin")!=std::string::npos || f.find("lieknockout_begin")!=std::string::npos ||
            f.find("liedead_begin")!=std::string::npos || f.find("_die_")!=std::string::npos)) {
          const size_t before = set.list.size();
          add(f);
          if(set.list.size()>before) { set.fall = int(before); fallName = f; break; }
          }
      }
    // the state and the weapon the fall ends in (..._Stand_None_<w>_P0_<State>_Begin_...): the dying on the ground,
    // the lying and the getting up of the same, else they do not go on from the fall without a jump
    std::string state = "liedead", wpn = "none";
    for(const char* st : {"lieknockdown","lieknockout","liedead"})
      if(fallName.find(std::string("_p0_")+st+"_begin")!=std::string::npos) { state = st; break; }
    for(const char* w : {"none","1h","2h","fist","staff","cast"})
      if(fallName.find(std::string("_stand_none_")+w+"_p")!=std::string::npos) { wpn = w; break; }
    set.die        = role({k+"_"+state+"_none_"+wpn+"_p0_die_begin_n_fwd_",
                           k+"_lieknockdown_none_none_p0_die_begin_n_fwd_",k+"_lieknockdown_none_2h_p0_die_begin_n_fwd_",
                           k+"_lieknockdown_none_1h_p0_die_begin_n_fwd_",k+"_lieknockout_none_none_p0_die_begin_n_fwd_",
                           k+"_lieknockout_none_2h_p0_die_begin_n_fwd_"});
    const std::string dieName = lastFound;
    // lying dead at the end: the lying of the state the fall ends in. The motions of the game go on one into the
    // other without a jump (read from the files of the orc: the end of Stand_..._LieKnockDown_Begin, the whole of
    // LieKnockDown_..._Die_Begin and LieKnockDown_..._Ambient_Loop hold the same pose of the pelvis), but the lying
    // of the dead (LieDead_..._Ambient_Loop) is another pose: it follows only Stand_..._LieDead_Begin. After a fall
    // into LieKnockDown the lying of LieDead made the body jump flat onto the ground.
    set.dead       = role({k+"_"+state+"_none_"+wpn+"_p0_ambient_loop_n_fwd_",k+"_"+state+"_none_none_p0_ambient_loop_n_fwd_",k+"_"+state+"_none_2h_p0_ambient_loop_n_fwd_",
                           k+"_"+state+"_none_fist_p0_ambient_loop_n_fwd_",k+"_"+state+"_none_none_p0_ambient_loop_",
                           k+"_liedead_none_none_p0_ambient_loop_",k+"_lieknockdown_none_none_p0_ambient_loop_n_fwd_"});
    const std::string deadName = lastFound;
    // a blow from behind: the same motions ending in _N_Back (down forward, on the face), where the kind has them
    auto backRole = [&](const std::string& fwdFile) -> int {
      const auto at = fwdFile.find("_n_fwd_");
      if(fwdFile=="-" || at==std::string::npos) return -1;
      return role({fwdFile.substr(0,at)+"_n_back_"});
      };
    set.fallB = backRole(fallName);
    set.dieB  = backRole(dieName);
    set.deadB = backRole(deadName);
    // getting up (a creature only beaten): from the lying of the fall, each side
    set.getUp  = role({k+"_"+state+"_none_"+wpn+"_p0_stand_begin_n_fwd_"});
    set.getUpB = backRole(lastFound);
    if(onLog)
      onLog("dying of " + kind + ": fall " + fallName + ", on the ground " + dieName + ", lying " + deadName +
            " (from behind: " + std::to_string(set.fallB) + "/" + std::to_string(set.dieB) + "/" + std::to_string(set.deadB) + ")");
    }
  if(onLog)
    onLog("motions of " + kind + ": " + std::to_string(set.list.size()) + " (run " + std::to_string(set.run) +
          ", blow " + std::to_string(set.raise) + "/" + std::to_string(set.hit) + ", death " + std::to_string(set.fall) + "+" + std::to_string(set.die) +
          "/" + std::to_string(set.dead) + ", parade " + std::to_string(set.parade) + "/" + std::to_string(set.parade2) +
          ", aside " + std::to_string(set.strafe[0]) + "/" + std::to_string(set.strafe[1]) +
          ", from behind " + std::to_string(set.stumbleBack[0]) + "/" + std::to_string(set.stumbleBack2[0]) +
          ", to sitting " + std::to_string(set.sitDown) + "/" + std::to_string(set.sitDown2) + " up " +
          std::to_string(set.sitUp) + "/" + std::to_string(set.sitUp2) + ")");
  return set.list.empty() ? nullptr : &set;
  }

std::unique_ptr<World::NpcChar> World::buildNpc(const g3::NpcEntry& e) {
  if(npcMotions.empty())
    return nullptr;
  const MotionSet* kindSet = nullptr;
  if(!e.kind.empty() && (kindSet = motionsOf(e.kind))==nullptr)
    return nullptr;
  auto ch = std::make_unique<NpcChar>();
  ch->person = e.kind.empty();
  if(kindSet) { ch->motions = &kindSet->list; ch->idleEnd = kindSet->idleEnd; }
  else        { ch->motions = &npcMotions;    ch->idleEnd = npcIdleEnd; }
  std::vector<g3::Vertex> vbo;
  std::vector<uint32_t>   ibo;
  std::vector<Part>       parts;
  std::string             log;
  std::map<uint16_t,float> headWeight;   // the bone that carries the head: the most weight of its vertices
  auto fileOf = [](const std::string& fxa) { return g3::lowerName(fxa.substr(0,fxa.size()-4)) + ".xact"; };
  // the head with the bones of the face (the same meshes) when it is there: it can talk
  std::string headFile = e.head.empty() ? std::string() : fileOf(e.head);
  std::string headAnim = e.headAnim;
  if(!e.head.empty() && (headAnim.empty() || !vfs.exists(fileOf(headAnim)))) {
    // not among the slots: by the name of the head, G3_Head_Fat_Myrtana_02 -> G3_Head_Fat_Animated_02,
    // G3_Head_Hero_Gorn_01 -> G3_Head_Hero_Gorn_Animated_01
    headAnim.clear();
    const std::string h = e.head.substr(0,e.head.size()-4);
    const auto last = h.rfind('_');
    if(last!=std::string::npos) {
      const std::string nr = h.substr(last);
      const auto prev = h.rfind('_',last-1);
      // the own head of a person of the story first (Gorn), then the common one of its type
      for(const std::string& c:{h.substr(0,last) + "_Animated" + nr,
                                prev!=std::string::npos ? h.substr(0,prev) + "_Animated" + nr : std::string()})
        if(!c.empty() && vfs.exists(g3::lowerName(c) + ".xact")) { headAnim = c + ".fxa"; break; }
      }
    }
  bool animated = false;
  if(!headAnim.empty() && vfs.exists(fileOf(headAnim))) {
    headFile = fileOf(headAnim);
    animated = true;
    }
  // a creature with a skeleton of its own file (G3_Orc_Skeleton): its bones first
  if(!e.kind.empty()) {
    auto sk = vfs.read("g3_" + e.kind + "_skeleton.xact");
    if(!sk.empty())
      ch->skeleton.addNodes(g3::loadActorNodes(sk));
    }
  for(const std::string& f:{fileOf(e.body),headFile}) {
    if(f.empty())
      continue;
    auto data = vfs.read(f);
    if(data.empty()) { log += f + " missing; "; continue; }
    auto meshes = g3::loadActor(data);
    const auto map = ch->skeleton.addNodes(g3::loadActorNodes(data));
    const bool head = f.find("_head_")!=std::string::npos;
    bool hasEyeMesh = false;
    for(auto& m:meshes)
      if(isEyeMaterial(m.material)) hasEyeMesh = true;
    for(auto& m:meshes) {
      if(m.influences.size()!=m.vertices.size())
        return nullptr;
      for(auto in:m.influences) {
        for(auto& b:in.bone) b = b<map.size() ? map[b] : uint16_t(0);
        if(head)
          for(int k=0; k<g3::Influence::kMax; ++k) headWeight[in.bone[k]] += in.weight[k];
        ch->influences.push_back(in);
        }
      Part part;
      part.first = uint32_t(ibo.size());
      part.count = uint32_t(m.indices.size());
      const uint32_t base = uint32_t(vbo.size());
      // the eyes of the people look ahead in the bind pose already (the front of the ball on the iris)
      const bool eyes = isEyeMaterial(m.material);
      // a head without an eye mesh (Gorn): the eyeballs inside the face get a part of their own
      std::vector<uint32_t> balls;
      if(head && !eyes && !hasEyeMesh)
        balls = eyeBalls(m);
      vbo.insert(vbo.end(),m.vertices.begin(),m.vertices.end());
      // the material of the eyes darkens the picture (a constant of 0.7) and the sockets shade them
      if(eyes)
        for(size_t i=base; i<vbo.size(); ++i) vbo[i].ao = 0.55f;
      Part ballPart;
      if(!balls.empty()) {
        std::vector<uint8_t> inBall(m.vertices.size(),0);
        for(auto i:balls) { inBall[i] = 1; vbo[base+i].ao = 0.55f; }
        std::vector<uint32_t> face, ball;
        for(size_t t=0; t+2<m.indices.size(); t+=3) {
          auto& to = inBall[m.indices[t]] ? ball : face;
          to.insert(to.end(),{m.indices[t],m.indices[t+1],m.indices[t+2]});
          }
        for(auto i:face) ibo.push_back(base+i);
        part.count     = uint32_t(face.size());
        ballPart.first = uint32_t(ibo.size());
        ballPart.count = uint32_t(ball.size());
        for(auto i:ball) ibo.push_back(base+i);
        }
      else {
        for(auto i:m.indices) ibo.push_back(base+i);
        }
      part.tex = actorTexture(m,meshes,part.cutoff,log);
      if(eyes)
        part.cutoff = -1.f;          // the eyes: sharper mip levels (mesh.frag)
      if(ballPart.count>0) {
        ballPart.tex    = part.tex;
        ballPart.cutoff = -1.f;
        parts.push_back(ballPart);
        }
      // the face of this person: the picture of its variant (Head_Hero_04_S16 -> G3_Animation_Head_Hero_04_S16), only
      // on the face itself (..._Main_01), not on the eyes or the mouth
      if(head && !e.headVariant.empty() && !eyes && g3::lowerName(m.material).find("main")!=std::string::npos) {
        auto* v = textureIfAny("G3_Animation_" + e.headVariant);
        if(v!=&white) part.tex = v;
        else if(onLog && faceMissLogged.insert(g3::lowerName(e.headVariant)).second && faceMissLogged.size()<=30)
          onLog("face variant G3_Animation_" + e.headVariant + ": no such picture, the head keeps its own");
        }
      parts.push_back(part);
      }
    }
  if(vbo.empty() || ch->influences.size()!=vbo.size()) {
    if(onLog) onLog("person " + e.body + " / " + e.head + ": not built (" + log + ")");
    return nullptr;
    }
  ch->skeleton.finish();
  ch->backSlot = ch->skeleton.find(backSlotName);
  ch->handSlot = ch->skeleton.find("Slot_RightHand_Weapon");
  if(ch->handSlot<0)
    for(int i=0; size_t(i)<ch->skeleton.size() && ch->handSlot<0; ++i) {
      const auto nm = g3::lowerName(ch->skeleton.nodeName(i));
      if(nm.find("slot")!=std::string::npos && nm.find("right")!=std::string::npos && nm.find("hand")!=std::string::npos)
        ch->handSlot = i;
      }
  // hair and beard: rigid meshes on the head
  uint16_t headBone = 0;
  {
    float best = -1;
    for(auto& [b,w]:headWeight)
      if(w>best) { best = w; headBone = b; }
  }
  for(const std::string& part:{e.hair,e.beard})
    if(!part.empty())
      addHeadPart(*ch,part,headBone,vbo,ibo,parts,log);
  ch->bind = vbo;
  boneShapes(*ch);
  if(onLog && !e.kind.empty() && shapesLogged.insert(e.kind).second) {
    int nshape = 0; float rmax = 0;
    for(float r:ch->boneR) if(r>0) { ++nshape; rmax = std::max(rmax,r); }
    onLog("bone shapes of " + e.kind + " from its mesh: " + std::to_string(nshape) + " capsules, thickest " + std::to_string(int(rmax)) + " cm");
    }
  for(auto& m:*ch->motions)
    ch->bound.push_back(ch->skeleton.bind(*m));
  if(animated) {
    auto data = vfs.read(g3::lowerName(headAnim.substr(0,headAnim.size()-4)) + "_lipsync.xmot");
    if(!data.empty()) {
      ch->lip = std::make_unique<g3::Motion>(g3::loadMotion(data));
      if(ch->lip->tracks.empty())
        ch->lip.reset();
      else
        ch->lipBound = ch->skeleton.bind(*ch->lip);
      }
    }
  for(auto& fr:ch->frames) {
    fr = std::make_unique<GpuMesh>();
    fr->parts  = parts;
    fr->center = {0,90,0};
    fr->radius = 110;
    fr->vbo    = device.vbo(Tempest::BufferHeap::Upload,vbo);
    fr->ibo    = device.ibo(ibo);
    }
  ch->rng  = uint32_t(std::lround(std::fabs(e.m[12]*7.f+e.m[14]*13.f)))|1u;
  ch->t    = float(ch->rng%1000)/1000.f;
  ch->wait = 4.f+float(ch->rng%900)/100.f;
  if(onLog)
    onLog((e.kind.empty() ? "person " : e.kind + " ") + e.name + ": " + (e.kind.empty() ? "head " + (animated ? headAnim : e.head) : e.body) + (ch->handSlot<0 ? ", no hand slot" : "") +
          (ch->lip ? ", mouth moves" : ", no mouth") +
          (log.empty() ? std::string() : "; " + log));
  return ch;
  }

const World::MotionSet* World::setOf(const NpcChar& c) const {
  for(auto& [k,set]:kindMotions)
    if(&set.list==c.motions) return &set;
  return nullptr;
  }

// The weapon of a character: the first item of its weapon treasure sets (TS_Weaponry_*) that has a model and damage
void World::armNpc(Npc& n) {
  n.armed = true;
  // its template: <folder>_<name>.tple with a character in it (Level of gCNPC_PS). Not the treasure set of the same
  // ending: Trophies_Monster_TS_Trophy_Wolf.tple ends like Wolf_Wolf.tple and came first
  const std::string me = "_" + g3::lowerName(n.e.name) + ".tple";
  std::vector<uint8_t> tdata;
  for(auto& f:vfs.find(me)) {
    if(!f.ends_with(me) || f.find("_ts_")!=std::string::npos) continue;
    auto d = vfs.read(f);
    if(g3::npcTemplateLevel(d)>=0) { tdata = std::move(d); break; }
    }
  if(tdata.empty())
    return;
  if(n.level<0) n.level = g3::npcTemplateLevel(tdata);
  if(n.levelMax<0) n.levelMax = g3::templateLong(tdata,"LevelMax");
  n.voice = g3::templateText(tdata,"Voice");
  n.alignment = g3::npcTemplateEnum(tdata,"PoliticalAlignment");
  n.species   = g3::npcTemplateEnum(tdata,"Species");
  // the revolution of a town (gEAttackReason_Revolution of the game): its slaves and rebels rise against the orcs;
  // the others of the town (orc friends, merchants, nomads...) stay out of it
  if(n.militia && !n.defender && n.alignment>=0 && n.alignment!=3 && n.alignment!=8) { n.militia = false; n.ally = false; }
  n.treasure = g3::npcTemplateTreasure(tdata);
  for(auto& ts:g3::npcTemplateTreasure(tdata)) {
    const std::string lts = g3::lowerName(ts);
    if(lts.find("weaponry")==std::string::npos)
      continue;
    const std::string want = "_" + lts + ".tple";
    for(auto& f:vfs.find(want)) {
      if(!f.ends_with(want)) continue;
      auto d = vfs.read(f);
      for(auto& g:g3::treasureGuids(d)) {
        auto it = itemsByGuid.find(g);
        if(it==itemsByGuid.end() || it->second.mesh.empty() || it->second.damage<=0) continue;
        n.weapon       = mesh(it->second.mesh);
        n.weaponDamage = it->second.damage;
        n.weaponDamageType = it->second.damageType;
        if(onLog) onLog(n.e.name + ": weapon " + it->second.name + " (" + std::to_string(n.weaponDamage) + ")" +
                        (n.weapon ? "" : ", no model"));
        if(n.weapon) return;
        }
      }
    }
  }

// The places of the people of a city (G3_Myrtana_01_Ardea_NPC_01 -> ardea): the entities of their GUIDs in the
// nodes of the city (benches, stools, the spots to stand, talk or guard)
void World::resolvePlaces(const std::string& city) {
  placesDone[city] = true;
  std::vector<std::string> guids;
  std::vector<Npc*> who;
  for(auto& n:npcs) {
    if(n.sector.find("_"+city+"_")==std::string::npos) continue;
    n.placesLooked = true;
    who.push_back(&n);
    for(auto& l:n.e.points) for(auto& g:l) guids.push_back(g);
    if(!n.e.guardPoint.empty()) guids.push_back(n.e.guardPoint);
    }
  std::sort(guids.begin(),guids.end());
  guids.erase(std::unique(guids.begin(),guids.end()),guids.end());
  std::unordered_map<std::string,g3::GuidEntity> found;
  size_t seats0 = seats.size();
  int seatKinds[3] = {};
  // its static files (_shyb.node) and its dynamic entities (.lrentdat: G3_Myrtana_01_<Town>_Dynamic_Objects ...).
  // Before, only the static files: of the places of the routines of a town a part was found (Faring 71 of 161,
  // Geldern 126 of 210) and the rest stood about at their place in the world file (ZS_HangAround) - the places of
  // the friends after Ardea lay in sysdyn (Fix 373), those of the towns likely in their dynamic files (a guess:
  // the log says how many are found now)
  size_t dynFound = 0;
  for(auto& f:vfs.find("_"+city+"_")) {
    const bool node = f.ends_with("_shyb.node"), dyn = f.ends_with(".lrentdat");
    if((!node && !dyn) || f.find("navzone")!=std::string::npos) continue;
    if(dyn && (f.find("_lights_")!=std::string::npos || f.find("_vfx")!=std::string::npos || f.find("levelmesh")!=std::string::npos)) continue;
    const auto data = vfs.read(f);
    for(auto& [g,e]:g3::findEntities(data,guids))
      if(found.emplace(g,e).second && dyn) ++dynFound;
    // the places to sit of the town (for those standing about: World::idleLife)
    for(auto& e:g3::findUsables(data,{83,84,88,89,90})) {
      Seat st;
      st.pos  = Float3{e.m[12],e.m[13],e.m[14]};
      st.yaw  = std::atan2(e.m[8],e.m[10]);
      st.use  = e.use;
      st.name = e.name;
      bool twice = false;
      for(size_t k=seats0; k<seats.size() && !twice; ++k) {
        const float dx = seats[k].pos.x-st.pos.x, dz = seats[k].pos.z-st.pos.z;
        twice = dx*dx+dz*dz<20.f*20.f && std::fabs(seats[k].pos.y-st.pos.y)<50.f;
        }
      if(twice) continue;
      ++seatKinds[e.use==83 ? 0 : e.use==84 ? 1 : 2];
      seats.push_back(std::move(st));
      }
    }
  // still missing: the dynamic entities of the story (sysdyn)
  if(found.size()<guids.size()) {
    std::vector<std::string> rest;
    for(auto& g:guids) if(!found.count(g)) rest.push_back(g);
    for(auto& f:vfs.find("sysdyn_")) {
      if(!f.ends_with(".lrentdat")) continue;
      for(auto& [g,e]:g3::findEntities(vfs.read(f),rest))
        if(found.emplace(g,e).second) ++dynFound;
      }
    }
  for(auto& [g,e]:found) pointsKnown.emplace(g,e);
  if(onLog) onLog("places of " + city + ": " + std::to_string(found.size()) + " of " + std::to_string(guids.size()) +
                  " points found, " + std::to_string(dynFound) + " of them among the dynamic entities (.lrentdat)");
  // the gate guards of the town: the entity each guards (GuardPoint)
  {
    int guards = 0, lost = 0;
    for(auto* n:who) {
      if(n->e.guardPoint.empty()) continue;
      auto it = found.find(n->e.guardPoint);
      if(it==found.end()) { ++lost; continue; }
      n->guardPos = Float3{it->second.m[12],it->second.m[13],it->second.m[14]};
      n->hasGuardPt = true;
      ++guards;
      if(onLog) onLog("guard " + n->e.name + ": guard point " + it->second.name + " at " + std::to_string(int(n->guardPos.x)) + "," +
                      std::to_string(int(n->guardPos.y)) + "," + std::to_string(int(n->guardPos.z)) + ", status " + std::to_string(n->e.guardStatus));
      }
    if(onLog && (guards || lost)) onLog("guards of " + city + ": " + std::to_string(guards) + " with a guard point, " + std::to_string(lost) + " not found");
  }
  if(onLog)
    onLog("seats of " + city + ": " + std::to_string(seats.size()-seats0) + " (stool " + std::to_string(seatKinds[0]) +
          ", bench " + std::to_string(seatKinds[1]) + ", ground by a fire " + std::to_string(seatKinds[2]) + ")");
  // the navigation of the city: rooms (small zones) and the paths between them
  {
    const size_t r0 = navRooms.size();
    std::vector<g3::NavShape> paths;
    for(auto& f:vfs.find("_"+city+"_")) {
      if(!f.ends_with("_shyb.node") || f.find("navzone")==std::string::npos) continue;
      for(auto& sh:g3::loadNavigation(vfs.read(f))) {
        if(sh.path) { paths.push_back(std::move(sh)); continue; }
        NavRoom r;
        float area = 0;
        for(size_t i=0; i<sh.pts.size(); ++i) {
          auto& p = sh.pts[i];
          auto& q = sh.pts[(i+1)%sh.pts.size()];
          area += p[0]*q[2]-q[0]*p[2];
          r.poly.push_back(Float3{p[0],p[1],p[2]});
          r.y += p[1];
          }
        r.area = std::fabs(area)*0.5f;
        if(r.poly.size()<3 || r.area>2.5e6f) continue;   // a large zone: open ground, walked straight
        r.y /= float(r.poly.size());
        r.minX = r.maxX = r.poly[0].x; r.minZ = r.maxZ = r.poly[0].z;
        for(auto& p:r.poly) { r.minX = std::min(r.minX,p.x); r.maxX = std::max(r.maxX,p.x); r.minZ = std::min(r.minZ,p.z); r.maxZ = std::max(r.maxZ,p.z); }
        navRooms.push_back(std::move(r));
        }
      }
    size_t doors = 0;
    for(auto& sh:paths) {
      NavDoor dr;
      for(auto& p:sh.pts) dr.pts.push_back(Float3{p[0],p[1],p[2]});
      dr.a = navRoomOf(dr.pts.front());
      dr.b = navRoomOf(dr.pts.back());
      if(dr.a==dr.b) continue;                         // within one room or outside: nothing to pass
      navDoors.push_back(std::move(dr));
      ++doors;
      }
    if(onLog)
      onLog("navigation of " + city + ": " + std::to_string(navRooms.size()-r0) + " rooms, " + std::to_string(doors) + " doors");
  }
  size_t placed = 0;
  for(auto* n:who) {
    for(int k=0; k<3; ++k) {
      // the point of its routine (RoutineNames: the same index), else the first one found as before
      std::vector<std::string> order;
      if(n->routine>=0 && size_t(n->routine)<n->e.points[k].size()) order.push_back(n->e.points[k][size_t(n->routine)]);
      for(auto& g:n->e.points[k]) order.push_back(g);
      for(auto& g:order) {
        auto it = found.find(g);
        if(it==found.end()) continue;
        auto& p = n->place[k];
        p.pos  = Float3{it->second.m[12],it->second.m[13],it->second.m[14]};
        p.yaw  = std::atan2(it->second.m[8],it->second.m[10]);
        p.use  = it->second.use;
        p.name = it->second.name;
        p.ok   = true;
        ++placed;
        break;
        }
      }
    }
  size_t walkers = 0;
  for(auto* n:who)
    if(int(n->place[0].ok)+int(n->place[1].ok)+int(n->place[2].ok)>=2) ++walkers;
  if(onLog)
    onLog("places of " + city + ": " + std::to_string(found.size()) + " of " + std::to_string(guids.size()) +
          " found, " + std::to_string(placed) + " given to " + std::to_string(who.size()) + " people, " +
          std::to_string(walkers) + " with two or more (they follow the day: 0-6 sleep, 6-20 work, 20-24 rest)");
  }

std::string World::regionAt(const Float3& p) const {
  float bd = 40000.f*40000.f;
  const Npc* best = nullptr;
  for(auto& n:npcs) {
    const float dx = n.pos.x-p.x, dz = n.pos.z-p.z, d = dx*dx+dz*dz;
    if(d<bd && !n.sector.empty()) { bd = d; best = &n; }
    }
  if(best==nullptr)
    return {};
  // g3_<land>_01_<place>_npc_01
  const std::string sc = g3::lowerName(best->sector);
  const auto a = sc.find('_'), b = sc.find("_01");
  if(a==std::string::npos || b==std::string::npos || b<=a+1)
    return {};
  return sc.substr(a+1,b-a-1);
  }

std::string World::cityAt(const Float3& p) const {
  std::string best;
  float bd = 6000.f*6000.f;
  for(auto& [c,v]:cityCentres) {
    if(v.second<=0) continue;
    const Float3 m = v.first*(1.f/float(v.second));
    const float dx = m.x-p.x, dz = m.z-p.z, d = dx*dx+dz*dz;
    if(d<bd) { bd = d; best = c; }
    }
  return best;
  }

int World::navRoomOf(const Float3& p) const {
  int best = -1;
  for(size_t i=0; i<navRooms.size(); ++i) {
    const auto& r = navRooms[i];
    if(p.x<r.minX-30 || p.x>r.maxX+30 || p.z<r.minZ-30 || p.z>r.maxZ+30 || std::fabs(p.y-r.y)>250.f) continue;
    bool in = false;
    for(size_t a=0, b=r.poly.size()-1; a<r.poly.size(); b=a++) {
      const auto& A = r.poly[a]; const auto& B = r.poly[b];
      if((A.z>p.z)!=(B.z>p.z) && p.x<(B.x-A.x)*(p.z-A.z)/(B.z-A.z)+A.x) in = !in;
      }
    if(in && (best<0 || r.area<navRooms[size_t(best)].area)) best = int(i);
    }
  return best;
  }

// The way from one point to another through the rooms: the fewest doors (breadth first over the rooms and the
// open ground between them), the points of each door in the direction walked
std::vector<Float3> World::navRoute(const Float3& from, const Float3& to) const {
  std::vector<Float3> out;
  const int out0 = int(navRooms.size());                 // the open ground
  auto node = [&](int r) { return r<0 ? out0 : r; };
  const int a = node(navRoomOf(from)), b = node(navRoomOf(to));
  if(a==b)
    return out;
  std::vector<int> via(navRooms.size()+1,-2), door(navRooms.size()+1,-1);
  std::vector<int> queue = {a};
  via[size_t(a)] = -1;
  for(size_t qi=0; qi<queue.size() && via[size_t(b)]==-2; ++qi) {
    const int r = queue[qi];
    for(size_t k=0; k<navDoors.size(); ++k) {
      const int da = node(navDoors[k].a), db = node(navDoors[k].b);
      const int o = da==r ? db : (db==r ? da : -3);
      if(o<0 || via[size_t(o)]!=-2) continue;
      via[size_t(o)] = r; door[size_t(o)] = int(k);
      queue.push_back(o);
      }
    }
  if(via[size_t(b)]==-2)
    return out;                                           // no way known: straight
  std::vector<std::pair<int,int>> steps;                  // door, room it leads to
  for(int r=b; r!=a; r=via[size_t(r)])
    steps.push_back({door[size_t(r)],r});
  std::reverse(steps.begin(),steps.end());
  for(auto& [k,to_]:steps) {
    const auto& d = navDoors[size_t(k)];
    const bool forward = node(d.b)==to_;
    if(forward) out.insert(out.end(),d.pts.begin(),d.pts.end());
    else        out.insert(out.end(),d.pts.rbegin(),d.pts.rend());
    }
  return out;
  }

// The plan of the day as the scripts of the game (docs/walka.md, "Rutyna dnia"): 0-6 sleep, 6-20 work, 20-24 rest,
// each at its place (else the working point, else home); only people with two of the three points walk.
// Near: it walks there and then sits, sleeps or stands; far: it is there at once.
void World::planDay(Npc& n, float dt, bool near) {
  if(!n.placesLooked && !n.sector.empty()) {
    const auto a = n.sector.find("_01_"), b = n.sector.find("_npc");
    if(a!=std::string::npos && b!=std::string::npos && b>a+4) {
      const std::string city = n.sector.substr(a+4,b-a-4);
      if(!placesDone.count(city)) resolvePlaces(city);
      }
    n.placesLooked = true;
    }
  const float h = hourNow;
  // GetRoutineTime (Script_Game.dll 0x100a99d0) for humans and orcs: before 6 the sleeping point (0), from 6 to 20
  // the working point (1), from 20 the relaxing point (2). SelectRoutineDestination's helper (0x10008600) takes
  // that point, and the working point when the person has none of it (not the one before, as before: a sleeper
  // without a bed went to its bench)
  const int rt = h<6.f ? 0 : (h<20.f ? 1 : 2);
  const int ph = rt==0 ? 2 : (rt==2 ? 1 : 0);          // the index of place[]: 0 work, 1 rest, 2 sleep
  // gCNavigationAdmin::CallTheNextOnProcessRoutine (Game.dll 0x101205a0) runs OnProcessRoutine only for people with
  // at least two of the three points (or roaming/patrol points): the others stay where the world file put them,
  // at their task (ZS_Guard, ZS_Smith ...)
  const int points = int(n.place[0].ok)+int(n.place[1].ok)+int(n.place[2].ok);
  // OnProcessRoutine (0x100afa70) picks a new destination only after the person has been on its destination
  // 2160 s (120 s in the test mode of the scripts) - read as seconds of the game: 36 minutes of the day (a guess
  // of the unit: Entity::GetTimeStampInSeconds)
  const bool settled = n.walk!=2 || n.arrivedHour<0.f || std::fmod(h-n.arrivedHour+48.f,24.f)>=0.6f;
  if(ph!=n.phase && (n.phase<0 || settled)) {
    n.phase = ph;
    leaveSeat(n);
    n.chatWith = -1;
    const Npc::Place* p = nullptr;
    if(points>=2) {
      if(n.place[ph].ok)      p = &n.place[ph];
      else if(n.place[0].ok)  p = &n.place[0];
      }
    n.target    = p ? p->pos : n.home;
    n.targetYaw = p ? p->yaw : n.homeYaw;
    n.action    = 0;
    const std::string was = n.task;
    if(p) {
      // SelectRoutineTask: the state for the use of the point, and its motion there
      const char* act = nullptr;
      n.task = routineTask(n.e.kind,p->use,n.taskSub,act);
      n.action = taskMotion(act);
      if(p->use<0) {
        // the use of the point not read: by its name, as before
        std::string nm = g3::lowerName(p->name);
        if(nm.find("bench")!=std::string::npos || nm.find("stool")!=std::string::npos) n.action = npcSitBench;
        else if(nm.find("campfire")!=std::string::npos) n.action = npcSitGround;
        else if(nm.find("bed")!=std::string::npos) n.action = npcSleepBed;
        }
      }
    else {
      // no routine (fewer than two points): the state of the world file stays (CurrentTask), standing
      n.task = n.e.task.empty() ? std::string("ZS_HangAround") : n.e.task;
      n.taskSub.clear();
      }
    if(n.action<0) n.action = 0;
    if(n.task!=was && near && onLog)
      onLog("task: " + n.e.name + " " + n.task + (n.taskSub.empty() ? "" : " (" + n.taskSub + ")") +
            (p ? " at its " + std::string(ph==0 ? "working" : ph==1 ? "relaxing" : "sleeping") + " point, use " + std::to_string(p->use) : " (world file)") +
            ", motion " + std::to_string(n.action) + " (from routine)");
    const float dx = n.target.x-n.pos.x, dz = n.target.z-n.pos.z;
    if(!near || dx*dx+dz*dz<60.f*60.f) {
      n.pos = n.target; n.yaw = n.yawTarget = n.targetYaw; n.walk = 2; n.turning = false;
      n.arrivedHour = h;
      placeNpc(n);
      }
    else {
      n.walk    = 1;
      n.route   = navRoute(n.pos,n.target);   // through the doors of the houses on the way
      n.routeAt = 0;
      }
    }
  if(n.walk==1) {
    const bool last = n.routeAt>=n.route.size();
    const Float3 goal = last ? n.target : n.route[n.routeAt];
    const float dx = goal.x-n.pos.x, dz = goal.z-n.pos.z, d = std::sqrt(dx*dx+dz*dz);
    if(!near || (last && d<25.f)) {
      n.pos = n.target; n.yaw = n.yawTarget = n.targetYaw; n.walk = 2; n.turning = false; n.dayStuckN = 0;
      n.arrivedHour = h;
      placeNpc(n);
      return;
      }
    if(!last && d<35.f) { ++n.routeAt; return; }
    const float step = std::min(150.f*dt,d);
    // round what is in the way (crates, sacks, the corner of a wall): the way of findPath, not a straight step
    moveTo(n,goal,step);
    // not getting on for a while: it goes round - a few steps to the side that is free, then a new way from there
    // (never put somewhere at once while the hero is near: he would see it jump)
    if(n.moveSpd<20.f && n.detourT<=0) n.dayStuck += dt; else n.dayStuck = 0;
    if(n.dayStuck>1.5f) {
      n.dayStuck = 0;
      const float tx = n.target.x-n.pos.x, tz = n.target.z-n.pos.z, td = std::sqrt(tx*tx+tz*tz);
      // (or stopped eight times anywhere: its place cannot be reached from here - RebNovice_04 in Ardea went round
      // 20 m from its place for minutes; it waits here and tries again with its next plan of the day)
      if((last && td<150.f) || (td<600.f && n.dayStuckN>=5) || n.dayStuckN>=8) {
        if(n.dayStuckN>=8 && td>=600.f && onLog)
          onLog("day: " + n.e.name + " cannot reach its place (" + std::to_string(int(td)) + " cm), waits where it is");
        // as good as there (or near it and stopped five times: a slave by the forge of Ardea, 4 m off for minutes) (a bench or a crate on its very place): it stays where it stands
        n.walk = 2; n.yawTarget = n.targetYaw; n.turning = true; n.dayStuckN = 0;
        n.arrivedHour = h;
        // not on its seat or bed: standing (not sitting in the air beside it)
        if(td>40.f) { n.action = 0; leaveSeat(n); }
        placeNpc(n);
        return;
        }
      startDetour(n,goal);
      ++n.dayStuckN;
      if(onLog) onLog("day: " + n.e.name + " stuck at " + std::to_string(int(n.pos.x)) + "," + std::to_string(int(n.pos.z)) +
                      ", " + std::to_string(int(td)) + " cm from its place, goes round (" + std::to_string(n.dayStuckN) + ")");
      }
    float gy = 0;
    const float yMax = std::max(n.pos.y,goal.y)+120.f;      // up stairs: the height of the path ahead
    if(groundHeight(n.pos.x,n.pos.z,yMax,gy) && gy-n.pos.y<160.f && n.pos.y-gy<2000.f) n.pos.y = gy;
    n.turning   = true;      // to the way it goes (moveTo turned it)
    placeNpc(n);
    return;
    }
  if(n.walk==2) idleLife(n,dt,near);
  }

// Those standing about with nothing to do (no task at a point, or ZS_HangAround standing): who may sit down or chat
bool World::idleOne(const Npc& n) const {
  if(!n.e.kind.empty() || n.follow!=0 || n.stayed || n.hostile || n.fight!=0 || n.sector.empty()) return false;
  if(int(&n-npcs.data())==talkNpc) return false;
  if(!n.task.empty() && n.task!="ZS_HangAround") return false;      // guards, traders, smiths ... at their work
  if(n.seat<0 && n.action>0) return false;                            // sitting or lying at its own point
  return n.taskSub.empty() || n.taskSub=="Stand" || n.seat>=0;
  }

int World::freeSeat(const Npc& n, float maxDist) const {
  int best = -1;
  float bd = maxDist*maxDist;
  for(size_t k=0; k<seats.size(); ++k) {
    const auto& st = seats[k];
    if(st.user>=0 || std::fabs(st.pos.y-n.home.y)>300.f) continue;
    const float dx = st.pos.x-n.home.x, dz = st.pos.z-n.home.z, d = dx*dx+dz*dz;
    if(d>=bd) continue;
    // taken by one of the routines (its own bench, stool, fire) or the hero beside it
    bool taken = false;
    for(auto& m:npcs) {
      if(&m==&n || m.sector!=n.sector) continue;
      const Float3& at = m.walk==1 ? m.target : m.pos;
      const float ex = at.x-st.pos.x, ez = at.z-st.pos.z;
      if(ex*ex+ez*ez<70.f*70.f && std::fabs(at.y-st.pos.y)<150.f) { taken = true; break; }
      }
    if(!taken && heroVisible) {
      const float ex = heroAt.x-st.pos.x, ez = heroAt.z-st.pos.z;
      taken = ex*ex+ez*ez<100.f*100.f;
      }
    if(taken) continue;
    bd = d; best = int(k);
    }
  return best;
  }

void World::leaveSeat(Npc& n) {
  if(n.seat>=0 && size_t(n.seat)<seats.size() && seats[size_t(n.seat)].user==int(&n-npcs.data()))
    seats[size_t(n.seat)].user = -1;
  n.seat = -1;
  }

// Ours (the scripts do not send anyone to a seat that is not its point: ZS_HangAround sits only on the point of its
// routine, and at a point taken by another it goes into ZS_Smalltalk or ZS_HangAround_DoNothing): a person
// standing about now and then sits down on a free stool, bench or by a fire within 20 m of its place for a minute
// or three, then goes back; two standing within 3 m of each other chat (they face each other, the gestures of
// talks in turn). Not at night (0-6: the hours of sleep) and never with the hero looking at a jump.
void World::idleLife(Npc& n, float dt, bool near) {
  const size_t self = size_t(&n-npcs.data());
  if(!idleOne(n)) {
    if(n.seat>=0 && n.follow!=0) leaveSeat(n);
    n.chatWith = -1;
    return;
    }
  // ZS_HangAround of Script_Game.dll (0x10093de0) at a point of the use Smalltalk (gEUseType 91): one standing in
  // ZS_HangAround at another Smalltalk point within 5 m (0x10009790, the distance 500 at 0x10107420) is its partner:
  // ZS_Smalltalk for both, the first the leader (ZS_Smalltalk_Leader), the other the partner; without one,
  // ZS_HangAround_DoNothing (it stands). At once, not after a while: before, a chat began only now and then (20 to
  // 60 s, within 3 m) and many stood side by side in silence
  const int myUse = n.phase>=0 && n.phase<3 ? n.place[n.phase].use : -1;
  if(n.chatWith<0 && myUse==91 && near && n.seat<0) {
    for(size_t k=0; k<npcs.size(); ++k) {
      auto& o = npcs[k];
      if(k==self || o.chatWith>=0 || o.walk!=2 || o.seat>=0 || !o.ch || !idleOne(o)) continue;
      const int oUse = o.phase>=0 && o.phase<3 ? o.place[o.phase].use : -1;
      if(oUse!=91) continue;
      const float dx = o.pos.x-n.pos.x, dz = o.pos.z-n.pos.z;
      if(dx*dx+dz*dz>500.f*500.f || std::fabs(o.pos.y-n.pos.y)>150.f) continue;
      n.chatWith = int(k); o.chatWith = int(self);
      n.chatLeader = true; o.chatLeader = false;
      n.chatT = o.chatT = 90.f+lifeRnd()*90.f;
      n.chatTurnT = 0.5f; o.chatTurnT = 3.5f;
      if(onLog) onLog("smalltalk: " + n.e.name + " (leader) and " + o.e.name + " at their Smalltalk points, " +
                      std::to_string(int(std::sqrt(dx*dx+dz*dz))) + " cm apart (ZS_HangAround -> ZS_Smalltalk)");
      break;
      }
    }
  // chatting: facing the other, now one now the other moves the hands
  if(n.chatWith>=0) {
    Npc* o = size_t(n.chatWith)<npcs.size() ? &npcs[size_t(n.chatWith)] : nullptr;
    const float ox = o ? o->pos.x-n.pos.x : 0, oz = o ? o->pos.z-n.pos.z : 0;
    n.chatT -= dt;
    if(o==nullptr || n.chatT<=0 || o->chatWith!=int(self) || o->walk!=2 || !idleOne(*o) || ox*ox+oz*oz>400.f*400.f) {
      if(o && o->chatWith==int(self)) { o->chatWith = -1; o->idleT = 10.f+lifeRnd()*20.f; }
      n.chatWith = -1;
      n.idleT = 10.f+lifeRnd()*20.f;
      return;
      }
    const float y = std::atan2(ox,oz);
    if(std::fabs(std::remainder(y-n.yaw,6.2831853f))>0.2f && !n.turning) { n.yawTarget = y; n.turning = true; }
    n.chatTurnT -= dt;
    if(n.chatTurnT<=0 && n.ch && (o->ch==nullptr || o->ch->talkLeft<=0.f)) {
      // ZS_Smalltalk_Leader_Loop (0x100a02e0): _AI_SaySVM with one of the lines Smalltalk_00..09 of its voice, each
      // of the ten once before any again (0x1000b6a0), then a wait of 3000 + 88 * (0..8) ms. Ours: the two speak in
      // turn (the partner's own lines in _Partner_Loop are not read), and only near the hero (the sound fades out
      // at 25 m anyway)
      n.ch->talkLeft = 2.f+lifeRnd()*1.5f;
      n.chatTurnT = n.ch->talkLeft+3.f+0.088f*float(int(lifeRnd()*9.f));
      if(near && !n.voice.empty()) {
        if((n.smalltalkUsed&0x3ff)==0x3ff) n.smalltalkUsed = 0;
        int pick = int(lifeRnd()*10.f)%10;
        while(n.smalltalkUsed&(1u<<pick)) pick = (pick+1)%10;
        n.smalltalkUsed |= uint16_t(1u<<pick);
        shouts.push_back({n.voice,"smalltalk_0" + std::to_string(pick),n.pos});
        }
      }
    return;
    }
  if(n.idleT<0) n.idleT = 5.f+lifeRnd()*40.f;          // the first choice at different times for each
  n.idleT -= dt;
  if(n.idleT>0) return;
  n.idleT = 20.f+lifeRnd()*40.f;
  const float h = hourNow;
  if(n.seat>=0) {
    // sat long enough: back to where it stood
    n.seatT -= 20.f;
    if(n.seatT>0 && h>=6.f) return;
    leaveSeat(n);
    n.action = 0;
    n.task = "ZS_HangAround"; n.taskSub = "Stand";
    n.target = n.idleBack; n.targetYaw = n.idleBackYaw;
    const float dx = n.target.x-n.pos.x, dz = n.target.z-n.pos.z;
    if(!near || dx*dx+dz*dz<60.f*60.f) {
      if(!near) { n.pos = n.target; n.yaw = n.yawTarget = n.targetYaw; }
      n.arrivedHour = h;
      placeNpc(n);
      }
    else { n.walk = 1; n.route = navRoute(n.pos,n.target); n.routeAt = 0; }
    if(near && onLog) onLog("life: " + n.e.name + " gets up");
    return;
    }
  if(h<6.f) return;
  const float pick = lifeRnd();
  if(pick<0.45f) {
    const int k = freeSeat(n,2000.f);
    if(k<0) return;                                   // none free: it stays standing
    auto& st = seats[size_t(k)];
    st.user = int(self);
    n.seat = k;
    n.seatT = 60.f+lifeRnd()*120.f;
    n.idleBack = n.pos; n.idleBackYaw = n.yaw;
    n.task = "ZS_HangAround";
    n.taskSub = st.use==83 ? "Stool" : st.use==84 ? "Bench" : "SitGround";
    n.action = taskMotion(st.use==83 ? "sitstool" : st.use==84 ? "sitbench" : "sitground");
    if(n.action<=0) n.action = taskMotion("sitbench");
    n.target = st.pos; n.targetYaw = st.yaw;
    const float dx = n.target.x-n.pos.x, dz = n.target.z-n.pos.z;
    if(!near || dx*dx+dz*dz<60.f*60.f) {
      n.pos = n.target; n.yaw = n.yawTarget = n.targetYaw; n.turning = false;
      n.arrivedHour = h;
      placeNpc(n);
      }
    else { n.walk = 1; n.route = navRoute(n.pos,n.target); n.routeAt = 0; }
    if(near && onLog)
      onLog("life: " + n.e.name + " to the " + n.taskSub + " " + st.name + ", " + std::to_string(int(std::sqrt(dx*dx+dz*dz))) + " cm");
    return;
    }
  if(pick<0.8f && near) {
    // one standing about near it: a chat (ZS_Smalltalk)
    for(size_t k=0; k<npcs.size(); ++k) {
      auto& o = npcs[k];
      if(k==self || o.chatWith>=0 || o.walk!=2 || o.seat>=0 || o.action>0 || !o.ch || !idleOne(o)) continue;
      const float dx = o.pos.x-n.pos.x, dz = o.pos.z-n.pos.z;
      if(dx*dx+dz*dz>300.f*300.f || std::fabs(o.pos.y-n.pos.y)>100.f) continue;
      n.chatWith = int(k); o.chatWith = int(self);
      n.chatT = o.chatT = 20.f+lifeRnd()*30.f;
      n.chatTurnT = 0.5f; o.chatTurnT = 3.f;
      if(onLog) onLog("life: " + n.e.name + " and " + o.e.name + " chat (ZS_Smalltalk)");
      return;
      }
    }
  }

bool World::seatedMotion(int m) const {
  if(m<=0) return false;
  if(m==npcSitBench || m==npcSitGround || m==npcSleepBed || m==npcSleepGround) return true;
  for(const char* a:{"sitstool","sitthrone","kneel"})
    if(auto it = npcTaskMotion.find(a); it!=npcTaskMotion.end() && it->second==m) return true;
  return false;
  }

int World::taskMotion(const char* act) const {
  if(act==nullptr) return 0;
  const std::string a = act;
  if(a=="sitbench")    return npcSitBench>=0    ? npcSitBench    : 0;
  if(a=="sitground")   return npcSitGround>=0   ? npcSitGround   : 0;
  if(a=="sleepbed")    return npcSleepBed>=0    ? npcSleepBed    : 0;
  if(a=="sleepground") return npcSleepGround>=0 ? npcSleepGround : 0;
  auto it = npcTaskMotion.find(a);
  return it!=npcTaskMotion.end() ? it->second : 0;
  }

// SelectRoutineTask (Script_Game.dll 0x100a9440), after its checks of the arena, the guide, the party and the
// travellers: the state by the use of the destination point (gEInteractionUseType, index use-57 into its table).
// The part of the state (sub) is what the state does at such a point (ZS_Smith_Anvil, ZS_HangAround_Bench ...);
// act is the motion we play there (the word of its file; a guess where the state picks among several: guard and
// trader stand, the boss stands with the hands on the hips, the shrine kneels)
std::string World::routineTask(const std::string& kind, int use, std::string& sub, const char*& act) {
  sub.clear();
  act = nullptr;
  if(!kind.empty() && kind!="orc") {
    // the creatures: sleeping on the ground, roaming / eating, else ambient
    if(use==75)               { sub = "SleepGround"; act = "sleepground"; return "ZS_AnimalSleep"; }
    if(use==103 || use==109)  { sub = "Roam"; return "ZS_Monster"; }
    return "ZS_Ambient";
    }
  const bool orc = kind=="orc";
  // the orcs do no work of the men: hanging around instead; their drums, dance and boulder are a party
  if(orc && ((use>=65 && use<=73) || (use>=76 && use<=78) || use==82)) return "ZS_HangAround";
  if(orc && use==98)  { sub = "OrcDance";   act = "orcdance"; return "ZS_OrcParty"; }
  if(orc && use==100) { sub = "OrcDrum";    act = "orcdrum";  return "ZS_OrcParty"; }
  if(orc && use==102) { sub = "OrcBoulder";                   return "ZS_OrcParty"; }
  switch(use) {
    case 57:  sub = "Anvil";       act = "anvil";            return "ZS_Smith";
    case 58:  sub = "Forge";       act = "forge";            return "ZS_Smith";
    case 59:                       act = "grindstone";       return "ZS_Grind";
    case 60:                       act = "cauldron";         return "ZS_Cook";
    case 61:                       act = "barbecue";         return "ZS_Barbecue";
    case 62:  sub = "Alchemy";     act = "alchemy";          return "ZS_Alchemy";
    case 63:  sub = "Bookshelf";   act = "bookstand";        return "ZS_Study";      // (no motion of a shelf: the stand's)
    case 64:  sub = "Bookstand";   act = "bookstand";        return "ZS_Study";
    case 65: case 66:                                        return "ZS_CarryStones";
    case 67:  sub = "PickOre";     act = "pickore";          return "ZS_Digger";
    case 68:  sub = "PickGround";  act = "pickground";       return "ZS_Digger";
    case 69:  sub = "DigGround";   act = "digground";        return "ZS_Digger";
    case 70:  sub = "FieldWork";   act = "fieldwork";        return "ZS_Farmer";
    case 71:  sub = "Repair";      act = "repair";           return "ZS_Woodwork";
    case 72:  sub = "SawLog";      act = "sawlog";           return "ZS_Woodwork";
    case 73:                       act = "lumberjack";       return "ZS_Lumberjack";
    case 74:  sub = "Bed";         act = "sleepbed";         return "ZS_Sleep";
    case 75:  sub = "Ground";      act = "sleepground";      return "ZS_Sleep";
    case 76:  sub = "CleanFloor";  act = "cleanfloor";       return "ZS_SlaveBabe";
    case 77:  sub = "Dance";       act = "dance";            return "ZS_SlaveBabe";
    case 78:  sub = "FanBoss";     act = "fan";              return "ZS_SlaveBabe";
    case 79:  sub = "Stand";       act = "handsonhips";      return "ZS_Boss";
    case 80:  sub = "Throne";      act = "sitthrone";        return "ZS_Boss";
    case 81:  sub = "Pace";                                  return "ZS_Boss";
    case 82:                       act = "lute";             return "ZS_Bard";
    case 83:  sub = "Stool";       act = "sitstool";         return "ZS_HangAround";
    case 84:  sub = "Bench";       act = "sitbench";         return "ZS_HangAround";
    case 85:  sub = "Waterpipe";   act = "waterpipe";        return "ZS_HangAround";
    case 86:  sub = "WaterBarrel"; act = "drinkwaterbarrel"; return "ZS_HangAround";
    case 88: case 89: case 90:
              sub = "SitGround";   act = "sitground";        return "ZS_HangAround";
    case 92:                                                 return "ZS_Preach";
    case 94:  sub = "Stand";                                 return "ZS_HangAround";
    case 95:                                                 return "ZS_Guard";
    case 96:  sub = "Stand";                                 return "ZS_Trader";
    case 97:  sub = "Listener";    act = "listen";           return "ZS_HangAround";
    case 98:                       act = "orcdance";         return "ZS_HangAround";
    case 99:                       act = "stoneplate";       return "ZS_HangAround";
    case 100:                      act = "orcdrum";          return "ZS_HangAround";
    case 105: sub = "Pee";         act = "pee";              return "ZS_HangAround";
    case 106: sub = "Chest";       act = "openchest";        return "ZS_HangAround";
    case 107: sub = "Shrine";      act = "kneel";            return "ZS_Pray";
    case 108:                                                return "ZS_RunToAttackPoint";
    default:                                                 return "ZS_HangAround";
    }
  }

bool World::setRoutine(size_t i, const std::string& name, std::string& why, bool now) {
  if(i>=npcs.size()) { why = "no such person"; return false; }
  auto& n = npcs[i];
  int idx = -1;
  for(size_t r=0; r<n.e.routines.size(); ++r)
    if(g3::lowerName(n.e.routines[r])==g3::lowerName(name)) idx = int(r);
  if(idx<0) {
    why = "no routine " + name + " (it has:";
    for(auto& r:n.e.routines) why += " " + r;
    why += ")";
    return false;
    }
  n.routine = idx;
  // its points of that routine: in the files of the towns its name speaks of (Reddock, Gotha_Prison: gotha) and of
  // its own town; the navigation and the seats of those towns come with them
  std::vector<std::string> guids;
  for(int k=0; k<3; ++k)
    if(size_t(idx)<n.e.points[k].size()) {
      // one place may serve for work, rest and sleep (Braga_Diego): each GUID once, or the search never ends
      const auto& g = n.e.points[k][size_t(idx)];
      if(std::find(guids.begin(),guids.end(),g)==guids.end()) guids.push_back(g);
      }
  std::vector<std::string> towns;
  {
    std::string l = g3::lowerName(name);
    size_t a = 0;
    while(a<=l.size()) { size_t b = l.find('_',a); if(b==std::string::npos) b = l.size(); if(b>a) towns.push_back(l.substr(a,b-a)); a = b+1; }
    // and its words by capitals (GothaPrison: gotha, prison)
    const std::string& o = n.e.routines[size_t(idx)];
    std::string w;
    for(size_t c=0; c<=o.size(); ++c) {
      const bool cut = c==o.size() || o[c]=='_' || (std::isupper(static_cast<unsigned char>(o[c])) && !w.empty());
      if(cut) { if(w.size()>=3 && std::find(towns.begin(),towns.end(),w)==towns.end()) towns.push_back(w); w.clear(); }
      if(c<o.size() && o[c]!='_') w += char(std::tolower(static_cast<unsigned char>(o[c])));
      }
    const auto a0 = n.sector.find("_01_"), b0 = n.sector.find("_npc");
    if(a0!=std::string::npos && b0!=std::string::npos && b0>a0+4) towns.push_back(n.sector.substr(a0+4,b0-a0-4));
  }
  std::unordered_map<std::string,g3::GuidEntity> found;
  for(auto& g:guids) { auto k = pointsKnown.find(g); if(k!=pointsKnown.end()) found.emplace(g,k->second); }   // (found before)
  for(auto& t:towns) {
    if(t.size()<3) continue;
    bool any = false;
    for(auto& f:vfs.find("_"+t+"_")) {
      // its places: in the static files of the town (_shyb.node) or among its dynamic entities (.lrentdat; a guess
      // for those not in any node: Braga, Monastery, GothaPrison of the friends)
      const bool node = f.ends_with("_shyb.node"), dyn = f.ends_with(".lrentdat");
      if((!node && !dyn) || f.find("navzone")!=std::string::npos) continue;
      if(node) any = true;
      for(auto& [g,e]:g3::findEntities(vfs.read(f),guids))
        if(found.emplace(g,e).second && dyn && onLog) onLog("routine: point " + e.name + " of " + n.e.name + " in " + f);
      }
    if(any && !placesDone.count(t)) resolvePlaces(t);
    if(found.size()>=guids.size()) break;
    }
  // the dynamic entities of the story (sysdyn_*.lrentdat): the places of the friends after Ardea lie there
  // (Braga_Diego, Milten_Monastery, Gotha_Gorn_Prison)
  if(found.size()<guids.size())
    for(auto& f:vfs.find("sysdyn_")) {
      if(!f.ends_with(".lrentdat")) continue;
      std::vector<std::string> rest;
      for(auto& g:guids) if(!found.count(g)) rest.push_back(g);
      for(auto& [g,e]:g3::findEntities(vfs.read(f),rest))
        if(found.emplace(g,e).second && onLog) onLog("routine: point " + e.name + " of " + n.e.name + " in " + f);
      if(found.size()>=guids.size()) break;
      }
  // not in the files of those towns (Gorn: Reddock - its points lie with FP_Reddock in start_points): the other
  // world files (before, none was found and it went back to its home in Ardea)
  if(found.size()<guids.size()) {
    std::vector<std::string> rest;
    for(auto& g:guids) if(!found.count(g)) rest.push_back(g);
    for(auto& f:vfs.find("_shyb.node")) {
      if(f.find("navzone")!=std::string::npos || f.find("_nav")!=std::string::npos) continue;
      for(auto& [g,e]:g3::findEntities(vfs.read(f),rest)) {
        if(found.emplace(g,e).second && onLog) onLog("routine: point " + e.name + " of " + n.e.name + " in " + f);
        }
      if(found.size()>=guids.size()) break;
      }
    // nor there: the dynamic entities of the whole world (not the lights, effects, maps)
    size_t dynFiles = 0;
    const auto t0 = std::chrono::steady_clock::now();
    rest.clear();
    for(auto& g:guids) if(!found.count(g) && !pointsNowhere.count(g)) rest.push_back(g);
    if(!rest.empty()) {
      for(auto& f:vfs.find(".lrentdat")) {
        bool skip = false;
        for(const char* w:{"_lights_","_vfx","levelmesh","_border_","_map","maps"}) if(f.find(w)!=std::string::npos) skip = true;
        if(skip) continue;
        ++dynFiles;
        for(auto& [g,e]:g3::findEntities(vfs.read(f),rest))
          if(found.emplace(g,e).second && onLog) onLog("routine: point " + e.name + " of " + n.e.name + " in " + f);
        if(found.size()>=guids.size()) break;
        }
      }
    for(auto& g:guids) if(!found.count(g)) pointsNowhere.insert(g);
    if(found.size()<guids.size() && onLog) {
      std::string miss;
      for(auto& g:guids) if(!found.count(g)) miss += " " + g.substr(0,8);
      const long ms = long(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count());
      std::string ts;
      for(auto& t:towns) ts += " " + t;
      onLog("routine: " + n.e.name + " " + name + ": points not in any world file (towns:" + ts + "; " +
            std::to_string(dynFiles) + " dynamic files searched in " + std::to_string(ms) + " ms; not found:" + miss + ")");
      }
    }
  for(auto& [g,e]:found) pointsKnown.emplace(g,e);
  int got = 0;
  for(int k=0; k<3; ++k) {
    auto& p = n.place[k];
    p.ok = false;
    if(size_t(idx)>=n.e.points[k].size()) continue;
    auto it = found.find(n.e.points[k][size_t(idx)]);
    if(it==found.end()) continue;
    p.pos  = Float3{it->second.m[12],it->second.m[13],it->second.m[14]};
    p.yaw  = std::atan2(it->second.m[8],it->second.m[10]);
    p.use  = it->second.use;
    p.name = it->second.name;
    p.ok   = true;
    ++got;
    }
  // its home is now there (a routine of one point: the scripts send it there; planDay walks only with two); with
  // no point found it stays where it is (not back to the home of its old routine)
  bool homeSet = false;
  for(int k:{0,1,2})
    if(n.place[k].ok) { n.home = n.place[k].pos; n.homeYaw = n.place[k].yaw; homeSet = true; break; }
  if(!homeSet) { n.home = n.pos; n.homeYaw = n.yaw; n.placesLooked = true; }
  leaveSeat(n);
  n.follow = 0; n.stayed = false; n.chatWith = -1;
  n.task.clear(); n.taskSub.clear(); n.action = 0;
  n.phase = -1; n.walk = 0;
  if(now) { n.pos = n.home; n.yaw = n.yawTarget = n.homeYaw; n.fileYSet = false; placeNpc(n); }   // (a loaded game)
  int want = 0;
  for(int k=0; k<3; ++k) if(size_t(idx)<n.e.points[k].size()) ++want;     // (its places of work, rest, sleep)
  why = "routine " + n.e.routines[size_t(idx)] + " (" + std::to_string(idx) + "): " + std::to_string(got) + " of " +
        std::to_string(want) + " points found, home " + std::to_string(int(n.home.x)) + "," + std::to_string(int(n.home.z));
  if(onLog) onLog("routine: " + n.e.name + " -> " + why);
  return true;
  }

bool World::setTask(size_t i, const std::string& zs, const std::string& from) {
  if(i>=npcs.size()) return false;
  static const char* states[] = {"ZS_Smith","ZS_Grind","ZS_Cook","ZS_Barbecue","ZS_Alchemy","ZS_Study","ZS_CarryStones",
                                 "ZS_Digger","ZS_Farmer","ZS_Woodwork","ZS_Lumberjack","ZS_Sleep","ZS_SlaveBabe","ZS_Boss",
                                 "ZS_Bard","ZS_HangAround","ZS_Preach","ZS_Guard","ZS_Trader","ZS_Pray","ZS_OrcParty",
                                 "ZS_RunToAttackPoint","ZS_AnimalSleep","ZS_Monster","ZS_Ambient"};
  auto& n = npcs[i];
  if(g3::lowerName(zs)=="zs_standup") {
    // ZS_StandUp (ContinueRoutine for AIMode 8): up from the bench, the bed, the ground - standing where it is
    n.action = 0; n.taskSub.clear();
    if(n.walk==2) n.arrivedHour = hourNow;
    if(onLog) onLog("task: " + n.e.name + " ZS_StandUp, stands (from " + (from.empty() ? std::string("script") : from) + ")");
    return true;
    }
  std::string st;
  for(const char* s:states) if(g3::lowerName(zs)==g3::lowerName(s)) st = s;
  if(st.empty()) return false;
  // its own point of that state (of the three of its routine): it goes there, as the routine would send it
  const Npc::Place* p = nullptr;
  int pk = -1;
  for(int k=0; k<3 && p==nullptr; ++k) {
    if(!n.place[k].ok) continue;
    std::string sub; const char* act = nullptr;
    if(routineTask(n.e.kind,n.place[k].use,sub,act)==st) { p = &n.place[k]; pk = k; }
    }
  n.follow  = 0;
  n.stayed  = false;
  n.task    = st;
  n.taskSub.clear();
  n.action  = 0;
  const float h = hourNow;
  // the phase of the day it is in now: planDay keeps it there until the next one
  n.phase = h<6.f ? 2 : (h<20.f ? 0 : 1);
  if(p) {
    const char* act = nullptr;
    routineTask(n.e.kind,p->use,n.taskSub,act);
    n.action    = std::max(0,taskMotion(act));
    n.target    = p->pos;
    n.targetYaw = p->yaw;
    n.walk      = 1;
    n.route     = navRoute(n.pos,n.target);
    n.routeAt   = 0;
    }
  else {
    // no point of it: the state where it stands (sleeping on the ground, praying on its knees, else standing)
    const char* act = st=="ZS_Sleep" || st=="ZS_AnimalSleep" ? "sleepground" : st=="ZS_Pray" ? "kneel" : nullptr;
    if(act) n.taskSub = st=="ZS_Pray" ? "Shrine" : "Ground";
    n.action    = std::max(0,taskMotion(act));
    n.target    = n.pos;
    n.targetYaw = n.yaw;
    n.walk      = 2;
    n.arrivedHour = h;
    }
  if(onLog)
    onLog("task: " + n.e.name + " " + st + (n.taskSub.empty() ? "" : " (" + n.taskSub + ")") +
          (p ? " -> its point " + std::to_string(pk) + " (use " + std::to_string(p->use) + ")" : " where it stands") +
          ", motion " + std::to_string(n.action) + " (from " + (from.empty() ? std::string("script") : from) + ")");
  return true;
  }

// The story: going with the hero (1), coming to him to speak (2), leading him somewhere (3, waiting when he stays
// behind). Walking near, running farther; straight over the ground (no navigation outside the towns).
// A killed body as a rag doll. In the game ZS_RagDollDead (Script_Game.dll 0x1001c4a0) switches the body to the
// physics of PhysX (gCCharacterMovement_PS::SetMovementMode(14)) and pushes it where the weapon that killed it is
// (PSAnimation::AddForceAtPos: the forward axis of the weapon of the last inflictor times 7000 for one kind of use,
// 10000 for another, 15000 else, at its position); on the PC recording the orc felled by a sword flies back along the
// blow and sprawls on the ground within about a second. Ours, as PhysX is not here: a particle on each node of the
// skeleton (model space - the model stays where the body fell), the bones held at their length (Verlet, the links
// solved over and over), the shoulders and hips held by links between brothers, the joints stiffened a little by
// soft links to the grandparent, gravity, the ground under each particle with friction. The pose is rebuilt from the
// particles: each node turned so its children lie where their particles are. The speeds of the push are guessed (the
// forces of PhysX are in its own units of mass): 300 cm/s for the whole body along the blow, up to 350 cm/s more and
// 120 cm/s up where the blade met it (falling off over 90 cm) - on the PC recording the orc killed by a sword flies
// back about 2 m within half a second.
void World::ragdoll(Npc& n, float dt) {
  auto& c = *n.ch;
  auto& r = c.rag;
  const size_t N = c.skeleton.size();
  if(N<2 || c.mats.size()<N) { r.tried = true; return; }
  // model <-> world (the model: a turn about y and a scale, row vectors)
  g3::Affine M;
  for(int i=0; i<3; ++i) {
    for(int j=0; j<3; ++j) M.r[i][j] = n.model.m[j*4+i];
    M.t[i] = n.model.m[12+i];
    }
  const g3::Affine Mi = g3::affineInverse(M);
  auto xf = [](const g3::Affine& a, const Float3& p) {
    return Float3{a.r[0][0]*p.x+a.r[0][1]*p.y+a.r[0][2]*p.z+a.t[0], a.r[1][0]*p.x+a.r[1][1]*p.y+a.r[1][2]*p.z+a.t[1],
                  a.r[2][0]*p.x+a.r[2][1]*p.y+a.r[2][2]*p.z+a.t[2]};
    };
  auto xd = [](const g3::Affine& a, const Float3& p) {
    return Float3{a.r[0][0]*p.x+a.r[0][1]*p.y+a.r[0][2]*p.z, a.r[1][0]*p.x+a.r[1][1]*p.y+a.r[1][2]*p.z,
                  a.r[2][0]*p.x+a.r[2][1]*p.y+a.r[2][2]*p.z};
    };
  if(r.rest) { c.mats = r.mats; return; }
  // nodes driven by the particles (a root has none: it follows a child)
  auto sim = [&](int i) { return i>=0 && size_t(i)<N && c.skeleton.parentOf(i)>=0; };
  if(!r.on) {
    r.tried = true; r.on = true; r.rest = false; r.t = 0; r.still = 0; r.groundT = 0;
    r.skin0.assign(c.mats.begin(),c.mats.begin()+long(N));
    r.g0.resize(N); r.p0.resize(N); r.kids.assign(N,{}); r.links.clear();
    for(size_t i=0; i<N; ++i) {
      r.g0[i] = c.skeleton.global(c.mats,int(i));
      r.p0[i] = Float3{r.g0[i].t[0],r.g0[i].t[1],r.g0[i].t[2]};
      if(int pa = c.skeleton.parentOf(int(i)); pa>=0 && size_t(pa)<N) r.kids[size_t(pa)].push_back(int(i));
      }
    auto link = [&](int a, int b, float k) { r.links.push_back({a,b,(r.p0[size_t(a)]-r.p0[size_t(b)]).length(),k}); };
    for(size_t i=0; i<N; ++i) {
      const int pa = c.skeleton.parentOf(int(i));
      if(!sim(int(i))) continue;
      if(sim(pa)) {
        link(int(i),pa,1.f);
        if(int gp = c.skeleton.parentOf(pa); sim(gp)) link(int(i),gp,0.25f);
        }
      }
    for(size_t i=0; i<N; ++i) {
      const auto& k = r.kids[i];
      for(size_t a=0; a<k.size(); ++a)
        for(size_t b=a+1; b<k.size(); ++b)
          if(sim(k[a]) && sim(k[b])) link(k[a],k[b],1.f);
      }
    r.p = r.p0; r.prev = r.p0;
    r.floor.assign(N,-1e9f);
    // the push (world speeds, cm/s), turned into model space
    const float sc = std::max(0.01f,n.scale);
    Float3 dir = n.hitPtOk ? n.hitSwing : Float3{n.hitDirX,0,n.hitDirZ};
    dir.y = 0; dir = normalize(dir);
    const Float3 at = n.hitPtOk ? n.hitPt : n.pos+Float3{0,110.f*sc,0};
    const float h0 = 1.f/60.f;
    float vMax = 0;
    for(size_t i=0; i<N; ++i) {
      const Float3 w = xf(M,r.p0[i]);
      const float f = std::max(0.f,1.f-(w-at).length()/90.f);
      const Float3 vw = dir*(300.f+350.f*f)+Float3{0,120.f*f,0};
      vMax = std::max(vMax,vw.length());
      r.prev[i] = r.p0[i]-xd(Mi,vw)*h0;
      }
    if(onLog) onLog("ragdoll: " + n.e.name + " (ZS_RagDollDead: " + std::to_string(N) + " nodes, " + std::to_string(r.links.size()) +
                    " links) pushed up to " + std::to_string(int(vMax)) + " cm/s " + (n.hitPtOk ? "where the blade met it" : "at the chest") +
                    " along the blow");
    n.hitPtOk = false;
    }
  // the step: substeps of at most 1/60 s
  dt = std::min(dt,0.05f);
  r.t += dt;
  r.groundT -= dt;
  if(r.groundT<=0) {
    r.groundT = 0.1f;
    for(size_t i=0; i<N; ++i) {
      if(!sim(int(i))) continue;
      const Float3 w = xf(M,r.p[i]);
      float gy = 0;
      if(groundHeight(w.x,w.z,w.y+80.f,gy)) r.floor[i] = xf(Mi,Float3{w.x,gy,w.z}).y+3.f/std::max(0.01f,n.scale);
      }
    }
  const Float3 g = xd(Mi,Float3{0,-981.f,0});
  const int steps = std::max(1,int(std::ceil(dt*60.f-1e-3f)));
  const float h = dt/float(steps);
  std::vector<Float3> before = r.p;
  for(int s=0; s<steps; ++s) {
    for(size_t i=0; i<N; ++i) {
      if(!sim(int(i))) continue;
      const Float3 v = r.p[i]-r.prev[i];
      r.prev[i] = r.p[i];
      r.p[i] = r.p[i]+v*0.995f+g*(h*h);
      }
    for(int it=0; it<8; ++it) {
      for(const auto& l:r.links) {
        Float3 d = r.p[size_t(l.b)]-r.p[size_t(l.a)];
        const float len = d.length();
        if(len<1e-4f) continue;
        const float k = (len-l.len)/len*0.5f*l.k;
        r.p[size_t(l.a)] = r.p[size_t(l.a)]+d*k;
        r.p[size_t(l.b)] = r.p[size_t(l.b)]-d*k;
        }
      for(size_t i=0; i<N; ++i) {
        if(!sim(int(i)) || r.p[i].y>=r.floor[i]) continue;
        r.p[i].y = r.floor[i];
        // friction on the ground: most of the sliding lost
        r.prev[i].x = r.p[i].x-(r.p[i].x-r.prev[i].x)*0.6f;
        r.prev[i].z = r.p[i].z-(r.p[i].z-r.prev[i].z)*0.6f;
        if(r.prev[i].y<r.p[i].y) r.prev[i].y = r.p[i].y;
        }
      }
    }
  float moved = 0;
  for(size_t i=0; i<N; ++i) if(sim(int(i))) moved = std::max(moved,(r.p[i]-before[i]).length());
  // the pose: each node driving children turned (two children: its whole frame; one: the shortest turn) and moved
  // to its particle; the others carried along by their parent (a root by its first driving child)
  auto fromTo = [](Float3 a, Float3 b) {
    g3::Affine R;
    a = normalize(a); b = normalize(b);
    const Float3 v = cross(a,b);
    const float co = dot(a,b);
    if(co<-0.9999f) return R;     // (turned right round: not in one step of a body)
    const float k = 1.f/(1.f+co);
    const float vx[3][3] = {{0,-v.z,v.y},{v.z,0,-v.x},{-v.y,v.x,0}};
    for(int i=0; i<3; ++i)
      for(int j=0; j<3; ++j) {
        float s = 0;
        for(int q=0; q<3; ++q) s += vx[i][q]*vx[q][j];
        R.r[i][j] = (i==j ? 1.f : 0.f)+vx[i][j]+s*k;
        }
    return R;
    };
  auto frame = [](Float3 a, Float3 b, float F[3][3]) {
    const Float3 e1 = normalize(a), e3n = cross(a,b);
    if(e3n.length()<1e-3f*a.length()*b.length()) return false;
    const Float3 e3 = normalize(e3n), e2 = cross(e3,e1);
    const Float3 e[3] = {e1,e2,e3};
    for(int j=0; j<3; ++j) { F[0][j] = e[j].x; F[1][j] = e[j].y; F[2][j] = e[j].z; }
    return true;
    };
  std::vector<g3::Affine> delta(N);
  std::vector<char> state(N,0);   // 0 not yet, 1 being made, 2 made
  std::function<const g3::Affine&(int)> make = [&](int i) -> const g3::Affine& {
    auto& D = delta[size_t(i)];
    if(state[size_t(i)]==2 || state[size_t(i)]==1) return D;
    state[size_t(i)] = 1;
    std::vector<int> dk;
    for(int k:r.kids[size_t(i)]) if(sim(k) && (r.p0[size_t(k)]-r.p0[size_t(i)]).length()>0.5f) dk.push_back(k);
    if(sim(i) && !dk.empty()) {
      const Float3 p0 = r.p0[size_t(i)], p1 = r.p[size_t(i)];
      g3::Affine R;
      float F0[3][3], F1[3][3];
      if(dk.size()>=2 && frame(r.p0[size_t(dk[0])]-p0,r.p0[size_t(dk[1])]-p0,F0) && frame(r.p[size_t(dk[0])]-p1,r.p[size_t(dk[1])]-p1,F1)) {
        for(int a=0; a<3; ++a)
          for(int b=0; b<3; ++b) R.r[a][b] = F1[a][0]*F0[b][0]+F1[a][1]*F0[b][1]+F1[a][2]*F0[b][2];
        }
      else {
        Float3 m0{}, m1{};
        for(int k:dk) { m0 = m0+r.p0[size_t(k)]; m1 = m1+r.p[size_t(k)]; }
        R = fromTo(m0*(1.f/float(dk.size()))-p0,m1*(1.f/float(dk.size()))-p1);
        }
      const Float3 rp = xd(R,p0);
      R.t[0] = p1.x-rp.x; R.t[1] = p1.y-rp.y; R.t[2] = p1.z-rp.z;
      D = R;
      }
    else if(int pa = c.skeleton.parentOf(i); pa>=0 && size_t(pa)<N) D = make(pa);
    else {
      for(int k:r.kids[size_t(i)]) if(sim(k)) { D = make(k); break; }
      }
    state[size_t(i)] = 2;
    return D;
    };
  for(size_t i=0; i<N; ++i) {
    make(int(i));
    c.mats[i] = g3::affineMul(delta[i],r.skin0[i]);
    }
  // at rest: hardly moving for half a second, or after 6 s
  r.still = moved*n.scale<2.f*dt ? r.still+dt : 0.f;    // (under 2 cm/s)
  if(r.still>=0.5f || r.t>=6.f) {
    r.rest = true;
    r.mats.assign(c.mats.begin(),c.mats.begin()+long(N));
    if(onLog) {
      float far = 0;
      for(size_t i=0; i<N; ++i) if(sim(int(i))) far = std::max(far,(r.p[i]-r.p0[i]).length()*n.scale);
      onLog("ragdoll: " + n.e.name + " at rest after " + std::to_string(r.t).substr(0,4) + " s (moved up to " +
            std::to_string(int(far)) + " cm)");
      }
    }
  }

// The shoulders turned by a blow of the hero (the player, from the PC: the blade drives the body before it and the
// one struck takes it in the shoulders, turned about 45 degrees away from the blade). Over the pose of its motion
// (the reeling, the falling) the nodes of the spine are turned about the upright axis, the turn shared out among them
// from the root up (each node turns all that hangs below it: chest, arms, head, the weapon in the hand), the way the
// blade went. 45 degrees at most (the player), the top of the body bent 15 degrees back along the push; rising in
// 0.07 s, held to 0.15 s, gone by 0.6 s (ours, guessed).
// A skeleton without nodes named *spine* is not turned.
void World::turnShoulders(Npc& n, float dt) {
  (void)dt;
  auto& c = *n.ch;
  const size_t N = c.skeleton.size();
  if(!c.spineDone) {
    c.spineDone = true;
    for(size_t i=0; i<N; ++i) {
      std::string nm = c.skeleton.nodeName(int(i));
      for(auto& ch:nm) ch = char(std::tolower(uint8_t(ch)));
      if(nm.find("spine")!=std::string::npos) c.spine.push_back(int(i));
      }
    // from the root up: by depth
    auto depth = [&](int i) { int d = 0; while((i = c.skeleton.parentOf(i))>=0) ++d; return d; };
    std::sort(c.spine.begin(),c.spine.end(),[&](int a, int b) { return depth(a)<depth(b); });
    c.spineSub.assign(c.spine.size(),{});
    for(size_t j=0; j<c.spine.size(); ++j)
      for(size_t i=0; i<N; ++i)
        for(int k=int(i); k>=0; k=c.skeleton.parentOf(k))
          if(k==c.spine[j]) { c.spineSub[j].push_back(int(i)); break; }
    if(onLog) onLog("shoulders of " + n.e.name + ": " + std::to_string(c.spine.size()) + " spine nodes" +
                    (c.spine.empty() ? " (not turned)" : ""));
    }
  if(c.spine.empty() || c.mats.size()<N) return;
  const float t = n.shoulderT;
  auto ss = [](float u) { u = std::clamp(u,0.f,1.f); return u*u*(3.f-2.f*u); };
  const float e = t<0.07f ? ss(t/0.07f) : t<0.15f ? 1.f : 1.f-ss((t-0.15f)/0.45f);
  const float a = n.shoulderSign*0.785398f*e/float(c.spine.size());
  if(std::fabs(a)<1e-4f) return;
  // and bent back along the push (15 degrees at the lowest node of the spine: the top of the body goes with the
  // blade; on the PC recording the chest of the orc gives way before the legs): about up x push, in model space
  {
    const float* m = n.model.m;
    float dx = n.hitSwing.x*m[0]+n.hitSwing.z*m[2], dz = n.hitSwing.x*m[8]+n.hitSwing.z*m[10];
    const float dl = std::hypot(dx,dz);
    if(dl>1e-4f) {
      dx /= dl; dz /= dl;
      const float b = 0.2618f*e, cb = std::cos(b), sb = std::sin(b);
      const float ax[3] = {dz,0,-dx};    // up x push: a turn about it leans the top towards the push
      g3::Affine T;
      for(int i=0; i<3; ++i)
        for(int j=0; j<3; ++j) {
          const float kx[3][3] = {{0,-ax[2],ax[1]},{ax[2],0,-ax[0]},{-ax[1],ax[0],0}};
          T.r[i][j] = (i==j ? cb : 0.f)+sb*kx[i][j]+(1.f-cb)*ax[i]*ax[j];
          }
      const g3::Vec3 p = c.skeleton.position(c.mats,c.spine[0]);
      const float pv[3] = {p.x,p.y,p.z};
      for(int i=0; i<3; ++i) T.t[i] = pv[i]-(T.r[i][0]*pv[0]+T.r[i][1]*pv[1]+T.r[i][2]*pv[2]);
      for(int i:c.spineSub[0]) c.mats[size_t(i)] = g3::affineMul(T,c.mats[size_t(i)]);
      }
  }
  const float co = std::cos(a), si = std::sin(a);
  for(size_t j=0; j<c.spine.size(); ++j) {
    const g3::Vec3 p = c.skeleton.position(c.mats,c.spine[j]);
    // about the upright axis through the node: p' = R (x - p) + p
    g3::Affine T;
    T.r[0][0] = co;  T.r[0][2] = si;
    T.r[2][0] = -si; T.r[2][2] = co;
    T.t[0] = p.x-(co*p.x+si*p.z);
    T.t[2] = p.z-(-si*p.x+co*p.z);
    for(int i:c.spineSub[j]) c.mats[size_t(i)] = g3::affineMul(T,c.mats[size_t(i)]);
    }
  }

// ZS_RansackBody of Script_Game.dll (0x1001f7c0; the wish to: WantToRansack 0x100117c0, after ZS_Attack_End
// 0x1001a610). The log of the PC game (tools/g3logger, the raid on Ardea): Milten, 0.16 s after the orc he fought
// fell, SetTask ZS_RansackBody with the body as target, _AI_Goto_Ext to it; there (OnRansackBody 0x1001fd70) the
// motion of gEAction 66 phase 4 (down on the knees), the gold of the body taken (It_Gold), RansackGold_00..02 said,
// or ShitNoGold with none; phase 6 (up); then ZS_ObserveSuspect -> ContinueRoutine -> ZS_HangAround.
// WantToRansack: the body down and not ransacked yet (PSNpc::PropertyRansacked), set ransacked at once.
// Guessed here: who ransacks (the friends of the hero, the men of Ardea, his companions: those that fought at his
// side), the bodies (people and orcs that were against them), 15 m round it, 3 s on the knees, the kneeling motion
// of praying for gEAction 66 (its motion name is not read).
bool World::ransackStep(Npc& n, float dt, bool near) {
  const size_t self = size_t(&n-npcs.data());
  if(n.ransack<0) {
    if(!near || n.hostile || !(n.ally || n.militia || n.follow==1) || n.seat>=0) return false;
    n.ransackLookT -= dt;
    if(n.ransackLookT>0) return false;
    n.ransackLookT = 1.f;
    int best = -1;
    float bestD = 1500.f*1500.f;
    for(size_t k=0; k<npcs.size(); ++k) {
      const auto& b = npcs[k];
      if(k==self || !b.down() || b.ransacked || b.looted || !(b.e.kind.empty() || b.e.kind=="orc")) continue;
      if(!(b.hostile || b.e.kind=="orc")) continue;                     // not one of their own
      const float dx = b.pos.x-n.pos.x, dz = b.pos.z-n.pos.z;
      if(std::fabs(b.pos.y-n.pos.y)>200.f || dx*dx+dz*dz>=bestD) continue;
      bool fighting = false;                                            // a foe still standing near: not yet
      for(const auto& o:npcs)
        if(&o!=&n && o.hostile && !o.down() && !o.off) {
          const float ox = o.pos.x-n.pos.x, oz = o.pos.z-n.pos.z;
          if(ox*ox+oz*oz<1500.f*1500.f) { fighting = true; break; }
          }
      if(fighting) return false;
      best = int(k); bestD = dx*dx+dz*dz;
      }
    if(best<0) return false;
    npcs[size_t(best)].ransacked = true;          // (WantToRansack sets it at once: one ransacker for a body)
    n.ransack = best; n.ransackT = 0;
    leaveSeat(n); n.chatWith = -1; n.action = 0;
    n.walk = 1; n.route.clear(); n.routeAt = 0;
    n.task = "ZS_RansackBody"; n.taskSub.clear();
    if(onLog) onLog("ransack: " + n.e.name + " goes to the body of " + npcs[size_t(best)].e.name + ", " +
                    std::to_string(int(std::sqrt(bestD))) + " cm (ZS_RansackBody)");
    }
  auto& b = npcs[size_t(n.ransack)];
  auto done = [&]() {
    n.ransack = -1; n.ransackT = 0; n.action = 0; n.walk = 2;
    n.task = "ZS_HangAround"; n.taskSub = "Stand";
    n.phase = -1;                                 // ContinueRoutine: its day again (back to its point)
    n.ransackLookT = 2.f;
    };
  if(n.hostile || n.fight!=0 || !b.down()) { done(); return false; }
  const float dx = b.pos.x-n.pos.x, dz = b.pos.z-n.pos.z, d = std::sqrt(dx*dx+dz*dz);
  if(n.walk!=2) {
    // _AI_Goto_Ext to the body (walking: no jump to it, a body out of reach is left after 12 s)
    n.ransackT += dt;
    if(!near || n.ransackT>12.f) { if(onLog) onLog("ransack: " + n.e.name + " does not reach the body of " + b.e.name); done(); return true; }
    if(d>80.f) {
      const Float3 goal{b.pos.x-dx/d*70.f,b.pos.y,b.pos.z-dz/d*70.f};
      moveTo(n,goal,std::min(150.f*dt,d-70.f));
      float gy = 0;
      if(groundHeight(n.pos.x,n.pos.z,std::max(n.pos.y,goal.y)+120.f,gy) && gy-n.pos.y<160.f) n.pos.y = gy;
      n.turning = true;
      placeNpc(n);
      return true;
      }
    n.walk = 2; n.ransackT = 0;
    n.yawTarget = std::atan2(dx,dz); n.turning = true;
    n.action = std::max(0,taskMotion("kneel"));
    return true;
    }
  n.ransackT += dt;
  if(n.ransackT<3.f) return true;
  // OnRansackBody: the gold of the body to it (taken from what the hero would find on it), and its words
  (void)lootNpc(size_t(n.ransack));           // (made now if the hero has not looked yet)
  int gold = 0;
  auto& bl = b.loot;
  for(auto it = bl.begin(); it!=bl.end();) {
    if(g3::lowerName(it->first)=="it_gold") { gold += it->second; it = bl.erase(it); } else ++it;
    }
  if(!n.voice.empty())
    shouts.push_back({n.voice,gold>0 ? "ransackgold_0" + std::to_string(int(lifeRnd()*3.f)%3) : std::string("shitnogold"),n.pos});
  if(onLog) onLog("ransack: " + n.e.name + " took " + std::to_string(gold) + " gold from the body of " + b.e.name +
                  (gold>0 ? " (RansackGold)" : " (ShitNoGold)"));
  done();
  return true;
  }

void World::followHero(Npc& n, const Float3& hero, float dt, bool near) {
  const float hx = hero.x-n.pos.x, hz = hero.z-n.pos.z, dh = std::sqrt(hx*hx+hz*hz);
  auto ground = [&]() {
    float gy = 0;
    const float y0 = n.pos.y;
    if(groundHeight(n.pos.x,n.pos.z,n.pos.y+250.f,gy) && std::fabs(gy-n.pos.y)<300.f) n.pos.y = gy;
    else if(groundHeight(n.pos.x,n.pos.z,hero.y+250.f,gy)) n.pos.y = gy;
    // (a jump up or down in one step: through a rock or off it - the log says where)
    if(std::fabs(n.pos.y-y0)>120.f && onLog)
      onLog("walk: " + n.e.name + " jumps " + std::to_string(int(n.pos.y-y0)) + " cm at " + std::to_string(int(n.pos.x)) + "," +
            std::to_string(int(n.pos.z)) + " (hero at y " + std::to_string(int(hero.y)) + ")");
    };
  auto stand = [&]() {
    n.walk = 2; n.action = 0;
    if(dh>1.f) {
      const float y = std::atan2(hx,hz);
      if(std::fabs(std::remainder(y-n.yaw,6.2831853f))>0.15f) { n.yawTarget = y; n.turning = true; }
      }
    placeNpc(n);
    };
  auto go = [&](float gx, float gz, float dist) {
    const bool run = dist>600.f && personFight.run>=0;
    n.walk = run ? 3 : 1;
    const float step = std::min((run ? 400.f : 150.f)*dt,dist);
    const Float3 before = n.pos;
    moveTo(n,Float3{n.pos.x+gx,n.pos.y,n.pos.z+gz},step);
    ground();
    // a step up more than 120 cm (onto a fence, a rock - it climbed them and stood on top) or down more than 250 cm
    // (off a cliff): not taken. It stays, is stuck after a while and goes round (dayStuck, detours)
    if(n.pos.y-before.y>120.f || before.y-n.pos.y>250.f) {
      if(onLog && n.dayStuck<=0.f) onLog("walk: " + n.e.name + " does not take a step of " + std::to_string(int(n.pos.y-before.y)) + " cm at " +
                                           std::to_string(int(n.pos.x)) + "," + std::to_string(int(n.pos.z)));
      n.pos = before;
      }
    n.turning   = true;
    placeNpc(n);
    };
  n.phase = -1;                     // the plan of the day again afterwards
  if(n.follow==4) {
    // going to a place and staying there (the friends to the fire of Ardea after the battle; _AI_Goto_Ext of the
    // scripts)
    const float gx = n.guideTo.x-n.pos.x, gz = n.guideTo.z-n.pos.z, dg = std::sqrt(gx*gx+gz*gz);
    // not getting on (the fire behind sacks and benches): near it, it stays where it is
    if(n.moveSpd<20.f && n.detourT<=0) n.dayStuck += dt; else n.dayStuck = 0;
    if(n.dayStuck>1.5f && (n.dayStuckN<3 || dg>=600.f)) { n.dayStuck = 0; ++n.dayStuckN; startDetour(n,n.guideTo); }
    if(dg<120.f || !near || (n.dayStuck>1.5f && dg<600.f)) {
      n.dayStuckN = 0;
      if(!near) {
        // far from the hero: it is there at once, on the ground of that place (the point may be the height of a
        // flame or of a person)
        n.pos = n.guideTo;
        float gy = 0;
        if(groundHeight(n.pos.x,n.pos.z,n.guideTo.y+300.f,gy) && std::fabs(gy-n.guideTo.y)<1000.f) n.pos.y = gy;
        }
      if(onLog) onLog("follow: " + n.e.name + " at its place " + std::to_string(int(n.pos.x)) + "," + std::to_string(int(n.pos.y)) + "," +
                      std::to_string(int(n.pos.z)) + (near ? "" : " (out of sight)"));
      if(near && dg>=120.f && onLog) onLog("follow: " + n.e.name + " stuck " + std::to_string(int(dg)) + " cm from its place, stays");
      n.dayStuck = 0;
      stayHere(size_t(&n-npcs.data()));
      return;
      }
    go(gx,gz,dg);
    return;
    }
  if(n.follow==3) {
    const float gx = n.guideTo.x-n.pos.x, gz = n.guideTo.z-n.pos.z, dg = std::sqrt(gx*gx+gz*gz);
    // there: within 2.5 m of the place (it went to FP_Reddock itself, up the stairs; before 12 m: it stopped below
    // and the friends' routine took it back). Stuck again and again near it: there too
    if(dg<250.f || (dg<1500.f && n.dayStuckN>=4)) {
      if(!n.arrived && onLog) onLog("guide: " + n.e.name + " arrived, " + std::to_string(int(dg)) + " cm from the place");
      n.arrived = true; stand(); return;
      }
    if(!near)           return;     // far from the hero: it waits for him
    // the hero more than 10 m behind: it waits, facing him, and goes on when he is within 6 m again
    if(dh>1000.f || (n.walk==2 && dh>600.f)) {
      if(n.walk!=2 && onLog) onLog("guide: " + n.e.name + " waits for the hero (" + std::to_string(int(dh/100.f)) + " m)");
      stand(); return;
      }
    // not getting on (a rock, a fence, a tree): round it, as the friends to the fire (StartGuidePlayer walks the
    // navigation of the game; we have none outside the towns)
    if(n.moveSpd<20.f && n.detourT<=0) n.dayStuck += dt; else n.dayStuck = 0;
    if(n.dayStuck>1.5f) {
      n.dayStuck = 0; ++n.dayStuckN;
      // caught again where it was caught before (in front of a house, going back and forth): a point 10 m aside
      // that is free to walk to, then on from there
      const float sx = n.pos.x-n.stuckAt.x, sz = n.pos.z-n.stuckAt.z;
      const bool again = sx*sx+sz*sz<400.f*400.f;
      n.stuckAt = n.pos;
      if(again && n.dayStuckN>=2 && n.roadT<27.f) n.roadT = 0;     // its way runs into something: planned again from here
      if(again && n.dayStuckN>=3 && n.viaT<=0 && dg>1.f) {
        const float ux = gx/dg, uz = gz/dg;
        for(float a : {1.05f,-1.05f,1.9f,-1.9f}) {
          const float c = std::cos(a), sn = std::sin(a);
          const float sgn = ((n.dayStuckN/3)%2==1) ? -1.f : 1.f;
          const float vx = ux*c-uz*sn*sgn, vz = ux*sn*sgn+uz*c;
          Float3 p{n.pos.x+vx*1000.f,n.pos.y,n.pos.z+vz*1000.f};
          float gy = 0;
          if(!groundHeight(p.x,p.z,n.pos.y+300.f,gy) || std::fabs(gy-n.pos.y)>400.f) continue;
          p.y = gy;
          if(findPath(n.pos,p,3000).empty()) continue;
          n.via = p; n.viaT = 10.f;
          if(onLog) onLog("guide: " + n.e.name + " caught again, goes by " + std::to_string(int(p.x)) + "," + std::to_string(int(p.z)));
          break;
          }
        }
      startDetour(n,n.viaT>0 ? n.via : n.roadAt<n.road.size() ? n.road[n.roadAt] : n.guideTo);
      if(onLog) onLog("guide: " + n.e.name + " stuck at " + std::to_string(int(n.pos.x)) + "," + std::to_string(int(n.pos.z)) +
                      ", " + std::to_string(int(dg/100.f)) + " m left, goes round (" + std::to_string(n.dayStuckN) + ")");
      }
    // now and then how far it is yet
    n.guideLogT -= dt;
    if(n.guideLogT<=0) {
      n.guideLogT = 20.f;
      if(onLog) onLog("guide: " + n.e.name + " leads, " + std::to_string(int(dg/100.f)) + " m left");
      }
    // along the roads of the game (as StartGuidePlayer walks the navigation): their points one after another,
    // the last stretch straight to the place
    // planned again every 30 s and when its way ends short of the place (the land far off was not known yet)
    n.roadT -= dt;
    if(!n.roadFixed && (n.roadT<=0 || (n.roadAt>=n.road.size() && dg>3000.f && n.roadT<25.f))) {
      const bool first = n.road.empty() && n.roadAt==0;
      n.roadT = 30.f;
      n.road = first ? roadRoute(n.pos,n.guideTo) : std::vector<Float3>{};
      if(n.road.size()<2) n.road = longPath(n.pos,n.guideTo);
      n.roadAt = 0;
      if(onLog) onLog("guide: " + n.e.name + (n.road.empty() ? std::string(" no way, straight") :
                      " way of " + std::to_string(n.road.size()) + " points"));
      if(n.road.empty()) n.roadAt = 1;
      }
    while(n.roadAt<n.road.size()) {
      const Float3& r = n.road[n.roadAt];
      const float rx = r.x-n.pos.x, rz = r.z-n.pos.z;
      // passed it (near, or the next one nearer than it)
      if(rx*rx+rz*rz<300.f*300.f) { ++n.roadAt; continue; }
      break;
      }
    if(n.viaT<=0 && n.roadAt<n.road.size()) {
      const Float3& r = n.road[n.roadAt];
      const float rx = r.x-n.pos.x, rz = r.z-n.pos.z;
      go(rx,rz,std::max(std::sqrt(rx*rx+rz*rz),700.f));
      return;
      }
    if(n.viaT>0) {
      n.viaT -= dt;
      const float vx = n.via.x-n.pos.x, vz = n.via.z-n.pos.z, dv = std::sqrt(vx*vx+vz*vz);
      if(dv<120.f) n.viaT = 0;
      else { go(vx,vz,std::max(dv,700.f)); return; }
      }
    go(gx,gz,dg);
    return;
    }
  const float stop = n.follow==2 ? 170.f : 320.f;
  if(!near || dh>4000.f) {
    // left far behind (a teleport, a long run): beside the hero again
    if(dh>1.f) { n.pos.x = hero.x-hx/dh*300.f; n.pos.z = hero.z-hz/dh*300.f; }
    n.pos.y = hero.y;
    ground();
    stand();
    return;
    }
  if(dh>stop+(n.walk==2 ? 120.f : 0.f)) go(hx,hz,dh);
  else                                  stand();
  }

void World::heroKnockDown(bool killed) {
  if(!heroAnim) return;
  auto& a = *heroAnim;
  // which side: the blow from behind (it went the way he faces) - down forward, where all of that side is there
  const bool behind = heroHitDir.x*heroModel.m[8]+heroHitDir.z*heroModel.m[10]>0.3f;
  a.downBack = behind && a.knockB>=0 && a.lieB>=0 && (killed ? a.dieB>=0 : a.getUpB>=0);
  a.react = killed ? 5 : 2;
  if(onLog && debugFight) onLog(std::string(killed ? "hero falls dead" : "hero knocked down") + (a.downBack ? " (forward, from behind)" : ""));
  // beaten down: carried back along the blow as far as the falling motion says (150 cm over 1.2 s), then lies
  heroKnockT = 0;
  if(const int k = a.downBack ? a.knockB : a.knock; k>=0) {
    const auto& mo = *heroAnim->motions[size_t(k)];
    if(mo.move>0 && mo.duration>0.05f) {
      heroKnockV = {heroHitDir.x*fallCarry(mo.move)/mo.duration,0,heroHitDir.z*fallCarry(mo.move)/mo.duration};
      heroKnockT = mo.duration;
      }
    }
  // the orcs of a town he provoked have beaten him: they leave it at that (no battle for the town)
  // The nearest of them says why (StartSayAttackEnd of Script_Game.dll 0x10050cf0, by gEAttackReason): 9
  // ReactToDamage NeverHitMeAgain, 6 ReactToWeapon YouBetterShouldHaveListened, 2 Livestock YouLearnedALesson
  {
    const Npc* said = nullptr;
    float best = 1e30f;
    for(auto& n:npcs) {
      if(!n.provoked || n.down() || n.voice.empty() || !n.e.kind.empty()) continue;
      if(n.attackReason!=9 && n.attackReason!=6 && n.attackReason!=2) continue;
      const float dx = n.pos.x-heroModel.m[12], dz = n.pos.z-heroModel.m[14];
      if(dx*dx+dz*dz<best) { best = dx*dx+dz*dz; said = &n; }
      }
    if(said) shouts.push_back({said->voice,said->attackReason==9 ? "neverhitmeagain" :
                                           said->attackReason==6 ? "youbettershouldhavelistened" : "youlearnedalesson",said->pos});
  }
  for(auto& n:npcs)
    if(n.provoked) {
      n.foughtHero = true;
      n.attackReason = 0;
      n.warn = 0;
      n.provoked = false;
      n.hostile  = false;
      n.foe = -2;
      if(!n.down()) { n.fight = 0; if(n.ch) n.ch->cur = 0; }
      }
  }

// ZS_ReactToWeapon of Script_Game.dll (0x10021200 .. 0x10021dd0), sent by AssessWarn (0x100318c0): a humanoid
// within 1000 cm (the constant at 0x10107588) of the hero with a dangerous weapon in his hand
//  - ZS_ReactToWeapon: stands up, turns to him, says WeaponDown (LookingForTroubleAgain when it fought him before:
//    LastFightAgainstPlayer), state ZS_ReactToWeapon_WaitForSecondWarn;
//  - after 4 s of the state (GetStateTime, 0x10107698): his weapon put away - WiseMove, the end; else
//    ISaidWeaponDown, the others near warned (SendPerceptionWarn), state ZS_ReactToWeapon_WaitForAttack;
//  - after 4 s more: put away - WiseMove; else AssessTarget with gEAttackReason 6 ReactToWeapon: it attacks him.
// Ours: one voice at a time (each of the people near would say it at once: a choir of WeaponDown), at least 1.5 s
// apart; a person sitting or lying looks on without getting up; a bystander of a fight with the hero says
// ThereIsAFight (ZS_WatchFight) at most every 8 s. The perception of the game (its senses, walls) is not read:
// within 10 m it sees him.
void World::reactToWeapon(float dt, const Float3& hero) {
  if(!combatOn) return;     // (fighting switched off: no warnings that end in an attack)
  warnShoutT += dt;
  fightWatchT += dt;
  const bool armed = heroArmed() && heroWeapon!=nullptr;
  static uint32_t rng = 12345u;
  auto rnd = [&]() { rng = rng*1664525u+1013904223u; return float(rng>>8)/float(1u<<24); };
  auto say = [&](Npc& n, const char* key) {
    if(n.voice.empty() || warnShoutT<1.5f) return;
    shouts.push_back({n.voice,key,n.pos});
    warnShoutT = 0;
    };
  // (IsHumanoid: people, and the orcs of a town at peace; the people of Ardea stay militia after the raid - only
  // ally is cleared - so militia alone does not keep them out: before, nobody in Ardea reacted)
  auto eligible = [&](const Npc& n) {
    const bool orcAtPeace = n.e.kind=="orc" && n.battle>=0 && size_t(n.battle)<battles.size() && battles[size_t(n.battle)].state==0;
    return (n.e.kind.empty() || orcAtPeace) && n.ch && !n.off && !n.down() && !n.hostile && !n.ally && n.follow==0 &&
           (n.battle<0 || orcAtPeace) && n.fight==0 && int(&n-npcs.data())!=talkNpc;
    };
  auto dist = [&](const Npc& n) { const float x = n.pos.x-hero.x, y = n.pos.y-hero.y, z = n.pos.z-hero.z; return std::sqrt(x*x+y*y+z*z); };
  // (in the log: his weapon drawn or put away, and who within 10 m may take it up)
  if(armed!=warnArmed) {
    warnArmed = armed;
    if(onLog) {
      std::string who;
      int k = 0, all = 0;
      for(auto& n:npcs) {
        if(dist(n)>=1000.f || n.off) continue;
        ++all;
        if(eligible(n) && ++k<=8) who += " " + n.e.name;
        }
      onLog(std::string("weapon: the hero's weapon ") + (armed ? "drawn" : "put away") + "; within 10 m " + std::to_string(all) +
            " people, " + std::to_string(k) + " who react:" + who);
      }
    }
  bool fightNear = false;
  for(auto& n:npcs) {
    if(n.provoked && n.hostile && !n.down() && n.e.kind.empty() && dist(n)<1500.f) fightNear = true;
    if(n.warn==0) {
      if(!armed || !eligible(n) || dist(n)>=1000.f) continue;
      n.warn = 1; n.warnT = 0;
      say(n,n.foughtHero ? "lookingfortroubleagain" : "weapondown");
      if(onLog) onLog("weapon: " + n.e.name + " warns the hero (ZS_ReactToWeapon, " + std::to_string(int(dist(n))) + " cm)");
      continue;
      }
    // gone out of it: struck, talked to, fighting, he far away (OnReactToWeapon: the end)
    if(!eligible(n) || dist(n)>=1500.f) { n.warn = 0; continue; }
    n.warnT += dt;
    if(n.warnT<4.f) continue;
    if(!armed) {
      say(n,"wisemove");
      if(onLog) onLog("weapon: " + n.e.name + ": the weapon put away (WiseMove)");
      n.warn = 0;
      continue;
      }
    if(n.warn==1) {
      n.warn = 2; n.warnT = 0;
      say(n,"isaidweapondown");
      if(onLog) onLog("weapon: " + n.e.name + " warns the hero again (ISaidWeaponDown)");
      // SendPerceptionWarn: those near it not yet warned take it up
      for(auto& m:npcs)
        if(&m!=&n && m.warn==0 && eligible(m)) {
          const float x = m.pos.x-n.pos.x, z = m.pos.z-n.pos.z;
          if(x*x+z*z<1000.f*1000.f && dist(m)<1500.f) { m.warn = 1; m.warnT = 0; }
          }
      continue;
      }
    // the second warning not heeded: it attacks him (AssessTarget, gEAttackReason 6 ReactToWeapon)
    n.warn = 0;
    n.hostile = true; n.provoked = true; n.foe = -1; n.attackReason = 6;
    n.fight = 1; n.cool = 0;
    if(onLog) onLog("weapon: " + n.e.name + " attacks the hero (ReactToWeapon: the warnings not heeded)");
    }
  // ZS_WatchFight: one standing by a fight of the hero with a person says ThereIsAFight now and then
  if(fightNear && fightWatchT>8.f) {
    std::vector<Npc*> by;
    for(auto& n:npcs) if(eligible(n) && n.warn==0 && !n.voice.empty() && dist(n)<1500.f) by.push_back(&n);
    if(!by.empty()) {
      Npc& w = *by[size_t(rnd()*float(by.size()))%by.size()];
      shouts.push_back({w.voice,"thereisafight",w.pos});
      fightWatchT = 0;
      }
    }
  }

bool World::stepNpc(Npc& n, float dx, float dz, float step) {
  const float len = std::sqrt(dx*dx+dz*dz);
  if(len<1e-3f || step<=0)
    return false;
  const float ux = dx/len, uz = dz/len;
  for(float a:{0.f,0.7f,-0.7f,1.4f,-1.4f}) {
    const float c = std::cos(a), s = std::sin(a);
    const Float3 dir{ux*c-uz*s,0,ux*s+uz*c};
    bool shut = false;
    for(float h:{50.f,110.f}) {
      float t = 0;
      Float3 nn;
      if(raycast(n.pos+Float3{0,h,0},dir,step+35.f,t,&nn) && std::fabs(nn.y)<0.6f) { shut = true; break; }
      }
    if(!shut) {
      // nor under a floor at the height of the body (a platform of planks with no sides in the collision: the
      // chief of the orcs walked under it, into the ground of the hero)
      // nor onto a table or a crate: the ground a little ahead (the body has a front) higher than a step
      const float ahead = step+30.f;
      const float nx2 = n.pos.x+dir.x*ahead, nz2 = n.pos.z+dir.z*ahead;
      float gy = 0;
      if(groundHeight(nx2,nz2,n.pos.y+170.f,gy) && gy-n.pos.y>45.f) shut = true;
      }
    if(!shut) {
      // nor into another one (it goes round): only a step that brings it nearer to a body in its room
      const float nx2 = n.pos.x+dir.x*step, nz2 = n.pos.z+dir.z*step;
      const float rn = personRadius(n);
      for(int k:nearFighters.empty() ? std::vector<int>{} : nearFighters) {
        const auto& m = npcs[size_t(k)];
        if(&m==&n || !m.ch || m.down() || std::fabs(m.pos.y-n.pos.y)>170.f) continue;
        const float r = rn+personRadius(m);
        const float ox = m.pos.x-n.pos.x, oz = m.pos.z-n.pos.z, qx = m.pos.x-nx2, qz = m.pos.z-nz2;
        if(qx*qx+qz*qz<r*r && qx*qx+qz*qz<ox*ox+oz*oz) { shut = true; break; }
        }
      // nor into the hero (the orcs walked into him and the pushing apart shook them)
      if(!shut && heroVisible && std::fabs(heroAt.y-n.pos.y)<170.f) {
        const float r = rn+40.f;
        const float ox = heroAt.x-n.pos.x, oz = heroAt.z-n.pos.z, qx = heroAt.x-nx2, qz = heroAt.z-nz2;
        if(qx*qx+qz*qz<r*r && qx*qx+qz*qz<ox*ox+oz*oz) shut = true;
        }
      }
    if(shut)
      continue;
    // aside: slower (it feels its way along the wall)
    const float st = a==0.f ? step : step*0.7f;
    n.pos.x += dir.x*st;
    n.pos.z += dir.z*st;
    return true;
    }
  return false;
  }

bool World::clearLine(const Float3& a, const Float3& b) const {
  const Float3 d = b-a;
  const float len = std::sqrt(d.x*d.x+d.z*d.z);
  if(len<1.f)
    return true;
  const Float3 dir{d.x/len,0,d.z/len};
  for(float h:{60.f,110.f}) {
    float t = 0;
    Float3 nn;
    if(raycast(a+Float3{0,h,0},dir,len,t,&nn) && std::fabs(nn.y)<0.6f)
      return false;
    }
  // what the rays at the height of the body pass under or over: a table, a bench, a low crate (Diego walked into
  // a table) - the ground along the line rising more than a step at once
  const float yTop = std::max(a.y,b.y)+170.f;
  float prev = a.y;
  for(float s=40.f; s<len+1.f; s+=40.f) {
    const float u = std::min(s,len);
    float gy = 0;
    if(!groundHeight(a.x+dir.x*u,a.z+dir.z*u,yTop,gy)) continue;
    if(gy-prev>45.f) return false;
    prev = gy;
    }
  return true;
  }

std::vector<Float3> World::findPath(const Float3& from, const Float3& toFar, int budget) const {
  if(clearLine(from,toFar))
    return {toFar};
  constexpr float cell = 75.f;
  // the grid holds at most 200 x 200 cells (150 m with its margins): a goal farther off (a guide to the next town,
  // 200 m) is planned to a point on the way within the grid, and again from there. Before, the start fell outside
  // the grid: the way ended at the wall of the nearest house every time (Gorn stuck in Ardea)
  Float3 to = toFar;
  {
    const float span = 200.f*cell-3000.f-2.f*cell;
    const float ex = std::fabs(to.x-from.x), ez = std::fabs(to.z-from.z), m = std::max(ex,ez);
    if(m>span) { const float k = span/m; to.x = from.x+(to.x-from.x)*k; to.z = from.z+(to.z-from.z)*k; }
    }
  const float x0 = std::min(from.x,to.x)-1500.f, z0 = std::min(from.z,to.z)-1500.f;
  const int nx = std::min(200,int((std::fabs(from.x-to.x)+3000.f)/cell)+1);
  const int nz = std::min(200,int((std::fabs(from.z-to.z)+3000.f)/cell)+1);
  auto key = [&](int x, int z) { return z*nx+x; };
  auto cellOf = [&](const Float3& p, int& x, int& z) {
    x = std::clamp(int((p.x-x0)/cell),0,nx-1); z = std::clamp(int((p.z-z0)/cell),0,nz-1);
    };
  // the height of the ground in a cell (looked for once): NaN where there is none
  std::unordered_map<int,float> height;
  const float yTop = std::max(from.y,to.y)+250.f;
  auto groundOf = [&](int x, int z) {
    auto it = height.find(key(x,z));
    if(it!=height.end()) return it->second;
    float gy = 0;
    const float cx = x0+(float(x)+0.5f)*cell, cz = z0+(float(z)+0.5f)*cell;
    const float v = groundHeight(cx,cz,yTop,gy) ? gy : std::numeric_limits<float>::quiet_NaN();
    height[key(x,z)] = v;
    return v;
    };
  int sx, sz, gx, gz;
  cellOf(from,sx,sz);
  cellOf(to,gx,gz);
  struct Node { float f; int k; bool operator<(const Node& o) const { return f>o.f; } };
  std::priority_queue<Node> open;
  std::unordered_map<int,float> cost;
  std::unordered_map<int,int>   prev;
  auto h = [&](int x, int z) { return std::hypot(float(x-gx),float(z-gz))*cell; };
  height[key(sx,sz)] = from.y;
  cost[key(sx,sz)] = 0;
  open.push({h(sx,sz),key(sx,sz)});
  int found = -1, best = key(sx,sz);
  float bestH = h(sx,sz);
  while(!open.empty() && budget-->0) {
    const Node nd = open.top(); open.pop();
    const int cx = nd.k%nx, cz = nd.k/nx;
    if(cx==gx && cz==gz) { found = nd.k; break; }
    const float cc = cost[nd.k];
    if(nd.f-h(cx,cz)>cc+1.f) continue;     // an older entry
    const float cy = groundOf(cx,cz);
    for(int dz=-1; dz<=1; ++dz)
      for(int dx=-1; dx<=1; ++dx) {
        if(dx==0 && dz==0) continue;
        const int x = cx+dx, z = cz+dz;
        if(x<0 || z<0 || x>=nx || z>=nz) continue;
        const float y = groundOf(x,z);
        if(std::isnan(y) || std::fabs(y-cy)>55.f) continue;   // a table: no step (stairs: about 50 a cell)
        const Float3 a{x0+(float(cx)+0.5f)*cell,cy,z0+(float(cz)+0.5f)*cell};
        const Float3 b{x0+(float(x)+0.5f)*cell,y,z0+(float(z)+0.5f)*cell};
        const float step = (dx!=0 && dz!=0) ? cell*1.414f : cell;
        const int k = key(x,z);
        auto it = cost.find(k);
        if(it!=cost.end() && it->second<=cc+step) continue;
        if(!clearLine(a,b)) continue;
        cost[k] = cc+step;
        prev[k] = nd.k;
        const float hh = h(x,z);
        if(hh<bestH) { bestH = hh; best = k; }
        open.push({cc+step+hh,k});
        }
    }
  if(found<0)
    found = best;                 // not reached: as near as it gets
  if(found==key(sx,sz))
    return {};
  std::vector<Float3> pts;
  for(int k=found; ; ) {
    const int x = k%nx, z = k/nx;
    pts.push_back(Float3{x0+(float(x)+0.5f)*cell,height[k],z0+(float(z)+0.5f)*cell});
    auto it = prev.find(k);
    if(it==prev.end() || it->second==key(sx,sz)) break;
    k = it->second;
    }
  std::reverse(pts.begin(),pts.end());
  if(found==key(gx,gz)) pts.back() = to;
  // straightened: from each point the farthest one seen
  std::vector<Float3> out;
  Float3 at = from;
  size_t i = 0;
  while(i<pts.size()) {
    size_t j = pts.size()-1;
    while(j>i && !clearLine(at,pts[j])) --j;
    out.push_back(pts[j]);
    at = pts[j];
    i = j+1;
    }
  return out;
  }

// The way of a guide over the land (the roads of the game do not join the towns: "the roads of the start and of
// the goal do not meet"). A grid of 3 m cells over the stretch and 40 m round it, A* over the ground: no step up
// or down of more than 1.6 m between cells (a roof, a wall, a cliff), no wall between their middles (clearLine),
// the cells near a living beast that attacks cost much more (the pack of boars by the way from Ardea to Reddock),
// a cell with no ground known (its collision not loaded yet: far from the hero) is walkable at a higher cost - the
// way is planned again as they go. Ours (guessed): the game walks its navigation (StartGuidePlayer).
std::vector<Float3> World::longPath(const Float3& from, const Float3& to) const {
  constexpr float cell = 300.f, margin = 4000.f;
  const float x0 = std::min(from.x,to.x)-margin, z0 = std::min(from.z,to.z)-margin;
  const int nx = std::min(360,int((std::fabs(from.x-to.x)+2.f*margin)/cell)+1);
  const int nz = std::min(360,int((std::fabs(from.z-to.z)+2.f*margin)/cell)+1);
  auto key = [&](int x, int z) { return z*nx+x; };
  auto centre = [&](int x, int z, float y) { return Float3{x0+(float(x)+0.5f)*cell,y,z0+(float(z)+0.5f)*cell}; };
  int sx = std::clamp(int((from.x-x0)/cell),0,nx-1), sz = std::clamp(int((from.z-z0)/cell),0,nz-1);
  int gx = std::clamp(int((to.x-x0)/cell),0,nx-1),   gz = std::clamp(int((to.z-z0)/cell),0,nz-1);
  // the beasts that attack
  static const char* harmless[] = {"chicken","rabbit","deer","meatbug","seagull","pig","cow","turtle","sheep"};
  std::vector<Float3> beasts;
  for(auto& n:npcs) {
    if(n.e.kind.empty() || n.e.kind=="orc" || n.down() || n.ally) continue;
    bool calm = false;
    for(auto* h:harmless) if(n.e.kind.find(h)!=std::string::npos) calm = true;
    if(!calm) beasts.push_back(n.pos);
    }
  auto danger = [&](const Float3& p) {
    float c = 0;
    for(auto& b:beasts) {
      const float dx = b.x-p.x, dz = b.z-p.z, d2 = dx*dx+dz*dz;
      if(d2<1800.f*1800.f) return 10.f;          // within 18 m: a cell as 11
      if(d2<3000.f*3000.f) c = std::max(c,2.f);
      }
    return c;
    };
  // the paths of the game in the towns (gCNavPath_PS: through the gate of Ardea, not over its fence onto the cliff):
  // the cells along them cost half - the way keeps to them where there are any
  std::unordered_set<int> roadCell;
  for(size_t i=0; i<roads.pts.size(); ++i) {
    const Float3& a = roads.pts[i];
    if(a.x<x0 || a.z<z0 || a.x>x0+float(nx)*cell || a.z>z0+float(nz)*cell) continue;
    for(int j:roads.next[i]) {
      const Float3& b = roads.pts[size_t(j)];
      const float dx = b.x-a.x, dz = b.z-a.z, l = std::sqrt(dx*dx+dz*dz);
      if(l>1500.f || std::fabs(b.y-a.y)>400.f) continue;      // (not the links across a zone)
      for(float u=0; u<=l; u+=100.f) {
        const float px = a.x+dx*(l>0 ? u/l : 0), pz = a.z+dz*(l>0 ? u/l : 0);
        const int x = int((px-x0)/cell), z = int((pz-z0)/cell);
        if(x>=0 && z>=0 && x<nx && z<nz) roadCell.insert(key(x,z));
        }
      }
    }
  // the ground of a cell (NaN: none under the probe; +inf: not known) looked for from just above the cell it is
  // reached from (under a gate, not on its top)
  std::unordered_map<int,float> height;
  auto groundOf = [&](int x, int z, float yRef) {
    auto it = height.find(key(x,z));
    if(it!=height.end()) return it->second;
    float gy = 0;
    const Float3 c = centre(x,z,0);
    float v = std::numeric_limits<float>::infinity();
    if(groundHeight(c.x,c.z,yRef+250.f,gy)) v = gy;
    else if(groundHeight(c.x,c.z,yRef+3000.f,gy)) v = gy;      // up a hill
    height[key(x,z)] = v;
    return v;
    };
  struct Node { float f; int k; bool operator<(const Node& o) const { return f>o.f; } };
  std::priority_queue<Node> open;
  std::unordered_map<int,float> cost;
  std::unordered_map<int,int>   prev;
  auto h = [&](int x, int z) { return std::hypot(float(x-gx),float(z-gz))*cell; };
  height[key(sx,sz)] = from.y;
  cost[key(sx,sz)] = 0;
  open.push({h(sx,sz),key(sx,sz)});
  int found = -1, best = key(sx,sz), budget = 25000;
  const auto t0 = std::chrono::steady_clock::now();
  float bestH = h(sx,sz);
  while(!open.empty() && budget-->0) {
    const Node nd = open.top(); open.pop();
    const int cx = nd.k%nx, cz = nd.k/nx;
    if(cx==gx && cz==gz) { found = nd.k; break; }
    const float cc = cost[nd.k];
    if(nd.f-h(cx,cz)>cc+1.f) continue;
    float cy = height[nd.k];
    const bool known = std::isfinite(cy);
    for(int dz=-1; dz<=1; ++dz)
      for(int dx=-1; dx<=1; ++dx) {
        if(dx==0 && dz==0) continue;
        const int x = cx+dx, z = cz+dz;
        if(x<0 || z<0 || x>=nx || z>=nz) continue;
        float y = groundOf(x,z,known ? cy : from.y);
        if(std::isnan(y)) continue;
        const bool yKnown = std::isfinite(y);
        if(known && yKnown && std::fabs(y-cy)>120.f) continue;     // (160: down the cliff below the fence of Ardea)
        float step = (dx!=0 && dz!=0) ? cell*1.414f : cell;
        if(known && yKnown) {
          if(!clearLine(centre(cx,cz,cy),centre(x,z,y))) continue;
          }
        else step *= 1.3f;
        step *= 1.f+danger(centre(x,z,0));
        const int k = key(x,z);
        if(roadCell.count(k)) step *= 0.5f;
        auto it = cost.find(k);
        if(it!=cost.end() && it->second<=cc+step) continue;
        cost[k] = cc+step;
        prev[k] = nd.k;
        const float hh = h(x,z);
        if(hh<bestH) { bestH = hh; best = k; }
        open.push({cc+step+hh,k});
        }
    }
  if(found<0) found = best;
  if(found==key(sx,sz)) {
    if(onLog) onLog("land way: none from " + std::to_string(int(from.x)) + "," + std::to_string(int(from.z)));
    return {};
    }
  std::vector<Float3> pts;
  for(int k=found; ; ) {
    const float y = height[k];
    pts.push_back(centre(k%nx,k/nx,std::isfinite(y) ? y : from.y));
    auto it = prev.find(k);
    if(it==prev.end() || it->second==key(sx,sz)) break;
    k = it->second;
    }
  std::reverse(pts.begin(),pts.end());
  if(found==key(gx,gz)) pts.back() = to;
  // a point every few cells where the way bends, and always every 15 m
  std::vector<Float3> out;
  for(size_t i=0; i<pts.size(); ++i) {
    const bool last = i+1==pts.size();
    bool bend = false;
    if(i>0 && !last) {
      const float ax = pts[i].x-pts[i-1].x, az = pts[i].z-pts[i-1].z, bx = pts[i+1].x-pts[i].x, bz = pts[i+1].z-pts[i].z;
      bend = std::fabs(ax*bz-az*bx)>1.f;
      }
    const Float3& lastOut = out.empty() ? from : out.back();
    const float dx = pts[i].x-lastOut.x, dz = pts[i].z-lastOut.z;
    if(last || dx*dx+dz*dz>1500.f*1500.f || (bend && dx*dx+dz*dz>600.f*600.f)) out.push_back(pts[i]);
    }
  if(onLog) {
    std::string s = "land way: " + std::to_string(out.size()) + " points, " + std::to_string(int(cost[found]/100.f)) + " (cost), " +
                    std::to_string(beasts.size()) + " beasts, " + std::to_string(roadCell.size()) + " road cells, " + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count()) + " ms" +
                    (found==key(gx,gz) ? "" : ", not to the end (budget)") + ":";
    for(size_t i=0; i<out.size() && i<12; ++i) s += " " + std::to_string(int(out[i].x)) + "," + std::to_string(int(out[i].z));
    onLog(s);
    }
  return out;
  }

void World::loadRoads() {
  if(roads.loaded) return;
  roads.loaded = true;
  std::vector<std::vector<Float3>> zones;
  struct End { int pt; };
  std::vector<int> ends;
  size_t files = 0, paths = 0;
  std::set<std::string> navFiles;
  for(const char* w:{"navzone","navpath","_nav_"})
    for(auto& f:vfs.find(w)) if(f.ends_with("_shyb.node")) navFiles.insert(f);
  for(auto& f:navFiles) {
    ++files;
    for(auto& sh:g3::loadNavigation(vfs.read(f))) {
      if(sh.pts.size()<2 && sh.path) continue;
      if(!sh.path) {
        std::vector<Float3> z;
        for(auto& p:sh.pts) z.push_back(Float3{p[0],p[1],p[2]});
        if(z.size()>=3) zones.push_back(std::move(z));
        continue;
        }
      ++paths;
      int prev = -1;
      for(size_t i=0; i<sh.pts.size(); ++i) {
        const int k = int(roads.pts.size());
        roads.pts.push_back(Float3{sh.pts[i][0],sh.pts[i][1],sh.pts[i][2]});
        roads.next.emplace_back();
        if(prev>=0) { roads.next[size_t(prev)].push_back(k); roads.next[size_t(k)].push_back(prev); }
        prev = k;
        if(i==0 || i+1==sh.pts.size()) ends.push_back(k);
        }
      }
    }
  auto link = [&](int a, int b) {
    if(a==b) return;
    for(int x:roads.next[size_t(a)]) if(x==b) return;
    roads.next[size_t(a)].push_back(b); roads.next[size_t(b)].push_back(a);
    };
  // the ends that meet (within 8 m, not far up or down)
  size_t links = 0;
  for(size_t i=0; i<ends.size(); ++i)
    for(size_t j=i+1; j<ends.size(); ++j) {
      const Float3& a = roads.pts[size_t(ends[i])]; const Float3& b = roads.pts[size_t(ends[j])];
      const float dx = a.x-b.x, dz = a.z-b.z;
      if(dx*dx+dz*dz<800.f*800.f && std::fabs(a.y-b.y)<300.f) { link(ends[i],ends[j]); ++links; }
      }
  // the ends inside one zone: the zone is walked across
  for(auto& z:zones) {
    float minX = z[0].x, maxX = minX, minZ = z[0].z, maxZ = minZ, y = 0;
    for(auto& p:z) { minX = std::min(minX,p.x); maxX = std::max(maxX,p.x); minZ = std::min(minZ,p.z); maxZ = std::max(maxZ,p.z); y += p.y; }
    y /= float(z.size());
    std::vector<int> in;
    for(int e:ends) {
      const Float3& p = roads.pts[size_t(e)];
      if(p.x<minX-200 || p.x>maxX+200 || p.z<minZ-200 || p.z>maxZ+200 || std::fabs(p.y-y)>600.f) continue;
      bool inside = false;
      for(size_t a=0, b=z.size()-1; a<z.size(); b=a++)
        if((z[a].z>p.z)!=(z[b].z>p.z) && p.x<(z[b].x-z[a].x)*(p.z-z[a].z)/(z[b].z-z[a].z)+z[a].x) inside = !inside;
      if(!inside) {
        // (an end on the border of its zone)
        for(auto& q:z) { const float dx = q.x-p.x, dz = q.z-p.z; if(dx*dx+dz*dz<300.f*300.f) { inside = true; break; } }
        }
      if(inside) in.push_back(e);
      }
    for(size_t a=0; a<in.size(); ++a) for(size_t b=a+1; b<in.size(); ++b) { link(in[a],in[b]); ++links; }
    roads.zones.push_back({z,minX,maxX,minZ,maxZ,y,std::move(in)});
    }
  if(onLog)
    onLog("roads: " + std::to_string(files) + " navigation files, " + std::to_string(paths) + " paths, " +
          std::to_string(roads.pts.size()) + " points, " + std::to_string(zones.size()) + " zones, " + std::to_string(links) + " links");
  }

std::vector<Float3> World::roadRoute(const Float3& from, const Float3& to) {
  loadRoads();
  std::vector<Float3> out;
  // the beasts that attack (a pack of boars by the way to Reddock): the points within 15 m of a living one cost more
  static const char* harmless[] = {"chicken","rabbit","deer","meatbug","seagull","pig","cow","turtle","sheep"};
  std::vector<Float3> beasts;
  for(auto& n:npcs) {
    if(n.e.kind.empty() || n.e.kind=="orc" || n.down() || n.ally) continue;
    bool calm = false;
    for(auto* h:harmless) if(n.e.kind.find(h)!=std::string::npos) calm = true;
    if(!calm) beasts.push_back(n.pos);
    }
  auto fail = [&](const std::string& why) { if(onLog) onLog("roads: no way: " + why); return std::vector<Float3>{}; };
  if(roads.pts.empty()) return fail("no roads");
  auto flat = [](const Float3& a, const Float3& b) { const float dx = a.x-b.x, dz = a.z-b.z; return std::sqrt(dx*dx+dz*dz); };
  // where a point may join the roads: every end of the zones it stands in (a zone is walked across), and the
  // nearest points within 40 m
  auto entries = [&](const Float3& p) {
    std::vector<int> e;
    for(auto& z:roads.zones) {
      if(p.x<z.minX || p.x>z.maxX || p.z<z.minZ || p.z>z.maxZ || std::fabs(p.y-z.y)>800.f) continue;
      bool inside = false;
      for(size_t a=0, b=z.poly.size()-1; a<z.poly.size(); b=a++)
        if((z.poly[a].z>p.z)!=(z.poly[b].z>p.z) && p.x<(z.poly[b].x-z.poly[a].x)*(p.z-z.poly[a].z)/(z.poly[b].z-z.poly[a].z)+z.poly[a].x) inside = !inside;
      if(inside) e.insert(e.end(),z.ends.begin(),z.ends.end());
      }
    std::vector<std::pair<float,int>> near;
    for(size_t i=0; i<roads.pts.size(); ++i) {
      const float d = flat(roads.pts[i],p);
      if(d<4000.f && std::fabs(roads.pts[i].y-p.y)<800.f) near.push_back({d,int(i)});
      }
    std::sort(near.begin(),near.end());
    for(size_t i=0; i<near.size() && i<6; ++i) e.push_back(near[i].second);
    return e;
    };
  const auto src = entries(from), dst = entries(to);
  if(src.empty()) return fail("no road near the start (" + std::to_string(int(from.x)) + "," + std::to_string(int(from.z)) + ")");
  if(dst.empty()) return fail("no road near the goal (" + std::to_string(int(to.x)) + "," + std::to_string(int(to.z)) + ")");
std::vector<float> dng(roads.pts.size(),0.f);
  for(size_t i=0; i<roads.pts.size(); ++i)
    for(auto& b:beasts) { const float dx = b.x-roads.pts[i].x, dz = b.z-roads.pts[i].z; if(dx*dx+dz*dz<1500.f*1500.f) { dng[i] = 4000.f; break; } }
  std::vector<float> dist(roads.pts.size(),1e30f);
  std::vector<int> prev(roads.pts.size(),-1);
  using QN = std::pair<float,int>;
  std::priority_queue<QN,std::vector<QN>,std::greater<QN>> q;
  for(int k:src) {
    const float d = flat(from,roads.pts[size_t(k)])+dng[size_t(k)];
    if(d<dist[size_t(k)]) { dist[size_t(k)] = d; prev[size_t(k)] = -1; q.push({d,k}); }
    }
  std::vector<char> isDst(roads.pts.size(),0);
  for(int k:dst) isDst[size_t(k)] = 1;
  int best = -1; float bestCost = 1e30f;
  while(!q.empty()) {
    auto [d,k] = q.top(); q.pop();
    if(d>dist[size_t(k)]) continue;
    if(d>=bestCost) break;
    if(isDst[size_t(k)]) {
      const float c = d+flat(roads.pts[size_t(k)],to);
      if(c<bestCost) { bestCost = c; best = k; }
      }
    for(int x:roads.next[size_t(k)]) {
      const float nd = d+flat(roads.pts[size_t(x)],roads.pts[size_t(k)])+dng[size_t(x)];
      if(nd<dist[size_t(x)]) { dist[size_t(x)] = nd; prev[size_t(x)] = k; q.push({nd,x}); }
      }
    }
  if(best<0) return fail("the roads of the start and of the goal do not meet (" + std::to_string(src.size()) + " / " +
                         std::to_string(dst.size()) + " ways in)");
  for(int k=best; k>=0; k=prev[size_t(k)]) out.push_back(roads.pts[size_t(k)]);
  std::reverse(out.begin(),out.end());
  const float straight = flat(from,to);
  if(onLog) onLog("roads: way of " + std::to_string(out.size()) + " points, " + std::to_string(int(bestCost/100.f)) +
                  " m (straight " + std::to_string(int(straight/100.f)) + " m, " + std::to_string(beasts.size()) + " beasts)");
  if(bestCost>straight*3.f+5000.f) return fail("the way is too long");
  return out;
  }

// Round what stops it: a few steps to the side (the free one of the two), then a new way from there.
void World::startDetour(Npc& n, const Float3& goal) {
  const float gx = goal.x-n.pos.x, gz = goal.z-n.pos.z, gl = std::sqrt(gx*gx+gz*gz);
  if(gl<1.f) return;
  const float ux = gx/gl, uz = gz/gl;
  // the two sides (and a little back), the free one; both free: by turns
  const Float3 side[2] = {Float3{-uz*0.8f-ux*0.6f,0,ux*0.8f-uz*0.6f}, Float3{uz*0.8f-ux*0.6f,0,-ux*0.8f-uz*0.6f}};
  bool ok[2];
  for(int k=0; k<2; ++k)
    ok[k] = clearLine(n.pos,Float3{n.pos.x+side[k].x*180.f,n.pos.y,n.pos.z+side[k].z*180.f});
  int pick = n.detourSide;
  if(ok[0]!=ok[1]) pick = ok[0] ? 0 : 1;
  n.detourSide = 1-pick;
  n.detourDir = side[pick];
  n.detourT = 1.2f;
  n.path.clear(); n.pathT = 0;
  }

void World::moveTo(Npc& n, const Float3& goal, float step) {
  if(n.detourT>0) {
    n.detourT -= frameDt;
    stepNpc(n,n.detourDir.x,n.detourDir.z,step);
    n.yawTarget = std::atan2(n.detourDir.x,n.detourDir.z);
    if(n.detourT<=0) { n.path.clear(); n.pathT = 0; }     // from here a new way
    return;
    }
  const float gdx = goal.x-n.pathGoal.x, gdz = goal.z-n.pathGoal.z;
  const bool moved = gdx*gdx+gdz*gdz>200.f*200.f;
  if((n.path.empty() || moved || n.pathT<=0) && pathsThisFrame<2) {
    ++pathsThisFrame;
    n.path = findPath(n.pos,goal);
    n.pathAt = 0;
    n.pathGoal = goal;
    n.pathT = 1.5f;
    }
  Float3 w = goal;
  while(n.pathAt<n.path.size()) {
    w = n.path[n.pathAt];
    const float dx = w.x-n.pos.x, dz = w.z-n.pos.z;
    if(dx*dx+dz*dz>40.f*40.f || n.pathAt+1==n.path.size()) break;
    ++n.pathAt;
    }
  if(n.path.empty()) w = goal;
  const float dx = w.x-n.pos.x, dz = w.z-n.pos.z, d = std::sqrt(dx*dx+dz*dz);
  if(d>1e-3f)
    stepNpc(n,dx,dz,std::min(step,d));
  n.yawTarget = std::atan2(dx,dz);
  }

void World::startBattle(int b) {
  if(b<0 || size_t(b)>=battles.size() || battles[size_t(b)].state!=0)
    return;
  auto& bt = battles[size_t(b)];
  bt.state = 1;
  for(auto i:bt.orcs) {
    npcs[i].hostile  = true;
    npcs[i].provoked = false;
    }
  // its slaves and rebels rise with the hero (the others of the town keep out of it)
  for(auto& n:npcs)
    if(n.e.kind.empty() && n.town==bt.town && !n.ally && (n.alignment<0 || n.alignment==3 || n.alignment==8)) {
      n.militia = true;
      n.ally = true;
      }
  if(onLog) onLog("the battle for " + bt.town + ": " + std::to_string(bt.orcs.size()) + " orcs");
  }

int World::battleGoingOn(const Float3& p) const {
  int best = -1;
  float bd = 12000.f*12000.f;
  for(size_t b=0; b<battles.size(); ++b) {
    if(battles[b].state!=1) continue;
    auto it = cityCentres.find(battles[b].town);
    if(it==cityCentres.end() || it->second.second<=0) continue;
    const Float3 c = it->second.first*(1.f/float(it->second.second));
    const float dx = c.x-p.x, dz = c.z-p.z;
    if(dx*dx+dz*dz<bd) { bd = dx*dx+dz*dz; best = int(b); }
    }
  return best;
  }

std::string World::battleAt(const Float3& p) const {
  const int b = battleGoingOn(p);
  return b>=0 ? battles[size_t(b)].town : std::string();
  }

void World::resetBattles() {
  for(auto& bt:battles) {
    if(bt.state==0) continue;
    bt.state = 0;
    for(auto i:bt.orcs) { npcs[i].hostile = false; npcs[i].foe = -2; if(!npcs[i].down()) npcs[i].fight = 0; }
    }
  for(auto& n:npcs)
    if(n.provoked) { n.provoked = false; n.hostile = false; n.foe = -2; if(!n.down()) n.fight = 0; }
  for(auto& bt:battles) {
    if(bt.state!=0) continue;
    for(auto& n:npcs)
      if(n.militia && n.town==bt.town) { n.militia = false; n.ally = false; n.foe = -2; if(!n.down()) n.fight = 0; }
    }
  townFreed.clear();
  }

std::vector<std::pair<std::string,int>> World::battleStates() const {
  std::vector<std::pair<std::string,int>> out;
  for(auto& b:battles)
    if(b.state!=0) out.emplace_back(b.town,b.state);
  return out;
  }

void World::setBattleState(const std::string& town, int state) {
  for(size_t b=0; b<battles.size(); ++b)
    if(battles[b].town==town) {
      if(state==1) startBattle(int(b));
      battles[b].state = state;
      if(state==2)
        for(auto& n:npcs)
          if(n.militia && n.town==town) { n.militia = false; n.ally = false; }
      }
  }

bool World::ardeaFreed() {
  if(freed)
    return true;
  if(!raidersLooked) {
    raidersLooked = true;
    for(size_t i=0; i<npcs.size(); ++i) {
      const std::string nm = g3::lowerName(npcs[i].e.name);
      if(nm.rfind("orc_gamestartraider",0)==0 || nm.rfind("ardea_orkboss",0)==0) { raiders.push_back(i); npcs[i].raider = true; }
      }
    }
  int all = 0, dead = 0;
  for(auto i:raiders) {
    if(npcs[i].off) continue;
    ++all;
    if(npcs[i].down()) ++dead;
    }
  freed = (all>0 && dead==all) || freedKnown;
  if(freed && onLog) {
    std::string l = "raid over: " + std::to_string(dead) + " of " + std::to_string(all) + " raiders down;";
    for(auto i:raiders)
      l += " " + npcs[i].e.name + "[" + std::to_string(npcs[i].fight) + (npcs[i].off ? " off" : "") +
           " hp " + std::to_string(int(npcs[i].hp)) + "]";
    onLog(l);
    }
  if(freed) {
    // the people of the village are done fighting: back to their day
    for(auto& n:npcs)
      if(n.militia) {
        n.ally = false;
        if(n.fight!=5 && n.fight!=6) { n.fight = 0; n.foe = -2; n.hp = n.hpMax; if(n.ch) n.ch->cur = 0; }
        n.phase = -1;
        }
    }
  return freed;
  }

// The people do not walk through each other (nor through the hero): those near him that touch are pushed apart,
// each half the overlap (the hero is not moved: his own walking keeps off them)
// a push of bodies apart: not through a wall, a fence or a crate (the orc pushed off the hero into a shed)
bool World::shove(Npc& n, float dx, float dz) {
  const Float3 to{n.pos.x+dx,n.pos.y,n.pos.z+dz};
  const float len = std::sqrt(dx*dx+dz*dz);
  if(len<0.5f) return false;
  // the line a little longer than the push (the body has a radius): the wall stays outside it
  const float k = (len+personRadius(n)*0.6f)/len;
  if(!clearLine(n.pos,Float3{n.pos.x+dx*k,n.pos.y,n.pos.z+dz*k})) return false;
  float gy = 0;
  if(groundHeight(to.x,to.z,n.pos.y+120.f,gy) && gy-n.pos.y>75.f) return false;
  n.pos.x = to.x; n.pos.z = to.z;
  return true;
  }

void World::separateNpcs(const Float3& hero) {
  std::vector<Npc*> near;
  for(auto& n:npcs) {
    if(!n.ch || n.off || n.down()) continue;
    const float dx = n.pos.x-hero.x, dz = n.pos.z-hero.z;
    if(dx*dx+dz*dz<2500.f*2500.f) near.push_back(&n);
    }
  auto radius = [&](const Npc& n) { return personRadius(n); };
  // bodies part at most about as fast as one walks (an orc a metre in the hero was put out of him at once: it jumped)
  const float maxPush = std::max(4.f,260.f*std::max(frameDt,0.016f));
  auto still = [&](const Npc& n) { return n.e.kind.empty() && n.walk==2 && n.action>0; };   // sitting, sleeping
  // the one standing gives way less than the one walking into it: one talking to the hero not at all, one standing
  // still (not fighting) little - the walker goes round (a slave pushed Hamlar a metre away from the hero)
  auto weight = [&](const Npc& n) {
    if(still(n) || (talkNpc>=0 && size_t(talkNpc)<npcs.size() && &n==&npcs[size_t(talkNpc)])) return 0.f;
    if(!n.fighting() && n.moveSpd<20.f) return 0.2f;
    return 1.f;
    };
  for(size_t a=0; a<near.size(); ++a) {
    Npc& p = *near[a];
    for(size_t b=a+1; b<near.size(); ++b) {
      Npc& q = *near[b];
      if(std::fabs(p.pos.y-q.pos.y)>170.f) continue;
      float dx = q.pos.x-p.pos.x, dz = q.pos.z-p.pos.z;
      const float r = radius(p)+radius(q), d2 = dx*dx+dz*dz;
      if(d2>=r*r) continue;
      float d = std::sqrt(d2);
      if(d<1.f) { dx = 1.f; dz = 0.f; d = 1.f; }
      const float push = (r-d);
      const float mp = weight(p), mq = weight(q);
      if(mp<=0 && mq<=0) continue;
      const float wp = mp/(mp+mq), wq = 1.f-wp;
      // a little a frame (no jump of the whole overlap at once)
      const float pmax = std::min(push,maxPush);
      if(wp>0 && shove(p,-dx/d*pmax*wp,-dz/d*pmax*wp)) placeNpc(p);
      if(wq>0 && shove(q, dx/d*pmax*wq, dz/d*pmax*wq)) placeNpc(q);
      }
    // the hero: pushed off him
    if(weight(p)>0 && std::fabs(p.pos.y-hero.y)<170.f) {
      float dx = p.pos.x-hero.x, dz = p.pos.z-hero.z;
      const float r = radius(p)+40.f, d2 = dx*dx+dz*dz;
      if(d2<r*r && d2>1.f) {
        const float d = std::sqrt(d2);
        if(onLog && r-d>15.f && overlapLog<=0) {
          overlapLog = 1.f;
          onLog("bodies: " + (p.title.empty() ? p.e.name : p.title) + " pushed off the hero, " +
                std::to_string(int(d)) + " cm apart of " + std::to_string(int(r)));
          }
        const float pmax = std::min(r-d,maxPush);
        if(shove(p,dx/d*pmax,dz/d*pmax)) placeNpc(p);
        }
      }
    }
  }

int World::nearestFriend(const Float3& p) const {
  int best = -1;
  float bd = 2500.f*2500.f;
  for(size_t i=0; i<npcs.size(); ++i) {
    const auto& n = npcs[i];
    if(!n.ch || n.off || n.down() || n.voice.empty() || !(n.ally || n.militia)) continue;
    const float dx = n.pos.x-p.x, dz = n.pos.z-p.z, d = dx*dx+dz*dz;
    if(d<bd) { bd = d; best = int(i); }
    }
  return best;
  }

int World::npcByEntity(const std::string& name) const {
  const std::string k = g3::lowerName(name);
  for(size_t i=0; i<npcs.size(); ++i)
    if(g3::lowerName(npcs[i].e.name)==k)
      return int(i);
  return -1;
  }

bool World::cityCentre(const std::string& city, Float3& out) const {
  auto it = cityCentres.find(g3::lowerName(city));
  if(it==cityCentres.end() || it->second.second<=0)
    return false;
  out = it->second.first*(1.f/float(it->second.second));
  return true;
  }

void World::setGuideWay(size_t i, const std::vector<Float3>& way, bool endsThere) {
  if(i>=npcs.size() || way.empty()) return;
  auto& n = npcs[i];
  auto d2 = [](const Float3& a, const Float3& b) { return (a.x-b.x)*(a.x-b.x)+(a.z-b.z)*(a.z-b.z); };
  n.road = way;
  if(endsThere) n.guideTo = way.back();
  else          n.road.push_back(n.guideTo);
  n.roadAt = 0;
  const float mine = d2(n.pos,n.guideTo);
  while(n.roadAt+1<n.road.size() && d2(n.road[n.roadAt],n.guideTo)>=mine) ++n.roadAt;
  n.roadFixed = true;
  n.roadT = 1e9f;
  if(onLog) onLog("guide: " + n.e.name + " takes the given way of " + std::to_string(way.size()) + " points, from point " + std::to_string(n.roadAt+1));
  }

void World::setFollow(size_t i, int mode, const Float3& to) {
  if(i>=npcs.size())
    return;
  auto& n = npcs[i];
  n.follow  = mode;
  n.guideTo = to;
  n.road.clear(); n.roadAt = 0; n.viaT = 0; n.roadT = 0;      // a new way along the roads
  if(mode!=3) n.arrived = false;
  n.roadFixed = false;
  if(mode==1) n.ally = true;        // with the hero: fights at his side
  if(mode==0) { n.phase = -1; n.walk = 0; }
  else        { leaveSeat(n); n.chatWith = -1; n.action = 0; n.dayStuckN = 0; }   // up from its seat, the chat over
  }

void World::stayHere(size_t i) {
  if(i>=npcs.size())
    return;
  auto& n = npcs[i];
  n.follow = 0;
  n.home = n.pos; n.homeYaw = n.yaw;
  for(auto& p:n.place) p.ok = false;
  n.placesLooked = true;
  n.phase = -1;
  n.stayed = true;
  }

void World::stayAt(size_t i, const Float3& p) {
  if(i>=npcs.size())
    return;
  npcs[i].pos = p;
  stayHere(i);
  placeNpc(npcs[i]);
  }

std::vector<std::pair<size_t,int>> World::storyNpcs() const {
  std::vector<std::pair<size_t,int>> out;
  for(size_t i=0; i<npcs.size(); ++i) {
    if(npcs[i].follow==1) out.push_back({i,1});
    else if(npcs[i].stayed) out.push_back({i,-1});
    }
  return out;
  }

void World::placeNpc(Npc& n) {
  const float c = std::cos(n.yaw)*n.scale, s = std::sin(n.yaw)*n.scale;
  Mat4 m;   // rotation about y (row vectors): +z turns to (sin, 0, cos), as the hero
  m.m[0] = c;  m.m[2]  = -s;
  m.m[8] = s;  m.m[10] = c;
  m.m[5] = n.scale;
  m.m[12] = n.pos.x; m.m[13] = n.pos.y; m.m[14] = n.pos.z;
  n.model = m;
  }

bool World::sectorOn(const std::string& name) {
  auto it = sectorDefault.find(name);
  if(it!=sectorDefault.end())
    return it->second;
  // GENOMFLE: the offset of the string table at 10; the byte before it is the flag (gCSector, after IsPersistable)
  bool on = true;
  auto d = vfs.read(name + ".sec");
  if(d.size()>14) {
    uint32_t off = 0;
    std::memcpy(&off,d.data()+10,4);
    if(off>0 && off<=d.size() && off+4<=d.size() && d[off]==0xEF && d[off+1]==0xBE && d[off+2]==0xAD && d[off+3]==0xDE)
      on = d[off-1]!=0;
    }
  sectorDefault[name] = on;
  return on;
  }

void World::setSector(const std::string& name, bool on) {
  const std::string k = g3::lowerName(name);
  sectorChanged[k] = on;
  size_t n = 0;
  for(auto& p:npcs)
    if(p.sector==k) {
      p.off = !on;
      if(!on) p.ch.reset();
      ++n;
      }
  if(onLog)
    onLog("sector " + k + (on ? " on" : " off") + ": " + std::to_string(n) + " people");
  }

void World::resetSectors() {
  sectorChanged.clear();
  for(auto& p:npcs) {
    const bool off = !p.sector.empty() && !sectorOn(p.sector);
    if(off && !p.off) p.ch.reset();
    p.off = off;
    }
  }

void World::updateNpcs(const Float3& hero, float dt, uint8_t frame) {
  frameDt = std::max(dt,0.f);
  int built = 0;
  if(!heroAnim || heroAnim->attack!=2) {
    // a blow of the hero over that met nobody though someone stood before him: how near the blade came (the log)
    if(swingOn && !heroStrikeDone && swingWho>=0 && size_t(swingWho)<npcs.size() && onLog)
      onLog("blow of the hero missed " + npcs[size_t(swingWho)].e.name + " (" + std::to_string(int(swingDist)) +
            " cm away): the blade " + (swingBoneGap<1e8f ? std::to_string(int(swingBoneGap)) : std::string("-")) +
            " cm from its bones, " + std::to_string(int(swingBodyGap)) + " cm from its body" +
            (npcs[size_t(swingWho)].ch && npcs[size_t(swingWho)].ch->boneR.size()==npcs[size_t(swingWho)].ch->skeleton.size() ? "" : " (no bone shapes)"));
    heroStrikeDone = false;
    swingOn = false; swingWho = -1; swingBoneGap = swingBodyGap = 1e9f;
    }
  else swingOn = true;
  // the blade of the hero in the world (from the hand slot through the middle of the weapon to its tip): a blow
  // lands where it meets a body, not at a fixed moment of the motion
  bladePrevOk = bladeOk; bladePrevA = bladeA; bladePrevB = bladeB;
  bladeOk = false;
  if(heroAnim && heroWeapon && heroAnim->inHand && heroAnim->attack==2) {
    const Mat4 wm = heroAnim->weaponLocal*heroModel;
    if(bladeKnown) {
      // the blade as the template gives it (the trail of the blow)
      bladeA = wm.transformPoint(bladeFrom);
      bladeB = wm.transformPoint(bladeTo);
      bladeOk = true;
      }
    else {
      const Float3 c = heroWeapon->center;
      const float cl = std::sqrt(c.x*c.x+c.y*c.y+c.z*c.z);
      if(cl>1.f) {
        const float k = (cl+heroWeapon->radius)/cl;
        bladeA = wm.transformPoint({c.x*0.25f,c.y*0.25f,c.z*0.25f});
        bladeB = wm.transformPoint({c.x*k,c.y*k,c.z*k});
        bladeOk = true;
        }
      }
    }
  else bladePrevOk = false;
  // each blow of the hero (its raising begins): the enemies before him decide at once whether they block it
  {
    const int att = heroAnim ? heroAnim->attack : 0;
    if(att==1 && heroSwingAtt!=1) ++heroSwing;
    heroSwingAtt = att;
  }
  staggerCool = std::max(0.f,staggerCool-dt);
  overlapLog  = std::max(0.f,overlapLog-dt);
  if(dt>0)
    separateNpcs(hero);
  // the fights going on: who is fought by how many (no more than three on one; the others pick another or wait)
  attackers.assign(npcs.size()+1,0);
  for(int k:nearFighters) {
    const auto& m = npcs[size_t(k)];
    if(m.fighting()) {
      if(m.foe==-1) ++attackers[npcs.size()];
      else if(m.foe>=0 && size_t(m.foe)<npcs.size()) ++attackers[size_t(m.foe)];
      }
    }
  if(debugFight && (fightLogT -= dt)<=0 && onLog) {
    fightLogT = 2.f;
    std::string line = "fight:";
    for(int k:nearFighters) {
      const auto& m = npcs[size_t(k)];
      if(m.fight==0 && m.foe==-2) continue;
      line += " " + m.e.name + "[" + std::to_string(m.fight) + " foe " + (m.foe>=0 ? npcs[size_t(m.foe)].e.name : std::to_string(m.foe)) +
              " hp " + std::to_string(int(m.hp)) + "]";
      }
    onLog(line);
    }
  // those who may fight near the hero (enemies, allies): the targets are looked for among them
  // (while the raid on Ardea goes on, all who fight in it: the friends hunt the raiders over the whole village)
  // (the same for the battle of a town held by the orcs: its orcs, the friends, its risen people)
  pathsThisFrame = 0;
  heroAt = hero;
  for(auto& n:npcs) if(n.pathT>0) n.pathT -= dt;
  const bool ardeaRaid = !ardeaFreed() && !raiders.empty();
  const int  townBattle = battleGoingOn(hero);
  // the battle won: its last orc fell; the risen people go back to their day
  for(auto& bt:battles)
    if(bt.state==1) {
      bool left = false;
      for(auto i:bt.orcs) if(!npcs[i].off && !npcs[i].down()) { left = true; break; }
      if(!left) {
        bt.state = 2;
        townFreed = bt.town;
        for(auto& n:npcs)
          if(n.militia && n.town==bt.town) {
            n.militia = false; n.ally = false;
            if(n.fight!=5 && n.fight!=6) { n.fight = 0; n.foe = -2; n.hp = n.hpMax; if(n.ch) n.ch->cur = 0; }
            n.phase = -1;
            }
        if(onLog) onLog("the town " + bt.town + " is free");
        }
      }
  const bool raid = ardeaRaid || townBattle>=0;
  auto enemyOfBattle = [&](const Npc& n) {
    return (ardeaRaid && n.raider) || (townBattle>=0 && n.battle==townBattle);
    };
  auto inRaid = [&](const Npc& n) { return raid && (enemyOfBattle(n) || n.ally || n.militia); };
  nearFighters.clear();
  for(size_t i=0; i<npcs.size(); ++i) {
    const auto& n = npcs[i];
    if(!n.ch || n.off || (!n.hostile && !n.ally)) continue;
    const float dx = n.pos.x-hero.x, dz = n.pos.z-hero.z;
    const float r = inRaid(n) ? 9000.f : roi;
    if(dx*dx+dz*dz<r*r) nearFighters.push_back(int(i));
    }
  // the sword of the hero swishing at the beginning of each blow
  if(heroAnim) {
    // a light swish for the first blow, a heavier one for the next of a combination, the hardest for the third
    if(heroAnim->attack==2 && heroAttackPrev!=2)
      sfx.push_back({heroAnim->combo>=2 ? "sfx_ani_fight_whoosh_power_" : heroAnim->combo==1 ? "sfx_ani_fight_whoosh_normal_" :
                     "sfx_ani_fight_whoosh_light_",hero});
    heroAttackPrev = heroAnim->attack;
    }
  for(auto& n:npcs) {
    if(n.off)
      continue;
    const float dx = n.pos.x-hero.x, dz = n.pos.z-hero.z, d = std::sqrt(dx*dx+dz*dz);
    // Entity.ROI of ge3.ini (40 m): people and animals within it move and fight; the fighters of the raid live
    // over the whole village
    const float near = inRaid(n) ? 9000.f : roi;
    if(!n.ch && !n.failed && d<std::max(4500.f,near) && built<2) {
      // at most two new people a frame: no stutter while walking into a town
      n.ch = buildNpc(n.e);
      n.failed = !n.ch;
      if(onLog && n.ch)
        onLog("person at " + std::to_string(int(n.pos.x)) + "," + std::to_string(int(n.pos.z)) + ": " + n.e.body +
              " / " + n.e.head + " " + n.e.headVariant + " " + n.e.hair + " " + n.e.beard);
      ++built;
      }
    else if(n.ch && d>std::max(7000.f,near+2000.f))
      n.ch.reset();
    // under the ground (Lester came to the raid of Ardea from 90 m away, where there was no collision yet, and
    // walked on 28 m under the hill: walking only steps 1.6 m up, so it never came out): nothing under it but a
    // surface above - it is put on that surface. Not seen by the hero either way (it was inside the hill)
    if(!n.fileYSet) { n.fileY = n.pos.y; n.fileYSet = true; }
    n.groundCheck -= dt;
    if(n.groundCheck<=0 && d<2500.f) {
      n.groundCheck = 1.f;
      float gy = 0;
      // (Fix 302: there may be something far below it - Lester walked on a surface 50 m under Ardea, y 130 against
      // 5400 - so not only "nothing under it": no floor near under its feet and the surface over it high above.
      // One on a floor (a cave, a cellar, the ground floor of a house) has its floor within 40 cm and stays.)
      float below = 0, top = 0;
      const bool floor = groundHeight(n.pos.x,n.pos.z,n.pos.y+40.f,below) && n.pos.y-below<80.f;
      const bool onTop = groundHeight(n.pos.x,n.pos.z,n.pos.y+100000.f,top);
      const bool lost = std::fabs(n.fileY-top)+500.f<std::fabs(n.fileY-n.pos.y);
      if(onTop && top-n.pos.y>600.f && (!floor || (top-n.pos.y>2000.f && lost))) {
        // (a floor under it but 20 m of world over it, and its own place of the world is up there, not down here:
        // walked onto a mesh under the ground (Lester). The people of a mine or a cave have their place down there
        // and stay)
        gy = top;
        if(onLog) onLog("under the ground: " + n.e.name + " at " + std::to_string(int(n.pos.x)) + "," + std::to_string(int(n.pos.y)) + "," +
                        std::to_string(int(n.pos.z)) + ", put on the surface " + std::to_string(int(gy-n.pos.y)) + " cm above" +
                        (floor ? " (stood on something down there, its height in the file " + std::to_string(int(n.fileY)) + ")" : ""));
        n.pos.y = gy;
        if(n.follow==4) n.guideTo.y = gy;
        placeNpc(n);
        }
      else if(onTop && top-n.pos.y>2000.f && !n.deepLogged && onLog) {
        n.deepLogged = true;   // (a mine, a cave - or not: then the log tells)
        onLog("deep: " + n.e.name + " at " + std::to_string(int(n.pos.x)) + "," + std::to_string(int(n.pos.y)) + "," +
              std::to_string(int(n.pos.z)) + ", surface " + std::to_string(int(top-n.pos.y)) + " cm above, its height in the file " +
              std::to_string(int(n.fileY)) + ", left there");
        }
      }
    // the one the hero talks to looks at him the whole talk (its day turned it away again: the hero spoke to its back);
    // sitting or lying it stays as it is (at a work, the anvil, the field: it leaves the work and looks at him)
    if((int(&n-npcs.data())==talkNpc || n.warn>0) && !n.down() && !(n.walk==2 && seatedMotion(n.action))) {
      const float y = std::atan2(hero.x-n.pos.x,hero.z-n.pos.z);
      if(std::fabs(std::remainder(y-n.yaw,6.2831853f))>0.05f) { n.yawTarget = y; n.turning = true; }
      }
    if(n.turning) {
      // turning to someone: the shortest way, about a quarter turn in 0.4 s
      float diff = std::remainder(n.yawTarget-n.yaw,6.2831853f);
      const float step = 4.f*dt;
      if(std::fabs(diff)<=step) { n.yaw = n.yawTarget; n.turning = false; }
      else n.yaw += diff>0 ? step : -step;
      placeNpc(n);
      }
    // (warning him of his weapon it stands where it is: ZS_ReactToWeapon, its day goes on after)
    if(n.warn>0 && (n.walk==1 || n.walk==3)) { n.walk = 2; n.action = 0; n.path.clear(); }
    if(n.e.kind.empty() && n.fight==0 && int(&n-npcs.data())!=talkNpc && n.warn==0 && dt>0) {
      if(ransackStep(n,dt,n.ch && d<=roi)) {}
      else if(n.follow!=0) followHero(n,hero,dt,n.ch && d<=roi);
      else            planDay(n,dt,n.ch && d<=roi);
      }
    if(!n.ch || d>near)
      continue;            // far: the last pose stays
    auto& c = *n.ch;
    auto rnd = [&]() { c.rng = c.rng*1664525u+1013904223u; return float(c.rng>>8)/float(1u<<24); };
    const auto& motions = *c.motions;
    c.t += dt;
    c.talkLeft = std::max(0.f,c.talkLeft-dt);
    // how fast it really gets on (walls, the bodies of others): the legs move only when it does (it ran on the
    // spot against a crowd or a crate)
    if(dt>0) {
      float v = 0;
      if(n.prevSet) { const float mx = n.pos.x-n.prevPos.x, mz = n.pos.z-n.prevPos.z; v = std::sqrt(mx*mx+mz*mz)/dt; }
      if(v>2500.f) v = 0;                         // put somewhere at once: no running
      n.moveSpd += (v-n.moveSpd)*std::min(1.f,dt*8.f);
      n.prevPos = n.pos; n.prevSet = true;
      }
    // fighting: an enemy near the hero runs at him and strikes; hit, it staggers; at no life left it falls
    if(n.ally && !n.armed) armNpc(n);      // the friends carry their weapon on the back from the start
    // (the people of a town after its battle too: those lying get up with the motions of fighting)
    const bool downPerson = c.person && (n.fight==5 || n.fight==6 || n.fight==8);   // lying or getting up
    // (a person at peace within the reach of the hero swinging his weapon: his blow may land on it. Before, the
    // whole of the fighting below - the blow of the hero with it - was only for those already fighting: enemies,
    // friends, the orcs of a town; a blow went through every man of a town, only orcs could be struck)
    const bool inHisSwing = c.person && heroAnim && heroAnim->attack!=0 && d<450.f && !n.ally && n.follow==0 &&
                            int(&n-npcs.data())!=talkNpc;
    // (the undead on the human skeleton fight with the motions of a person: their templates name hero motions - the
    // zombies and skeletons of the game have only standing ones of their own; before, being enemies but no friends
    // nor men of a town, they got no motions of fighting and only stood)
    // (and every person fighting the hero: one provoked by him, one set on him by a talk, a hostile one - before,
    // a man of a town told to attack (Attack of the infos) got no motions of fighting and stood where he was)
    const MotionSet* fs = c.person ? ((n.ally || n.militia || n.undead || downPerson || n.provoked || n.hostile || inHisSwing) && personFight.hit>=0 ? &personFight : nullptr) : setOf(c);
    // (an orc of a town at peace too: the hero may strike it, which starts the battle for the town)
    // the one the hero talks to: it stops fighting and running (Gorn ran off in the middle of his talk)
    if(int(&n-npcs.data())==talkNpc && n.fight!=5 && n.fight!=6 && n.fight!=8 && n.fight!=0) {
      n.fight = 0; n.foe = -2; c.cur = 0; c.t = 0;
      }
    // (nor does it walk on the spot: its walk stopped where the talk began)
    if(int(&n-npcs.data())==talkNpc && (n.walk==1 || n.walk==3)) { n.walk = 2; n.action = 0; n.path.clear(); }
    // fighting switched off (combatOn: the old fight is out, a new sword fight is being made): nobody fights, the
    // ones that were fighting stop where they are and go on with their day
    if(!combatOn && n.fight!=0 && !n.down() && n.fight!=8) { n.fight = 0; n.foe = -2; n.blocking = -1; c.cur = 0; c.t = 0; }
    if(combatOn && fs && (n.hostile || n.ally || n.battle>=0 || (n.militia && n.fight!=0) || downPerson || inHisSwing) && dt>0 && int(&n-npcs.data())!=talkNpc) {
      const int self = int(&n-npcs.data());
      if(n.hpMax<=0) {
        if(!n.armed)
          armNpc(n);
        if(n.level<0) n.level = n.e.kind=="orc" ? 10 : (n.ally ? 20 : 5);
        if(n.levelMax<n.level) n.levelMax = n.level;
        // the life of the scripts of the game (GetHitPointsMax): 20 a level of its LevelMax, at least 100
        n.hpMax = n.hp = float(g3::rules::npcHitPointsMax(n.levelMax));
        }
      auto setMotion = [&](int m) { if(m>=0 && c.cur!=m) { c.cur = m; c.t = 0; } };
      auto mdur = [&](int m) { return m>=0 ? motions[size_t(m)]->duration : 0.5f; };
      // the motions of a blow by its move (gEAction 2 PowerAttack, 3 QuickAttack where the kind has them, else the
      // attack): raising (none: the blow at once) and the blow
      auto blowOf = [&](int mv, int& r, int& h) {
        const bool two2 = n.weapon!=nullptr && fs->hit2>=0;
        r = two2 ? fs->raise2 : fs->raise; h = two2 ? fs->hit2 : fs->hit;
        int pr = -1, ph = -1;
        if(mv==2) { pr = two2 ? fs->powerRaise2 : fs->powerRaise; ph = two2 ? fs->powerHit2 : fs->powerHit; }
        if(mv==3) {
          // right, left, right...: the left one where the kind has it, else the right one again
          const int lr = two2 ? fs->quickRaiseL2 : fs->quickRaiseL, lh = two2 ? fs->quickHitL2 : fs->quickHitL;
          if(n.quickLeft && lh>=0) { pr = lr; ph = lh; }
          else                     { pr = two2 ? fs->quickRaise2 : fs->quickRaise; ph = two2 ? fs->quickHit2 : fs->quickHit; }
          }
        if(ph>=0) { r = pr; h = ph; return mv; }
        return 1;      // no motion of it: an attack (and as an attack it hurts)
        };
      // its blow begins: the move it is (what it hurts, how hard it strikes, how far it carries it: OnHit,
      // GetCombatMoveLength) only where the kind has its motion
      auto startBlow = [&](int mv) {
        int r = -1, h = -1;
        n.blowMove = blowOf(mv,r,h);
        if(n.blowMove==3) n.quickLeft = !n.quickLeft;
        n.fight = 2; n.fightT = 0; c.cur = -1;
        setMotion(r>=0 ? r : (h>=0 ? h : 0));
        if(r<0) { n.fight = 3; n.struck = false; }
        if(onLog && debugFight && n.blowMove!=1) onLog("blow of " + n.e.name + ": " + (n.blowMove==2 ? "power attack" : "quick attack"));
        };
      const Float3 fwdHero{heroModel.m[8],0,heroModel.m[10]};
      // reeling from a blow: not again and again (several beating one held it reeling the whole time, it never
      // struck back; under the blows of the hero it jumped at each one). After it reels it shrugs blows off for a
      // while - an orc longer than a man - and in its own blow it is not stopped at all.
      // reeling from a blow (OnHit of the scripts): every blow not parried, whatever it did (FullStop) - a quick
      // stumble for a weak one, else a stumble to the left or right; with the two-handed weapon its own motions.
      // The body is carried back along the blow as far as the motion says (below, fight 4)
      bool byHero = false;      // the blow is the hero's (it always cries out: the PC)
      auto stagger = [&]() {
        if(n.sitPhase!=0) return;      // knocked to sitting: it gets up first
        const bool wasFighting = n.fight!=0;     // its weapon drawn (combat mode of OnHit)
        n.fight = 4; n.fightT = 0;
        // (ours, not the game's: OnHit of Script_Game.dll has no such time - there every blow not parried makes it
        // reel again. Here the blows of the others do not make it reel again for a while - the reeling 0.8 s and as
        // long again for an orc, 0.5 s for the others; else three friends of the hero beating one orc kept it
        // reeling the whole fight and it never struck once)
        n.staggerCool = n.e.kind=="orc" ? 1.6f : 0.9f;
        if(!n.voice.empty() && (byHero || rnd()<0.6f)) shouts.push_back({n.voice,"aargh",n.pos});
        const bool two = n.weapon!=nullptr && fs->hit2>=0;
        // StumbleL / StumbleR (_AI_Stumble, 0x1004ab00): by the motion of the blow that struck it - "_L." in its name
        // the left one, else the right one (reelSide, set where the blow lands); not known: by lot
        const int side = n.reelSide>=0 ? n.reelSide : (rnd()<0.5f ? 0 : 1);
        n.reelSide = -1;
        // from behind: the blow goes the way it faces (it reels forward: _Hit_N_Back)
        const bool back = n.hitDirX*std::sin(n.yaw)+n.hitDirZ*std::cos(n.yaw)>0.3f;
        int m = -1;
        // which reeling (OnHit, g3::rules::reelOf): a man or an orc fighting by the strength of the blow - 4 and more
        // down to sitting (ZS_SitKnockDown, up again after), under 2 a quick stumble, else a stumble; one not
        // fighting (no weapon drawn) and every other kind (beasts, skeletons, goblins) always a stumble
        const bool humanOrOrc = n.e.kind.empty() || n.e.kind=="orc";
        const auto reel = g3::rules::reelOf(n.hitStrength,humanOrOrc,wasFighting,true);
        const int sd = two && fs->sitDown2>=0 ? fs->sitDown2 : fs->sitDown;
        if(reel==g3::rules::Reel::SitDown && sd>=0) { m = sd; n.sitPhase = 1; }
        if(m<0 && back) m = two && fs->stumbleBack2[side]>=0 ? fs->stumbleBack2[side] : fs->stumbleBack[side];
        if(m<0 && reel==g3::rules::Reel::Quick) m = two && fs->quick2>=0 ? fs->quick2 : fs->quick;
        if(m<0) m = two && fs->stumble2[side]>=0 ? fs->stumble2[side] : fs->stumble[side];
        if(m<0) m = fs->stumble[0];
        c.cur = -1;
        setMotion(m);
        if(c.cur<0) c.cur = 0;
        // The body takes the blow at once (the PC: in the frame of the blow the orc is already bent by it): the
        // reeling begins near the pose where its motion bends the body the most, not from its first key (the
        // stance, the bending came a fifth of a second late). That moment: where the nodes of the body are
        // furthest from where they are at the start, in the first 60% of the motion. Begun at 3/4 of the way
        // there, the rest of the bending still shows. Ours, not read from the game.
        n.reelT0 = 0;
        if(m>=0 && size_t(m)<c.bound.size() && n.sitPhase==0) {
          const g3::Motion* mo = motions[size_t(m)].get();
          auto it = reelPeak.find(mo);
          if(it==reelPeak.end()) {
            std::vector<g3::Affine> m0, mt;
            c.skeleton.pose(c.bound[size_t(m)],0.f,nullptr,0,0,m0);
            float best = 0, at = 0;
            constexpr int N = 24;
            for(int i=1; i<=N; ++i) {
              const float t = mo->duration*0.6f*float(i)/float(N);
              c.skeleton.pose(c.bound[size_t(m)],t,nullptr,0,0,mt);
              float sum = 0;
              for(size_t k=0; k<c.skeleton.size(); ++k) {
                const auto a = c.skeleton.position(m0,int(k)), b = c.skeleton.position(mt,int(k));
                sum += std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z));
                }
              if(sum>best) { best = sum; at = t; }
              }
            it = reelPeak.emplace(mo,at).first;
            if(onLog) onLog("reeling " + std::to_string(m) + " of " + (n.e.kind.empty() ? std::string("people") : n.e.kind) +
                            ": bent the most at " + std::to_string(at) + " s of " + std::to_string(mo->duration) + " s");
            }
          n.reelT0 = it->second*0.75f;
          c.t = n.reelT0;
          }
        if(onLog && debugFight && m>=0)
          onLog(std::string(n.sitPhase==1 ? "knocked to sitting: " : back ? "reels (from behind): " : "reels: ") + n.e.name + " (strength " + std::to_string(n.hitStrength) +
                (reel==g3::rules::Reel::Quick ? ", quick" : reel==g3::rules::Reel::SitDown ? ", sit" : ", stumble") + ", " +
                std::to_string(int(motions[size_t(m)]->move)) + " cm in " + std::to_string(int(motions[size_t(m)]->duration*100.f)) + "/100 s)");
        };
      if(n.fight!=4) n.sitPhase = 0;
      // hit by someone else (an ally, an enemy): staggering or falling, asked for in their turn
      // (not while it shrugs blows off after reeling, nor in the middle of its own blow: it strikes through)
      if(n.hitReq==1 && !n.down()) {
        n.carryK = 1;
        n.hitReq = 0;
        // (its recovery after the blow is no longer the blow: there it can be made to reel)
        bool recovering = false;
        if(n.fight==3 && n.struck)
          for(auto& [h,r] : fs->recover) if(r==c.cur) recovering = true;
        if(n.staggerCool<=0 && ((n.fight!=2 && n.fight!=3) || recovering)) stagger();
        else if(onLog && debugFight) onLog("shrugs the blow off: " + n.e.name + (n.fight==2 || n.fight==3 ? " (in its own blow)" : ""));
        }
      if(n.hitReq==2 && !n.down()) { n.hitReq = 0; n.fight = 5; n.fightT = 0; }
      n.hitReq = 0;
      if(n.hpMax>0 && n.hp<=0 && !n.down() && n.fight!=8) { n.fight = 5; n.fightT = 0; }   // no life left: down, whatever it did
      // the answer to his blow (Script_Game.dll, the extended A.I.: SelectCombatMove, scored and picked as
      // g3::rules::duelMove reads them): one with a weapon face to face with the hero - the one he goes for, he facing
      // it, it inside the reach of his move - and standing ready (not in a blow of its own nor reeling: only then does
      // ZS_Attack_Loop choose) chooses the moment he raises his weapon: the parade, its own blow at once, a step back
      // or nothing. A blow that lands makes it reel, so the next of his combination comes through.
      if((n.hostile || n.battle>=0) && n.weapon && heroAnim && heroAnim->attack==1 && n.blockSwing!=heroSwing && !n.down() &&
         d<330.f+bodyReach(n.e.kind) && std::fabs(n.pos.y-hero.y)<150.f+bodyReach(n.e.kind) &&
         (n.hostile ? (n.foe==-1 || int(&n-npcs.data())==blowTarget) : true)) {
        // (only the one he goes for, or one fighting him: before, every orc near him dropped the friend it fought
        // to hold its weapon against the hero, and turned on him - with many about they all stood blocking)
        const float ax = n.pos.x-hero.x, az = n.pos.z-hero.z;
        const float hf = (ax*fwdHero.x+az*fwdHero.z)/std::max(d,1.f);     // he faces it
        const float fx = std::sin(n.yaw), fz = std::cos(n.yaw);
        const bool sees = -(ax*fx+az*fz)>0.f;
        // (also one reeling from his last blow, past the half of its reeling - a guess, not read from the scripts:
        // there ZS_Stumble ends before the next choice, but the reeling of an orc lasts 0.8 s and the next blow of
        // his combination came while it still reeled, so no orc ever got its weapon up against a combination; from
        // the reeling only the parade or the step back, no blow of its own)
        const bool reeling = n.fight==4 && n.sitPhase==0 && c.cur>=0 && c.t>=0.5f*mdur(c.cur);
        const bool free = n.fight==0 || n.fight==1 || n.fight==7 || n.fight==9 || reeling;
        if(hf>0.5f && sees && free) {
          n.blockSwing = heroSwing;
          g3::rules::DuelChoice ch;
          ch.reach      = d<=float(g3::rules::attackRange(n.e.kind,false,1))-25.f;
          ch.recovering = n.sinceStrike<0.6f;
          ch.lastMove   = n.lastMove;
          ch.mistake    = g3::rules::combatMistake(std::max(1,n.level),n.ally);
          const int mv = g3::rules::duelMove(ch,[&](int k){ return std::min(k-1,int(rnd()*float(k))); });
          if(mv!=0) n.lastMove = mv;
          if(onLog && debugFight) onLog("choice of " + n.e.name + ": " + std::to_string(mv) + (reeling ? " (reeling)" : ""));
          if(reeling && mv!=16 && mv!=53) {
            // it reels on
            }
          else if(mv==16) {
            n.blocking = heroSwing;
            n.fight = 9; n.fightT = 0;
            if(n.hostile) n.foe = -1;
            const bool two = fs->hit2>=0;
            const int pm = two && fs->parade2>=0 ? fs->parade2 : fs->parade>=0 ? fs->parade : (two ? fs->raise2 : fs->raise);
            c.cur = -1; setMotion(pm>=0 ? pm : 0);
            }
          else if((mv==1 || mv==2 || mv==3) && n.fight!=9) {
            // its own blow straight away: the one landing first wins
            if(n.hostile) n.foe = -1;
            startBlow(mv);
            }
          else if(mv==53 && d>1.f) {
            // a step back (out of the reach of his blow: it goes by)
            n.knockX = ax/d*260.f; n.knockZ = az/d*260.f; n.knockT = 0.4f;
            }
          }
        }
      // the blow of the hero: once, at a third of his striking motion; the nearest enemy before him
      // A blow lands only where the blade meets the body (gCTouchDamage_PS: the touch is the blow): one that passes
      // by is a miss. Before, a blow that had not met it by 60% of the motion landed anyway - the blade went through
      // the air or through the body and the orc reeled a moment later, nothing to see of the blow. Without the
      // shapes of a body (a creature not built, no blade known) as before.
      const bool touchOnly = bladeOk && n.ch && !n.ch->mats.empty();
      const float heroDur = heroAnim && heroAnim->cur>=0 ? heroAnim->motions[size_t(heroAnim->cur)]->duration : 1.f;
      // the one before him in this blow: how near the blade comes (written to the log when the blow misses)
      // who his blow may land on: every one but his friends and those following him (the PC: the hero may strike
      // anyone; a person at peace struck fights back - ReactToDamage, below). Before, only enemies and the orcs of
      // a town: a blow went through the people of a town as through the air
      const bool mayHit = n.hostile || n.battle>=0 || (!n.ally && n.follow==0 && !n.off && int(&n-npcs.data())!=talkNpc);
      if(bladeOk && !heroStrikeDone && mayHit && !n.down() && d<350.f &&
         (int(&n-npcs.data())==blowTarget || (n.pos.x-hero.x)*fwdHero.x+(n.pos.z-hero.z)*fwdHero.z>0.4f*d) &&
         (swingWho<0 || swingWho==int(&n-npcs.data()) || d<swingDist)) {
        float bg = 0, dg = 0;
        bladeGaps(n,bg,dg);
        if(swingWho!=int(&n-npcs.data())) { swingBoneGap = swingBodyGap = 1e9f; }
        swingWho = int(&n-npcs.data()); swingDist = d;
        swingBoneGap = std::min(swingBoneGap,bg); swingBodyGap = std::min(swingBodyGap,dg);
        }
      if(mayHit && heroAnim && heroAnim->attack==2 && heroAnim->cur>=0 && !heroStrikeDone && !n.down() &&
         (touchOnly ? (heroAnim->t>=heroDur*0.3f && heroAnim->t<=heroDur*0.92f && bladeMeets(n))
                    : (heroAnim->t>=heroDur*0.6f || (heroAnim->t>=heroDur*0.12f && bladeMeets(n)))) &&
         d<(int(&n-npcs.data())==blowTarget ? 280.f : 230.f)+bodyReach(n.e.kind) &&
         std::fabs(n.pos.y-hero.y)<150.f+bodyReach(n.e.kind)) {
        const float ax = n.pos.x-hero.x, az = n.pos.z-hero.z;
        if((ax*fwdHero.x+az*fwdHero.z)>0.4f*d || int(&n-npcs.data())==blowTarget) {
          heroStrikeDone = true;
          lastHit = int(&n-npcs.data());
          if(onLog && debugFight)
            onLog(std::string("blow of the hero on ") + n.e.name + (bladeMeets(n) ? ": the blade met it" : ": late (the blade did not meet it)") +
                  " " + std::to_string(int(d)) + " cm away" +
                  " at " + std::to_string(int(100.f*heroAnim->t/std::max(0.01f,heroAnim->motions[size_t(heroAnim->cur)]->duration))) + "%");
          // the hero strikes an orc of a town at peace: that one fights him (as in the game: it beats him down);
          // only when an orc of the town is killed does the town rise
          if(!n.hostile && n.battle>=0 && battles[size_t(n.battle)].state==0) { n.hostile = true; n.provoked = true; n.foe = -1; }
          // one at peace struck (gEAttackReason 9 ReactToDamage of AssessHit): it fights him; a person cries out
          // YouDareHitMe first (StartSayAttackReason, Script_Game.dll 0x100515aa). Beaten down, he is left with
          // NeverHitMeAgain (StartSayAttackEnd); a crime of Attack where its town sees it (Viewer::crimesUpdate)
          else if(!n.hostile && n.battle<0 && !n.ally) {
            n.hostile = true; n.provoked = true; n.foe = -1; n.attackReason = 9; n.warn = 0;
            if(n.fight==0 || n.fight==7) { n.fight = 1; n.cool = 0; }
            if(n.e.kind.empty() && !n.voice.empty()) shouts.push_back({n.voice,"youdarehitme",n.pos});
            if(onLog) onLog("provoked: " + n.e.name + " struck by the hero (ReactToDamage): fights him");
            }
          // blocked: its weapon was up against this blow (decided as he raised it)
          // a parade held is a stance (CanParade of Script_Game.dll: the one striking in its field of view, the blow
          // not a HackAttack): it stops every blow of his from before it, the next of his combination too - before,
          // only the one blow it had chosen the parade against, the next went through the raised weapon
          const bool heroBefore = -((n.pos.x-hero.x)*std::sin(n.yaw)+(n.pos.z-hero.z)*std::cos(n.yaw))>0.f;
          if(n.fight==9 && (n.blocking==heroSwing || heroBefore)) {
            n.blocking = heroSwing;
            ++n.parries; n.parryT = 0;
            n.fightT = 0;
            // The bag held from behind (the player: an orc parrying is someone holding the training bag - the hero
            // strikes the weapon): the blade meets something hard - it halts 0.05 s and springs back a little
            // (0.12 s of the blow backwards), then the blow is over (the next of the combo or the stance). The orc
            // gives way only a little: a fifth of the carry of ZS_ParadeStumble (90 cm: ~18 cm), not thrown, not
            // turned. Ours, from the description; before, the barest halt and the blade went on through.
            heroAnim->bounceT  = 0.17f;
            heroAnim->bouncing = true;
            heroAnim->bagT     = 0;
            n.impX = n.impZ = 0; n.twist = 0;
            n.hitDirX = fwdHero.x; n.hitDirZ = fwdHero.z;
            n.carryK = 0.2f; n.reelT0 = 0;
            if(fs->paradeStumble>=0) { n.fight = 4; n.fightT = 0; n.blocking = -1; c.cur = -1; setMotion(fs->paradeStumble); }
            sfx.push_back({"sfx_col_fight_wh_me_me_",n.pos});
            if(onLog) onLog("parade: " + n.e.name + " (" + std::to_string(n.parries) + " in a row)");
            }
          else {
          n.parries = 0;
          // the blade bites: on the PC recording it stays at the body two frames running (~0.05 s) while the
          // swing otherwise goes a long way each frame - the barest halt (the 0.14 s of before looked stuck)
          // The blade into the body as into a hanging training bag (the player on the PC: the hero feels the orc,
          // but it is not strong enough to stop the swing): slowed to 30% where it meets the body, back to full
          // speed over 0.2 s, and on through. (Before: a halt of 0.05 s.) Ours, from the description.
          // The blade goes through as the motion plays (it does not slow in the body: the bag of Fix 296 is gone).
          // The one struck reels by its motion (AssessHit -> ZS_Stumble / ZS_QuickStumble -> _AI_Stumble, carried
          // as far as that motion says, along the blow; the side by the motion of the blow, "_L." left) and besides
          // (the player, from the PC: the hero striking drives the body before the blade) it is pushed away from
          // where the blade met it, the way the blade went, dragged on while the blade is still in it, and its
          // shoulders turn 45 degrees with the blade (turnShoulders). The push and the turn are ours, guessed.
          n.impX = n.impZ = 0; n.twist = 0;
          n.hitDirX = fwdHero.x; n.hitDirZ = fwdHero.z;
          {
            const float ox = n.pos.x-hero.x, oz = n.pos.z-hero.z, ol = std::hypot(ox,oz);
            if(ol>1.f) { n.hitDirX = ox/ol; n.hitDirZ = oz/ol; }
          }
          n.carryK = 1;
          // where the blade met it and the way it swung (the push along it, the turn of the shoulders)
          n.hitPtOk = bladeOk;
          if(bladeOk) {
            n.hitPt = (bladeA+bladeB)*0.5f;
            const Float3 sw = bladePrevOk ? bladeB-bladePrevB : Float3{};
            n.hitSwing = std::hypot(sw.x,sw.z)>1.f ? normalize(Float3{sw.x,0,sw.z}) : Float3{n.hitDirX,0,n.hitDirZ};
            // (the swing across the body: half of it along the way from the hero, so it is thrown back, not aside)
            n.hitSwing = normalize(n.hitSwing*0.5f+Float3{n.hitDirX,0,n.hitDirZ});
            }
          else n.hitSwing = Float3{n.hitDirX,0,n.hitDirZ};
          {
            // pushed by the blade: the faster it swung, the harder (250..480 cm/s, dying away over 0.1 s: 25..48 cm;
            // on the PC recording the orc gives way about half a step to each blow)
            const Float3 md = (bladeA+bladeB-bladePrevA-bladePrevB)*0.5f;
            const float bs = bladeOk && bladePrevOk ? std::hypot(md.x,md.z)/std::max(dt,1e-3f) : 0.f;
            const float v = std::clamp(bs*0.3f,250.f,480.f);
            n.impX = n.hitSwing.x*v; n.impZ = n.hitSwing.z*v;
            n.dragT = 0.25f;
            // the shoulders turned the way the blade went past the middle of the body (the turn of the push about it)
            const Float3 r = (n.hitPtOk ? n.hitPt : n.pos)-n.pos;
            const float ty = r.z*n.hitSwing.x-r.x*n.hitSwing.z;
            n.shoulderSign = std::fabs(ty)>1.f ? (ty>0 ? 1.f : -1.f) : (heroAnim->cur>=0 && size_t(heroAnim->cur)<heroAnim->motions.size() &&
                                                                         heroAnim->motions[size_t(heroAnim->cur)]->side=='L' ? 1.f : -1.f);
            n.shoulderT = 0;
            if(onLog) onLog("blade pushes " + n.e.name + " " + std::to_string(int(v)) + " cm/s (blade " + std::to_string(int(bs)) +
                            " cm/s) away from where it met it, shoulders turned 45 deg " + (n.shoulderSign>0 ? "left" : "right"));
          }
          if(heroAnim->cur>=0 && size_t(heroAnim->cur)<heroAnim->motions.size())
            n.reelSide = heroAnim->motions[size_t(heroAnim->cur)]->side=='L' ? 0 : 1;
          if(onLog) {
            const char sd = heroAnim->cur>=0 && size_t(heroAnim->cur)<heroAnim->motions.size() ? heroAnim->motions[size_t(heroAnim->cur)]->side : 0;
            onLog("blow lands on " + n.e.name + ": reels " + (n.reelSide==0 ? "left" : "right") + " (the motion of the blow ends " +
                  (sd ? std::string("_") + sd : std::string("without a side")) + ", _AI_Stumble)");
            }
          // the blade met resistance: his step on with the blow halved
          heroAnim->lunge *= 0.5f;
          // the blow is felt by the body giving way along it (reeling back, below); the blade does not halt in it:
          // it halted 0.14 s at 8% speed and looked stuck on something - in the game on the PC the blow goes
          // through and the orc jumps back a little
          {
            // which way and how hard (OnHit): the hero's blows are attacks (force 2), his level with the one-handed
            // weapon 0 (no Perk_1H_2/3 yet), the orc's by its level (the way: the throw of the blade, above)
            n.hitStrength = g3::rules::hitStrength(2,0,g3::rules::fightLevelOfNpc(
                              g3::rules::npcCurrentLevel(std::max(1,n.level),std::max(n.level,n.levelMax),heroLevel)));
          }
          // a crime: a person hit (Attack) or killed (Murder) outside a battle for a town, a beast of the farms killed
          // (Livestock). Whether it counts (in a town, seen by its people, not the fight of a dialogue): Viewer::
          // crimesUpdate. (Who may be hit at all - hostile ones - is decided above: the crimes of a hero striking
          // peaceful people first come when he can)
          const bool atPeace = !n.ally && n.battle<0;
          n.hp -= float(g3::rules::afterProtection(int(heroBlow+0.5f),g3::rules::npcProtection(n.levelMax),altBalance));
          // no life left: dead or unconscious by IsDeadlyDamage of Script_Game.dll (the weapon of the hero)
          if(n.hp<=0) n.knockedOut = !blowIsDeadly(n,heroWeaponDamageType,false);
          if(atPeace) {
            const size_t idx = size_t(&n-npcs.data());
            static const char* stock[] = {"sheep","pig","chicken","cow","goat"};   // (the kinds: guessed)
            bool farm = false;
            for(auto* k:stock) if(n.e.kind.find(k)!=std::string::npos) farm = true;
            // (a person he provoked only falls unconscious: no Murder, an Attack)
            if(n.e.kind.empty()) addCrime(idx,n.hp<=0 && !n.knockedOut ? 4 : 2);
            else if(farm && n.hp<=0) addCrime(idx,1);
            }
          sfx.push_back({"sfx_col_fight_wh_me_fl_",n.pos});
          if(n.hp<=0) {
            n.fight = 5; n.fightT = 0;
            if(n.battle>=0) startBattle(n.battle);     // an orc of the town killed: the town rises
            if(!n.voice.empty()) shouts.push_back({n.voice,"dead",n.pos});
            sfx.push_back({"sfx_ani_clothes_",n.pos});           // the body going down
            // a friend near says something of it now and then (MonsterKilled, BigMonsterKilled, Victory)
            if(int f = nearestFriend(hero); f>=0 && rnd()<0.45f) {
              static const char* big[] = {"troll","ogre","dragon","shadowbeast","golem","trex","demon","rhino"};
              bool isBig = false;
              for(auto* b:big) if(n.e.kind.find(b)!=std::string::npos) isBig = true;
              shouts.push_back({npcs[size_t(f)].voice,n.e.kind.empty() || n.e.kind=="orc" ? "victory" :
                                                     (isBig ? "bigmonsterkilled" : "monsterkilled"),npcs[size_t(f)].pos});
              }
            killXp += g3::rules::killXp(n.level,!n.e.kind.empty() && n.e.kind!="orc" && n.e.kind!="goblin",altBalance);
            if(onLog) onLog((n.knockedOut ? "defeated (unconscious, " : "killed (") + std::string("IsDeadlyDamage: weapon damage type ") +
                            std::to_string(heroWeaponDamageType) + (n.species==0 || n.species==5 || n.e.kind.empty() || n.e.kind=="orc" ? ", humanoid" : "") + ") " + n.e.name);
            }
          else {
            byHero = true;
            stagger();
            // a person feels it (ThatHurt, Ooh) now and then besides the groan of reeling
            if(!n.voice.empty() && n.e.kind.empty() && rnd()<0.18f) shouts.push_back({n.voice,rnd()<0.5f ? "thathurt" : "ooh",n.pos});
            // struck by the hero while its own one is out of reach: it turns on him at once
            if(n.hostile && n.foe!=-1) {
              const Float3 mt = n.foe>=0 && size_t(n.foe)<npcs.size() ? npcs[size_t(n.foe)].pos : n.pos;
              const float ox = mt.x-n.pos.x, oz = mt.z-n.pos.z;
              if(n.foe==-2 || ox*ox+oz*oz>260.f*260.f) { n.foe = -1; if(n.fight==0 || n.fight==7) { n.fight = 1; n.cool = 0; } }
              }
            }
          }
          }
        }
      n.fightT += dt;
      // the blade still in the body after the blow: it drags it along as far as the blade goes on that way
      if(n.dragT>0) {
        n.dragT -= dt;
        if(bladeOk && bladePrevOk && heroAnim && heroAnim->attack==2 && heroStrikeDone && bladeMeets(n)) {
          const Float3 md = (bladeA+bladeB-bladePrevA-bladePrevB)*0.5f;
          const float k = (md.x*n.hitSwing.x+md.z*n.hitSwing.z)*0.6f;
          if(k>0 && shove(n,n.hitSwing.x*k,n.hitSwing.z*k)) {
            float gy = 0;
            if(groundHeight(n.pos.x,n.pos.z,n.pos.y+120.f,gy) && std::fabs(gy-n.pos.y)<120.f) n.pos.y = gy;
            placeNpc(n);
            }
          }
        }
      n.parryT += dt; n.sinceStrike += dt;
      n.avoidT = std::max(0.f,n.avoidT-dt);
      // reeling or falling: carried back along the blow as far as the motion says, evenly over it (walls stop it)
      // (a rag doll: the body is carried by its own physics, the model stays where it fell)
      if(c.rag.on) { n.impX = n.impZ = 0; n.twist = 0; n.dragT = 0; }
      if((n.fight==4 || n.fight==5) && !c.rag.on && c.cur>=0 && size_t(c.cur)<motions.size() && (n.hitDirX!=0 || n.hitDirZ!=0)) {
        const auto& mo = *motions[size_t(c.cur)];
        if(mo.move>0 && mo.duration>0.05f && c.t<mo.duration) {
          const float carry = n.fight==4 ? npcReelCarry(mo.move)*n.carryK : fallCarry(mo.move);
          float v = carry/mo.duration*std::min(dt,mo.duration-c.t+dt);
          if(n.fight==4) {
            // reeling: thrown back hardest at the moment of the blow, slowing over its first 0.4 s (distance
            // 1-(1-u)^3) - before evenly over the whole 0.8 s of the motion, a drift with nothing to feel of the
            // blow. The same distance; the shape is ours, as the PC looks, not read from the game.
            const float T = std::min(0.4f,std::max(0.05f,mo.duration-n.reelT0));
            const float u0 = std::min(1.f,(c.t-n.reelT0-dt)/T), u1 = std::min(1.f,(c.t-n.reelT0)/T);
            auto f = [](float u) { u = std::clamp(u,0.f,1.f); return 1.f-(1.f-u)*(1.f-u)*(1.f-u); };
            v = carry*(f(u1)-f(u0));
            }
          if(shove(n,n.hitDirX*v,n.hitDirZ*v)) {
            float gy = 0;
            if(groundHeight(n.pos.x,n.pos.z,n.pos.y+120.f,gy) && std::fabs(gy-n.pos.y)<120.f) n.pos.y = gy;
            placeNpc(n);
            }
          }
        }
      // pushed by a blow: along it while the push lasts, slowing; walls and steps stop it (shove)
      // turned by a blow: most of it in the first 0.1 s
      if(n.twist!=0) {
        const float d = n.twist*(1.f-std::exp(-dt/0.05f));
        n.yaw += d; n.twist -= d;
        if(std::fabs(n.twist)<0.01f) n.twist = 0;
        n.turning = false;
        placeNpc(n);
        }
      // thrown by a blow (impX/Z): carried on, the speed dying away (time constant 0.1 s); walls stop it
      if(n.impX!=0 || n.impZ!=0) {
        const float k = std::exp(-dt/0.1f);
        const float f = 0.1f*(1.f-k);           // the distance of this frame for a unit of speed
        if(!shove(n,n.impX*f,n.impZ*f)) { n.impX = n.impZ = 0; }
        else {
          float gy = 0;
          if(groundHeight(n.pos.x,n.pos.z,n.pos.y+120.f,gy) && std::fabs(gy-n.pos.y)<120.f) n.pos.y = gy;
          placeNpc(n);
          n.impX *= k; n.impZ *= k;
          if(n.impX*n.impX+n.impZ*n.impZ<25.f*25.f) n.impX = n.impZ = 0;
          }
        }
      if(n.knockT>0 && !n.down()) {
        const float f = std::min(dt,n.knockT);
        if(!shove(n,n.knockX*f,n.knockZ*f)) n.knockT = 0;
        else {
          float gy = 0;
          if(groundHeight(n.pos.x,n.pos.z,n.pos.y+120.f,gy) && std::fabs(gy-n.pos.y)<120.f) n.pos.y = gy;
          placeNpc(n);
          }
        n.knockT -= dt;
        n.knockX *= 0.85f; n.knockZ *= 0.85f;
        }
      else n.knockT = 0;
      n.staggerCool = std::max(0.f,n.staggerCool-dt);
      // the one it fights: the enemies go for the hero or an ally, the allies for the enemies; the nearest
      auto alive = [&](int t) {
        if(t==-1) return combatEnabled && n.hostile;
        if(t<0 || size_t(t)>=npcs.size()) return false;
        const auto& m = npcs[size_t(t)];
        return m.ch && !m.down() && !m.off && (n.hostile ? m.ally : m.hostile);
        };
      // a friend of the hero keeps to the one it fights until that one is dead (then the next on the list);
      // the enemies look round for the nearest all the time
      // (but not when two others beat it already: then it looks whether another enemy is free - all the friends
      // stood in a heap round one orc while the others beat them from behind)
      const bool keep = !n.hostile && alive(n.foe) && attackers[size_t(n.foe)]-1<2;
      if((n.hostile || n.ally) && !keep &&
         (n.fight<=1 || n.fight==7 || !alive(n.foe)) && !(n.fight==7 && n.foe==-2 && n.cool>0 && n.hostile)) {
        // the friends of the hero look over all the living enemies near (as far as the hero sees them fight)
        float best = n.hostile ? 1400.f : 3500.f;
        int pick = -2;
        if(n.hostile && combatEnabled && std::fabs(n.pos.y-hero.y)<400.f && d<best) { best = d; pick = -1; }
        if(pick==-1) {
          best += 250.f*float(std::max(0,attackers[npcs.size()]-(n.foe==-1 ? 1 : 0)));
          if(n.foe==-1) best -= 200.f;                          // the one it fights: not dropped for a nearly as near
          if(n.avoidFoe==-1 && n.avoidT>0) best += 900.f;       // could not get to him lately: another rather
          }
        for(int k:nearFighters) {
          if(k==self || !alive(k)) continue;
          const auto& m = npcs[size_t(k)];
          if(std::fabs(m.pos.y-n.pos.y)>200.f) continue;            // above or below: not to be reached
          const float ex = m.pos.x-n.pos.x, ez = m.pos.z-n.pos.z, e = std::sqrt(ex*ex+ez*ez);
          // the friends of the hero go for the enemies that fight (an animal grazing far off is left alone)
          if(!n.hostile && m.foe==-2 && m.fight==0 && e>600.f) continue;
          // three on one at most: the others take another, nearer or not; a friend of the hero rather goes to a
          // crowded one than stands about
          const int others = attackers[size_t(k)]-(n.foe==k ? 1 : 0);
          if(others>=3 && n.hostile) continue;
          // the one it fights kept (else, two near alike, it turned from one to the other each moment and stood);
          // one it could not get to lately (the backs of the others before it) only when there is no other
          // a friend of the hero: two on one at most while another enemy is about (else to the crowded one too)
          const float crowd = n.hostile ? 250.f*float(others)+(others>=3 ? 1500.f : 0.f)
                                        : 450.f*float(others)+(others>=2 ? 2500.f : 0.f);
          // an enemy that beats it (or one of the friends from behind): the friend turns on it first
          const bool onUs = !n.hostile && (m.foe==self || (m.foe>=0 && m.fighting() && npcs[size_t(m.foe)].ally));
          const float score = e+crowd-(onUs ? 300.f : 0.f)-(k==n.foe ? 200.f : 0.f)
                              +(k==n.avoidFoe && n.avoidT>0 ? 900.f : 0.f);
          if(score<best*0.95f) { best = score; pick = k; }
          }
        if(pick==-2 && !n.hostile && raid) {
          // nobody near: the friends look over the list of the orcs of the battle (the raiders of Ardea, the
          // orcs of the town) and go to the nearest one still alive, wherever in the town it is (above or below too)
          float bd = 1e30f;
          for(int k:nearFighters) {
            if(k==self || !alive(k) || !enemyOfBattle(npcs[size_t(k)])) continue;
            const float ex = npcs[size_t(k)].pos.x-n.pos.x, ez = npcs[size_t(k)].pos.z-n.pos.z;
            const int others = attackers[size_t(k)]-(n.foe==k ? 1 : 0);
            const float sc = std::sqrt(ex*ex+ez*ez)+450.f*float(others)+(others>=2 ? 2500.f : 0.f);   // the least beset
            if(sc<bd) { bd = sc; pick = k; }
            }
          }
        // shouts only from the enemies: the friends of the hero kept calling out the whole fight
        if(n.foe!=pick && n.fight==0 && pick!=-2 && !n.voice.empty() && n.hostile)
          // the revolution of Ardea: the people rise (RevolutionReady), the friends call to it (RunRevolution)
          shouts.push_back({n.voice,n.hostile ? (rnd()<0.5f ? "dieenemy" : "intruder")
                                              : n.militia && !freed ? "revolutionready"
                                              : (pick>=0 && npcs[size_t(pick)].e.kind=="orc" ? (!freed && !raiders.empty() && rnd()<0.5f ? "runrevolution" : "thereareorcs") : "diemonster"),n.pos});
        // the count of who fights whom kept true at once: the others choosing in the same moment see it (all the
        // friends took the same orc when the one before died)
        if(n.foe!=pick) {
          auto slot = [&](int f) -> int* { return f==-1 ? &attackers[npcs.size()] : (f>=0 && size_t(f)<npcs.size() ? &attackers[size_t(f)] : nullptr); };
          if(int* a = n.fighting() ? slot(n.foe) : nullptr) *a = std::max(0,*a-1);
          if(int* a = slot(pick))  ++*a;
          }
        n.foe = pick;
        }
      const Float3 tp = n.foe==-1 ? hero : (n.foe>=0 ? npcs[size_t(n.foe)].pos : n.pos);
      const float tx = n.pos.x-tp.x, tz = n.pos.z-tp.z, td = std::sqrt(tx*tx+tz*tz);
      // with a weapon in the hands: the motions with it where the kind has them
      const bool two = n.weapon!=nullptr && fs->hit2>=0;
      const int mStand = two && fs->stand2>=0 ? fs->stand2 : (fs==&personFight && fs->stand2>=0 ? fs->stand2 : 0);
      const int mRun   = two && fs->run2>=0 ? fs->run2 : fs->run;
      int mRaise = -1, mHit = -1;
      blowOf(n.blowMove,mRaise,mHit);
      // waiting for its turn near the one it fights: not standing like a post, small steps to the side round it
      // (now this way, now that, now a moment still), keeping about a blow away; the legs step aside only when it
      // really moves
      auto strafeRound = [&](const Float3& at, float dist) -> bool {
        if(n.foe==-2 || dist>320.f || dist<1.f) return false;
        n.strafeT -= dt;
        if(n.strafeT<=0) {
          const float r = rnd();
          n.strafeDir = r<0.3f ? 0 : (r<0.65f ? -1 : 1);
          n.strafeT   = 0.6f+rnd()*0.9f;
          }
        if(n.strafeDir==0) return false;
        const float ux = (at.x-n.pos.x)/dist, uz = (at.z-n.pos.z)/dist;
        // the side (right of it facing the one fought: x of the forward z), and in or out to about a blow away
        const float sx = uz*float(n.strafeDir), sz = -ux*float(n.strafeDir);
        const float in = std::clamp((dist-150.f)/150.f,-0.5f,0.5f);
        const float mx = sx+ux*in, mz = sz+uz*in;
        const Float3 before = n.pos;
        if(!stepNpc(n,mx,mz,110.f*dt)) { n.strafeDir = -n.strafeDir; return false; }
        float gy = 0;
        if(groundHeight(n.pos.x,n.pos.z,n.pos.y+120.f,gy) && gy-n.pos.y<120.f && n.pos.y-gy<300.f) n.pos.y = gy;
        n.yawTarget = std::atan2(at.x-n.pos.x,at.z-n.pos.z);
        n.turning = true;
        placeNpc(n);
        const int ms = fs->strafe[n.strafeDir<0 ? 0 : 1];
        if(ms>=0 && (n.pos.x!=before.x || n.pos.z!=before.z)) setMotion(ms);
        return true;
        };
      const float runSpeed = n.e.kind=="lurker" ? 220.f : 330.f;
      switch(n.fight) {
        case 0:
          if(c.cur==0 && n.weapon && mStand!=0 && n.hostile) setMotion(mStand);
          // a person at peace again: not in the stance of fighting (the weapon is put away)
          if(c.person && !n.hostile && c.cur>=0 && (c.cur==mStand || c.cur==mRun || c.cur==fs->strafe[0] || c.cur==fs->strafe[1]) && c.cur!=0)
            setMotion(0);
          if(n.foe!=-2) n.fight = 1;
          break;
        case 1: case 7: {
          if(n.foe==-2 && n.fight==1) {
            n.fight = 0; setMotion(0);
            if(c.person && n.weapon && !n.hostile) sfx.push_back({"sfx_ani_fight_undraw_sword_",n.pos});
            break;
            }
          if(n.foe!=-2) {
            n.yawTarget = std::atan2(tp.x-n.pos.x,tp.z-n.pos.z);
            n.turning = true;
            }
          if(n.fight==7) {
            n.cool -= dt;
            if(!strafeRound(tp,td)) setMotion(mStand);
            if(n.cool<=0) {
              n.fight = n.foe==-2 ? 0 : 1; n.stuck = 0; n.lastTd = 1e9f;
              // nobody left to fight: a person puts the weapon away (out of the stance of fighting)
              if(n.fight==0 && c.person) { setMotion(0); if(n.weapon && !n.hostile) sfx.push_back({"sfx_ani_fight_undraw_sword_",n.pos}); }
              }
            break;
            }
          if(td>(n.hostile ? 3000.f : raid ? 9000.f : 4500.f)) { n.fight = 0; n.foe = -2; setMotion(mStand); break; }
          // several on one: each to its own place round it (spread evenly in the order they stand round it), not
          // all to its middle where the first ones stand in the way of the others
          Float3 goal = tp;
          bool ring = false;
          if(n.foe!=-2 && td<900.f) {
            float angs[24]; int ids[24]; int cnt = 0;
            auto add = [&](const Npc& m, int id) {
              if(cnt<24) { angs[cnt] = std::atan2(m.pos.x-tp.x,m.pos.z-tp.z); ids[cnt] = id; ++cnt; }
              };
            add(n,self);
            for(int k:nearFighters) {
              if(k==self) continue;
              const auto& m = npcs[size_t(k)];
              if(m.foe!=n.foe || !m.ch || m.off || m.down() || !m.fighting() || std::fabs(m.pos.y-tp.y)>200.f) continue;
              const float ex = m.pos.x-tp.x, ez = m.pos.z-tp.z;
              if(ex*ex+ez*ez>900.f*900.f) continue;
              add(m,k);
              }
            if(cnt>=2) {
              // in their order round the one fought, from a fixed one of them (the first in the list keeps its side,
              // so the places do not jump when someone steps across): the others at even steps after it
              int first = 0;
              for(int a=1; a<cnt; ++a) if(ids[a]<ids[first]) first = a;
              const float a0 = angs[first];
              float rel[24];
              for(int a=0; a<cnt; ++a) { rel[a] = std::fmod(angs[a]-a0+12.5663706f,6.2831853f); if(a==first) rel[a] = 0; }
              const float mine = rel[0];            // (index 0: itself)
              int me = 0;
              for(int a=1; a<cnt; ++a) if(rel[a]<mine || (rel[a]==mine && ids[a]<self)) ++me;
              const float slot = a0+float(me)*6.2831853f/float(cnt);
              const float rt = n.foe==-1 ? 40.f : personRadius(npcs[size_t(n.foe)]);
              const float rr = rt+personRadius(n)+30.f;
              goal = Float3{tp.x+std::sin(slot)*rr,tp.y,tp.z+std::cos(slot)*rr};
              ring = true;
              }
            }
          const float gx = goal.x-n.pos.x, gz = goal.z-n.pos.z, gd = std::sqrt(gx*gx+gz*gz);
          const float far = ring ? gd : td;
          // not getting nearer (others in the way, a fence): close enough strikes, else another one later
          if(far>n.lastTd-3.f) n.stuck += dt; else n.stuck = 0;
          n.lastTd = far;
          // the distance it begins its blow from (GetAttackRange of the scripts: the reach of its body and how far the
          // blow carries it forward - an orc with an axe 3.2 m), the blow then carries it there (below, the lunge)
          const float startD = float(g3::rules::attackRange(n.e.kind,n.weapon==nullptr && n.e.kind.empty(),1));
          if(n.stuck>(n.hostile ? 1.2f : 4.f) && td>startD) {
            n.stuck = 0;
            if(td<startD+90.f) { startBlow(1); break; }
            // a friend of the hero picks the next one at once (the list of the living), an enemy waits a moment;
            // first a few steps round what stopped it
            startDetour(n,goal);
            n.avoidFoe = n.foe; n.avoidT = 3.f;
            n.foe = -2; n.fight = 7; n.cool = n.hostile ? 0.1f+rnd()*0.2f : 0.15f; setMotion(mStand);
            break;
            }
          if(td>startD && !(ring && gd<35.f && td<startD+70.f)) {
            // the legs run only while it gets on (against the backs of the others or a crate: it stands ready)
            const bool running = c.cur==mRun ? n.moveSpd>50.f : n.moveSpd>90.f;
            // blocked near the one it fights (the backs of the others): round it, aside, for a while, to find a gap
            if(n.asideT>0) { n.asideT -= dt; if(td<320.f && strafeRound(tp,td)) break; }
            else if(!running && td<320.f && n.moveSpd<20.f && n.fightT>0.4f) { n.asideT = 0.9f; if(strafeRound(tp,td)) break; }
            setMotion(mRun>=0 && running ? mRun : (c.cur==fs->strafe[0] || c.cur==fs->strafe[1] ? c.cur : mStand));
            const float step = ring ? std::min(runSpeed*dt,gd) : std::min(runSpeed*dt,td-startD+10.f);
            moveTo(n,goal,step);
            if(ring && gd<120.f) n.yawTarget = std::atan2(tp.x-n.pos.x,tp.z-n.pos.z);   // at its place: to the one fought
            float gy = 0;
            // up at most a step, down any drop (off a shed it does not float on)
            if(groundHeight(n.pos.x,n.pos.z,n.pos.y+120.f,gy) && gy-n.pos.y<120.f && n.pos.y-gy<2000.f) n.pos.y = gy;
            placeNpc(n);
            }
          else {
            // its own turn against the hero (Script_Game.dll SelectCombatMove, the scored set of the extended A.I.,
            // g3::rules::freeMove): by what he does - he parries: as often round him (the turns) as into his weapon;
            // he reels: at once after him; he stands: a blow. The turns go round him a while, nothing chosen waits.
            if(n.foe==-1 && n.hostile && n.weapon && heroAnim) {
              using g3::rules::FoeDoes;
              const auto& ha = *heroAnim;
              g3::rules::FreeChoice ch;
              ch.foe = ha.attack!=0 ? FoeDoes::Other :
                       heroParrying() ? FoeDoes::Parries :
                       ha.react==1 ? (ha.reactMotion==ha.quick ? FoeDoes::ReelsLight : FoeDoes::ReelsHard) :
                       ha.react!=0 ? FoeDoes::Other : FoeDoes::Stands;
              ch.reach      = td<=startD-25.f;
              ch.recovering = n.sinceStrike<0.6f;
              ch.lastMove   = n.lastMove;
              ch.mistake    = g3::rules::combatMistake(std::max(1,n.level),n.ally);
              const int mv = g3::rules::freeMove(ch,[&](int k){ return std::min(k-1,int(rnd()*float(k))); });
              if(onLog && debugFight)
                onLog("own turn of " + n.e.name + ": " + std::to_string(mv) + " (the hero " +
                      (ch.foe==FoeDoes::Parries ? "parries" : ch.foe==FoeDoes::ReelsLight ? "reels lightly" :
                       ch.foe==FoeDoes::ReelsHard ? "reels" : ch.foe==FoeDoes::Other ? "is busy" : "stands") + ")");
              if(mv==7 || mv==8) {
                // ZS_Attack_TurnLeft/Right: round him for a while, then it chooses again
                n.lastMove = mv;
                n.fight = 7; n.cool = 0.5f+rnd()*0.5f;
                n.strafeDir = mv==7 ? -1 : 1; n.strafeT = n.cool;
                break;
                }
              if(mv==53 && td>1.f) {
                // ZS_Attack_GoBack: a step back
                n.lastMove = mv;
                n.knockX = (n.pos.x-tp.x)/td*200.f; n.knockZ = (n.pos.z-tp.z)/td*200.f; n.knockT = 0.4f;
                n.fight = 7; n.cool = 0.4f;
                break;
                }
              if(mv==0) {
                // ZS_Attack_Wait
                n.fight = 7; n.cool = 0.25f+rnd()*0.25f;
                break;
                }
              // 1, 2, 3: its blow; 52 (forward): the lunge of the blow carries it there
              n.lastMove = mv==52 ? 1 : mv;
              }
            startBlow(n.foe==-1 && n.hostile && n.weapon && heroAnim ? n.lastMove : 1);
            }
          break;
          }
        case 2: case 3:
          // the lunge: the blow carries it forward (GetCombatMoveLength: 1.2 m for an attack) until it is at the
          // body of the one it strikes - over the raising and the blow up to the moment it lands
          if(n.foe!=-2 && (n.fight==2 || !n.struck)) {
            const float len = float(std::max(0,g3::rules::combatMoveLength(n.blowMove,n.e.kind=="zombie")));
            const float tdur = (mRaise>=0 ? mdur(mRaise) : 0.f) + (mHit>=0 ? mdur(mHit)*0.45f : 0.3f);
            const float contact = (n.foe==-1 ? 45.f : personRadius(npcs[size_t(n.foe)])) + personRadius(n) + 15.f;
            if(td>contact && tdur>0.05f) {
              const float step = std::min(len/tdur*dt,td-contact);
              moveTo(n,tp,step);
              placeNpc(n);
              }
            }
          if(n.fight==3) goto strikePhase;
          if(c.t>=mdur(c.cur)) { n.fight = 3; n.struck = false; setMotion(mHit>=0 ? mHit : mStand); }
          break;
          strikePhase:
          if(!n.struck && c.t>=mdur(c.cur)*0.45f) {
            n.struck = true; n.sinceStrike = 0; n.lastMove = n.blowMove;
            // the blow of a character (AssessHit): its strength, from its level grown with the hero's; by its move
            // (OnHit): a quick attack half, a power attack double (in the game on what the protection left; here
            // before it - the protection is in percent, so the same but for rounding)
            const float dmg = float(g3::rules::blowByMove(g3::rules::npcStrength(g3::rules::npcCurrentLevel(std::max(1,n.level),
                                                                                       std::max(n.level,n.levelMax),heroLevel)),n.blowMove));
            if(n.foe==-1) {
              const bool parried = heroAnim && heroAnim->parrying;
              if(combatEnabled && td<230.f)
                // on his blade: metal on metal; in the body: the axe of an orc, a blade, a fist or a club
                sfx.push_back({parried ? "sfx_col_fight_wh_me_me_" :
                               (n.weapon ? (n.e.kind=="orc" ? "sfx_col_fight_hit_axe_" : "sfx_col_fight_wh_me_fl_") :
                                (n.e.kind.empty() ? "sfx_col_fight_hit_staff_" : "sfx_col_fight_wh_me_fl_")),n.pos});
              else
                sfx.push_back({n.weapon ? "sfx_ani_fight_whoosh_axe_" : "sfx_ani_fight_whoosh_light_",n.pos});
              if(combatEnabled && td<230.f && !parried) {
                heroDamage += dmg;
                lastHitByBeast = n.e.kind!="orc" && n.e.kind!="goblin";
                // which way and how hard (OnHit): the viewer makes him reel with it (heroStagger)
                if(td>1.f) heroHitDir = {-tx/td,0,-tz/td};
                heroHitStrength = g3::rules::hitStrength(g3::rules::hitForce(n.blowMove,2),
                                                         g3::rules::fightLevelOfNpc(g3::rules::npcCurrentLevel(std::max(1,n.level),std::max(n.level,n.levelMax),heroLevel)),0);
                }
              }
            else if(n.foe>=0 && td<230.f && alive(n.foe)) {
              // a blow at another: an ally (falls down, gets up later) or an enemy (dies)
              auto& m = npcs[size_t(n.foe)];
              // the other parries it when it chooses so (g3::rules::duelMove, as against the hero): weapon against
              // weapon, nothing taken
              const float mfx = std::sin(m.yaw), mfz = std::cos(m.yaw);
              const bool mSees = (n.pos.x-m.pos.x)*mfx+(n.pos.z-m.pos.z)*mfz>0.f;
              const bool mFree = m.fight==1 || m.fight==7 || m.fight==9 || m.fight==0;
              g3::rules::DuelChoice mch;
              mch.reach      = td<=float(g3::rules::attackRange(m.e.kind,false,1))-25.f;
              mch.recovering = m.sinceStrike<0.6f;
              mch.lastMove   = m.lastMove;
              mch.mistake    = g3::rules::combatMistake(std::max(1,m.level),m.ally);
              // (holding its parade already, it stops this blow too, coming from before it: CanParade)
              const bool mHolds = m.fight==9 && mSees && m.weapon && m.ch;
              if(mHolds && onLog && debugFight) onLog("parade held: " + m.e.name + " against " + n.e.name);
              const bool mParades = mHolds || (m.weapon && m.ch && mSees && mFree &&
                                    g3::rules::duelMove(mch,[&](int k){ return std::min(k-1,int(rnd()*float(k))); })==16);
              if(mParades) m.lastMove = 16;
              if(mParades) {
                const MotionSet* ms = m.ch->person ? (m.ally && personFight.hit>=0 ? &personFight : nullptr) : setOf(*m.ch);
                if(ms!=nullptr) {
                  const bool two = ms->hit2>=0;
                  const int pm = two && ms->parade2>=0 ? ms->parade2 : ms->parade>=0 ? ms->parade : (two ? ms->raise2 : ms->raise);
                  m.fight = 9; m.fightT = 0;
                  if(pm>=0) { m.ch->cur = pm; m.ch->t = 0; }
                  if(td>1.f) { m.knockX = -tx/td*80.f; m.knockZ = -tz/td*80.f; m.knockT = 0.12f; }
                  sfx.push_back({"sfx_col_fight_wh_me_me_",m.pos});
                  }
                }
              else {
              // a creature striking a man or an orc (OnHit): a fifth of its blow, before the protection
              int blow = int(dmg+0.5f);
              const bool nPerson = n.e.kind.empty() || n.e.kind=="orc", mPerson = m.e.kind.empty() || m.e.kind=="orc";
              if(!nPerson && mPerson) {
                blow = g3::rules::creatureBlowOnPerson(blow);
                if(onLog && debugFight) onLog("blow of " + n.e.name + " on " + m.e.name + ": a creature on a person, " +
                                              std::to_string(int(dmg+0.5f)) + " -> " + std::to_string(blow));
                }
              m.hp -= float(g3::rules::afterProtection(blow,g3::rules::npcProtection(std::max(m.level,m.levelMax)),altBalance));
              sfx.push_back({n.weapon && n.e.kind=="orc" ? "sfx_col_fight_hit_axe_" : (n.weapon ? "sfx_col_fight_wh_me_fl_" : "sfx_col_fight_hit_staff_"),m.pos});

              if(m.hp<=0) {
                m.hitReq = 2;
                // dead or unconscious (IsDeadlyDamage): by the weapon of the one striking (a person without one:
                // its fists, taken as a blunt blow - a guess; a creature: its bite, not blunt)
                m.knockedOut = !blowIsDeadly(m,n.weapon ? n.weaponDamageType : (nPerson ? 1 : 0),false);
                if(td>1.f) { m.hitDirX = -tx/td; m.hitDirZ = -tz/td; } m.hitPtOk = false;
                if(m.battle>=0) startBattle(m.battle);   // an orc of a town killed (by a friend too): the town rises
                if(m.hostile && !m.voice.empty()) shouts.push_back({m.voice,"dead",m.pos});
                sfx.push_back({"sfx_ani_clothes_",m.pos});
                // the one who beat it: a friend of the hero glad (Victory, FriendWon), an orc over a beaten man
                if(!n.voice.empty() && rnd()<0.35f)
                  shouts.push_back({n.voice,n.hostile ? "victory" : (m.e.kind.empty() || m.e.kind=="orc" ? "victory" : "monsterkilled"),n.pos});
                // beaten by a friend of the hero (with him, leading him, an ally of his fight): the hero gets the
                // experience as for his own kill (the party shares it: a guess, the rule of the scripts not read)
                if((n.follow!=0 || n.ally) && !n.hostile && (m.hostile || !m.e.kind.empty()) && !m.ally) {
                  const int xp = g3::rules::killXp(m.level,!m.e.kind.empty() && m.e.kind!="orc" && m.e.kind!="goblin",altBalance);
                  killXp += xp;
                  if(onLog) onLog("experience for " + m.e.name + " beaten by " + n.e.name + ": " + std::to_string(xp));
                  }
                if(onLog) onLog(n.e.name + " beat " + m.e.name);
                }
              else {
                // every blow makes it reel (OnHit), as hard as the levels of the two say
                m.hitReq = 1;
                m.hitStrength = g3::rules::hitStrength(g3::rules::hitForce(n.blowMove,2),g3::rules::fightLevelOfNpc(std::max(n.level,1)),g3::rules::fightLevelOfNpc(std::max(m.level,1)));
                if(td>1.f) { m.hitDirX = -tx/td; m.hitDirZ = -tz/td; } m.hitPtOk = false;
                // struck by one while its own is out of reach: at once against the one striking it (it does not
                // stand being beaten)
                const int mi = int(&m-npcs.data());
                {
                  const Float3 mt = m.foe==-1 ? hero : (m.foe>=0 && size_t(m.foe)<npcs.size() ? npcs[size_t(m.foe)].pos : m.pos);
                  const float ox = mt.x-m.pos.x, oz = mt.z-m.pos.z;
                  // (a friend of the hero also when two others beat its own already)
                  const bool crowded = !m.hostile && m.foe>=0 && size_t(m.foe)<npcs.size() && attackers[size_t(m.foe)]>=3;
                  if((m.foe==-2 || ox*ox+oz*oz>260.f*260.f || crowded) && (m.hostile ? n.ally : n.hostile) && mi!=self) {
                    m.foe = self;
                    if(m.fight==0 || m.fight==7) { m.fight = 1; m.cool = 0; }
                    }
                  }
                }
              }
              }
            else
              sfx.push_back({n.weapon ? "sfx_ani_fight_whoosh_axe_" : "sfx_ani_fight_whoosh_light_",n.pos});
            }
          if(c.t>=mdur(c.cur)) {
            // the blow is over: its recovery (the weapon comes back, Raise - Hit - Recover as in the game), where the
            // kind has one; then a short pause before the next (the recovery already took its time)
            const auto rc = c.cur==mHit ? fs->recover.find(c.cur) : fs->recover.end();
            if(rc!=fs->recover.end() && rc->second>=0) { setMotion(rc->second); break; }
            const bool recovered = fs->recover.count(mHit)>0;
            n.fight = 7;
            n.cool  = recovered ? 0.05f+rnd()*0.2f : (n.hostile ? 0.2f+rnd()*0.45f : 0.15f+rnd()*0.4f);
            setMotion(mStand);
            }
          break;
        case 4:
          if(c.t>=mdur(c.cur)) {
            // knocked to sitting: up again (its own motion), then on
            const int su = n.weapon!=nullptr && fs->hit2>=0 && fs->sitUp2>=0 ? fs->sitUp2 : fs->sitUp;
            if(n.sitPhase==1 && su>=0) { n.sitPhase = 2; n.hitDirX = n.hitDirZ = 0; c.cur = -1; setMotion(su); break; }
            n.sitPhase = 0;
            n.fight = 1; setMotion(mStand);
            }
          break;
        case 5: {
          // the fall from standing, then the dying on the ground (each where the kind has it), then lying dead; a
          // blow from behind with the motions ending in _N_Back (down forward, on the face) where the kind has all
          // of them (a fall forward and a lying on the back did not fit)
          const bool bk = n.deathBack;
          // (one only beaten - a friend of the hero, a man of a town - gets up later: it falls and lies, no dying)
          // (and one fighting him only because he provoked it - struck, his weapon not put away, a talk: in the game
          // a person beaten falls unconscious and gets up, only a finishing move kills; before, those died)
          // (IsDeadlyDamage of Script_Game.dll decided it at the blow that took the last life: n.knockedOut. Before,
          // ours: the friends, the men of a town and those he provoked got up, the rest died - the enemies of a battle
          // for a town got up and the people he struck died, the wrong way round)
          const bool getsUp = n.knockedOut;
          const int fall = bk ? fs->fallB : fs->fall, die = getsUp ? -1 : (bk ? fs->dieB : fs->die);
          if(c.cur==fall && fall>=0) {
            if(c.t>=mdur(fall)) {
              if(die>=0) { c.cur = die; c.t = 0; }
              else n.fight = 6;
              }
            }
          else if(c.cur==die && die>=0) {
            if(c.t>=mdur(die)) n.fight = 6;
            }
          else {
            // falling now: which way (the blow went the way it faces: from behind)
            const bool behind = n.hitDirX*std::sin(n.yaw)+n.hitDirZ*std::cos(n.yaw)>0.3f;
            n.deathBack = behind && fs->fallB>=0 && (fs->dead<0 || fs->deadB>=0) &&
                          (getsUp ? (fs->getUp<0 || fs->getUpB>=0) : (fs->die<0 || fs->dieB>=0));
            const int f2 = n.deathBack ? fs->fallB : fs->fall, d2 = getsUp ? -1 : (n.deathBack ? fs->dieB : fs->die);
            if(f2>=0)      { c.cur = f2; c.t = 0; }
            else if(d2>=0) { c.cur = d2; c.t = 0; }
            else {
              // no motion of falling (wolves, goblins, ogres...: the game lets their body fall by physics,
              // ZS_RagDollDead): the pose of the dead faded into slowly, as if the body sank down
              n.fight = 6;
              c.fadeTime = 0.6f;
              }
            if(onLog && debugFight) onLog("falls: " + n.e.name + (n.deathBack ? " (forward, from behind)" : "") +
                                          (f2<0 && d2<0 ? " (no motion of falling: sinks into lying)" : ""));
            }
          break;
          }
        case 6:
          if((n.deathBack ? fs->deadB : fs->dead)>=0) setMotion(n.deathBack ? fs->deadB : fs->dead);
          else if(fs->dead>=0) setMotion(fs->dead);
          else if(fs->die>=0)  { c.cur = fs->die;  c.t = mdur(fs->die); }
          else if(fs->fall>=0) { c.cur = fs->fall; c.t = mdur(fs->fall); }
          // an ally is only beaten: it gets up again after a while
          // (a man of a town beaten in its battle too: only enemies stay down)
          // getting up: its life back at once (else, still at none, it fell again the moment it began to rise - the
          // slaves of Ardea fell and rose and fell)
          if(n.knockedOut && n.fightT>12.f) {
            const int up = n.deathBack && fs->getUpB>=0 ? fs->getUpB : fs->getUp;
            n.hp = std::max(n.hp,n.hpMax*0.5f); n.fight = 8; n.fightT = 0; c.cur = -1; setMotion(up>=0 ? up : 0);
            }
          break;
        case 8:
          if(c.t>=mdur(c.cur)) {
            n.fight = 0; n.hp = n.hpMax*0.5f; n.foe = -2; setMotion(0); n.knockedOut = false;
            // up again after a fight he provoked: it leaves it at that (LastFightAgainstPlayer: it remembers)
            if(n.provoked) {
              n.provoked = false; n.hostile = false; n.foughtHero = true; n.attackReason = 0; n.warn = 0;
              if(onLog) onLog("defeated " + n.e.name + " gets up (the fight with the hero over)");
              }
            }
          break;
        case 9: {
          // the parade held while the blow of the hero lasts (the next of his combo too), then the answer at once:
          // close enough, its own blow straight away; else at him
          if(n.foe!=-2) { n.yawTarget = std::atan2(tp.x-n.pos.x,tp.z-n.pos.z); n.turning = true; }
          const bool heBlows = n.blocking==heroSwing && heroAnim && heroAnim->attack!=0 && n.fightT<1.6f;
          if(!heBlows && n.fightT>=0.3f) {
            n.blocking = -1;
            if(n.foe!=-2 && td<240.f) {
              startBlow(1);
              }
            else { n.fight = 1; n.cool = 0; }
            }
          break;
          }
        }
      }
    const float dur = motions[size_t(c.cur)]->duration;
    if(n.fight>=1) {
      // the motions of fighting: looped while running or dead, held at their end otherwise
      if(n.fight==1 || n.fight==6 || n.fight==7) c.t = std::fmod(c.t,std::max(dur,0.05f));
      }
    else if(c.person && (n.walk==1 || n.walk==3 ||
                         // (talking to the hero: the work at its point waits - standing with the gestures of talks;
                         // sitting and lying stay)
                         (n.walk==2 && n.action>0 && (int(&n-npcs.data())!=talkNpc || seatedMotion(n.action))))) {
      // walking to its place (running after the hero), or sitting or sleeping there: looped
      // running: unarmed when it is not fighting (a guide, a friend after the hero), with the weapon otherwise
      const int run = !n.hostile && !n.fighting() && npcRun>=0 ? npcRun : personFight.run;
      int m = n.walk==3 && run>=0 ? run : n.walk!=2 ? (npcWalk>=0 ? npcWalk : 0) : n.action;
      // walking but not getting on (a crate, a wall, others in the way): it stands, no walking on the spot
      if(n.walk!=2 && !(c.cur==m ? n.moveSpd>20.f : n.moveSpd>40.f)) m = 0;
      if(c.cur!=m) { c.cur = m; c.t = 0; }
      c.t = std::fmod(c.t,std::max(motions[size_t(m)]->duration,0.05f));
      }
    else if(c.cur==0) {
      c.t = std::fmod(c.t,std::max(dur,0.05f));
      c.wait -= dt;
      const size_t gestures = c.person && c.motions==&npcMotions ? npcGestureEnd-c.idleEnd : 0;
      if(c.talkLeft>0.8f && gestures>0 && c.wait>0.3f)
        c.wait = 0.1f+rnd()*0.2f;     // speaking: the hands soon, one gesture after another while it speaks
      if(c.wait<=0 && c.talkLeft>0.8f && gestures>0) {
        // speaking: a gesture of talks. Which one the game takes for a line is not read (the lines of the infos
        // carry no gesture); ours: mostly the calm Say_Ambient, now and then one of the two the person is given
        // by its name (Approve, Point, Preach, Proud, Nervous) - never the angry, sad or begging ones, which with
        // no regard to the line looked out of place
        std::vector<int> calm, own;
        for(size_t g=0; g<npcGestureKind.size() && npcIdleEnd+g<npcGestureEnd; ++g) {
          const std::string& k = npcGestureKind[g];
          if(k=="ambient") calm.push_back(int(npcIdleEnd+g));
          else if(k=="approve" || k=="point" || k=="preach" || k=="proud" || k=="nervous") own.push_back(int(npcIdleEnd+g));
          }
        int pick = calm.empty() ? int(npcIdleEnd) : calm[size_t(rnd()*float(calm.size()))%calm.size()];
        if(!own.empty() && rnd()<0.35f) {
          // its two: by its name, the same each time
          uint32_t h = 2166136261u;
          for(char ch:n.e.name) h = (h^uint8_t(ch))*16777619u;
          pick = own[(h + (rnd()<0.5f ? 0u : 7u))%own.size()];
          }
        c.cur  = pick;
        c.t    = 0;
        c.wait = 0.f;
        }
      else if(c.wait<=0 && c.idleEnd>1) {
        // now and then something of the idle ones
        c.cur  = 1+int(rnd()*float(c.idleEnd-1))%int(c.idleEnd-1);
        c.t    = 0;
        c.wait = 6.f+rnd()*12.f;
        }
      }
    else if(c.person && c.motions==&npcMotions && size_t(c.cur)>=c.idleEnd && size_t(c.cur)<npcGestureEnd && c.talkLeft<=0.f && dur-c.t>0.6f) {
      c.cur = 0;      // the line is over: the hands down (not the rest of the gesture after it went quiet)
      c.t   = 0;
      }
    else if(c.t>=dur) {
      c.cur = 0;
      c.t   = 0;
      }
    // a new motion: the last pose of the one before fades into it (falling, being struck, the stance after a blow)
    if(c.cur!=c.shown) {
      if(c.shown>=0 && size_t(c.shown)<c.bound.size()) { c.prev = c.shown; c.tPrev = c.tShown; c.fade = 0; }
      // (the slow fade of a body with no motion of falling only into its lying; any other change a fifth of a second)
      if(!(n.fight==6 && c.fadeTime>0.2f)) c.fadeTime = 0.2f;
      // into and out of a gesture of talks a little slower (the hands go on from one gesture into the next)
      auto gesture = [&](int m) { return c.person && c.motions==&npcMotions && m>=0 && size_t(m)>=c.idleEnd && size_t(m)<npcGestureEnd; };
      if(n.fight==0 && (gesture(c.cur) || gesture(c.shown))) c.fadeTime = 0.35f;
      // struck: the reeling at once (a fifth of a second of fade softened the blow: the body only slowly gave way)
      if(n.fight==4 && n.fightT<0.05f) c.fadeTime = 0.06f;
      c.shown = c.cur;
      }
    c.tShown = std::min(c.t,motions[size_t(c.cur)]->duration);
    c.fade   = std::min(1.f,c.fade+dt/std::max(0.05f,c.fadeTime));
    if(c.prev>=0 && c.fade<1.f && size_t(c.prev)<c.bound.size())
      c.skeleton.pose(c.bound[size_t(c.cur)],c.tShown,&c.bound[size_t(c.prev)],c.tPrev,1.f-c.fade,c.mats);
    else
      c.skeleton.pose(c.bound[size_t(c.cur)],c.tShown,nullptr,0,0,c.mats);
    if(c.speaking) {
      // the mouth: the poses of the line one after another (frames of the lip motion, 25 a second), blended
      c.lipT = float(speechClock()-c.lipStart);
      const auto& k = c.lipKeys;
      size_t i = 0;
      while(i+1<k.size() && k[i+1].first<=c.lipT) ++i;
      if(c.lipT>k.back().first+0.15f)
        c.speaking = false;
      else {
        const size_t j = std::min(i+1,k.size()-1);
        const float span = k[j].first-k[i].first;
        const float w    = span>1e-4f ? std::clamp((c.lipT-k[i].first)/span,0.f,1.f) : 0.f;
        c.skeleton.overlay(c.lipBound,float(k[i].second)*0.04f,float(k[j].second)*0.04f,w,c.mats);
        }
      }
    // struck by the hero: the shoulders turned along the blade
    if(n.shoulderT<0.6f) turnShoulders(n,dt);
    n.shoulderT = std::min(n.shoulderT+dt,9.f);
    // killed (not unconscious): at the end of the blow the body a rag doll from the pose it was in (ZS_RagDollDead)
    if(!n.down() || n.knockedOut) { c.rag.on = false; c.rag.tried = false; c.rag.rest = false; }
    if(c.rag.on || (!c.rag.tried && n.fight==5 && n.fightT<0.3f && !n.knockedOut)) ragdoll(n,dt);
    if(c.rag.on) { n.impX = n.impZ = 0; n.dragT = 0; n.twist = 0; }   // (the throw is the rag doll's now)
    g3::skin(c.bind,c.influences,c.mats,c.out);
    // the weapon: in the hand while fighting, else on the back (the friends of the hero walk with it there)
    const int wslot = n.weaponInHand() ? c.handSlot : c.backSlot;
    if(n.weapon && wslot>=0) {
      const g3::Affine g = c.skeleton.global(c.mats,wslot);
      Mat4 m;
      for(int r=0; r<3; ++r)
        for(int k=0; k<3; ++k)
          m.m[r*4+k] = g.r[k][r];
      m.m[12] = g.t[0]; m.m[13] = g.t[1]; m.m[14] = g.t[2];
      n.weaponLocal = m;
      }
    auto& fr = c.frames[frame%c.frames.size()];
    fr->vbo.update(c.out);
    c.drawFrame = int(frame%c.frames.size());
    }
  }

bool World::bodyInWay(const Float3& from, const Float3& to, float radius, Float3& away, std::string& who) const {
  float best = 1e30f;
  bool found = false;
  for(auto& n:npcs) {
    if(!n.ch || n.off || n.down() || std::fabs(n.pos.y-to.y)>180.f) continue;
    const float r = radius+personRadius(n);
    const float tx = to.x-n.pos.x, tz = to.z-n.pos.z, t2 = tx*tx+tz*tz;
    if(t2>=r*r) continue;
    const float fx = from.x-n.pos.x, fz = from.z-n.pos.z, f2 = fx*fx+fz*fz;
    if(t2>=f2) continue;                 // going away from it (out of it)
    if(t2<best) {
      best = t2; found = true;
      const float f = std::sqrt(std::max(f2,1.f));
      away = Float3{fx/f,0,fz/f};
      who = n.title.empty() ? n.e.name : n.title;
      }
    }
  return found;
  }

bool World::npcBlocks(const Float3& p, float radius) const {
  for(auto& n:npcs) {
    if(!n.ch || n.down()) continue;
    const float dx = n.pos.x-p.x, dz = n.pos.z-p.z;
    const float r = radius+personRadius(n);
    if(dx*dx+dz*dz<r*r && std::fabs(n.pos.y-p.y)<180.f)
      return true;
    }
  return false;
  }

void World::setHero(bool visible, const Float3& feet, float yaw) {
  heroVisible = visible;
  const float c = std::cos(yaw), s = std::sin(yaw);
  Mat4 m;   // rotation about y (row vectors): +z turns to (sin, 0, cos)
  m.m[0] = c;  m.m[2]  = -s;
  m.m[8] = s;  m.m[10] = c;
  m.m[12] = feet.x; m.m[13] = feet.y; m.m[14] = feet.z;
  heroModel = m;
  }

// The work the first frame of a game did all at once (2.5 s at the start in Ardea): the places and the navigation
// of every city (the day of all people looked them up in that frame), the collision around the hero, the people
// near him built (two a frame, the first of a kind reading the motions of its kind). Done here a piece a call
// behind the loading screen, as on the PC the bar is full a while before the game goes on. The number left: the
// cities not looked up, the collision, the people near not built
size_t World::warmUp(const Float3& at) {
  auto cityOf = [](const std::string& sector) {
    const auto a = sector.find("_01_"), b = sector.find("_npc");
    return a!=std::string::npos && b!=std::string::npos && b>a+4 ? sector.substr(a+4,b-a-4) : std::string();
    };
  const float dx = at.x-col.center.x, dz = at.z-col.center.z;
  const bool colNeeded = !col.valid || collisionDirty || std::fabs(dx)>kColHalf*0.5f || std::fabs(dz)>kColHalf*0.5f;
  const bool raid = raidGoesOn();
  size_t left = colNeeded ? 1 : 0;
  Npc* place = nullptr; Npc* build = nullptr;
  for(auto& n:npcs) {
    if(n.off) continue;
    if(n.e.kind.empty() && !n.placesLooked && !n.sector.empty()) {
      const std::string c = cityOf(n.sector);
      if(c.empty() || placesDone.count(c)) n.placesLooked = true;
      else { ++left; if(!place) place = &n; }
      }
    if(!n.ch && !n.failed) {
      const float ex = n.pos.x-at.x, ez = n.pos.z-at.z, d = std::sqrt(ex*ex+ez*ez);
      if(d<std::max(4500.f,roi) || (raid && n.raider && d<9000.f)) { ++left; if(!build) build = &n; }
      }
    }
  if(place!=nullptr) {
    resolvePlaces(cityOf(place->sector));
    place->placesLooked = true;
    }
  else if(colNeeded)
    buildCollision(at);
  else if(build!=nullptr) {
    build->ch = buildNpc(build->e);
    build->failed = !build->ch;
    if(onLog && build->ch)
      onLog("person at " + std::to_string(int(build->pos.x)) + "," + std::to_string(int(build->pos.z)) + ": " + build->e.body +
            " / " + build->e.head + " " + build->e.headVariant + " " + build->e.hair + " " + build->e.beard + " (behind the loading screen)");
    }
  return left>0 ? left-1 : 0;
  }

void World::prepareCollision(const Float3& p) {
  const float dx = p.x-col.center.x, dz = p.z-col.center.z;
  if(!col.valid || collisionDirty || std::fabs(dx)>kColHalf*0.5f || std::fabs(dz)>kColHalf*0.5f)
    buildCollision(p);
  }

void World::buildCollision(const Float3& p) {
  collisionDirty = false;
  col.center  = p;
  col.n       = int(2*kColHalf/kColBucket);
  col.x0      = p.x-kColHalf;
  col.z0      = p.z-kColHalf;
  col.tris.clear();
  col.surf.clear();
  col.buckets.assign(size_t(col.n*col.n),{});
  std::vector<Float3> world;
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    for(auto& in:c.instances) {
      if(in.maxDist>0 || in.mesh->solidIdx.empty())
        continue;
      if(in.center.x+in.radius<col.x0 || in.center.x-in.radius>col.x0+2*kColHalf ||
         in.center.z+in.radius<col.z0 || in.center.z-in.radius>col.z0+2*kColHalf)
        continue;
      auto& pos = in.mesh->cpuPos;
      world.resize(pos.size());
      for(size_t i=0; i<pos.size(); ++i)
        world[i] = in.model.transformPoint(pos[i]);
      auto& idx = in.mesh->solidIdx;
      for(size_t i=0; i+2<idx.size(); i+=3) {
        const Float3& a = world[idx[i]]; const Float3& b = world[idx[i+1]]; const Float3& cc = world[idx[i+2]];
        const float mnx = std::min({a.x,b.x,cc.x}), mxx = std::max({a.x,b.x,cc.x});
        const float mnz = std::min({a.z,b.z,cc.z}), mxz = std::max({a.z,b.z,cc.z});
        int bx0 = int(std::floor((mnx-col.x0)/kColBucket)), bx1 = int(std::floor((mxx-col.x0)/kColBucket));
        int bz0 = int(std::floor((mnz-col.z0)/kColBucket)), bz1 = int(std::floor((mxz-col.z0)/kColBucket));
        if(bx1<0 || bz1<0 || bx0>=col.n || bz0>=col.n)
          continue;
        bx0 = std::max(bx0,0); bz0 = std::max(bz0,0); bx1 = std::min(bx1,col.n-1); bz1 = std::min(bz1,col.n-1);
        const uint32_t t = uint32_t(col.tris.size()/3);
        col.tris.push_back(a); col.tris.push_back(b); col.tris.push_back(cc);
        col.surf.push_back(i/3<in.mesh->solidSurf.size() ? in.mesh->solidSurf[i/3] : uint8_t(0));
        for(int z=bz0; z<=bz1; ++z)
          for(int x=bx0; x<=bx1; ++x)
            col.buckets[size_t(z*col.n+x)].push_back(t);
        }
      }
    }
  col.valid = true;
  if(onLog)
    onLog("collision: " + std::to_string(col.tris.size()/3) + " triangles around " +
          std::to_string(int(p.x)) + "," + std::to_string(int(p.z)));
  placementCheck(p);
  }

// Placement check (the log only): are the things around the hero where the game has them? For each item lying in
// the world, each chest and each person in the middle of the collision square: the surface right under it. Lying
// on something (within 40 cm): fine; nothing under it for more than 40 cm: floating; nothing under it at all but a
// surface above: under the ground. The game itself sets nothing down when a world loads (the positions are those
// of its editor), so a thing far from any surface points at a wrong reading of its matrix or of the collision.
void World::placementCheck(const Float3& p) {
  if(!onLog || !col.valid)
    return;
  if(!placementChecked.insert(cellKey(cellCentre(p.x),cellCentre(p.z))).second)
    return;
  const float half = kColHalf*0.8f;   // the edge of the square has no collision of the cells beyond it
  auto inside = [&](const Float3& q) { return std::fabs(q.x-p.x)<half && std::fabs(q.z-p.z)<half; };
  struct Group { int n = 0, ok = 0, floating = 0, under = 0, none = 0; std::string worst; float worstGap = 0; };
  std::map<std::string,Group> groups;
  auto check = [&](const std::string& group, const std::string& name, const Float3& q) {
    auto& g = groups[group];
    ++g.n;
    float gy = 0;
    std::string what;
    float gap = 0;
    if(groundHeight(q.x,q.z,q.y+40.f,gy)) {
      gap = q.y-gy;
      if(gap<=40.f) { ++g.ok; return; }
      ++g.floating; what = "floating";
      }
    else if(groundHeight(q.x,q.z,q.y+100000.f,gy)) {
      gap = gy-q.y; ++g.under; what = "under";
      }
    else { ++g.none; return; }
    if(gap>g.worstGap) {
      g.worstGap = gap;
      g.worst = name + "@" + std::to_string(int(q.x)) + "," + std::to_string(int(q.y)) + "," + std::to_string(int(q.z)) +
                " " + what + " " + std::to_string(int(gap)) + " cm";
      }
    };
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    for(auto& it:c.items) {
      if(!inside(it.pos) || it.tmpl==nullptr) continue;
      // the group from the name of the template: It_Plant_Heal_01 -> plant, It_Potion_Mana_01 -> potion
      std::string ln = g3::lowerName(it.tmpl->name), grp = "item";
      if(ln.starts_with("it_")) {
        const auto e = ln.find('_',3);
        grp = "item " + ln.substr(3,e==std::string::npos ? std::string::npos : e-3);
        }
      check(grp,it.tmpl->name,it.pos);
      }
    for(auto& o:c.locations) {
      const Float3 q{o.m[12],o.m[13],o.m[14]};
      if(o.mesh.empty() || !inside(q)) continue;
      const std::string lm = g3::lowerName(o.mesh);
      if(lm.find("chest")!=std::string::npos)
        check("chest",o.mesh,q);
      }
    }
  for(auto& n:npcs) {
    if(n.off || !inside(n.pos)) continue;
    check(n.e.kind.empty() ? std::string("person") : n.e.kind,n.e.name,n.pos);
    }
  std::string l = "placement around " + std::to_string(int(p.x)) + "," + std::to_string(int(p.z)) + " (ok/floating/under/no surface):";
  for(auto& [name,g]:groups) {
    l += " " + name + " " + std::to_string(g.n) + " " + std::to_string(g.ok) + "/" + std::to_string(g.floating) + "/" +
         std::to_string(g.under) + "/" + std::to_string(g.none);
    }
  onLog(l);
  for(auto& [name,g]:groups)
    if(!g.worst.empty())
      onLog("placement around " + std::to_string(int(p.x)) + "," + std::to_string(int(p.z)) + ": worst " + name + ": " + g.worst);
  }

bool World::raycast(const Float3& o, const Float3& d, float maxT, float& tOut, Float3* normal, uint8_t* surface) const {
  if(!col.valid)
    return false;
  const Float3 e = o + d*maxT;
  int bx0 = int(std::floor((std::min(o.x,e.x)-col.x0)/kColBucket)), bx1 = int(std::floor((std::max(o.x,e.x)-col.x0)/kColBucket));
  int bz0 = int(std::floor((std::min(o.z,e.z)-col.z0)/kColBucket)), bz1 = int(std::floor((std::max(o.z,e.z)-col.z0)/kColBucket));
  if(bx1<0 || bz1<0 || bx0>=col.n || bz0>=col.n)
    return false;
  bx0 = std::max(bx0,0); bz0 = std::max(bz0,0); bx1 = std::min(bx1,col.n-1); bz1 = std::min(bz1,col.n-1);
  float  best = maxT;
  bool   hit  = false;
  Float3 bestN;
  uint8_t bestS = 0;
  for(int z=bz0; z<=bz1; ++z)
    for(int x=bx0; x<=bx1; ++x)
      for(uint32_t t:col.buckets[size_t(z*col.n+x)]) {
        // Moller-Trumbore, both sides
        const Float3& a = col.tris[t*3]; const Float3& b = col.tris[t*3+1]; const Float3& c = col.tris[t*3+2];
        const Float3 e1 = b-a, e2 = c-a;
        const Float3 pv = cross(d,e2);
        const float  det = dot(e1,pv);
        if(std::fabs(det)<1e-8f)
          continue;
        const float  inv = 1.f/det;
        const Float3 tv = o-a;
        const float  u = dot(tv,pv)*inv;
        if(u<0 || u>1)
          continue;
        const Float3 qv = cross(tv,e1);
        const float  v = dot(d,qv)*inv;
        if(v<0 || u+v>1)
          continue;
        const float  dist = dot(e2,qv)*inv;
        if(dist>=0 && dist<best) {
          best = dist; hit = true; bestN = normalize(cross(e1,e2));
          bestS = t<col.surf.size() ? col.surf[t] : 0;
          }
        }
  if(hit) {
    tOut = best;
    if(normal!=nullptr)
      *normal = bestN;
    if(surface!=nullptr)
      *surface = bestS;
    }
  return hit;
  }

bool World::groundHeight(float x, float z, float yMax, float& y) const {
  float t = 0;
  // down to far below the lowest point of the world (the start point looks from 1 km above itself)
  if(!raycast(Float3{x,yMax,z},Float3{0,-1,0},yMax+300000.f,t))
    return false;
  y = yMax-t;
  return true;
  }

// The leaf atlas ("composite map") of SpeedTree holds billboards of whole trees, branches and leaf clusters.
// Its layout is not decoded, so the leaf clusters are found in the picture: connected opaque regions on a coarse
// grid that are compact (filled, about square) and not too small.
// The game's own settings files (Gothic 3/Ini). Values as the original reads them; what they change here:
//  ge3.ini Entity.ROI - the range in which people and animals are moved and fight (before: 35 m of our own);
//  imagequality.ini   - per folder of pictures the largest mip levels left out at the chosen texture quality.
void World::readGameIni(const std::string& dir, int quality) {
  iniDir = dir;
  g3::Ini ge3;
  if(onLog && !combatOn) onLog("fight: switched off (combatOn false: the old sword fight is out, a new one is being made)");
  if(ge3.load(dir+"/ge3.ini")) {
    roi      = std::clamp(ge3.getF("Engine.Setup","Entity.ROI",4000.f),2000.f,12000.f);
    aiModeCP = ge3.getB("Game","AIMode",true);
    if(onLog)
      onLog("ge3.ini: version " + ge3.get("Engine.Setup","Version","?") + ", Entity.ROI " + std::to_string(int(roi)) +
            " cm, AIMode " + (aiModeCP ? "on" : "off") + ", ExtendedContent " +
            (ge3.getB("Game","ExtendedContent",false) ? "on" : "off") + ", MinHitDuration " +
            ge3.get("Game","MinHitDuration","?") + ", Camera.FOV " + ge3.get("Engine.Setup","Camera.FOV","?") +
            ", text " + ge3.get("Language","Text","?") + ", audio " + ge3.get("Language","Audio","?"));
    }
  else if(onLog)
    onLog("ge3.ini not found in " + dir + ": the defaults of the game are used (Entity.ROI 4000)");
  setTextureQuality(quality);
  }

void World::setTextureQuality(int quality) {
  texQ.clear();
  g3::Ini iq;
  if(iniDir.empty() || !iq.load(iniDir+"/imagequality.ini")) {
    if(onLog) onLog("imagequality.ini not found: the textures are loaded whole");
    return;
    }
  static const char* lods[] = {"LOD-Quality.Low","LOD-Quality.Medium","LOD-Quality.High"};
  const std::string lod = lods[std::clamp(quality,0,2)];
  std::string l = "texture quality " + lod.substr(12) + ":";
  auto add = [&](const std::string& group, const std::string& folder) {
    const std::string stage = iq.get(lod,group);              // Low, Normal, High
    if(stage.empty()) return;
    TexQ q;
    q.group = group;
    q.skip  = std::max(0,iq.getI(group+"."+stage,"MipMapCount",0));
    q.min   = uint32_t(std::max(0,iq.getI(group+"."+stage,"Min",0)));
    if(iq.getB(group+"."+stage,"NoMip",false)) q.skip = 0;     // pictures without mip levels stay whole
    texQ.emplace_back(folder,q);
    l += " " + group + " -" + std::to_string(q.skip) + "/" + std::to_string(q.min);
    };
  if(auto* m = iq.section("Mounts"))
    for(auto& [group,path]:*m) {
      if(group.rfind("__gui",0)==0) continue;                   // the pictures of the interface: DDS, not touched
      std::string f = path;
      for(auto& c:f) c = char(std::tolower(static_cast<unsigned char>(c)));
      const auto sl = f.find_last_of("/\\");
      add(group,sl==std::string::npos ? f : f.substr(sl+1));
      }
  add("rootdir","");
  texQUsed.clear();
  texQLogged = 0;
  if(onLog) onLog(l + " (MipMapCount/Min)");
  }

// The quality of a picture by the folder it lies in (its path in _compiledImage); pictures of no known folder take
// RootDir. The folder names are also looked for at the start of the file name (G3_Level_..., G3_Items_...)
const World::TexQ* World::texQualityOf(const std::string& key) const {
  if(texQ.empty())
    return nullptr;
  const std::string path = vfs.path(key+".ximg");
  const TexQ* root = nullptr;
  for(auto& [folder,q]:texQ) {
    if(folder.empty()) { root = &q; continue; }
    if(path.find(folder+"/")!=std::string::npos || key.rfind(folder+"_",0)==0)
      return &q;
    }
  return root;
  }

const World::LeafAtlas& World::leafAtlas(const std::string& name) {
  auto key = g3::lowerName(name);
  if(auto it = atlases.find(key); it!=atlases.end())
    return it->second;
  LeafAtlas& la = atlases[key];
  const Texture2d* tex = texture(key);
  if(tex==&white)
    return la;
  la.tex = tex;
  try {
    g3::Image img;
    auto data = vfs.read(key + ".ximg");
    if(!data.empty() && g3::loadImage(data,img)) {
      MemReader rd(img.dds.data(),img.dds.size());
      Pixmap    src(rd);
      Pixmap    pm(src,TextureFormat::RGBA8);
      const int W = int(pm.w()), H = int(pm.h()), G = 128, GH = std::max(1,G*H/W);
      const auto* px = reinterpret_cast<const uint8_t*>(pm.data());
      std::vector<uint8_t> grid(size_t(G*GH),0);
      for(int y=0; y<H; ++y)
        for(int x=0; x<W; ++x)
          if(px[(size_t(y)*W+x)*4+3]>128)
            grid[size_t((y*GH/H)*G+(x*G/W))] = 1;
      std::vector<int> lab(grid.size(),-1);
      std::deque<int>  q;
      int id = 0;
      for(int i=0; i<G*GH; ++i) {
        if(!grid[size_t(i)] || lab[size_t(i)]>=0)
          continue;
        int x0=G, y0=GH, x1=0, y1=0, n=0;
        q.push_back(i); lab[size_t(i)] = id;
        while(!q.empty()) {
          int c = q.front(); q.pop_front();
          int cx = c%G, cy = c/G; ++n;
          x0 = std::min(x0,cx); x1 = std::max(x1,cx+1); y0 = std::min(y0,cy); y1 = std::max(y1,cy+1);
          const int nb[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
          for(auto& d:nb) {
            int nx = cx+d[0], ny = cy+d[1];
            if(nx<0 || ny<0 || nx>=G || ny>=GH) continue;
            int j = ny*G+nx;
            if(grid[size_t(j)] && lab[size_t(j)]<0) { lab[size_t(j)] = id; q.push_back(j); }
            }
          }
        ++id;
        const int w = x1-x0, h = y1-y0;
        const float fill = float(n)/float(w*h), aspect = float(w)/float(h);
        if(w>=5 && h>=5 && fill>0.45f && aspect>0.5f && aspect<2.f)
          la.clusters.push_back({float(x0)/G,float(y0)/GH,float(x1)/G,float(y1)/GH});
        }
      }
    }
  catch(const std::exception& e) {
    Log::e("leaf atlas ",name,": ",e.what());
    }
  if(onLog)
    onLog("leaf atlas " + key + ": " + std::to_string(la.clusters.size()) + " leaf clusters");
  return la;
  }

// SpeedTree files (.spt) describe trees procedurally (the SpeedTree SDK builds branches and leaves at run time),
// which is not reimplemented. A stand-in of the right size and kind is built instead: a trunk with the bark texture
// of the tree and a crown of crossed leaf cards with the leaf atlas ("composite map") named in the .spt file.
std::unique_ptr<World::GpuMesh> World::makeTree(const std::string& spt) {
  const std::string n = g3::lowerName(spt);
  float h = 900;                                   // height (cm) by size class in the name
  if(n.find("_xxl_")!=std::string::npos)     h = 2600;
  else if(n.find("_xl_")!=std::string::npos) h = 2000;
  else if(n.find("_l_")!=std::string::npos)  h = 1500;
  else if(n.find("_m_")!=std::string::npos)  h = 1000;
  else if(n.find("_xs_")!=std::string::npos) h = 350;
  else if(n.find("_s_")!=std::string::npos)  h = 550;
  else if(n.find("bush")!=std::string::npos) h = 250;
  const bool conifer = n.find("fir")!=std::string::npos || n.find("pine")!=std::string::npos || n.find("cypress")!=std::string::npos;
  const bool palm    = n.find("palm")!=std::string::npos;

  // textures named in the file: the first .tga is the bark, "...Composite...dds#N" the leaf atlas
  std::string barkName, leafName;
  {
    auto data = vfs.read(n);
    std::string cur;
    auto flush = [&]() {
      auto l = g3::lowerName(cur);
      if(auto hash = l.find('#'); hash!=std::string::npos)
        l = l.substr(0,hash);
      if(barkName.empty() && l.ends_with(".tga"))
        barkName = l.substr(0,l.size()-4);
      if(leafName.empty() && l.find("composite")!=std::string::npos && (l.ends_with(".dds") || l.ends_with(".tga")))
        leafName = l.substr(0,l.size()-4);
      cur.clear();
      };
    for(auto c:data) {
      if(std::isalnum(c) || c=='_' || c=='.' || c=='#' || c=='-') cur.push_back(char(c)); else flush();
      }
    flush();
  }
  const Texture2d* barkTex = barkName.empty() ? &bark : texture(barkName);
  if(barkTex==&white) barkTex = &bark;
  const LeafAtlas* atlas   = leafName.empty() ? nullptr : &leafAtlas(leafName);
  const Texture2d* leafTex = atlas!=nullptr ? atlas->tex : nullptr;

  uint32_t seed = 2166136261u;
  for(auto c:n) seed = (seed^uint8_t(c))*16777619u;
  auto rnd = [&]() { seed = seed*1664525u+1013904223u; return float(seed>>8)/float(1u<<24); };

  std::vector<g3::Vertex> vbo;
  std::vector<uint32_t>   ibo;
  auto vert = [&](float x, float y, float z, float nx, float ny, float nz, float u, float v) {
    g3::Vertex o{};
    o.pos[0]=x; o.pos[1]=y; o.pos[2]=z; o.nrm[0]=nx; o.nrm[1]=ny; o.nrm[2]=nz; o.uv[0]=u; o.uv[1]=v; o.ao=1;
    vbo.push_back(o);
    return uint32_t(vbo.size()-1);
    };

  auto gm = std::make_unique<GpuMesh>();

  // The .spt of SpeedTree describes the tree as a recipe: size, then one block per level (trunk, limbs, twigs,
  // leaf level) with length, radius and angle (each as "BezierSpline min max variance {...}"), the place of the
  // children along the parent (first/last) and how many there are. The tree is grown from that recipe.
  {
    struct Range { float mn = 0, mx = 0; float at(float t) const { return mn+(mx-mn)*t; } };
    struct Level { Range length, radius, angle; int radial = 6, segs = 4; float first = 0, last = 1, freq = 0; };
    std::vector<Level> lv;
    float size = 0, leafSize = 0;
    auto d = vfs.read(n);
    auto i32 = [&](size_t p) { int32_t v = 0; if(p+4<=d.size()) std::memcpy(&v,d.data()+p,4); return v; };
    auto f32 = [&](size_t p) { float v = 0; if(p+4<=d.size()) std::memcpy(&v,d.data()+p,4); return v; };
    auto tokenAt = [&](size_t p) { int32_t t = i32(p); return p+4<=d.size() && t>=1000 && t<=30000; };
    auto spline = [&](const std::string& s) {
      Range r;
      std::sscanf(s.c_str(),"BezierSpline %f %f",&r.mn,&r.mx);
      return r;
      };
    for(size_t p=0; p+4<=d.size(); ) {
      if(!tokenAt(p)) { ++p; continue; }
      const int32_t t = i32(p);
      p += 4;
      // a string: length + printable characters
      const int32_t len = i32(p);
      bool str = len>1 && len<5000 && p+4+size_t(len)<=d.size();
      for(int32_t k=0; str && k<len; ++k) {
        uint8_t c = d[p+4+size_t(k)];
        str = (c>=32 && c<127) || c==9 || c==10 || c==13;
        }
      if(str) {
        std::string v(reinterpret_cast<const char*>(d.data()+p+4),size_t(len));
        p += 4+size_t(len);
        if(t==6000) lv.emplace_back();            // the first parameter of a level
        if(!lv.empty()) {
          if(t==6004) lv.back().length = spline(v);
          if(t==6005) lv.back().radius = spline(v);
          if(t==6007) lv.back().angle  = spline(v);
          }
        continue;
        }
      // the value is 4, 1 or 0 bytes: whatever ends right before the next token
      size_t sz = tokenAt(p+4) ? 4 : (tokenAt(p+1) ? 1 : (tokenAt(p) ? 0 : 4));
      if(sz==4) {
        if(t==2001) size = f32(p);
        if(t==3000) leafSize = f32(p);
        if(!lv.empty()) {
          auto& l = lv.back();
          if(t==6008) l.radial = i32(p);
          if(t==6009) l.segs   = i32(p);
          if(t==6010) l.first  = f32(p);
          if(t==6011) l.last   = f32(p);
          if(t==6012) l.freq   = f32(p);
          }
        }
      p += sz;
      }

    if(size>10.f && size<20000.f && lv.size()>=2) {
      // branches as tubes; the last level of the file holds the leaves, they hang on the level before it
      const size_t leafHost = lv.size()-2;
      struct Card { Float3 c; float s; };
      std::vector<Card> cards;
      std::vector<g3::Vertex> bv;
      std::vector<uint32_t>   bi;
      auto vtx = [&](const Float3& p, const Float3& nn, float u, float v) {
        g3::Vertex o{};
        o.pos[0]=p.x; o.pos[1]=p.y; o.pos[2]=p.z; o.nrm[0]=nn.x; o.nrm[1]=nn.y; o.nrm[2]=nn.z; o.uv[0]=u; o.uv[1]=v; o.ao=1;
        bv.push_back(o);
        };
      const float gravity = 0.25f;   // branches bend down a little with their length
      size_t budget = 30000;         // triangles of the wood
      std::function<void(size_t,Float3,Float3,float,float)> grow;
      grow = [&](size_t level, Float3 base, Float3 dir, float length, float radius) {
        const Level& L = lv[level];
        const int rad  = std::clamp(level==0 ? L.radial : std::min(L.radial,5), 3, 10);
        const int segs = std::clamp(L.segs, 1, level==0 ? 6 : 3);
        // a side vector for the rings
        Float3 side = std::fabs(dir.y)<0.9f ? normalize(cross(dir,Float3{0,1,0})) : normalize(cross(dir,Float3{1,0,0}));
        Float3 up2  = cross(side,dir);
        auto pointAt = [&](float t) {
          Float3 p = base + dir*(length*t);
          if(level>0) p.y -= gravity*length*t*t*(1.f-std::fabs(dir.y));
          return p;
          };
        if(bi.size()/3 < budget) {
          const uint32_t b0 = uint32_t(bv.size());
          for(int s=0; s<=segs; ++s) {
            const float t = float(s)/float(segs);
            const Float3 c = pointAt(t);
            const float  r = radius*(1.f-0.75f*t);
            for(int k=0; k<=rad; ++k) {
              const float a = float(k)*6.2831853f/float(rad);
              Float3 nn = side*std::cos(a) + up2*std::sin(a);
              vtx(c+nn*r, nn, float(k)/float(rad)*std::max(1.f,std::round(radius/15.f)), length*t/200.f);
              }
            }
          for(int s=0; s<segs; ++s)
            for(int k=0; k<rad; ++k) {
              uint32_t a = b0+uint32_t(s*(rad+1)+k), c = a+uint32_t(rad+1);
              bi.insert(bi.end(),{a,c,a+1, a+1,c,c+1});
              }
          }
        const Level& C = lv[std::min(level+1,lv.size()-1)];
        if(level==leafHost) {
          // leaves along this branch (the leaf level gives no count of its own on palms: a few anyway)
          int nl = std::clamp(int(L.freq), 2, level==0 ? 14 : 2);
          // conifers have big cards (whole twigs of needles): at most twice the branch they hang on
          float ls = std::clamp(leafSize*size, 40.f, std::max(70.f,length*1.6f));
          for(int k=0; k<nl; ++k) {
            float t = L.first+(L.last-L.first)*(float(k)+rnd())/float(nl);
            cards.push_back({pointAt(std::clamp(t,0.f,1.f)), ls*(0.8f+0.4f*rnd())});
            }
          return;
          }
        // children: spread between first and last, turned around the parent by the golden angle
        int nc = int(L.freq);
        nc = std::clamp(nc, 0, level==0 ? 90 : 14);
        float az = rnd()*6.2831853f;
        for(int k=0; k<nc; ++k) {
          float t   = L.first+(L.last-L.first)*(nc>1 ? float(k)/float(nc-1) : 0.5f);
          t = std::clamp(t+(rnd()-0.5f)*0.04f,0.f,1.f);
          az += 2.39996f;
          // lower children stand out more (the angle range of the file), the higher ones point upwards
          float ang = C.angle.at(1.f-t)*(0.85f+0.3f*rnd())*3.14159265f/180.f;
          ang = std::clamp(ang, 0.f, 2.6f);
          Float3 around = side*std::cos(az) + up2*std::sin(az);
          Float3 cdir   = normalize(dir*std::cos(ang) + around*std::sin(ang));
          float  clen   = C.length.at(rnd())*size*(level==0 ? 1.f-0.45f*t : 1.f-0.3f*t);
          float  crad   = std::min(C.radius.at(0.25f)*size, radius*(1.f-0.75f*t)*0.8f);
          if(clen<5.f) continue;
          grow(level+1, pointAt(t), cdir, clen, std::max(crad,0.8f));
          }
        };
      const float trunkLen = std::max(lv[0].length.mx,0.1f)*size;
      Float3 lean = normalize(Float3{(rnd()-0.5f)*0.08f,1.f,(rnd()-0.5f)*0.08f});
      grow(0, Float3{0,0,0}, lean, trunkLen, std::max(lv[0].radius.mx*size,4.f));

      Part wood;
      wood.first = 0; wood.count = uint32_t(bi.size()); wood.tex = barkTex;
      gm->parts.push_back(wood);

      // leaf cards: two crossed quads with a cluster of the atlas, at random turns
      std::vector<std::array<float,4>> pick;
      if(atlas!=nullptr)
        for(int k=0; k<4 && !atlas->clusters.empty(); ++k)
          pick.push_back(atlas->clusters[size_t(rnd()*float(atlas->clusters.size()))%atlas->clusters.size()]);
      if(pick.empty())
        pick.push_back({0.f,0.f,1.f,1.f});
      if(cards.size()>420) {           // keep the crown light and affordable: drop cards evenly
        std::vector<Card> kept;
        const float step = float(cards.size())/420.f;
        for(float f=0; size_t(f)<cards.size(); f+=step)
          kept.push_back(cards[size_t(f)]);
        cards.swap(kept);
        }
      const uint32_t leafFirst = uint32_t(bi.size());
      float top = 0;
      for(auto& c:cards) {
        const auto& r = pick[size_t(rnd()*float(pick.size()))%pick.size()];
        const float a0 = rnd()*3.14159f, tilt = (rnd()-0.5f)*0.8f;
        for(int q=0; q<2; ++q) {
          const float a = a0+float(q)*1.5707963f;
          const Float3 ax{std::cos(a)*c.s*0.5f, 0, std::sin(a)*c.s*0.5f};
          const Float3 ay{0, c.s*0.5f, 0};
          const Float3 tl = ay*tilt;
          // normals mostly up: the crown is lit as a whole instead of each card by its own side
          const Float3 nn = normalize(Float3{-std::sin(a)*0.3f,1.f,std::cos(a)*0.3f});
          const uint32_t b = uint32_t(bv.size());
          vtx(c.c-ax-ay+tl, nn, r[0], r[3]);
          vtx(c.c+ax-ay-tl, nn, r[2], r[3]);
          vtx(c.c+ax+ay-tl, nn, r[2], r[1]);
          vtx(c.c-ax+ay+tl, nn, r[0], r[1]);
          bi.insert(bi.end(),{b,b+1,b+2, b,b+2,b+3});
          }
        top = std::max(top,c.c.y+c.s*0.5f);
        }
      if(leafTex!=nullptr && bi.size()>leafFirst) {
        Part leavesPart;
        leavesPart.first  = leafFirst;
        leavesPart.count  = uint32_t(bi.size())-leafFirst;
        leavesPart.tex    = leafTex;
        leavesPart.cutoff = 0.5f;
        leavesPart.sway   = 2;
        gm->parts.push_back(leavesPart);
        }
      // bounds from the vertices
      Float3 mn{1e9f,1e9f,1e9f}, mx{-1e9f,-1e9f,-1e9f};
      for(auto& v:bv) {
        mn = Float3{std::min(mn.x,v.pos[0]),std::min(mn.y,v.pos[1]),std::min(mn.z,v.pos[2])};
        mx = Float3{std::max(mx.x,v.pos[0]),std::max(mx.y,v.pos[1]),std::max(mx.z,v.pos[2])};
        }
      if(!bv.empty() && !bi.empty()) {
        gm->center = (mn+mx)*0.5f;
        gm->radius = (mx-mn).length()*0.5f;
        gm->vbo    = device.vbo(bv);
        gm->ibo    = device.ibo(bi);
        if(onLog)
          onLog("tree " + n + ": " + std::to_string(lv.size()) + " levels, " + std::to_string(bi.size()/3) +
                " triangles, " + std::to_string(cards.size()) + " leaf cards");
        return gm;
        }
      gm->parts.clear();
      }
  }

  // trunk: a tapered cylinder, bark repeats around and every ~2 m up
  const int   seg   = 7;
  const float trunk = palm ? h*0.92f : (conifer ? h*0.85f : h*0.55f);
  const float tr    = std::max(10.f,h*(palm ? 0.018f : 0.03f));
  for(int i=0; i<=seg; ++i) {
    float a = float(i)*6.2831853f/float(seg), c = std::cos(a), sn = std::sin(a);
    float lean = palm ? h*0.08f : 0.f;
    vert(c*tr,0,sn*tr, c,0,sn, float(i)/float(seg),0);
    vert(c*tr*0.45f+lean,trunk,sn*tr*0.45f, c,0,sn, float(i)/float(seg),trunk/200.f);
    }
  for(int i=0; i<seg; ++i) {
    uint32_t a = uint32_t(i*2);
    ibo.insert(ibo.end(),{a,a+1,a+2, a+2,a+1,a+3});
    }
  Part p;
  p.first = 0; p.count = uint32_t(ibo.size()); p.tex = barkTex;
  gm->parts.push_back(p);

  // crown
  const uint32_t crownFirst = uint32_t(ibo.size());
  if(leafTex!=nullptr) {
    // crossed cards; each one shows one leaf cluster of the atlas (2-3 per tree, so that a tree looks uniform)
    std::vector<std::array<float,4>> pick;
    for(int k=0; k<3 && !atlas->clusters.empty(); ++k)
      pick.push_back(atlas->clusters[size_t(rnd()*float(atlas->clusters.size()))%atlas->clusters.size()]);
    if(pick.empty())
      pick.push_back({0.f,0.5f,0.5f,1.f});
    auto card = [&](float cx, float cy, float cz, float size, float yaw, float tilt) {
      const auto& r = pick[size_t(rnd()*float(pick.size()))%pick.size()];
      const float u0 = r[0], v0 = r[1], du = r[2]-r[0], dv = r[3]-r[1];
      for(int k=0; k<2; ++k) {
        float a  = yaw+float(k)*1.5707963f;
        float dx = std::cos(a)*size*0.5f, dz = std::sin(a)*size*0.5f;
        float dy = size*0.5f, ty = tilt*size*0.5f;
        float nx = -std::sin(a), nz = std::cos(a);
        uint32_t b = vert(cx-dx,cy-dy+ty,cz-dz, nx*0.3f,1,nz*0.3f, u0,v0+dv);
        vert(cx+dx,cy-dy-ty,cz+dz, nx*0.3f,1,nz*0.3f, u0+du,v0+dv);
        vert(cx+dx,cy+dy-ty,cz+dz, nx*0.3f,1,nz*0.3f, u0+du,v0);
        vert(cx-dx,cy+dy+ty,cz-dz, nx*0.3f,1,nz*0.3f, u0,v0);
        ibo.insert(ibo.end(),{b,b+1,b+2, b,b+2,b+3});
        }
      };
    if(conifer) {
      // whorls of branches: cards point outwards from the trunk and droop a little
      const int layers = 12;
      for(int l=0; l<layers; ++l) {
        float t  = float(l)/float(layers-1);
        float y  = h*(0.2f+0.75f*t);
        float r  = h*0.2f*(1.f-t*0.85f)+h*0.02f;
        int   nc = 7-(l*5)/layers;
        float a0 = rnd()*6.2831853f;
        for(int k=0; k<nc; ++k) {
          float a = a0+float(k)*6.2831853f/float(nc)+(rnd()-0.5f)*0.5f;
          card(std::cos(a)*r*0.55f,y,std::sin(a)*r*0.55f, r*1.25f+h*0.05f, a, 0.25f+rnd()*0.3f);
          }
        }
      } else if(palm) {
      for(int k=0; k<8; ++k) {
        float a = float(k)*0.785f+rnd()*0.3f;
        card(std::cos(a)*h*0.15f+h*0.08f,trunk,std::sin(a)*h*0.15f, h*0.35f, a, 0.6f);
        }
      } else {
      const float cy = trunk+(h-trunk)*0.45f, ry = (h-trunk)*0.55f, rx = std::max(ry,h*0.3f);
      // many smaller clusters at random angles fill the crown without showing flat sheets
      for(int k=0; k<28; ++k) {
        float a = rnd()*6.2831853f, r = std::sqrt(rnd());
        float y = cy+(rnd()*2.f-1.f)*ry*0.75f;
        card(std::cos(a)*rx*r*0.8f,y,std::sin(a)*rx*r*0.8f, rx*0.7f, rnd()*3.14f, (rnd()-0.5f)*1.0f);
        }
      }
    p.tex = leafTex;
    p.cutoff = 0.5f;
    p.sway   = 2;
    } else {
    // no atlas: a simple green cone / ellipsoid
    const int cs = 8;
    auto ring = [&](float y, float r) {
      uint32_t b = uint32_t(vbo.size());
      for(int i=0; i<cs; ++i) {
        float a = float(i)*6.2831853f/float(cs);
        vert(std::cos(a)*r,y,std::sin(a)*r, std::cos(a),0.4f,std::sin(a), 0,0);
        }
      return b;
      };
    auto cone = [&](uint32_t b, float y) {
      uint32_t t = vert(0,y,0, 0,1,0, 0,0);
      for(int i=0; i<cs; ++i) ibo.insert(ibo.end(),{b+uint32_t(i),t,b+uint32_t((i+1)%cs)});
      };
    if(conifer) {
      for(int k=0; k<3; ++k) {
        float y0 = h*0.25f+float(k)*h*0.22f;
        cone(ring(y0,h*(0.22f-0.05f*float(k))),y0+h*0.35f);
        }
      } else {
      float yc = trunk+(h-trunk)*0.45f, r = std::max((h-trunk)*0.55f,h*0.25f);
      cone(ring(yc,r),h);
      cone(ring(yc,r),trunk*0.85f);
      }
    p.tex = &leaves;
    p.cutoff = 0;
    }
  p.first = crownFirst; p.count = uint32_t(ibo.size())-crownFirst;
  gm->parts.push_back(p);

  gm->center = Float3{0,h*0.5f,0};
  gm->radius = h*0.65f;
  gm->vbo    = device.vbo(vbo);
  gm->ibo    = device.ibo(ibo);
  return gm;
  }

std::vector<std::string> World::itemNames() const {
  std::vector<std::string> v;
  for(auto& [g,t]:itemsByGuid) if(!t.name.empty()) v.push_back(t.name);
  std::sort(v.begin(),v.end());
  v.erase(std::unique(v.begin(),v.end()),v.end());
  return v;
  }

std::vector<std::string> World::cityNames() const {
  std::vector<std::string> v;
  for(auto& [c,x]:cityCentres) v.push_back(c);
  return v;
  }

void World::killNpc(size_t i) {
  if(i>=npcs.size() || npcs[i].down()) return;
  auto& n = npcs[i];
  n.hp = 0;
  if(n.hpMax<=0) n.hpMax = 1;
  n.knockedOut = false;
  if(n.ch) n.hitReq = 2;      // it falls (and dies) as from a blow
  else     n.fight  = 6;      // not built (far): lying dead
  }

const Texture2d* World::textureIfAny(const std::string& name) {
  // the name a model gives is often not the file (the picture is named by its material): tried without
  // counting it as missing
  if(name.empty() || !vfs.exists(g3::lowerName(name)+".ximg"))
    return &white;
  return texture(name);
  }

const Texture2d* World::texture(const std::string& name) {
  if(name.empty())
    return &white;
  auto key = g3::lowerName(name);
  if(auto it = textures.find(key); it!=textures.end())
    return it->second ? it->second.get() : &white;
  std::unique_ptr<Texture2d> tex;
  try {
    g3::Image img;
    auto data = vfs.read(key + ".ximg");
    const TexQ* q = texQualityOf(key);
    if(data.empty()) {
      ++st.missingTextures;
      loadProblem("texture " + key + ": no .ximg (white)");
      }
    else if(!g3::loadImage(data,img,q ? q->skip : 0,q ? q->min : 0)) {
      // the formats read are DXT1/3/5; another one (uncompressed, a number of D3DFORMAT) is named here
      ++st.badTextures;
      std::string f;
      for(int i=0; i<4; ++i) {
        const unsigned char ch = static_cast<unsigned char>(img.fourcc[i]);
        if(ch>=32 && ch<127) f += char(ch);
        else { char b[8]; std::snprintf(b,sizeof(b),"\\x%02x",ch); f += b; }
        }
      loadProblem("texture " + key + ": not read, format '" + f + "', " + std::to_string(img.width) + "x" + std::to_string(img.height) +
                  ", " + std::to_string(data.size()) + " bytes (white)");
      }
    else {
      MemReader rd(img.dds.data(),img.dds.size());
      Pixmap    pm(rd);
      tex = std::make_unique<Texture2d>(device.texture(pm));
      if(q!=nullptr) {
        ++texQUsed[q->group];
        if(onLog && ++texQLogged==300) {
          std::string l = "texture quality: pictures by group (imagequality.ini):";
          for(auto& [g,n]:texQUsed) l += " " + g + " " + std::to_string(n);
          onLog(l);
          }
        }
      if(img.cutout)
        cutoutTextures.insert(key);
      if(img.alphaHint)
        alphaTextures.insert(key);
      ++st.textures;
      }
    }
  catch(const std::exception& e) {
    ++st.badTextures;
    loadProblem("texture " + key + ": " + e.what() + " (white)");
    }
  auto* ret = tex ? tex.get() : &white;
  textures[key] = std::move(tex);
  // its normal map (the game draws the relief of stones, wood and cloth with it): _diffuse_ -> _normal_
  if(ret!=&white) {
    const auto d = key.rfind("_diffuse");
    if(d!=std::string::npos) {
      // the same number (_Diffuse_01 -> _Normal_01, _Diffuse_S1 -> _normal_S1); else any normal map of the same
      // picture (Ground_City_02: _Diffuse_02 has _Normal_02, GroundPlates_01: _Diffuse_02 only _Normal_01)
      std::string nk = key.substr(0,d) + "_normal" + key.substr(d+8);
      if(!vfs.exists(nk + ".ximg")) {
        nk.clear();
        const std::string base = key.substr(0,d) + "_normal";
        for(auto& f:vfs.find(base))
          if(f.size()>5 && f.compare(f.size()-5,5,".ximg")==0) {
            const auto sl = f.find_last_of('/');
            const std::string nm = g3::lowerName(f.substr(sl==std::string::npos ? 0 : sl+1));
            if(nm.rfind(base,0)==0) { nk = nm.substr(0,nm.size()-5); break; }
            }
        }
      ++normalTried;
      if(!nk.empty()) {
        const Texture2d* n = texture(nk);
        if(n!=&white) {
          normalMaps[ret] = n;
          if(normalLogged<3 && onLog) { ++normalLogged; onLog("normal map " + nk + " for " + key); }
          }
        }
      if(onLog && (normalTried==50 || normalTried==500))
        onLog("normal maps: " + std::to_string(normalMaps.size()) + " for " + std::to_string(normalTried) + " pictures");
      }
    }
  return ret;
  }

const Texture2d* World::uiTexture(const std::string& name) {
  const auto key = g3::lowerName(name);
  if(key.ends_with(".dds")) {
    // pictures of gui.pak are plain DDS files
    if(auto it = textures.find(key); it!=textures.end())
      return it->second.get();
    std::unique_ptr<Texture2d> tex;
    try {
      auto data = vfs.read(key);
      if(!data.empty()) {
        MemReader rd(data.data(),data.size());
        Pixmap    pm(rd);
        tex = std::make_unique<Texture2d>(device.texture(pm));
        if(onLog)
          onLog("gui picture " + key + ": " + std::to_string(pm.w()) + "x" + std::to_string(pm.h()));
        }
      }
    catch(const std::exception& e) {
      Log::e("gui picture ",name,": ",e.what());
      }
    auto* ret = tex.get();
    textures[key] = std::move(tex);
    return ret;
    }
  if(!vfs.exists(key+".ximg"))
    return nullptr;
  auto* t = texture(name);
  return t==&white ? nullptr : t;
  }

namespace {
// what a surface is made of, by the names of its texture and mesh (for the sound of the steps)
uint8_t surfaceOf(const std::string& names) {
  const std::string n = g3::lowerName(names);
  auto has = [&](std::initializer_list<const char*> w) {
    for(auto x:w) if(n.find(x)!=std::string::npos) return true;
    return false;
    };
  if(has({"wood","plank","board","beam","timber","barrel","crate","bridge","jetty","pier","floor_wood"}))
    return World::Wood;
  if(has({"sand","beach","desert"}))
    return World::Sand;
  if(has({"stone","rock","cobble","brick","pave","tile","marble","cliff","wall","castle","stair","step","ruin"}))
    return World::Stone;
  if(has({"grass","meadow","moss","lawn"}))
    return World::Grass;
  return World::Earth;
  }
}

World::Surface World::groundSurface(const Float3& feet) const {
  float   t = 0;
  uint8_t s = 0;
  if(raycast(feet+Float3{0,30.f,0},Float3{0,-1,0},80.f,t,nullptr,&s))
    return Surface(s);
  return Earth;
  }

const World::GpuMesh* World::mesh(const std::string& name) {
  auto key = g3::lowerName(name);
  if(auto it = meshes.find(key); it!=meshes.end())
    return it->second.get();

  if(key.ends_with(".spt")) {
    auto tree = makeTree(key);
    auto* ret = tree.get();
    meshes[key] = std::move(tree);
    ++st.meshes;
    return ret;
    }

  std::unique_ptr<GpuMesh> gm;
  auto data = vfs.read(key);
  if(!data.empty() && key.ends_with(".xlmsh")) {
    // level of detail: the most detailed .xcmsh of the list
    auto lods = g3::loadLodList(data);
    data.clear();
    for(auto& l:lods) {
      data = vfs.read(l);
      if(!data.empty())
        break;
      }
    }
  if(data.empty()) {
    ++st.missingMeshes;
    loadProblem("mesh " + key + (key.ends_with(".xlmsh") ? ": none of its levels found" : ": no file") + " (not drawn)");
    } else {
    try {
      g3::Mesh m;
      if(key.ends_with(".xact")) {
        // an animated thing of the world (a chest, a well): its meshes in the pose of the file, as a static mesh; the
        // material by the names the hero's parts are found by (<material>.xshmat, <texture>_a / _b / .xshmat)
        for(auto& am:g3::loadActor(data)) {
          g3::SubMesh sm;
          sm.vertices = am.vertices;
          sm.indices  = am.indices;
          sm.material = g3::lowerName(am.material) + ".xshmat";
          for(std::string mn:{g3::lowerName(am.material)+".xshmat",g3::lowerName(am.texture)+"_a.xshmat",
                              g3::lowerName(am.texture)+"_b.xshmat",g3::lowerName(am.texture)+".xshmat"})
            if(vfs.exists(mn)) { sm.material = mn; break; }
          for(auto& v:sm.vertices)
            for(int k=0; k<3; ++k) {
              if(m.subMeshes.empty() && &v==&sm.vertices.front()) { m.bboxMin[k] = m.bboxMax[k] = v.pos[k]; }
              m.bboxMin[k] = std::min(m.bboxMin[k],v.pos[k]);
              m.bboxMax[k] = std::max(m.bboxMax[k],v.pos[k]);
              }
          if(!sm.indices.empty())
            m.subMeshes.push_back(std::move(sm));
          }
        m.declared = uint32_t(m.subMeshes.size());
        if(onLog && actorObjLogged<12) {
          ++actorObjLogged;
          onLog("animated object " + key + ": " + std::to_string(m.subMeshes.size()) + " meshes" +
                (m.subMeshes.empty() ? std::string() : ", material " + m.subMeshes[0].material));
          }
        if(m.subMeshes.empty())
          throw std::runtime_error("no meshes in the actor");
        }
      else
        m = g3::loadMesh(data);
      if(m.fileBoxOff>100.f && onLog && boxLogged<20) {
        ++boxLogged;
        onLog("mesh " + key + ": its vertices reach " + std::to_string(int(m.fileBoxOff)) + " cm out of the box in the file (box from the vertices)");
        }
      const bool plant = key.find("_plant_")!=std::string::npos || key.find("_fern")!=std::string::npos ||
                         key.find("grass")!=std::string::npos  || key.find("_herb")!=std::string::npos ||
                         key.find("underbrush")!=std::string::npos || key.find("_bush")!=std::string::npos;
      const bool landscape = key.find("_landscape_")!=std::string::npos;
      if(!landscape && m.lost>0 && onLog && lostLogged<20) {
        ++lostLogged;
        onLog("mesh " + key + ": " + std::to_string(m.lost) + " of " + std::to_string(m.declared) + " parts LOST | " + m.note);
        }
      int         landCut = 0;
      std::string landInfo;
      std::vector<g3::Vertex> vbo;
      std::vector<uint32_t>   ibo;
      gm = std::make_unique<GpuMesh>();
      for(auto& sm:m.subMeshes) {
        Part part;
        part.first = uint32_t(ibo.size());
        part.count = uint32_t(sm.indices.size());
        const uint32_t base = uint32_t(vbo.size());
        vbo.insert(vbo.end(),sm.vertices.begin(),sm.vertices.end());
        for(auto i:sm.indices)
          ibo.push_back(base+i);

        auto mk = g3::lowerName(sm.material);
        auto mt = materials.find(mk);
        if(mt==materials.end()) {
          g3::MaterialInfo info;
          auto md = vfs.read(mk);
          if(!md.empty())
            info = g3::loadMaterial(md);
          // water: the shaders of water are not decoded, the name tells it (lakes, rivers, waterfalls)
          const bool water = mk.find("water")!=std::string::npos || mk.find("ocean")!=std::string::npos ||
                             mk.find("river")!=std::string::npos && mk.find("riverstone")==std::string::npos;
          mt = materials.emplace(mk,MaterialRef{info.diffuse,info.alphaCutoff,info.uvScale,water,info.diffuse2,info.blendMode}).first;
          if(onLog && landscape && !md.empty()) {
            std::string l = "terrain material " + mk + ": pictures";
            for(auto& i:info.images) l += " " + i;
            onLog(l + " -> first " + info.diffuse + (info.diffuse2.empty() ? "" : ", second " + info.diffuse2) +
                  ", scale " + std::to_string(info.uvScale));
            }
          if(onLog && !water && (md.empty() || info.diffuse.empty() || !vfs.exists(g3::lowerName(info.diffuse)+".ximg")))
            onLog("no texture: material " + mk + (md.empty() ? " (missing)" : " -> '" + info.diffuse + "'"));
          }
        part.tex     = texture(mt->second.texture);
        part.cutoff  = mt->second.cutoff;
        part.uvScale = mt->second.uvScale;
        part.water   = mt->second.water;
        if(!mt->second.texture2.empty()) {
          part.tex2 = texture(mt->second.texture2);
          if(part.tex2==&white)
            part.tex2 = nullptr;
          }
        if(part.cutoff<=0 && cutoutTextures.count(g3::lowerName(mt->second.texture)))
          part.cutoff = 0.5f;
        // the BlendMode of the material (eEShaderMaterialBlendMode, values from skan.py over all materials): 2 alpha
        // blended (cobwebs, flags, the gradients), 7 added light (waterfalls, crystals, the magic barrier). They were
        // drawn solid or cut by their alpha: the cobwebs came out as white streaks. Now drawn after the solid world,
        // blended, without writing the depth (the water keeps its own way)
        if(!landscape && !part.water && !plant && (mt->second.blendMode==2 || mt->second.blendMode==7)) {
          part.blend  = mt->second.blendMode==7 ? 2 : 1;
          part.cutoff = 0;
          // a blended picture without alpha (the cobwebs: light threads on black, the whole card came out as a dark
          // rectangle): its brightness as the alpha (how the shader of the game makes it is not read - a guess)
          const std::string tk = g3::lowerName(mt->second.texture);
          if(part.blend==1 && !alphaTextures.count(tk) && !cutoutTextures.count(tk)) {
            part.blend = 3;
            if(onLog && blendNoAlpha.insert(tk).second && blendNoAlpha.size()<=20)
              onLog("blended material " + mk + ": picture " + mt->second.texture + " without alpha, its brightness as the alpha");
            }
          }
        ++blendParts[mt->second.blendMode];
        // the ground is never cut out: the alpha of terrain pictures is gloss or height, and a BlendMode of the
        // material read as masked made holes in the landscape of Varant (the sky seen through, the hero fell
        // through, since alpha-tested parts have no collision). Guess from the screenshots, not from the shader.
        if(landscape && part.cutoff>0) {
          ++landCut;
          part.cutoff = 0;
          }
        if(landscape)
          landInfo += " " + mk + " (" + std::to_string(part.count/3) + " tris" + (part.tex2!=nullptr ? ", 2 pictures" : "") +
                      (part.water ? ", water" : "") + (part.tex==&white ? ", white" : "") + ")";
        if(plant && !part.water) {
          // grass, herbs, ferns: always alpha tested; lit like the ground below them (normal up, no baked
          // occlusion), otherwise the thin cards come out black from the back side
          if(part.cutoff<=0 && alphaTextures.count(g3::lowerName(mt->second.texture)))
            part.cutoff = 0.5f;
          part.uvScale = 1.f;   // the scale nodes of plant shaders feed detail maps, not the leaf atlas
          part.sway    = part.cutoff>0 ? 1 : 0;
          for(size_t v=base; v<vbo.size(); ++v) {
            vbo[v].nrm[0] = 0; vbo[v].nrm[1] = 1; vbo[v].nrm[2] = 0;
            vbo[v].ao     = 1;
            }
          }
        gm->parts.push_back(part);
        // collision: everything solid (not water, not alpha-tested foliage, fences, banners)
        if(!plant && !part.water && part.cutoff<=0 && part.blend==0) {
          gm->solidIdx.insert(gm->solidIdx.end(),ibo.begin()+part.first,ibo.end());
          gm->solidSurf.resize(gm->solidIdx.size()/3,surfaceOf(mt->second.texture+" "+key));
          }
        }
      // each piece of terrain once: how many parts the file announces and how many came through, by material
      if(landscape && onLog && (m.lost>0 || landCut>0 || (landLogged<40 && key.find("lowpoly")==std::string::npos))) {
        ++landLogged;
        onLog("terrain " + key + ": " + std::to_string(m.subMeshes.size()) + " of " + std::to_string(m.declared) + " parts" +
              (m.lost>0 ? " (" + std::to_string(m.lost) + " LOST)" : "") +
              (landCut>0 ? ", " + std::to_string(landCut) + " were alpha-tested (no more)" : "") + ":" + landInfo +
              (m.note.empty() ? "" : " | " + m.note));
        }
      if(!gm->solidIdx.empty()) {
        gm->cpuPos.resize(vbo.size());
        for(size_t i=0; i<vbo.size(); ++i)
          gm->cpuPos[i] = Float3{vbo[i].pos[0],vbo[i].pos[1],vbo[i].pos[2]};
        }
      if(vbo.empty() || ibo.empty()) {
        gm.reset();
        } else {
        Float3 mn{m.bboxMin[0],m.bboxMin[1],m.bboxMin[2]}, mx{m.bboxMax[0],m.bboxMax[1],m.bboxMax[2]};
        gm->center = (mn+mx)*0.5f;
        gm->radius = (mx-mn).length()*0.5f;
        gm->top    = mx.y;
        gm->vbo    = device.vbo(vbo);
        gm->ibo    = device.ibo(ibo);
        ++st.meshes;
        }
      }
    catch(const std::exception& e) {
      ++st.badMeshes;
      loadProblem("mesh " + key + ": " + e.what() + " (not drawn)");
      gm.reset();
      }
    }
  auto* ret = gm.get();
  meshes[key] = std::move(gm);
  return ret;
  }

int World::cellCentre(float v) {
  return int(std::floor(v/10000.f))*10000+5000;
  }

void World::addObject(Cell& cell, const std::string& name, const float* m, float maxDist) {
  if(name.empty())
    return;           // an entity with only a light or an effect
  const GpuMesh* gm = mesh(name);
  if(gm==nullptr)
    return;
  Instance in;
  in.mesh   = gm;
  in.model  = Mat4::fromRaw(m);
  in.center = in.model.transformPoint(gm->center);
  in.radius  = gm->radius*in.model.maxScale();
  in.maxDist = maxDist;
  cell.instances.push_back(in);
  ++st.objects;
  }

void World::init() {
  // the start (3 s on the phone before the first picture): what does not depend on the rest is read and parsed on
  // threads of its own meanwhile - the dialogues with the quests, the objects of the locations. Only the archives
  // are shared (a lock per archive); the results are put in here, on this thread
  const auto t0 = std::chrono::steady_clock::now();
  auto ms = [&]() { return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-t0).count()); };
  struct Talks { std::vector<g3::Info> infos; std::vector<std::string> quests; };
  auto talksJob = std::async(std::launch::async,[this]() {
    Talks r;
    auto data = vfs.read("compiledinfos_g3_world_01.bin");
    if(!data.empty())
      r.infos = g3::loadInfos(data);
    for(auto& f:vfs.find("_quest_g3_world_01.quest")) {
      auto q = vfs.read(f);
      r.quests.emplace_back(q.begin(),q.end());
      }
    return r;
    });
  using Located = std::vector<std::pair<std::string,std::vector<g3::PlacedObject>>>;
  auto locJob = std::async(std::launch::async,[this]() {
    Located r;
    for(auto& f:vfs.find("_shyb.node")) {
      if(f.find("dynamic_objects")==std::string::npos && f.find("items")==std::string::npos)
        continue;
      r.emplace_back(f,g3::loadSectorObjects(vfs.read(f)));
      }
    return r;
    });
  loadItems();
  const std::string tItems = ms();
  loadNpcs();
  const std::string tNpcs = ms();
  {
    Talks t = talksJob.get();
    if(!t.infos.empty())
      talks.load(std::move(t.infos));
    for(auto& q:t.quests)
      talks.loadQuest(q);
    if(onLog)
      onLog("dialogues: " + std::to_string(talks.size()) + ", quests: " + std::to_string(talks.questCount()));
  }
  const std::string tTalks = ms();
  // static cells: the whole content of the file belongs to the cell (terrain pieces too, whose pivot is at 0,0,0)
  static const std::regex cellName(R"(g3_world_01_x(-?\d+)y-?\d+z(-?\d+)_cstat\.node)");
  for(auto& f:vfs.find("_cstat.node")) {
    std::smatch m;
    if(!std::regex_match(f,m,cellName))
      continue;
    const int x = std::stoi(m[1].str()), z = std::stoi(m[2].str());
    auto& c = cells[cellKey(x,z)];
    c.x = x; c.z = z; c.file = f;
    }
  // objects of the locations (dynamic objects, items of the cities and camps) go to the cell under them
  size_t locObjects = 0;
  for(auto& [f,objs]:locJob.get()) {
    auto& sum = locationSums[f];
    for(auto& o:objs) {
      sum.x += o.m[12]; sum.y += o.m[13]; sum.z += o.m[14]; ++sum.n;
      const int x = cellCentre(o.m[12]), z = cellCentre(o.m[14]);
      auto& c = cells[cellKey(x,z)];
      c.x = x; c.z = z;
      c.locations.push_back(std::move(o));
      ++locObjects;
      }
    ++st.sectors;
    }
  const std::string tLoc = ms();
  // items, weapons and other dynamic objects of the whole world
  {
    auto dyn = vfs.read("sysdyn_{9a103cc2-4190-4db3-9618-0419e5445aad}.lrentdat");
    size_t items = 0;
    for(auto& o:g3::loadSectorObjects(dyn)) {
      // entities kept out of the world (inventories, templates) have positions far outside of it
      if(o.m[13]<-30000.f || o.m[13]>60000.f || std::fabs(o.m[12])>400000.f || std::fabs(o.m[14])>400000.f)
        continue;
      const int x = cellCentre(o.m[12]), z = cellCentre(o.m[14]);
      auto& c = cells[cellKey(x,z)];
      c.x = x; c.z = z;
      c.locations.push_back(std::move(o));
      ++items;
      }
    if(onLog)
      onLog("dynamic objects of the world: " + std::to_string(items));
  }
  // the low detail world
  auto data = vfs.read("g3_world_lowpoly_landscape_01_spg.node");
  Cell tmp;
  for(auto& o:g3::loadSectorObjects(data))
    addObject(tmp,o.mesh,o.m);
  horizon = std::move(tmp.instances);
  if(onLog) {
    onLog("world: " + std::to_string(cells.size()) + " cells, " + std::to_string(locObjects) + " objects of locations, " +
          std::to_string(horizon.size()) + " pieces of the horizon");
    onLog("init times (ms from its beginning): items " + tItems + ", people " + tNpcs + ", dialogues " + tTalks +
          ", locations " + tLoc + ", all " + ms());
    }
  }

bool World::locationCenter(const std::string& name, Float3& out) const {
  const std::string key = g3::lowerName(name);
  LocationSum best;
  for(auto& [f,s]:locationSums)
    if(f.find(key)!=std::string::npos && s.n>best.n)
      best = s;
  if(best.n==0)
    return false;
  out = Float3{float(best.x/double(best.n)),float(best.y/double(best.n)),float(best.z/double(best.n))};
  return true;
  }

void World::addBookstand(Cell& c, const g3::PlacedObject& o) {
  // where the reader stands: in front of it (its forward axis; which side is the front is a guess)
  Float3 fwd{o.m[8],0,o.m[10]};
  const float l = fwd.length();
  fwd = l>1e-3f ? fwd*(1.f/l) : Float3{0,0,1};
  c.bookstands.push_back({Float3{o.m[12],o.m[13],o.m[14]},fwd});
  if(onLog && bookstandLogged<20) {
    ++bookstandLogged;
    onLog("bookstand " + o.mesh + " at " + std::to_string(int(o.m[12])) + "," + std::to_string(int(o.m[13])) + "," +
          std::to_string(int(o.m[14])));
    }
  }

void World::addShrine(Cell& c, const g3::PlacedObject& o) {
  // the owner of its talks in the infos is the name of its model (G3_Object_Interact_Innos_Statue_01: 35 infos,
  // the one of Beliar 32); PS_Interact_Shrine of Script_Game.dll (0x10072600) plays the use, lets the statue teach
  // (PSDialog TeachEnabled) and opens the talk with it
  std::string owner = o.mesh.substr(0,o.mesh.rfind('.'));
  c.shrines.push_back({Float3{o.m[12],o.m[13],o.m[14]},owner});
  if(onLog && shrineLogged<20) {
    ++shrineLogged;
    onLog("statue " + owner + " at " + std::to_string(int(o.m[12])) + "," + std::to_string(int(o.m[13])) + "," +
          std::to_string(int(o.m[14])) + (talks.has(owner) ? ": has talks" : ": NO talks of this owner"));
    }
  }

void World::loadCell(int64_t key, Cell& c) {
  (void)key;
  c.loaded = true;
  if(!c.file.empty()) {
    auto data = vfs.read(c.file);
    g3::SectorScan scan;
    // objects that look misplaced (the world showed holes and ground upside down over the head in Varant): the
    // up axis pointing down, mirrored, or far outside the cell - by name in the log, a few per cell
    std::string odd;
    int oddN = 0;
    for(auto& o:g3::loadSectorObjects(data,&scan)) {
      addObject(c,o.mesh,o.m,o.vegetation ? kVegetationRange : 0.f);
      if(o.useType==64)
        addBookstand(c,o);
      if(o.useType==107)
        addShrine(c,o);
      if(o.vegetation || o.mesh.empty()) continue;
      const float* m = o.m;
      const float det = m[0]*(m[5]*m[10]-m[6]*m[9])-m[1]*(m[4]*m[10]-m[6]*m[8])+m[2]*(m[4]*m[9]-m[5]*m[8]);
      const float upY = m[5]/std::max(1e-6f,std::sqrt(m[4]*m[4]+m[5]*m[5]+m[6]*m[6]));
      const bool far = std::fabs(m[12]-float(c.x))>9000.f || std::fabs(m[14]-float(c.z))>9000.f;
      if(upY<-0.3f || det<0 || far) {
        ++oddN;
        if(oddN<=4)
          odd += " " + o.mesh + "@" + std::to_string(int(m[12])) + "," + std::to_string(int(m[13])) + "," + std::to_string(int(m[14])) +
                 (upY<-0.3f ? " upside-down" : "") + (det<0 ? " mirrored" : "") + (far ? " outside" : "");
        }
      }
    if(onLog && (oddN>0 || scan.empty*4>scan.entities+4))
      onLog("cell " + std::to_string(c.x) + "," + std::to_string(c.z) + " check: " + std::to_string(scan.entities) + " entities, " +
            std::to_string(scan.empty) + " without anything, " + std::to_string(scan.meshBlocks) + " meshes, " + std::to_string(oddN) +
            " odd:" + odd);
    st.lostMeshes += scan.meshBlocks-std::min(scan.meshBlocks,scan.placed);
    for(auto& f:scan.notVisual) {
      const auto dot = f.find_last_of('.');
      ++notVisualKinds[dot==std::string::npos ? std::string("(none)") : g3::lowerName(f.substr(dot))];
      }
    // which kinds of things (classes *_PS) the cells hold: what is drawn and what is not read yet
    std::vector<std::string> S;
    size_t end = 0;
    if(g3::readStringTable(data,S,end)) {
      ++censusCells;
      for(auto& x:S)
        if(x.size()>4 && x.ends_with("_PS") && (x.starts_with("eC") || x.starts_with("gC")))
          ++cellClasses[x];
      }
    if(data.empty())
      loadProblem("cell " + std::to_string(c.x) + "," + std::to_string(c.z) + ": no file " + c.file);
    }
  size_t chestsNew = 0, chestsLocked = 0;
  for(auto& o:c.locations) {
    if(o.useType==64)
      addBookstand(c,o);
    if(o.useType==107)
      addShrine(c,o);
    if(o.useType==106) {
      // a chest: the same number in every build (saved games keep it): FNV-1a of the model, then the place
      uint64_t id = 1469598103934665603ull;
      for(char ch:g3::lowerName(o.mesh))
        id = (id ^ uint8_t(ch))*1099511628211ull;
      for(int k=12; k<15; ++k)
        id = id*1000003u ^ uint64_t(int64_t(std::lround(o.m[k])));
      c.chests.push_back({Float3{o.m[12],o.m[13],o.m[14]},id,size_t(&o-c.locations.data())});
      ++chestsNew;
      if(o.lockStatus==0) ++chestsLocked;
      if(onLog && chestLogged<40) {
        ++chestLogged;
        std::string ts;
        for(auto& t:o.treasure) ts += " " + t;
        onLog("chest " + o.mesh + " at " + std::to_string(int(o.m[12])) + "," + std::to_string(int(o.m[13])) + "," +
              std::to_string(int(o.m[14])) + ": lock " + (o.lockStatus<0 ? std::string("none") : o.lockStatus==0 ? std::string("locked") : std::string("open")) +
              ", difficulty " + std::to_string(o.lockDifficulty) + (o.key.empty() ? std::string() : ", key " + o.key) +
              ", treasure sets" + (ts.empty() ? std::string(" -") : ts) + ", own stacks " + std::to_string(o.stacks.size()) +
              "; in its record:" + (o.note.empty() ? std::string(" -") : o.note) + [&]{
                // the nearest other object with a model (the chest may be drawn by another entity at its place)
                float bd = 150.f; std::string bm;
                for(auto& q:c.locations) {
                  if(&q==&o || q.mesh.empty()) continue;
                  const float dx = q.m[12]-o.m[12], dy = q.m[13]-o.m[13], dz = q.m[14]-o.m[14];
                  const float dd = std::sqrt(dx*dx+dy*dy+dz*dz);
                  if(dd<bd) { bd = dd; bm = q.mesh; }
                  }
                return bm.empty() ? std::string("; nothing with a model within 150 cm")
                                  : "; nearest model " + bm + " " + std::to_string(int(bd)) + " cm away";
                }());
        }
      }
    if(!o.mesh.empty()) {
      auto it = itemsByMesh.find(g3::lowerName(o.mesh));
      if(it!=itemsByMesh.end()) {
        // an item: not when it was taken; remember which instance it is
        // the same number in every build (saved games keep it): FNV-1a of the model, then the place
        uint64_t id = 1469598103934665603ull;
        for(char ch:it->first)
          id = (id ^ uint8_t(ch))*1099511628211ull;
        for(int k=12; k<15; ++k)
          id = id*1000003u ^ uint64_t(int64_t(std::lround(o.m[k])));
        if(taken.count(id))
          continue;
        const size_t before = c.instances.size();
        addObject(c,o.mesh,o.m);
        if(c.instances.size()>before)
          c.items.push_back({before,&it->second,Float3{o.m[12],o.m[13],o.m[14]},id});
        continue;
        }
      const size_t before = c.instances.size();
      addObject(c,o.mesh,o.m);
      if(o.useType==106 && c.instances.size()>before && !c.chests.empty() && c.chests.back().loc==size_t(&o-c.locations.data()))
        c.chests.back().inst = before;      // its model: the lid moves when it is opened
      }
    if(!o.light && o.effect.empty())
      continue;
    // fires and lights: by the kind of the effect; the flame on the top of the mesh (torch, candle) or in the
    // middle of a fireplace
    const std::string e = g3::lowerName(o.effect);
    Cell::Fire f;
    float flame = 0, radius = 0;
    if(e.find("campfire")!=std::string::npos || e.find("fireplace")!=std::string::npos) { radius = 1100; flame = 85; }
    else if(e.find("torch")!=std::string::npos)      { radius = 750;  flame = 38; }
    else if(e.find("candle")!=std::string::npos)     { radius = 300;  flame = 9;  }
    else if(e.find("fire")!=std::string::npos)       { radius = 700;  flame = 30; }
    else if(e.find("glow")!=std::string::npos)       { radius = 350;  flame = 0;  }
    else if(o.light && e.empty())                     { radius = 600;  flame = 0;  }
    else
      continue;    // flies and other effects that give no light
    const Mat4  m  = Mat4::fromRaw(o.m);
    float       up = 0;
    if(const GpuMesh* gm = o.mesh.empty() ? nullptr : mesh(o.mesh)) {
      const bool fireplace = e.find("campfire")!=std::string::npos || e.find("fireplace")!=std::string::npos;
      up = fireplace ? std::min(gm->top,40.f)*0.5f : gm->top - flame*0.25f;
      }
    f.pos    = m.transformPoint(Float3{0,up,0});
    f.radius = radius;
    f.flame  = flame;
    for(int i=0; i<3; ++i)
      f.color[i] = o.light ? o.lightColor[i] : (i==0 ? 1.f : i==1 ? 0.75f : 0.5f);
    c.fires.push_back(f);
    }
  ++st.cells;
  if(col.valid && std::fabs(float(c.x)-col.center.x)<kColHalf+5000.f && std::fabs(float(c.z)-col.center.z)<kColHalf+5000.f &&
     !c.instances.empty())
    collisionDirty = true;
  if(onLog)
    onLog("cell " + std::to_string(c.x) + "," + std::to_string(c.z) + ": " + std::to_string(c.instances.size()) + " objects" +
          (chestsNew>0 ? ", chests " + std::to_string(chestsNew) + " (locked " + std::to_string(chestsLocked) + ")" : std::string()));
  }

bool World::update(const Float3& cam) {
  // free the cells that are far away (meshes and textures stay cached)
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    const float dx = float(c.x)-cam.x, dz = float(c.z)-cam.z;
    if(std::sqrt(dx*dx+dz*dz)>loadRadius+20000.f) {
      st.objects -= c.instances.size();
      if(chestAnim.phase>=0 && chestAnim.cell==k) stopChestAnim();
      c.instances.clear();
      c.instances.shrink_to_fit();
      c.fires.clear();
      c.items.clear();
      c.chests.clear();
      c.bookstands.clear();
      c.shrines.clear();
      c.loaded = false;
      --st.cells;
      }
    }
  // load the nearest missing cell
  Cell*   best  = nullptr;
  int64_t bestK = 0;
  float   bestD = loadRadius+7072.f;  // + half of the diagonal of a cell
  for(auto& [k,c]:cells) {
    if(c.loaded)
      continue;
    const float dx = float(c.x)-cam.x, dz = float(c.z)-cam.z;
    const float d  = std::sqrt(dx*dx+dz*dz);
    if(d<bestD) { bestD = d; best = &c; bestK = k; }
    }
  if(best==nullptr)
    return false;
  loadCell(bestK,*best);
  return true;
  }

size_t World::pendingCells(const Float3& cam) const {
  size_t n = 0;
  for(auto& [k,c]:cells) {
    if(c.loaded)
      continue;
    const float dx = float(c.x)-cam.x, dz = float(c.z)-cam.z;
    if(std::sqrt(dx*dx+dz*dz)<loadRadius+7072.f)
      ++n;
    }
  return n;
  }

void World::loadProblem(const std::string& what) {
  // each thing not loaded once in the log (the first 80; the counts in the report)
  if(onLog && problemLines<80) {
    ++problemLines;
    onLog("not loaded: " + what);
    }
  }

void World::logLoadReport() {
  if(!onLog)
    return;
  onLog("world loaded: " + std::to_string(st.cells) + " cells, " + std::to_string(st.objects) + " objects, " +
        std::to_string(st.meshes) + " meshes (" + std::to_string(st.missingMeshes) + " missing, " + std::to_string(st.badMeshes) +
        " unreadable, " + std::to_string(st.lostMeshes) + " without an entity), " + std::to_string(st.textures) + " textures (" +
        std::to_string(st.missingTextures) + " missing, " + std::to_string(st.badTextures) + " unreadable)");
  std::string l = "classes in " + std::to_string(censusCells) + " cells (files holding them):";
  for(auto& [k,n]:cellClasses) l += " " + k + " " + std::to_string(n);
  onLog(l);
  if(!notVisualKinds.empty()) {
    std::string v = "files of blocks not drawn (no StaticLightingType):";
    for(auto& [k,n]:notVisualKinds) v += " " + k + " " + std::to_string(n);
    onLog(v);
    }
  }

void World::loadAll(const Float3& cam) {
  while(update(cam))
    ;
  Log::i("world: ",st.cells," cells, ",st.objects," objects, ",st.meshes," meshes, ",st.textures," textures, ",
         st.missingMeshes," missing, ",st.badMeshes," unreadable");
  }

void World::drawShadow(Encoder<CommandBuffer>& enc, const RenderPipeline& pso, const Mat4& lvp,
                       const Float3& center, float radius, const UniformBuffer<SceneUbo>& scene) {
  Push push;
  enc.setPipeline(pso);
  enc.setBinding(2,scene);
  auto one = [&](const Instance& in) {
    const float dx = in.center.x-center.x, dz = in.center.z-center.z;
    if(std::sqrt(dx*dx+dz*dz)-in.radius>radius)
      return;
    Mat4 mvp = in.model*lvp;
    std::memcpy(push.mvp,mvp.m,64);
    std::memcpy(push.model,in.model.m,64);
    for(auto& part:in.mesh->parts) {
      if(part.water || part.blend)
        continue;
      push.model[3]  = part.cutoff;
      push.model[7]  = 1.f;
      push.model[11] = part.uvScale;
      push.model[15] = part.sway ? 2.f+float(part.sway) : 0.f;
      enc.setBinding(0,*part.tex);
      enc.setPushData(push);
      enc.draw(in.mesh->vbo,in.mesh->ibo,part.first,part.count);
      }
    };
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    for(auto& in:c.instances)
      if(in.maxDist<=0)    // grass and small plants: no shadow (too many, too small)
        one(in);
    }
  if(heroVisible && heroMesh) {
    Instance h;
    h.mesh   = heroDraw();
    h.model  = heroModel;
    h.center = heroModel.transformPoint(heroMesh->center);
    h.radius = heroMesh->radius;
    one(h);
    }
  if(Instance wpn; heroWeaponInstance(wpn))
    one(wpn);
  if(Instance sh; heroShieldInstance(sh))
    one(sh);
  for(auto& n:npcs)
    if(n.ch && n.ch->drawFrame>=0) {
      Instance in;
      in.mesh   = n.ch->frames[size_t(n.ch->drawFrame)].get();
      in.model  = n.model;
      in.center = n.model.transformPoint(in.mesh->center);
      in.radius = in.mesh->radius;
      one(in);
      if(n.weapon && (n.weaponInHand() ? n.ch->handSlot : n.ch->backSlot)>=0) {
        Instance w;
        w.mesh = n.weapon; w.model = n.weaponLocal*n.model;
        w.center = w.model.transformPoint(n.weapon->center); w.radius = n.weapon->radius;
        one(w);
        }
      }
  }

void World::draw(Encoder<CommandBuffer>& enc, const RenderPipeline& pso, const RenderPipeline& waterPso,
                 const Mat4& viewProj, const Float3& camPos, float drawDistance,
                 const UniformBuffer<SceneUbo>& scene, const ZBuffer& shadowMap, const ZBuffer* sceneDepth) {
  static const Sampler shadowSampler = Sampler::nearest(ClampMode::ClampToEdge);
  // frustum planes from the combined matrix (row vectors: columns of the matrix)
  float planes[5][4];
  const float* m = viewProj.m;
  auto col = [&](int c, int r){ return m[r*4+c]; };
  for(int i=0; i<4; ++i) {
    planes[0][i] = col(3,i)+col(0,i);
    planes[1][i] = col(3,i)-col(0,i);
    planes[2][i] = col(3,i)+col(1,i);
    planes[3][i] = col(3,i)-col(1,i);
    planes[4][i] = col(2,i);           // reversed depth: far plane is z >= 0
    }
  for(auto& p:planes) {
    float l = std::sqrt(p[0]*p[0]+p[1]*p[1]+p[2]*p[2]);
    for(auto& v:p) v /= l;
    }

  Push push;
  st.drawn = 0;
  bool    waterPass = false;
  uint8_t blendPass = 0;      // 0 solid, 1 alpha blended, 2 added light
  auto drawList = [&](const std::vector<Instance>& list, bool isHorizon) {
  for(auto& in:list) {
    const float dist = (in.center-camPos).length();
    if(dist-in.radius>drawDistance || (in.maxDist>0 && dist>in.maxDist*vegScale))
      continue;
    // the low detail world only where the detailed cells are not loaded
    if(isHorizon && dist<loadRadius)
      continue;
    bool visible = true;
    for(int k=0; k<4 && visible; ++k)
      visible = planes[k][0]*in.center.x+planes[k][1]*in.center.y+planes[k][2]*in.center.z+planes[k][3] > -in.radius;
    if(!visible)
      continue;
    Mat4 model = in.model;
    if(isHorizon)
      model.m[13] -= 600.f;   // the low detail world 6 m lower: it must not poke through the detailed terrain
    Mat4 mvp = model*viewProj;
    std::memcpy(push.mvp,mvp.m,64);
    std::memcpy(push.model,in.model.m,64);
    for(auto& part:in.mesh->parts) {
      if(part.water!=waterPass || (part.blend==3 ? 1 : part.blend)!=blendPass)
        continue;
      push.model[3]  = part.cutoff;
      push.model[15] = part.water ? 1.f : part.blend ? (part.blend==3 ? 7.f : 4.f+float(part.blend)) :
                       (part.tex2!=nullptr ? 2.f : (part.sway ? 2.f+float(part.sway) : 0.f));
      push.model[7] = drawDistance;
      push.model[11] = part.uvScale;
      enc.setBinding(0,*part.tex);
      enc.setBinding(1,part.tex2!=nullptr ? *part.tex2 : *part.tex);
      if(!waterPass) enc.setBinding(4,normalOf(part.tex));   // (the water has no normal map)
      enc.setPushData(push);
      enc.draw(in.mesh->vbo,in.mesh->ibo,part.first,part.count);
      }
    ++st.drawn;
    }
  };
  // one pass per call: the solid world, or (with the depth of the solid world) the water
  for(int pass=(sceneDepth!=nullptr ? 1 : 0); pass<(sceneDepth!=nullptr ? 2 : 1); ++pass) {
    waterPass = pass==1;
    enc.setPipeline(waterPass ? waterPso : pso);
    enc.setBinding(2,scene);
    enc.setBinding(3,shadowMap,shadowSampler);
    if(waterPass)
      enc.setBinding(4,*sceneDepth,shadowSampler);
    for(auto& [k,c]:cells)
      if(c.loaded)
        drawList(c.instances,false);
    drawList(horizon,true);
    if(!waterPass && heroVisible && heroMesh) {
      Instance h;
      h.mesh   = heroDraw();
      h.model  = heroModel;
      h.center = heroModel.transformPoint(heroMesh->center);
      h.radius = heroMesh->radius;
      drawList({h},false);
      if(Instance wpn; heroWeaponInstance(wpn))
        drawList({wpn},false);
      if(Instance sh; heroShieldInstance(sh))
        drawList({sh},false);
      }
    if(!waterPass) {
      std::vector<Instance> people;
      for(auto& n:npcs)
        if(n.ch && n.ch->drawFrame>=0) {
          Instance in;
          in.mesh   = n.ch->frames[size_t(n.ch->drawFrame)].get();
          in.model  = n.model;
          in.center = n.model.transformPoint(in.mesh->center);
          in.radius = in.mesh->radius;
          people.push_back(in);
          if(n.weapon && (n.weaponInHand() ? n.ch->handSlot : n.ch->backSlot)>=0) {
            Instance w;
            w.mesh = n.weapon; w.model = n.weaponLocal*n.model;
            w.center = w.model.transformPoint(n.weapon->center); w.radius = n.weapon->radius;
            people.push_back(w);
            }
          }
      if(!people.empty())
        drawList(people,false);
      // the parts blended by their material (cobwebs, flags; waterfalls, crystals adding light): after the solid
      // world, tested against its depth, not written
      for(uint8_t b=1; b<=2; ++b) {
        const RenderPipeline* bp = b==1 ? blendPso : addPso;
        if(bp==nullptr)
          continue;
        blendPass = b;
        enc.setPipeline(*bp);
        enc.setBinding(2,scene);
        enc.setBinding(3,shadowMap,shadowSampler);
        for(auto& [k,c]:cells)
          if(c.loaded)
            drawList(c.instances,false);
        }
      blendPass = 0;
      }
    }
  if(onLog && !blendLogged && !blendParts.empty() && st.drawn>0) {
    blendLogged = true;
    std::string l;
    for(auto& [m,n]:blendParts) l += " " + std::to_string(m) + ":" + std::to_string(n);
    onLog(std::string("parts of the world by the BlendMode of their material:") + l +
          " (2 blended, 7 adding light: drawn after the solid world" + (blendPso ? "" : ", NO PIPELINE") + ")");
    }
  }
