#include "g3/assets.h"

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
