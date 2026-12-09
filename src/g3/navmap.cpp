#include "g3/navmap.h"
#include "g3/genome.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace g3;

namespace {

struct Reader {
  const std::vector<uint8_t>& d;
  const std::vector<std::string>& S;
  size_t p = 0, end = 0;
  bool   bad = false;
  bool need(size_t n) { if(bad || p+n>end) { bad = true; return false; } return true; }
  uint8_t  u8()  { if(!need(1)) return 0; return d[p++]; }
  uint16_t u16() { if(!need(2)) return 0; uint16_t v; std::memcpy(&v,&d[p],2); p+=2; return v; }
  int32_t  i32() { if(!need(4)) return 0; int32_t v; std::memcpy(&v,&d[p],4); p+=4; return v; }
  float    f32() { if(!need(4)) return 0; float v; std::memcpy(&v,&d[p],4); p+=4; return v; }
  NavigationMap::V3 vec() { return {f32(),f32(),f32()}; }
  void skip(size_t n) { if(need(n)) p += n; }
  // a count of a list: no more than the bytes left could hold (a broken file is not read past its end)
  uint32_t count(size_t minSize) {
    const int32_t n = i32();
    if(n<0 || size_t(n)*std::max<size_t>(1,minSize)>end-p) { bad = true; return 0; }
    return uint32_t(n);
    }
  // bTArray / bTObjArray: a byte of its own, then i32 count
  uint32_t list(size_t minSize) { skip(1); return count(minSize); }
  // the 16 bytes of a GUID as lower-case hex (then 4 more of bCPropertyID: 20 in all)
  std::string guid() {
    if(!need(20)) return {};
    static const char* hx = "0123456789abcdef";
    std::string s;
    for(int i=0; i<16; ++i) { s += hx[d[p+size_t(i)]>>4]; s += hx[d[p+size_t(i)]&15]; }
    p += 20;
    return s;
    }
  // eCPropertySetProxy: u16 version, bool + u16 class name; eCEntityProxy: u16 version, bool + GUID
  NavigationMap::Proxy proxy() {
    NavigationMap::Proxy r;
    u16();
    if(u8()==1) { const uint16_t i = u16(); if(i<S.size()) r.cls = S[i]; }
    u16();
    if(u8()==1) r.guid = guid();
    return r;
    }
  };

}

