#include "actor.h"

#include <algorithm>
#include <cstring>

// Layout: docs/formats.md, "Aktorzy .xact". After the GENOMFLE header an "FXA " block: u8 major, u8 minor,
// then chunks (u32 id, u32 size, u32 version, data).
//   chunk 3 (mesh): u32 node, u32 original vertices, u32 vertices, u32 indices, u32 submeshes, u32 uv layers,
//     16 bytes per submesh (..., u32 indices, u32 vertices), then the vertices, 36 bytes each:
//     u32 original vertex, float3 position, float3 normal, float2 uv; then u32 indices (triangle list)
//   chunk 7 (material): the name of the diffuse texture at its end

namespace {

template<class T> bool get(const std::vector<uint8_t>& d, size_t p, T& v) {
  if(p+sizeof(T)>d.size()) return false;
  std::memcpy(&v,d.data()+p,sizeof(T));
  return true;
  }

std::string lastName(const uint8_t* b, size_t n) {
  // the longest printable run at the end of the chunk
  size_t e = n;
  while(e>0 && (b[e-1]<32 || b[e-1]>=127)) --e;
  size_t s = e;
  while(s>0 && b[s-1]>=32 && b[s-1]<127) --s;
  return std::string(reinterpret_cast<const char*>(b+s),e-s);
  }

}

std::vector<g3::ActorMesh> g3::loadActor(const std::vector<uint8_t>& d) {
  std::vector<ActorMesh> out;
  std::vector<std::string> materials;
  const char tag[] = "FXA ";
  auto it = std::search(d.begin(),d.end(),tag,tag+4);
  if(it==d.end())
    return out;
  size_t p = size_t(it-d.begin())+6;
  struct Pending { size_t pos, size; };
  std::vector<Pending> meshes;
  while(p+12<=d.size()) {
    uint32_t id=0, size=0, ver=0;
    get(d,p,id); get(d,p+4,size); get(d,p+8,ver);
    if(id>100 || size>d.size()-p-12)
      break;
    const size_t b = p+12;
    if(id==7)
      materials.push_back(lastName(d.data()+b,size));
    if(id==3)
      meshes.push_back({b,size});
    p = b+size;
    }
  for(auto& m:meshes) {
    uint32_t h[6] = {};
    for(int i=0; i<6; ++i)
      get(d,m.pos+size_t(i)*4,h[i]);
    const uint32_t nv = h[2], ni = h[3], subs = h[4];
    const size_t   vb = m.pos+24+size_t(subs)*16;
    const size_t   ib = vb+size_t(nv)*36;
    if(nv==0 || ni==0 || ib+size_t(ni)*4>m.pos+m.size)
      continue;
    ActorMesh am;
    am.vertices.resize(nv);
    for(uint32_t i=0; i<nv; ++i) {
      float f[8];
      std::memcpy(f,d.data()+vb+size_t(i)*36+4,32);
      Vertex& v = am.vertices[i];
      v = Vertex{};
      v.pos[0]=f[0]; v.pos[1]=f[1]; v.pos[2]=f[2];
      v.nrm[0]=f[3]; v.nrm[1]=f[4]; v.nrm[2]=f[5];
      v.uv[0]=f[6];  v.uv[1]=f[7];
      v.ao = 1;
      }
    am.indices.resize(ni);
    std::memcpy(am.indices.data(),d.data()+ib,size_t(ni)*4);
    for(auto& i:am.indices)
      if(i>=nv) i = 0;
    am.texture = materials.empty() ? std::string() : materials.front();
    out.push_back(std::move(am));
    }
  return out;
  }
