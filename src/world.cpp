#include "world.h"

#include <Tempest/Log>
#include <Tempest/MemReader>
#include <Tempest/Pixmap>

#include <algorithm>
#include <cstdio>
#include <regex>

#include "g3/assets.h"

using namespace Tempest;

namespace {

struct Push {
  float mvp[16];
  float model[16];   // unused cells of the game matrix: [3] = alpha cutoff, [7] = fog distance, [11] = uv scale
  };
static_assert(sizeof(Push)==128, "push constants must fit the 128 bytes every Vulkan device has");

}

World::World(Device& device, const g3::Vfs& vfs) : device(device), vfs(vfs) {
  Pixmap pm(1,1,TextureFormat::RGBA8);
  auto* px = reinterpret_cast<uint8_t*>(pm.data());
  px[0] = px[1] = px[2] = 200; px[3] = 255;
  white = device.texture(pm,false);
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
    if(!data.empty() && g3::loadImage(data,img)) {
      MemReader rd(img.dds.data(),img.dds.size());
      Pixmap    pm(rd);
      tex = std::make_unique<Texture2d>(device.texture(pm));
      if(img.cutout)
        cutoutTextures.insert(key);
      ++st.textures;
      }
    }
  catch(const std::exception& e) {
    Log::e("texture ",name,": ",e.what());
    }
  auto* ret = tex ? tex.get() : &white;
  textures[key] = std::move(tex);
  return ret;
  }

const World::GpuMesh* World::mesh(const std::string& name) {
  auto key = g3::lowerName(name);
  if(auto it = meshes.find(key); it!=meshes.end())
    return it->second.get();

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
    } else {
    try {
      g3::Mesh m = g3::loadMesh(data);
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
          mt = materials.emplace(mk,MaterialRef{info.diffuse,info.alphaCutoff,info.uvScale}).first;
          }
        part.tex     = texture(mt->second.texture);
        part.cutoff  = mt->second.cutoff;
        part.uvScale = mt->second.uvScale;
        if(part.cutoff<=0 && cutoutTextures.count(g3::lowerName(mt->second.texture)))
          part.cutoff = 0.5f;
        gm->parts.push_back(part);
        }
      if(vbo.empty() || ibo.empty()) {
        gm.reset();
        } else {
        Float3 mn{m.bboxMin[0],m.bboxMin[1],m.bboxMin[2]}, mx{m.bboxMax[0],m.bboxMax[1],m.bboxMax[2]};
        gm->center = (mn+mx)*0.5f;
        gm->radius = (mx-mn).length()*0.5f;
        gm->vbo    = device.vbo(vbo);
        gm->ibo    = device.ibo(ibo);
        ++st.meshes;
        }
      }
    catch(const std::exception& e) {
      ++st.badMeshes;
      Log::e("mesh ",name,": ",e.what());
      gm.reset();
      }
    }
  auto* ret = gm.get();
  meshes[key] = std::move(gm);
  return ret;
  }

void World::loadSector(const std::string& file, const Float3& center, float minDist, float maxDist) {
  auto data = vfs.read(file);
  if(data.empty())
    return;
  auto objs = g3::loadSectorObjects(data);
  if(onLog)
    onLog("sector " + file + ": " + std::to_string(objs.size()) + " objects");
  ++st.sectors;
  for(auto& o:objs) {
    // the pivot of big pieces (terrain cells) can be far from their geometry (often at 0,0,0):
    // the test is on the bounding sphere
    const GpuMesh* gm = mesh(o.mesh);
    if(gm==nullptr)
      continue;
    Instance in;
    in.mesh   = gm;
    in.model  = Mat4::fromRaw(o.m);
    in.center = in.model.transformPoint(gm->center);
    in.radius = gm->radius*in.model.maxScale();
    const float dx = in.center.x-center.x, dz = in.center.z-center.z;
    const float d  = std::sqrt(dx*dx+dz*dz);
    if(d<minDist || d-in.radius>maxDist)
      continue;
    instances.push_back(in);
    ++st.objects;
    }
  }

size_t World::loadAround(const Float3& center, float radius) {
  // static cells of the world: G3_World_01_x{X}y0z{Z}_CStat.node, 10000 x 10000 units, named by their centre
  static const std::regex cell(R"(g3_world_01_x(-?\d+)y-?\d+z(-?\d+)_cstat\.node)");
  for(auto& f:vfs.find("_cstat.node")) {
    std::smatch m;
    if(!std::regex_match(f,m,cell))
      continue;
    const float x = std::stof(m[1].str()), z = std::stof(m[2].str());
    if(std::fabs(x-center.x)>radius+5000 || std::fabs(z-center.z)>radius+5000)
      continue;
    loadSector(f,center,0,radius);
    }
  // sectors of locations (dynamic objects, items) in the same area
  for(auto& f:vfs.find("_shyb.node"))
    if(f.find("dynamic_objects")!=std::string::npos || f.find("items")!=std::string::npos)
      loadSector(f,center,0,radius);
  // low detail world for the horizon, only beyond the loaded area
  loadSector("g3_world_lowpoly_landscape_01_spg.node",center,radius*0.9f,1e9f);
  Log::i("world: ",st.sectors," sectors, ",st.objects," objects, ",st.meshes," meshes, ",st.textures," textures, ",
         st.missingMeshes," missing, ",st.badMeshes," unreadable");
  return st.objects;
  }

void World::draw(Encoder<CommandBuffer>& enc, const RenderPipeline& pso, const Mat4& viewProj, const Float3& camPos, float drawDistance) {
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

  enc.setPipeline(pso);
  Push push;
  st.drawn = 0;
  for(auto& in:instances) {
    if((in.center-camPos).length()-in.radius>drawDistance)
      continue;
    bool visible = true;
    for(int k=0; k<4 && visible; ++k)
      visible = planes[k][0]*in.center.x+planes[k][1]*in.center.y+planes[k][2]*in.center.z+planes[k][3] > -in.radius;
    if(!visible)
      continue;
    Mat4 mvp = in.model*viewProj;
    std::memcpy(push.mvp,mvp.m,64);
    std::memcpy(push.model,in.model.m,64);
    for(auto& part:in.mesh->parts) {
      push.model[3] = part.cutoff;
      push.model[7] = drawDistance;
      push.model[11] = part.uvScale;
      enc.setBinding(0,*part.tex);
      enc.setPushData(push);
      enc.draw(in.mesh->vbo,in.mesh->ibo,part.first,part.count);
      }
    ++st.drawn;
    }
  }