bool g3::loadNavigationMap(const std::vector<uint8_t>& d, NavigationMap& m, std::string& log) {
  std::vector<std::string> S;
  size_t table = 0;
  if(!readStringTable(d,S,table)) { log = "not a GENOMFLE file"; return false; }
  // "GENOMFLE" u16 version, u32 offset of the table; the map right after
  Reader r{d,S,14,std::min(table,d.size())};
  if(!r.need(11) || std::memcmp(&d[r.p],"GE3-NAV-MAP",11)!=0) { log = "no GE3-NAV-MAP"; return false; }
  r.p += 11;
  const int32_t ver = r.i32(), zero = r.i32();
  if(ver!=3 || zero!=0) { log = "version " + std::to_string(ver) + "/" + std::to_string(zero) + " (ReadLists wants 3/0)"; return false; }

  // section 1: the grid of zones and paths, then its bounds and cell size
  m.gridX = int(r.list(5));
  for(int x=0; x<m.gridX && !r.bad; ++x) {
    const uint32_t nz = r.list(5);
    if(x==0) m.gridZ = int(nz);
    else if(int(nz)!=m.gridZ) { r.bad = true; break; }
    for(uint32_t z=0; z<nz && !r.bad; ++z) {
      std::vector<NavigationMap::Proxy> cell;
      const uint32_t n = r.list(6);
      for(uint32_t i=0; i<n && !r.bad; ++i) cell.push_back(r.proxy());
      m.grid.push_back(std::move(cell));
      }
    }
  m.minX = r.f32(); m.maxX = r.f32(); m.minZ = r.f32(); m.maxZ = r.f32(); m.cellX = r.f32(); m.cellZ = r.f32();

  // section 2: NegZones
  for(uint32_t n=r.list(58), i=0; i<n && !r.bad; ++i) {
    NavigationMap::NegZone z;
    for(uint32_t k=r.list(12), j=0; j<k && !r.bad; ++j) z.pts.push_back(r.vec());
    z.radius = r.f32(); z.centre = r.vec(); z.ccw = r.u8()==1;
    z.zone = r.guid(); z.guid = r.guid();
    m.negZones.push_back(std::move(z));
    }
  // 3a: the obstacle circles
  for(uint32_t n=r.list(42), i=0; i<n && !r.bad; ++i) {
    NavigationMap::Circle c;
    for(uint32_t k=r.list(12), j=0; j<k && !r.bad; ++j) c.pos.push_back(r.vec());
    for(uint32_t k=r.list(4), j=0; j<k && !r.bad; ++j) c.radius.push_back(r.f32());
    c.type = r.i32();
    for(uint32_t k=r.list(20), j=0; j<k && !r.bad; ++j) c.zones.push_back(r.guid());
    c.guid = r.guid(); c.y = r.f32();
    m.circles.push_back(std::move(c));
    }
  // 3b1: PrefPaths
  for(uint32_t n=r.list(46), i=0; i<n && !r.bad; ++i) {
    NavigationMap::PrefPath pp;
    for(uint32_t k=r.list(12), j=0; j<k && !r.bad; ++j) pp.pts.push_back(r.vec());
    for(uint32_t k=r.list(4), j=0; j<k && !r.bad; ++j) pp.pointRadius.push_back(r.f32());
    pp.radius = r.f32(); pp.centre = r.vec(); pp.zone = r.guid();
    m.prefPaths.push_back(std::move(pp));
    }
  // 3b2: per zone its NegZones, circles and PrefPaths (indices)
  for(uint32_t n=r.list(25), i=0; i<n && !r.bad; ++i) {
    NavigationMap::ZoneObjects z;
    z.zone = r.proxy().guid; z.cluster = r.i32();
    for(auto* v:{&z.negZones,&z.circles,&z.prefPaths})
      for(uint32_t k=r.list(4), j=0; j<k && !r.bad; ++j) v->push_back(r.i32());
    m.zoneObjects.push_back(std::move(z));
    }
  // 3c: the circles that meet, by zone
  for(uint32_t n=r.list(9), i=0; i<n && !r.bad; ++i) {
    NavigationMap::Overlap o;
    o.index = r.i32();
    for(uint32_t k=r.list(25), j=0; j<k && !r.bad; ++j) {
      std::pair<std::string,std::vector<int>> e;
      e.first = r.guid();
      for(uint32_t q=r.list(4), t=0; t<q && !r.bad; ++t) e.second.push_back(r.i32());
      o.zones.push_back(std::move(e));
      }
    m.overlaps.push_back(std::move(o));
    }
  // 3d: the paths: where they meet zone A and zone B
  for(uint32_t n=r.list(82), i=0; i<n && !r.bad; ++i) {
    NavigationMap::Portal pt;
    pt.path = r.proxy().guid; pt.cluster = r.i32();
    pt.aCentre = r.vec(); pt.aMargin1 = r.vec(); pt.aMargin2 = r.vec();
    pt.bCentre = r.vec(); pt.bMargin1 = r.vec(); pt.bMargin2 = r.vec();
    m.portals.push_back(std::move(pt));
    }
  // 3e: the zone of each usable object
  for(uint32_t n=r.list(12), i=0; i<n && !r.bad; ++i) {
    NavigationMap::Interactable it;
    it.object = r.proxy().guid; it.zone = r.proxy().guid;
    m.interactables.push_back(std::move(it));
    }
  // 3f/g: per zone and path the indices of its links (bool path, a byte, u16 count)
  for(uint32_t n=r.list(10), i=0; i<n && !r.bad; ++i) {
    NavigationMap::NavObject o;
    o.guid = r.proxy().guid; o.path = r.u8()==1;
    r.skip(1);
    const uint16_t k = r.u16();
    for(uint16_t j=0; j<k && !r.bad; ++j) o.indices.push_back(r.i32());
    m.navObjects.push_back(std::move(o));
    }
  // 3h: the links (a path meeting a zone)
  for(uint32_t n=r.list(24), i=0; i<n && !r.bad; ++i) {
    NavigationMap::Link l;
    l.at = r.vec(); l.zone = r.proxy().guid; l.path = r.proxy().guid;
    m.links.push_back(std::move(l));
    }
  // 4: the waypoints: per link its connections (a byte, u16 count; distance, back road, 3 bytes, index)
  for(uint32_t n=r.list(3), i=0; i<n && !r.bad; ++i) {
    NavigationMap::Waypoint w;
    r.skip(1);
    const uint16_t k = r.u16();
    for(uint16_t j=0; j<k && !r.bad; ++j) {
      NavigationMap::Waypoint::Con c;
      c.distance = r.f32(); c.backRoad = r.u8()==1; r.skip(3); c.index = r.i32();
      w.cons.push_back(c);
      }
    m.waypoints.push_back(std::move(w));
    }
  if(r.bad) {
    log = "cut short at byte " + std::to_string(r.p) + " (grid " + std::to_string(m.gridX) + "x" + std::to_string(m.gridZ) +
          ", " + std::to_string(m.negZones.size()) + " NegZones, " + std::to_string(m.circles.size()) + " circles, " +
          std::to_string(m.prefPaths.size()) + " PrefPaths, " + std::to_string(m.portals.size()) + " paths, " +
          std::to_string(m.links.size()) + " links read)";
    return false;
    }
  size_t gridRefs = 0, climb = 0, caps = 0, cons = 0;
  for(auto& c:m.grid) gridRefs += c.size();
  for(auto& c:m.circles) { climb += c.type==1; caps += c.pos.size()>=2; }
  for(auto& w:m.waypoints) cons += w.cons.size();
  char b[200];
  std::snprintf(b,sizeof(b),"grid %dx%d of %.0fx%.0f cm from %.0f,%.0f (%zu entries)",m.gridX,m.gridZ,m.cellX,m.cellZ,
                m.minX,m.minZ,gridRefs);
  log = std::string(b) + ", " + std::to_string(m.negZones.size()) + " NegZones, " + std::to_string(m.circles.size()) +
        " circles (" + std::to_string(climb) + " climbable, " + std::to_string(caps) + " of two), " +
        std::to_string(m.prefPaths.size()) + " PrefPaths, " + std::to_string(m.zoneObjects.size()) + " zones with objects, " +
        std::to_string(m.portals.size()) + " paths, " + std::to_string(m.interactables.size()) + " interactables, " +
        std::to_string(m.links.size()) + " links, " + std::to_string(m.waypoints.size()) + " waypoints (" +
        std::to_string(cons) + " connections), " + std::to_string(r.end-r.p) + " bytes left";
  m.index();
  return true;
  }

