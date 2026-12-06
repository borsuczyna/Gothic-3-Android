#include "infos.h"

#include "genome.h"

#include <cstring>

namespace {

struct Reader {
  const std::vector<uint8_t>&     d;
  const std::vector<std::string>& S;
  size_t                          end;

  template<class T> T at(size_t p) const {
    T v{};
    if(p+sizeof(T)<=end) std::memcpy(&v,d.data()+p,sizeof(T));
    return v;
    }
  std::string str(size_t p) const {
    const uint16_t i = at<uint16_t>(p);
    return i<S.size() ? S[i] : std::string();
    }
  // a property block at p: name -> (type, data, size); q: the end of the block
  bool block(size_t p, std::vector<g3::Property>& out, size_t& q) const {
    out.clear();
    if(at<uint16_t>(p)!=0x1E) return false;
    const uint32_t cnt = at<uint32_t>(p+2);
    if(cnt>=500) return false;
    q = p+6;
    for(uint32_t i=0; i<cnt; ++i) {
      const uint16_t nm = at<uint16_t>(q), tp = at<uint16_t>(q+2);
      const uint32_t sz = at<uint32_t>(q+6);
      if(nm>=S.size() || tp>=S.size() || q+10+sz>end) return false;
      out.push_back(g3::Property{S[nm],S[tp],d.data()+q+10,sz});
      q += 10+sz;
      }
    return true;
    }
  size_t off(const g3::Property& p) const { return size_t(p.data-d.data()); }
  // bTObjArray<bCString>: u8 version, u32 count, count x u16 string index
  std::vector<std::string> strings(const g3::Property& p) const {
    std::vector<std::string> v;
    const size_t o = off(p);
    const uint32_t n = p.size>=5 ? at<uint32_t>(o+1) : 0;
    for(uint32_t i=0; i<n && 5+2*i+2<=p.size; ++i) v.push_back(str(o+5+2*i));
    return v;
    }
  std::vector<uint32_t> values(const g3::Property& p) const {
    std::vector<uint32_t> v;
    const size_t o = off(p);
    const uint32_t n = p.size>=5 ? at<uint32_t>(o+1) : 0;
    for(uint32_t i=0; i<n && 5+4*i+4<=p.size; ++i) v.push_back(at<uint32_t>(o+5+4*i));
    return v;
    }
  // InfoScript: u16 version, u32 size, a block with InfoScriptLines: u8 version, u32 count, then per line
  // 3 bytes (a present pointer), u16 version, u32 size, a block (Command, Description, Entity1, Entity2, ID1, ID2, Text)
  std::vector<g3::InfoLine> lines(const g3::Property& p) const {
    std::vector<g3::InfoLine> out;
    std::vector<g3::Property> b, lp;
    size_t q = 0;
    if(!block(off(p)+6,b,q)) return out;
    for(auto& e:b) {
      if(e.name!="InfoScriptLines") continue;
      const size_t o = off(e);
      const uint32_t n = at<uint32_t>(o+1);
      size_t r = o+5;
      for(uint32_t i=0; i<n && r<o+e.size; ++i) {
        r += 3;
        const uint32_t sz = at<uint32_t>(r+2);
        size_t qq = 0;
        if(!block(r+6,lp,qq)) break;
        g3::InfoLine l;
        for(auto& x:lp) {
          if(x.size!=2) continue;
          const std::string v = str(off(x));
          if(x.name=="Command")      l.command = v;
          else if(x.name=="Entity1") l.entity1 = v;
          else if(x.name=="Entity2") l.entity2 = v;
          else if(x.name=="ID1")     l.id1 = v;
          else if(x.name=="ID2")     l.id2 = v;
          else if(x.name=="Text")    l.text = v;
          }
        out.push_back(std::move(l));
        r += 6+sz;
        }
      }
    return out;
    }
  };

}

std::vector<g3::Info> g3::loadInfos(const std::vector<uint8_t>& d) {
  std::vector<Info> out;
  std::vector<std::string> S;
  size_t end = 0;
  if(!readStringTable(d,S,end))
    return out;
  Reader rd{d,S,end};
  scanPropertyBlocks(d,S,14,end,[&](size_t, const std::vector<Property>& props){
    Info in;
    bool script = false;
    for(auto& p:props) {
      const size_t o = rd.off(p);
      if(p.name=="InfoScript")                 { in.lines = rd.lines(p); script = true; }
      else if(p.name=="Name" && p.size==2)     in.name   = rd.str(o);
      else if(p.name=="Owner" && p.size==2)    in.owner  = rd.str(o);
      else if(p.name=="Parent" && p.size==2)   in.parent = rd.str(o);
      else if(p.name=="Quest" && p.size==2)    in.quest  = rd.str(o);
      else if(p.name=="SortID" && p.size==4)   in.sort   = rd.at<int32_t>(o);
      else if(p.name=="GoldCost" && p.size==4) in.gold   = rd.at<int32_t>(o);
      else if(p.name=="Type")                  in.type   = p.enumValue();
      else if(p.name=="ConditionType")         in.cond   = p.enumValue();
      else if(p.name=="Permanent" && p.size==1)     in.permanent     = p.data[0]!=0;
      else if(p.name=="ClearChildren" && p.size==1) in.clearChildren = p.data[0]!=0;
      else if(p.name=="SuppressLog" && p.size==1)   in.suppressLog   = p.data[0]!=0;
      else if(p.name=="ConditionPlayerKnows")       in.knows       = rd.strings(p);
      else if(p.name=="ConditionPlayerKnowsNot")    in.knowsNot    = rd.strings(p);
      else if(p.name=="CondItems")                  in.items       = rd.strings(p);
      else if(p.name=="ConditionOwnerNearEntity" && p.size==2) in.nearEntity = rd.str(o);
      else if(p.name=="CondSecondaryNPC" && p.size==2)         in.secondNpc  = rd.str(o);
      else if(p.name=="Folder" && p.size==2)                   in.folder     = rd.str(o);
      else if(p.name=="CondItemAmounts")            in.itemAmounts = rd.values(p);
      else if(p.name=="TeachAttrib" && p.size==2)   in.teachAttrib = rd.str(o);
      else if(p.name=="TeachAttribValue" && p.size==4) in.teachAttribValue = rd.at<int32_t>(o);
      else if(p.name=="TeachSkill" && p.size==0x17) {
        static const char* hx = "0123456789abcdef";
        for(int k=0; k<16; ++k) { const uint8_t v = p.data[3+k]; in.teachSkill += hx[v>>4]; in.teachSkill += hx[v&15]; }
        }
      }
    if(script && !in.name.empty())
      out.push_back(std::move(in));
    });
  return out;
  }
