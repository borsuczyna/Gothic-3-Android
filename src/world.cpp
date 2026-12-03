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
  float model[16];   // unused cells of the game matrix: [3] = alpha cutoff, [7] = fog distance, [11] = uv scale,
                     // [15] = 1 for water (the shader uses only the 3x3 part for normals)
  };
static_assert(sizeof(Push)==128, "push constants must fit the 128 bytes every Vulkan device has");

}

World::World(Device& device, const g3::Vfs& vfs) : device(device), vfs(vfs) {
  Pixmap pm(1,1,TextureFormat::RGBA8);
  auto* px = reinterpret_cast<uint8_t*>(pm.data());
  px[0] = px[1] = px[2] = 128; px[3] = 255;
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
          // water: the shaders of water are not decoded, the name tells it (lakes, rivers, waterfalls)
          const bool water = mk.find("water")!=std::string::npos || mk.find("ocean")!=std::string::npos ||
                             mk.find("river")!=std::string::npos && mk.find("riverstone")==std::string::npos;
          mt = materials.emplace(mk,MaterialRef{info.diffuse,info.alphaCutoff,info.uvScale,water}).first;
          if(onLog && !water && (md.empty() || info.diffuse.empty() || !vfs.exists(g3::lowerName(info.diffuse)+".ximg")))
            onLog("no texture: material " + mk + (md.empty() ? " (missing)" : " -> '" + info.diffuse + "'"));
          }
        part.tex     = texture(mt->second.texture);
        part.cutoff  = mt->second.cutoff;
        part.uvScale = mt->second.uvScale;
        part.water   = mt->second.water;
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

int World::cellCentre(float v) {
  return int(std::floor(v/10000.f))*10000+5000;
  }

void World::addObject(Cell& cell, const std::string& name, const float* m) {
  const GpuMesh* gm = mesh(name);
  if(gm==nullptr)
    return;
  Instance in;
  in.mesh   = gm;
  in.model  = Mat4::fromRaw(m);
  in.center = in.model.transformPoint(gm->center);
  in.radius = gm->radius*in.model.maxScale();
  cell.instances.push_back(in);
  ++st.objects;
  }

void World::init() {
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
  for(auto& f:vfs.find("_shyb.node")) {
    if(f.find("dynamic_objects")==std::string::npos && f.find("items")==std::string::npos)
      continue;
    auto data = vfs.read(f);
    for(auto& o:g3::loadSectorObjects(data)) {
      const int x = cellCentre(o.m[12]), z = cellCentre(o.m[14]);
      auto& c = cells[cellKey(x,z)];
      c.x = x; c.z = z;
      c.locations.push_back(std::move(o));
      ++locObjects;
      }
    ++st.sectors;
    }
  // the low detail world
  auto data = vfs.read("g3_world_lowpoly_landscape_01_spg.node");
  Cell tmp;
  for(auto& o:g3::loadSectorObjects(data))
    addObject(tmp,o.mesh,o.m);
  horizon = std::move(tmp.instances);
  if(onLog)
    onLog("world: " + std::to_string(cells.size()) + " cells, " + std::to_string(locObjects) + " objects of locations, " +
          std::to_string(horizon.size()) + " pieces of the horizon");
  }

void World::loadCell(int64_t key, Cell& c) {
  (void)key;
  c.loaded = true;
  if(!c.file.empty()) {
    auto data = vfs.read(c.file);
    for(auto& o:g3::loadSectorObjects(data))
      addObject(c,o.mesh,o.m);
    }
  for(auto& o:c.locations)
    addObject(c,o.mesh,o.m);
  ++st.cells;
  if(onLog)
    onLog("cell " + std::to_string(c.x) + "," + std::to_string(c.z) + ": " + std::to_string(c.instances.size()) + " objects");
  }

bool World::update(const Float3& cam) {
  // free the cells that are far away (meshes and textures stay cached)
  for(auto& [k,c]:cells) {
    if(!c.loaded)
      continue;
    const float dx = float(c.x)-cam.x, dz = float(c.z)-cam.z;
    if(std::sqrt(dx*dx+dz*dz)>loadRadius+20000.f) {
      st.objects -= c.instances.size();
      c.instances.clear();
      c.instances.shrink_to_fit();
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

void World::loadAll(const Float3& cam) {
  while(update(cam))
    ;
  Log::i("world: ",st.cells," cells, ",st.objects," objects, ",st.meshes," meshes, ",st.textures," textures, ",
         st.missingMeshes," missing, ",st.badMeshes," unreadable");
  }

void World::draw(Encoder<CommandBuffer>& enc, const RenderPipeline& pso, const RenderPipeline& waterPso,
                 const Mat4& viewProj, const Float3& camPos, float drawDistance) {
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
  bool waterPass = false;
  auto drawList = [&](const std::vector<Instance>& list, bool isHorizon) {
  for(auto& in:list) {
    const float dist = (in.center-camPos).length();
    if(dist-in.radius>drawDistance)
      continue;
    // the low detail world only where the detailed cells are not loaded
    if(isHorizon && dist<loadRadius)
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
      if(part.water!=waterPass)
        continue;
      push.model[3]  = part.cutoff;
      push.model[15] = part.water ? 1.f : 0.f;
      push.model[7] = drawDistance;
      push.model[11] = part.uvScale;
      enc.setBinding(0,*part.tex);
      enc.setPushData(push);
      enc.draw(in.mesh->vbo,in.mesh->ibo,part.first,part.count);
      }
    ++st.drawn;
    }
  };
  for(int pass=0; pass<2; ++pass) {
    waterPass = pass==1;
    enc.setPipeline(waterPass ? waterPso : pso);
    for(auto& [k,c]:cells)
      if(c.loaded)
        drawList(c.instances,false);
    drawList(horizon,true);
    }
  }