void NavigationMap::index() {
  float x0 = 1e30f, z0 = 1e30f, x1 = -1e30f, z1 = -1e30f;
  auto grow = [&](float x, float z, float rr) { x0 = std::min(x0,x-rr); z0 = std::min(z0,z-rr); x1 = std::max(x1,x+rr); z1 = std::max(z1,z+rr); };
  for(auto& n:negZones) for(auto& p:n.pts) grow(p[0],p[2],0);
  for(auto& c:circles) for(size_t i=0; i<c.pos.size(); ++i) grow(c.pos[i][0],c.pos[i][2],i<c.radius.size() ? c.radius[i] : 0.f);
  buckets.clear();
  if(x1<x0) { bnx = bnz = 0; return; }
  bx0 = x0; bz0 = z0;
  bnx = std::min(4000,int((x1-x0)/kBucket)+1);
  bnz = std::min(4000,int((z1-z0)/kBucket)+1);
  buckets.assign(size_t(bnx)*size_t(bnz),Bucket{});
  auto add = [&](float ax, float az, float bx, float bz, bool neg, int i) {
    const int cx0 = std::clamp(int((ax-bx0)/kBucket),0,bnx-1), cx1 = std::clamp(int((bx-bx0)/kBucket),0,bnx-1);
    const int cz0 = std::clamp(int((az-bz0)/kBucket),0,bnz-1), cz1 = std::clamp(int((bz-bz0)/kBucket),0,bnz-1);
    for(int x=cx0; x<=cx1; ++x)
      for(int z=cz0; z<=cz1; ++z) {
        auto& b = buckets[size_t(x)*size_t(bnz)+size_t(z)];
        (neg ? b.neg : b.circ).push_back(i);
        }
    };
  for(size_t i=0; i<negZones.size(); ++i) {
    float ax = 1e30f, az = 1e30f, bx = -1e30f, bz = -1e30f;
    for(auto& p:negZones[i].pts) { ax = std::min(ax,p[0]); az = std::min(az,p[2]); bx = std::max(bx,p[0]); bz = std::max(bz,p[2]); }
    if(bx>=ax) add(ax,az,bx,bz,true,int(i));
    }
  for(size_t i=0; i<circles.size(); ++i) {
    auto& c = circles[i];
    if(c.type!=0) continue;                    // Climbable: walked over
    float ax = 1e30f, az = 1e30f, bx = -1e30f, bz = -1e30f;
    for(size_t k=0; k<c.pos.size(); ++k) {
      const float rr = k<c.radius.size() ? c.radius[k] : 0.f;
      ax = std::min(ax,c.pos[k][0]-rr); az = std::min(az,c.pos[k][2]-rr); bx = std::max(bx,c.pos[k][0]+rr); bz = std::max(bz,c.pos[k][2]+rr);
      }
    if(bx>=ax) add(ax,az,bx,bz,false,int(i));
    }
  }

