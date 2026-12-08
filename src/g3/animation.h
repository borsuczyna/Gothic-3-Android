#pragma once
#include <cstdlib>
#include <cctype>

#include <cstdint>
#include <string>
#include <vector>

#include "mesh.h"

namespace g3 {

struct Quat { float x = 0, y = 0, z = 0, w = 1; };
struct Vec3 { float x = 0, y = 0, z = 0; };

// A node (bone) of an actor (.xact chunk 0): its transform relative to the parent, in the bind pose
struct ActorNode {
  std::string name, parent;
  Vec3        pos;
  Quat        rot;
  };
std::vector<ActorNode> loadActorNodes(const std::vector<uint8_t>& data);

// A motion (.xmot, "LMA " block of EMotion FX): per node a pose and key tracks (seconds).
// Its nodes form their own, thinner hierarchy: the helper nodes of the actor (..._ROOT, ..._END) are left out,
// so the transform of a node is relative to its nearest ancestor that the motion also has.
struct Motion {
  struct Track {
    std::string                         node;
    Vec3                                pos;
    Quat                                rot;
    std::vector<std::pair<float,Quat>>  rotKeys;
    std::vector<std::pair<float,Vec3>>  posKeys;
    };
  std::vector<Track> tracks;
  float              duration = 0;
  float              move = 0;     // how far the motion carries the body (cm), from the end of its file name
  char               side = 0;     // 'L', 'R' or 'U' at the very end of its file name (..._L.xmot), else 0
  };
// The motions of the game do not move their root: how far the body goes during one is the number at the end of its
// file name (..._P<n>_<cm>[_L|_R|_U].xmot): a blow 118, an orc reeling from a blow in front 200 (0.8 s), the hero 100
// (0.4 s), falling down 150 (1.2 s), a parade stumble 90. The engine carries the body that far over the motion.
inline float motionMoveOf(const std::string& file) {
  size_t e = file.rfind(".xmot");
  if(e==std::string::npos) e = file.size();
  size_t p = file.rfind("_p",e);
  if(p==std::string::npos || p+3>=e || !std::isdigit(static_cast<unsigned char>(file[p+2])) || file[p+3]!='_') return 0;
  return float(std::atof(file.c_str()+p+4));
  }
// The side at the end of the file name (..._L.xmot / _R / _U): _AI_Stumble of Script_Game.dll (0x1004ab00) makes
// the one struck reel to the left (StumbleL) when the motion of the blow striking it has "_L." in its name, else to
// the right (StumbleR)
inline char motionSideOf(const std::string& file) {
  size_t e = file.rfind(".xmot");
  if(e==std::string::npos) e = file.size();
  if(e<2 || file[e-2]!='_') return 0;
  const char c = char(std::toupper(static_cast<unsigned char>(file[e-1])));
  return c=='L' || c=='R' || c=='U' ? c : 0;
  }
Motion loadMotion(const std::vector<uint8_t>& data);
// The movement of the mouth of a line (<Language>_LipSyncData/INFO_..._<Language>.xlip): GENOMFLE, u16 1, u32 count,
// count x (f32 time in seconds, u32 pose); the pose is a frame of <head>_LipSync.xmot (25 a second)
std::vector<std::pair<float,int>> loadLipSync(const std::vector<uint8_t>& data);

// Rigid transform, column vectors: p' = r*p + t
struct Affine {
  float r[3][3] = {{1,0,0},{0,1,0},{0,0,1}};
  float t[3]    = {0,0,0};
  };
Affine affineMul(const Affine& a, const Affine& b);   // a*b
Affine affineInverse(const Affine& a);

// The skeleton of a character (the nodes of its body and head, merged by name), the motions bound to it and the
// skinning of its meshes on the CPU.
class Skeleton {
  public:
    // adds the nodes of one actor file; returns for each of its node indices the index in the skeleton
    std::vector<uint16_t> addNodes(const std::vector<ActorNode>& nodes);
    void                  finish();      // after all addNodes: bind pose
    size_t                size() const { return nodes.size(); }
    int                   find(const std::string& name) const;
    int                   parentOf(int i) const { return i>=0 && size_t(i)<parent.size() ? parent[size_t(i)] : -1; }
    std::string           nodeName(int i) const { return i>=0 && size_t(i)<nodes.size() ? nodes[size_t(i)].name : std::string(); }
    // where a node is in a pose (its skinning matrices)
    Vec3                  position(const std::vector<Affine>& skin, int node) const;
    Affine                global(const std::vector<Affine>& skin, int node) const;   // its whole transform

    struct Bound {
      const Motion*        motion = nullptr;
      std::vector<int>     node;          // per track: the skeleton node (-1: not in the skeleton)
      std::vector<int>     parentTrack;   // per track: the track of its motion parent (-1: the root)
      std::vector<int>     order;         // the tracks, parents first
      };
    Bound                 bind(const Motion& m) const;

    // the skinning matrices of a pose: motion a at time ta, blended towards motion b at time tb by weight wb
    void                  pose(const Bound& a, float ta, const Bound* b, float tb, float wb,
                               std::vector<Affine>& skin) const;
    // over a pose: the nodes the motion 'face' moves (the face: jaw, lips, brows) as in it, at time ta blended towards
    // tb by wb, under their posed parents; the nodes it does not move stay
    void                  overlay(const Bound& face, float ta, float tb, float wb, std::vector<Affine>& skin) const;
    // the upper body: the lowest node with "spine" in its name and all under it (arms, neck, head, the slots of the
    // hands); empty when there is none
    std::vector<char>     upperBody() const;
    // over a pose: the nodes of mask posed as in motion m at time t, under their parents as posed (those of the mask
    // as overlaid); nodes of the mask the motion does not move keep their place to their parent. w blends the result
    // over the pose (0 none, 1 all). For walking holding the parade: the legs of walking, the arms of the parade.
    void                  overlayMasked(const Bound& m, float t, const std::vector<char>& mask, float w,
                                        std::vector<Affine>& skin) const;

  private:
    std::vector<ActorNode> nodes;
    std::vector<int>       parent;
    std::vector<int>       order;        // parents first
    std::vector<Affine>    bindGlobal, bindInverse;
  };

// bone influences of one vertex (skeleton node indices), weights summing to 1
struct Influence {
  static constexpr int kMax = 8;    // the bodies have up to 17; 4 lost up to a third of the weight at the shoulders
  uint16_t bone[kMax]   = {};
  float    weight[kMax] = {1};
  };
void skin(const std::vector<Vertex>& bind, const std::vector<Influence>& infl, const std::vector<Affine>& m,
          std::vector<Vertex>& out);

}
