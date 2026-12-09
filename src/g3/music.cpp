#include "music.h"
#include "genome.h"

#include <algorithm>
#include <cstring>

namespace {

uint32_t u32Of(const g3::Property& p) { uint32_t v = 0; if(p.size==4) std::memcpy(&v,p.data,4); return v; }
int32_t  i32Of(const g3::Property& p) { int32_t v = 0; if(p.size==4) std::memcpy(&v,p.data,4); return v; }
float    f32Of(const g3::Property& p) { float v = 0; if(p.size==4) std::memcpy(&v,p.data,4); return v; }
bool     boolOf(const g3::Property& p) { return p.size>=1 && p.data[0]!=0; }

std::string strOf(const g3::Property& p, const std::vector<std::string>& S) {
  uint16_t id = 0;
  if(p.u16(id) && id<S.size()) return S[id];
  return {};
  }

bool has(const std::vector<g3::Property>& props, std::string_view name) {
  for(auto& p:props) if(p.name==name) return true;
  return false;
  }

bool stream(g3::MusicStream& s, const g3::Property& p, const std::vector<std::string>& S) {
  if(p.name=="Sample")            s.sample = strOf(p,S);
  else if(p.name=="Volume")       s.volume = f32Of(p);
  else if(p.name=="LeadInEnd")    s.leadInEnd = u32Of(p);
  else if(p.name=="LeadOutBegin") s.leadOutBegin = u32Of(p);
  else if(p.name=="Duration")     s.duration = u32Of(p);
  else if(p.name=="Shuffled")     s.shuffled = boolOf(p);
  else return false;
  return true;
  }

}

std::string g3::MusicFragment::id() const {
  return location + "_" + situation + "_" + dayTime + "_" + variation;
  }

bool g3::loadMusicLibrary(const std::vector<uint8_t>& d, MusicLibrary& out, std::string& log) {
  std::vector<std::string> S;
  size_t table = 0;
  if(!readStringTable(d,S,table)) { log = "no GENOMFLE string table"; return false; }
  out = MusicLibrary();
  // the objects in the order of the file: the triggers, then each fragment followed by the links of its
  // gCMusicLinkSequence (gCMusicFragment::Read 0x100f24c0 reads them after its properties), then the transitions
  enum { None, Fragment, Transition } owner = None;
  size_t lostLinks = 0;
  scanPropertyBlocks(d,S,14,table,[&](size_t, const std::vector<Property>& props) {
    if(has(props,"Sample") && has(props,"Situation")) {
      MusicFragment f;
      for(auto& p:props) {
        if(stream(f,p,S)) continue;
        if(p.name=="Location")           f.location = strOf(p,S);
        else if(p.name=="Situation")     f.situation = strOf(p,S);
        else if(p.name=="DayTime")       f.dayTime = strOf(p,S);
        else if(p.name=="Variation")     f.variation = strOf(p,S);
        else if(p.name=="NextVariation") f.nextVariation = strOf(p,S);
        }
      out.fragments.push_back(std::move(f));
      owner = Fragment;
      }
    else if(has(props,"Sample") && has(props,"FadeInBegin")) {
      MusicTransition t;
      for(auto& p:props) {
        if(stream(t,p,S)) continue;
        if(p.name=="ID")                t.id = strOf(p,S);
        else if(p.name=="ConnectIn")    t.connectIn = i32Of(p);
        else if(p.name=="ConnectOut")   t.connectOut = i32Of(p);
        else if(p.name=="FadeInBegin")  t.fadeInBegin = u32Of(p);
        else if(p.name=="FadeInEnd")    t.fadeInEnd = u32Of(p);
        else if(p.name=="FadeOutBegin") t.fadeOutBegin = u32Of(p);
        else if(p.name=="FadeOutEnd")   t.fadeOutEnd = u32Of(p);
        else if(p.name=="Offset")       t.offset = u32Of(p);
        else if(p.name=="Timing")       t.timing = int(p.enumValue());
        }
      out.transitions.push_back(std::move(t));
      owner = Transition;
      }
    else if(has(props,"TransitionMode")) {
      ++out.triggers;
      for(auto& p:props)
        if(p.name=="ID") { const auto s = strOf(p,S); if(!s.empty()) out.triggerIds += (out.triggerIds.empty() ? "" : " ") + s; }
      owner = None;
      }
    else if(has(props,"Type") && has(props,"Offset")) {
      if(owner!=Fragment) { ++lostLinks; return; }
      MusicLink l;
      for(auto& p:props) {
        if(p.name=="Offset")          l.offset = u32Of(p);
        else if(p.name=="ConnectIn")  l.connectIn = i32Of(p);
        else if(p.name=="ConnectOut") l.connectOut = i32Of(p);
        else if(p.name=="IsPriority") l.priority = boolOf(p);
        else if(p.name=="Type")       l.type = int(p.enumValue());
        }
      out.fragments.back().links.push_back(l);
      }
    });
  // gCMusicFragmentList::Read sorts the fragments by their id (CompareItems 0x100f37b0, stricmp); the order among
  // equal ids is kept as in the file (qsort of the game: not defined)
  std::stable_sort(out.fragments.begin(),out.fragments.end(),[](const MusicFragment& a, const MusicFragment& b) {
    std::string x = a.id(), y = b.id();
    for(auto& c:x) c = char(std::tolower(static_cast<unsigned char>(c)));
    for(auto& c:y) c = char(std::tolower(static_cast<unsigned char>(c)));
    return x<y;
    });
  size_t links = 0;
  for(auto& f:out.fragments) links += f.links.size();
  log = std::to_string(out.fragments.size()) + " fragments (" + std::to_string(links) + " links" +
        (lostLinks ? ", " + std::to_string(lostLinks) + " links without a fragment" : std::string()) + "), " +
        std::to_string(out.transitions.size()) + " transitions, " + std::to_string(out.triggers) + " triggers" +
        (out.triggerIds.empty() ? std::string() : " (" + out.triggerIds + ")");
  return !out.fragments.empty();
  }
