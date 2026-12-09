#pragma once
// The navigation map of the world: NavigationMap.xnav (Projects_compiled), as Game.dll reads it
// (gCNavigationMap::ReadLists 0x10126810: "GE3-NAV-MAP", version 3, 0, then the lists). The layout of the records
// as the editor g3dit (georgeto, GPL-3.0) documents them - only the facts taken, checked against ReadLists; the
// reader is ours. See docs/formats.md, "Nawigacja (.xnav)".
//
// What it holds besides the zones and paths themselves (gCNavZone_PS / gCNavPath_PS of the .node files):
//   the grid       - which zones and paths touch each cell of the world
//   NegZones       - polygons inside a zone where no one walks (gCNegZone_PS)
//   circles        - obstacles: one circle or two (a capsule) of gCCollisionCircle_PS, Type gENavObstacleType
//                    (0 Obstacle, 1 Climbable), with the zones they lie in
//   PrefPaths      - preferred ways through a zone (gCPrefPath_PS)
//   zone objects   - per zone: its cluster, the indices of its NegZones, circles and PrefPaths
//   path portals   - per path: its cluster, where it meets zone A and zone B (centre and the two margins)
//   interactables  - the zone of each usable object (bench, anvil ...)
//   links          - the points where a path meets a zone, and the waypoint graph over them (distances)

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace g3 {

struct NavigationMap {
  using V3 = std::array<float,3>;
  struct Proxy { std::string cls, guid; };     // eCPropertySetProxy: class name and the entity's GUID (hex)

  // section 1: the grid (cells of cellX x cellZ from minX/minZ)
  int   gridX = 0, gridZ = 0;
  std::vector<std::vector<Proxy>> grid;        // gridX * gridZ, index x*gridZ + z
  float minX = 0, maxX = 0, minZ = 0, maxZ = 0, cellX = 0, cellZ = 0;

  struct NegZone  { std::vector<V3> pts; float radius = 0; V3 centre{}; bool ccw = false; std::string zone, guid; };
  struct Circle   { std::vector<V3> pos; std::vector<float> radius; int type = 0; std::vector<std::string> zones;
                    std::string guid; float y = 0; };
  struct PrefPath { std::vector<V3> pts; std::vector<float> pointRadius; float radius = 0; V3 centre{}; std::string zone; };
  struct ZoneObjects { std::string zone; int cluster = 0; std::vector<int> negZones, circles, prefPaths; };
  struct Overlap  { int index = 0; std::vector<std::pair<std::string,std::vector<int>>> zones; };
  struct Portal   { std::string path; int cluster = 0; V3 aCentre{}, aMargin1{}, aMargin2{}, bCentre{}, bMargin1{}, bMargin2{}; };
  struct Interactable { std::string object, zone; };
  struct NavObject { std::string guid; bool path = false; std::vector<int> indices; };
  struct Link     { V3 at{}; std::string zone, path; };
  struct Waypoint { struct Con { float distance = 0; bool backRoad = false; int index = 0; }; std::vector<Con> cons; };

  std::vector<NegZone>      negZones;        // section 2
  std::vector<Circle>       circles;         // 3a
  std::vector<PrefPath>     prefPaths;       // 3b1
  std::vector<ZoneObjects>  zoneObjects;     // 3b2
  std::vector<Overlap>      overlaps;        // 3c: circles meeting each other
  std::vector<Portal>       portals;         // 3d
  std::vector<Interactable> interactables;   // 3e
  std::vector<NavObject>    navObjects;      // 3f/g: index of the links per zone and path
  std::vector<Link>         links;           // 3h
  std::vector<Waypoint>     waypoints;       // 4: one per link

  // a point (x, z) inside a NegZone or an obstacle circle (Type 0); the circles of two parts as a capsule
  bool blocked(float x, float z, float y, float margin = 0.f) const;
  void index();                               // the buckets for blocked() (made by loadNavigationMap)

  private:
    struct Bucket { std::vector<int> neg, circ; };
    std::vector<Bucket> buckets;
    float bx0 = 0, bz0 = 0;
    int   bnx = 0, bnz = 0;
    static constexpr float kBucket = 2000.f;
};

bool loadNavigationMap(const std::vector<uint8_t>& data, NavigationMap& out, std::string& log);

}