bool NavigationMap::blocked(float x, float z, float y, float margin) const {
  if(buckets.empty()) return false;
  const int cx = int((x-bx0)/kBucket), cz = int((z-bz0)/kBucket);
  if(cx<0 || cz<0 || cx>=bnx || cz>=bnz) return false;
  const auto& b = buckets[size_t(cx)*size_t(bnz)+size_t(cz)];
  // the height: only what lies within 4 m of the point (a NegZone of a floor above is not this one)
  constexpr float kUpDown = 400.f;
  for(int i:b.circ) {
    const auto& c = circles[size_t(i)];
    if(std::fabs(c.y-y)>kUpDown && std::fabs(c.pos[0][1]-y)>kUpDown) continue;
    for(size_t k=0; k<c.pos.size() && k<c.radius.size(); ++k) {
      const float dx = x-c.pos[k][0], dz = z-c.pos[k][2], rr = c.radius[k]+margin;
      if(dx*dx+dz*dz<rr*rr) return true;
      }
    // two circles: the band between them (the convex hull of both)
    if(c.pos.size()>=2 && c.radius.size()>=2) {
      const float ax = c.pos[0][0], az = c.pos[0][2], bx = c.pos[1][0], bz = c.pos[1][2];
      const float ux = bx-ax, uz = bz-az, l2 = ux*ux+uz*uz;
      if(l2>1e-3f) {
        const float t = std::clamp(((x-ax)*ux+(z-az)*uz)/l2,0.f,1.f);
        const float px = ax+ux*t, pz = az+uz*t, rr = c.radius[0]+(c.radius[1]-c.radius[0])*t+margin;
        if((x-px)*(x-px)+(z-pz)*(z-pz)<rr*rr) return true;
        }
      }
    }
  for(int i:b.neg) {
    const auto& n = negZones[size_t(i)];
    if(n.pts.size()<3) continue;
    float ymin = 1e30f, ymax = -1e30f;
    for(auto& p:n.pts) { ymin = std::min(ymin,p[1]); ymax = std::max(ymax,p[1]); }
    if(y<ymin-kUpDown || y>ymax+kUpDown) continue;
    bool in = false;
    for(size_t a=0, c=n.pts.size()-1; a<n.pts.size(); c=a++) {
      const auto& p = n.pts[a]; const auto& q = n.pts[c];
      if((p[2]>z)!=(q[2]>z) && x<(q[0]-p[0])*(z-p[2])/(q[2]-p[2])+p[0]) in = !in;
      }
    if(in) return true;
    }
  return false;
  }
