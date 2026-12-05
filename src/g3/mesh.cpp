#include "mesh.h"
#include "genome.h"

#include <algorithm>
#include <stdexcept>

using namespace g3;

namespace {

// element size of the vertex streams that are known; others are guessed from the next header
uint32_t elemSize(uint32_t type) {
  switch(type) {
    case 0:  return 4;   // indices
    case 1:  return 12;  // position
    case 2:  return 12;
    case 3:  return 12;  // normal
    case 4:  return 4;
    case 5:  return 4;   // colour
    case 6:  return 4;
    case 11: case 12: case 13: case 14: case 15: return 8; // texture coordinates
    case 64: case 65: return 12; // tangents
    case 73: return 8;
    }
  return 0;
  }

bool isStreamHeader(const Stream& s, size_t q) {
  if(q+11>s.size())
    return false;
  uint32_t t = s.peek<uint32_t>(q);
  uint16_t v = s.peek<uint16_t>(q+4);
  uint8_t  b = s.peek<uint8_t>(q+6);
  uint32_t n = s.peek<uint32_t>(q+7);
  return v==1 && b==1 && t<256 && n>0 && n<10'000'000;
  }

uint32_t guessElemSize(const Stream& s, size_t p, uint32_t n) {
  static const uint32_t sizes[] = {4,8,12,16,2,1,24,32,6,20,28,36,48,64};
  for(auto es:sizes)
    if(isStreamHeader(s,p+size_t(n)*es))
      return es;
  return 0;
  }

// submesh header: u16 version (4 or 5), u32 466
size_t findSubMesh(const Stream& s, size_t from) {
  for(size_t q=from; q+6<=s.size(); ++q) {
    uint16_t v = s.peek<uint16_t>(q);
    if((v==4 || v==5) && s.peek<uint32_t>(q+2)==466)
      return q;
    }
  return size_t(-1);
  }

}

Mesh g3::loadMesh(const std::vector<uint8_t>& data) {
  std::vector<std::string> table;
  size_t tableOff = 0;
  Stream s(data);
  if(readStringTable(data,table,tableOff)) {
    s = Stream(data.data(),tableOff,14);
    s.table = &table;
    }

  s.skip(6);                       // u16 1, u8 1, u16 1, u8 1
  if(s.str()!="eCResourceMeshComplex_PS")
    throw std::runtime_error("mesh: not eCResourceMeshComplex_PS");
  s.get<uint16_t>(); s.get<uint8_t>();
  uint16_t verA = s.get<uint16_t>();
  s.get<uint16_t>(); s.get<uint32_t>();
  if(verA==1) {                    // object style header: name, GUID, u32
    s.str();
    s.skip(16+4);
    }
  s.get<uint16_t>();               // 0x1E
  uint32_t props = s.get<uint32_t>();
  for(uint32_t i=0; i<props && s.ok(); ++i) {
    s.str(); s.str(); s.get<uint16_t>();
    uint32_t sz = s.get<uint32_t>();
    s.skip(sz);
    }
  s.skip(2+2+4+4);                 // class version, 0x1E, size, ?
  uint32_t count = s.get<uint32_t>();
  if(!s.ok() || count>256)
    throw std::runtime_error("mesh: bad header");

  Mesh mesh;
  mesh.declared = count;
  bool first = true;
  for(uint32_t i=0; i<count; ++i) {
    if(i>0) {
      size_t q = findSubMesh(s,s.pos());
      if(q==size_t(-1))
        break;
      s.seek(q);
      }
    s.get<uint16_t>(); s.get<uint32_t>();
    float bb[6];
    for(auto& f:bb)
      f = s.get<float>();
    s.get<uint32_t>();
    SubMesh sm;
    sm.material = s.str();

    std::vector<float>    pos, nrm, uv;
    std::vector<uint8_t>  color, blend;
    std::vector<uint32_t> idx;
    uint32_t streams = s.get<uint32_t>();
    for(uint32_t k=0; k<streams && s.ok(); ++k) {
      uint32_t type = s.get<uint32_t>();
      s.get<uint16_t>(); s.get<uint8_t>();
      uint32_t n  = s.get<uint32_t>();
      uint32_t es = elemSize(type);
      if(es==0)
        es = guessElemSize(s,s.pos(),n);
      if(es==0)
        throw std::runtime_error("mesh: unknown stream type " + std::to_string(type));
      const size_t bytes = size_t(n)*es;
      if(s.pos()+bytes>s.size())
        throw std::runtime_error("mesh: stream out of file");
      const uint8_t* src = data.data()+s.pos();
      if(type==1)  { pos.resize(size_t(n)*3); std::memcpy(pos.data(),src,bytes); }
      if(type==3)  { nrm.resize(size_t(n)*3); std::memcpy(nrm.data(),src,bytes); }
      if(type==12) { uv .resize(size_t(n)*2); std::memcpy(uv .data(),src,bytes); }
      if(type==0)  { idx.resize(n);           std::memcpy(idx.data(),src,bytes); }
      if(type==5 && es==4) { color.assign(src,src+bytes); }
      if(type==4 && es==4) { blend.assign(src,src+bytes); }
      s.skip(bytes);
      }
    if(!s.ok())
      throw std::runtime_error("mesh: truncated submesh");
    if(pos.empty() || idx.empty())
      continue;

    const size_t nv = pos.size()/3;
    sm.vertices.resize(nv);
    for(size_t v=0; v<nv; ++v) {
      auto& o = sm.vertices[v];
      std::memcpy(o.pos,&pos[v*3],12);
      if(nrm.size()==nv*3) std::memcpy(o.nrm,&nrm[v*3],12); else { o.nrm[0]=0; o.nrm[1]=1; o.nrm[2]=0; }
      if(uv.size()==nv*2)  std::memcpy(o.uv, &uv [v*2],8);  else { o.uv[0]=0;  o.uv[1]=0; }
      o.ao    = color.size()==nv*4 ? float(color[v*4+3])/255.f : 1.f;
      o.blend = blend.size()==nv*4 ? float(blend[v*4+3])/255.f : 0.f;
      }
    idx.resize(idx.size()/3*3);
    for(auto& id:idx)
      if(id>=nv)
        throw std::runtime_error("mesh: index out of range");
    sm.indices = std::move(idx);

    // the box from the vertices themselves: the one written in the file did not always hold them (the landscape of
    // Varant: whole pieces of the ground were culled away, the sky seen through, as the camera turned)
    float lo[3] = { 1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f,-1e30f,-1e30f};
    for(auto& v:sm.vertices)
      for(int a=0; a<3; ++a) { lo[a] = std::min(lo[a],v.pos[a]); hi[a] = std::max(hi[a],v.pos[a]); }
    for(int a=0; a<3; ++a)
      mesh.fileBoxOff = std::max({mesh.fileBoxOff,bb[a]-lo[a],hi[a]-bb[a+3]});
    for(int a=0; a<3; ++a) {
      mesh.bboxMin[a] = first ? lo[a] : std::min(mesh.bboxMin[a],lo[a]);
      mesh.bboxMax[a] = first ? hi[a] : std::max(mesh.bboxMax[a],hi[a]);
      }
    first = false;
    mesh.subMeshes.push_back(std::move(sm));
    }
  mesh.lost = mesh.declared-std::min<uint32_t>(mesh.declared,uint32_t(mesh.subMeshes.size()));
  return mesh;
  }
