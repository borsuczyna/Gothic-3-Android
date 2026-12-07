#include "g3/assets.h"
#include "g3/actor.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
template<class T> void append(std::vector<uint8_t>& out, T value) {
  const auto* p = reinterpret_cast<const uint8_t*>(&value);
  out.insert(out.end(),p,p+sizeof(value));
  }

std::vector<uint8_t> material(const std::vector<std::string>& images, bool indexed) {
  std::vector<uint8_t> data;
  if(!indexed) {
    for(const auto& image:images) {
      data.insert(data.end(),image.begin(),image.end());
      data.push_back(0);
      }
    return data;
    }
  data.resize(14);
  std::memcpy(data.data(),"GENOMFLE",8);
  append(data,uint16_t(0x1e));
  append(data,uint32_t(images.size()));
  for(size_t i=0;i<images.size();++i) {
    append(data,uint16_t(0));
    append(data,uint16_t(1));
    append(data,uint16_t(0x1e));
    append(data,uint32_t(2));
    append(data,uint16_t(i+2));
    }
  const uint32_t offset = uint32_t(data.size());
  std::memcpy(data.data()+10,&offset,sizeof(offset));
  append(data,uint32_t(0xdeadbeef));
  append(data,uint8_t(1));
  append(data,uint32_t(images.size()+2));
  for(const auto& s:std::vector<std::string>{"ImageFilePath","bCString"}) {
    append(data,uint16_t(s.size()));
    data.insert(data.end(),s.begin(),s.end());
    }
  for(const auto& s:images) {
    append(data,uint16_t(s.size()));
    data.insert(data.end(),s.begin(),s.end());
    }
  return data;
  }
}

int main() {
  g3::ActorMesh mesh;
  mesh.material = "G3_Head_Hero_Special_Diego_01_B";
  mesh.texture = "G3_Human_Diego_Hair_Diffuse_01";
  if(g3::isActorEyeMesh(mesh)) {
    std::fprintf(stderr,"hair was classified as eyes\n");
    return 1;
    }
  mesh.material = "G3_Animation_Head_Eyes_01";
  mesh.texture = "G3_Animation_Head_Eyes_01_S1";
  if(!g3::isActorEyeMesh(mesh)) {
    std::fprintf(stderr,"dedicated eye mesh was not classified as eyes\n");
    return 1;
    }
  mesh.material = "G3_Head_Hero_Hero_01_B";
  mesh.texture = "G3_Human_Hero_Face_Diffuse_01";
  if(!g3::isActorEyeMesh(mesh)) {
    std::fprintf(stderr,"hero eye material was not classified as eyes\n");
    return 1;
    }
  for(bool indexed:{false,true}) {
    const auto one = g3::loadMaterial(material({"Head_Main_S1.tga","Head_Fat_Normal_S1.tga"},indexed));
    if(one.diffuse!="Head_Main_S1" || one.normal!="Head_Fat_Normal_S1" || one.normalAmbiguous) {
      std::fprintf(stderr,"material normal map was not read\n");
      return 1;
      }
    const auto duplicate = g3::loadMaterial(material({"Head_Normal_S1.tga","head_normal_s1.TGA"},indexed));
    if(duplicate.normal!="head_normal_s1" || duplicate.normalAmbiguous) {
      std::fprintf(stderr,"duplicate normal references were treated as different maps\n");
      return 1;
      }
    const auto ambiguous = g3::loadMaterial(material({"Head_Normal_S1.tga","Head_Normal_S2.tga"},indexed));
    if(!ambiguous.normal.empty() || !ambiguous.normalAmbiguous) {
      std::fprintf(stderr,"ambiguous normal references were not detected\n");
      return 1;
      }
    const auto absent = g3::loadMaterial(material({"Head_Main_S1.tga"},indexed));
    if(!absent.normal.empty() || absent.normalAmbiguous) {
      std::fprintf(stderr,"material without normal map was misidentified\n");
      return 1;
      }
    }
  return 0;
  }
