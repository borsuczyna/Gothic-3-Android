#include "genome.h"

using namespace g3;

std::string Stream::str() {
  if(table!=nullptr) {
    uint16_t id = get<uint16_t>();
    if(id<table->size())
      return (*table)[id];
    bad = true;
    return {};
    }
  uint16_t len = get<uint16_t>();
  if(p+len>n) { bad = true; p = n; return {}; }
  std::string s(reinterpret_cast<const char*>(d+p),len);
  p += len;
  return s;
  }

bool g3::readStringTable(const std::vector<uint8_t>& d, std::vector<std::string>& out, size_t& tableOffset) {
  out.clear();
  if(d.size()>=17 && std::memcmp(d.data(),"GENOMETP",8)==0) {
    // a template written without the GENOMFLE wrapper (It_Perk_*, some effects): "GENOMETP", u16 0x3E, u16 1, u8 1,
    // u32 count, count x (u16 length, chars) - its own table, which the property blocks after it index like the
    // GENOMFLE one (inside a GENOMFLE template the same header holds 0, 1, 2 ... into the table of the file)
    Stream s(d,13);
    const uint32_t cnt = s.get<uint32_t>();
    if(cnt>100000)
      return false;
    out.reserve(cnt);
    for(uint32_t i=0; i<cnt && s.ok(); ++i) {
      const uint16_t n = s.get<uint16_t>();
      if(s.pos()+n>d.size()) return false;
      out.emplace_back(reinterpret_cast<const char*>(d.data()+s.pos()),n);
      s.skip(n);
      }
    tableOffset = d.size();
    return s.ok();
    }
  if(d.size()<14 || std::memcmp(d.data(),"GENOMFLE",8)!=0)
    return false;
  Stream s(d,10);
  uint32_t off = s.get<uint32_t>();
  if(off+9>d.size())
    return false;
  s.seek(off);
  if(s.get<uint32_t>()!=0xDEADBEEF)
    return false;
  s.get<uint8_t>();
  uint32_t cnt = s.get<uint32_t>();
  out.reserve(cnt);
  for(uint32_t i=0; i<cnt && s.ok(); ++i)
    out.push_back(s.str());
  tableOffset = off;
  return s.ok();
  }

size_t g3::scanPropertyBlocks(const std::vector<uint8_t>& d, const std::vector<std::string>& S, size_t from, size_t to,
                              const std::function<void(size_t, const std::vector<Property>&)>& fn) {
  size_t blocks = 0;
  std::vector<Property> props;
  size_t p = from;
  Stream s(d.data(),to);
  while(p+6<to) {
    if(s.peek<uint16_t>(p)!=0x1E) { ++p; continue; }
    uint32_t cnt = s.peek<uint32_t>(p+2);
    if(cnt==0 || cnt>=500)        { ++p; continue; }
    props.clear();
    size_t q  = p+6;
    bool   ok = true;
    for(uint32_t i=0; i<cnt; ++i) {
      if(q+10>to) { ok = false; break; }
      uint16_t nm = s.peek<uint16_t>(q), tp = s.peek<uint16_t>(q+2), ver = s.peek<uint16_t>(q+4);
      uint32_t sz = s.peek<uint32_t>(q+6);
      if(nm>=S.size() || tp>=S.size() || ver!=0x1E || q+10+sz>to) { ok = false; break; }
      props.push_back(Property{S[nm],S[tp],d.data()+q+10,sz});
      q += 10+sz;
      }
    if(!ok) { ++p; continue; }
    fn(p,props);
    ++blocks;
    p = q;
    }
  return blocks;
  }
