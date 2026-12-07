#include "actor.h"

#include <algorithm>
#include <cctype>
#include <cstring>

// Layout: docs/formats.md, "Aktorzy .xact". After the GENOMFLE header an "FXA " block: u8 major, u8 minor,
// then chunks (u32 id, u32 size, u32 version, data).
//   chunk 3 (mesh): u32 node, u32 original vertices, u32 vertices, u32 indices, u32 submeshes, u32 uv layers,
//     4 bytes, then per submesh: u8 material, u8, u16, u32 indices, u32 vertices, the vertices (28 + 8 per uv layer:
//     u32 original vertex, float3 position, float3 normal, float2 uv per layer), then its u32 indices (local)
//   chunk 6 (material): its name at the end; a following chunk 7 names its diffuse picture

namespace {

// chunk 16 (the info of the file: 8 bytes, then the exporter, the source file and the date, each a u32 length and
// its text) sometimes declares a size shorter than its texts (G3_Head_Hero_Diego_01: 128 for 152 bytes)
inline size_t infoChunkEnd(const std::vector<uint8_t>& d, size_t b, size_t declared) {
  size_t q = b+8;
  for(int i=0; i<3; ++i) {
    uint32_t n = 0;
    if(q+4>d.size()) return b+declared;
    std::memcpy(&n,d.data()+q,4);
    if(n>4096 || q+4+n>d.size()) return b+declared;
    q += 4+n;
    }
  return std::max(q,b+declared);
  }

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

bool g3::isActorEyeMesh(const ActorMesh& mesh) {
  std::string material = mesh.material, texture = mesh.texture;
  for(auto& c:material) c = char(std::tolower(static_cast<unsigned char>(c)));
  for(auto& c:texture)  c = char(std::tolower(static_cast<unsigned char>(c)));
  for(const char* part:{"hair","beard","eyelash"})
    if(material.find(part)!=std::string::npos || texture.find(part)!=std::string::npos)
      return false;
  return material.ends_with("_b") || material.find("_eyes")!=std::string::npos;
  }

std::vector<g3::ActorMesh> g3::loadActor(const std::vector<uint8_t>& d) {
  std::vector<ActorMesh> out;
  struct Material { std::string name, texture; };
  std::vector<Material> materials;     // chunk 6 opens a material, a following chunk 7 names its picture
  const char tag[] = "FXA ";
  auto it = std::search(d.begin(),d.end(),tag,tag+4);
  if(it==d.end())
    return out;
  size_t p = size_t(it-d.begin())+6;
  struct Pending { size_t pos, size; };
  std::vector<Pending> meshes;
  std::vector<Pending> skins;
  while(p+12<=d.size()) {
    uint32_t id=0, size=0, ver=0;
    get(d,p,id); get(d,p+4,size); get(d,p+8,ver);
    if(id>100 || size>d.size()-p-12)
      break;
    const size_t b = p+12;
    if(id==6) {
      std::string n = lastName(d.data()+b,size);
      while(!n.empty() && n.back()=='|')
        n.pop_back();
      materials.push_back({n,""});
      }
    if(id==7) {
      if(materials.empty())
        materials.push_back({});
      // several pictures per material (diffuse, normal, specular): the diffuse one, else the first
      auto n = lastName(d.data()+b,size);
      auto low = n;
      for(auto& c:low) c = char(std::tolower(static_cast<unsigned char>(c)));
      auto& t = materials.back().texture;
      if(t.empty() || (low.find("diffuse")!=std::string::npos && t.find("iffuse")==std::string::npos))
        t = n;
      }
    if(id==3)
      meshes.push_back({b,size});
    if(id==4)
      skins.push_back({b,size});
    p = id==16 ? infoChunkEnd(d,b,size) : b+size;
    }
  for(size_t mi=0; mi<meshes.size(); ++mi) {
    auto& m = meshes[mi];
    uint32_t h[6] = {};
    for(int i=0; i<6; ++i)
      get(d,m.pos+size_t(i)*4,h[i]);
    // chunk 4: u32 node, then per original vertex u8 count and count x (u16 bone, u16, f32 weight)
    std::vector<Influence> orig;
    if(mi<skins.size()) {
      size_t q = skins[mi].pos+4;
      const size_t e = skins[mi].pos+skins[mi].size;
      orig.resize(h[1]);
      for(uint32_t v=0; v<h[1] && q<e; ++v) {
        const uint8_t n = d[q++];
        Influence in;
        in.weight[0] = 0;
        float sum = 0;
        for(uint8_t k=0; k<n && q+8<=e; ++k, q+=8) {
          uint16_t bone = 0; float w = 0;
          get(d,q,bone); get(d,q+4,w);
          // the four strongest
          int slot = -1;
          for(int s2=0; s2<Influence::kMax; ++s2)
            if(slot<0 || in.weight[s2]<in.weight[slot]) slot = s2;
          if(w>in.weight[slot]) { in.bone[slot] = bone; in.weight[slot] = w; }
          }
        for(int s2=0; s2<Influence::kMax; ++s2) sum += in.weight[s2];
        if(sum>1e-6f)
          for(int s2=0; s2<Influence::kMax; ++s2) in.weight[s2] /= sum;
        else
          in = Influence{};
        orig[v] = in;
        }
      }
    const uint32_t subs = h[4];
    // a vertex: u32 original vertex, position, normal, then a float2 per uv layer (36 bytes with one layer)
    const size_t stride = 28 + 8*size_t(std::max<uint32_t>(1,std::min<uint32_t>(h[5],4)));
    const size_t   end  = m.pos+m.size;
    size_t q = m.pos+24+4;                       // 4 bytes of the layer, then the submeshes one after another
    for(uint32_t s=0; s<subs; ++s) {
      uint32_t ni=0, nv=0;
      if(!get(d,q+4,ni) || !get(d,q+8,nv))
        break;
      const uint8_t mat = d[q];
      const size_t vb = q+12;
      const size_t ib = vb+size_t(nv)*stride;
      if(nv==0 || ni==0 || ib+size_t(ni)*4>end)
        break;
      ActorMesh am;
      am.vertices.resize(nv);
      if(!orig.empty())
        am.influences.resize(nv);
      for(uint32_t i=0; i<nv; ++i) {
        uint32_t ov = 0;
        get(d,vb+size_t(i)*stride,ov);
        if(!orig.empty() && ov<orig.size())
          am.influences[i] = orig[ov];
        float f[8];
        std::memcpy(f,d.data()+vb+size_t(i)*stride+4,32);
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
      if(mat<materials.size()) {
        am.material = materials[mat].name;
        am.texture  = materials[mat].texture.empty() ? materials[mat].name : materials[mat].texture;
        }
      else if(!materials.empty()) {
        am.material = materials.back().name;
        am.texture  = materials.back().texture;
        }
      out.push_back(std::move(am));
      q = ib+size_t(ni)*4;
      }
    }
  return out;
  }
