#include "combat/game_data.h"

#include <algorithm>

namespace combat {

constexpr float kOrcMass = 160.f;

float massOfCapsule(float radius, float height) {
  const float r = std::max(5.f,radius)/40.f, h = std::max(20.f,height)/180.f;
  return 80.f*r*r*h;
  }

void CombatDataAssembler::body(const std::string& name, const std::string& templ, FighterData& d, std::string* why) const {
  std::string shapeFrom = "port", massFrom;
  CollisionShapeInfo s;
  if(shapes_ && shapes_->movementShape(name,s) && s.type==ShapeType::Capsule && s.radius>0.f && s.height>0.f) {
    d.radius = s.radius; d.height = s.height;
    shapeFrom = "_compiledPhysic";
    }
  TemplatePhysics tp;
  if(templates_ && templates_->physics(templ.empty() ? name : templ,tp) && tp.totalMass>0.f) {
    d.phys.mass = tp.totalMass;
    massFrom = "template TotalMass";
    }
  else {
    d.phys.mass = massOfCapsule(d.radius,d.height);
    massFrom = "capsule volume, guessed";
    if(d.species==5 && d.phys.mass<kOrcMass) {       // an orc is far heavier than its slim capsule says (guessed)
      d.phys.mass = kOrcMass;
      massFrom = "orc minimum, guessed";
      }
    }
  if(why)
    *why = "physics of " + name + ": capsule r " + std::to_string(int(d.radius)) + " h " + std::to_string(int(d.height)) +
           " (" + shapeFrom + "), mass " + std::to_string(int(d.phys.mass)) + " kg (" + massFrom + ")";
  }

void CombatDataAssembler::weapon(const std::string& mesh, WeaponData& w, std::string* why) const {
  if(w.fist || w.bladeKnown || mesh.empty() || !meshes_) return;
  MeshBounds b;
  if(!meshes_->bounds(mesh,b)) return;
  for(float v:{b.min.x,b.min.y,b.min.z,b.max.x,b.max.y,b.max.z})
    if(!std::isfinite(v)) return;
  const Vec3 e = b.max-b.min;
  int k = 0;
  if(e.y>e.x && e.y>=e.z) k = 1; else if(e.z>e.x && e.z>e.y) k = 2;
  auto axis = [&](const Vec3& v) { return k==0 ? v.x : k==1 ? v.y : v.z; };
  auto at   = [&](float a) { Vec3 c = (b.min+b.max)*0.5f; (k==0 ? c.x : k==1 ? c.y : c.z) = a; return c; };
  // the blade: the far 70% of the longest side (the grip near the origin of the model, where the hand holds it)
  const float lo = axis(b.min), hi = axis(b.max);
  const bool  up = std::fabs(hi)>=std::fabs(lo);
  const float tip = up ? hi : lo, base = up ? lo+(hi-lo)*0.3f : hi-(hi-lo)*0.3f;
  w.bladeFrom = at(base); w.bladeTo = at(tip);
  w.bladeKnown = true;
  w.bladeFromMesh = true;
  if(why) *why = "blade of " + mesh + " from its bounds: " + std::to_string(int(std::fabs(tip-base))) + " cm (guessed)";
  }

void CombatDataAssembler::motion(const std::string& file, MoveData& m) const {
  MotionInfo mi;
  if(!motions_ || !motions_->motion(file,mi)) return;
  if(mi.duration>0.f)   m.duration = mi.duration;
  if(mi.moveLength>=0.f) m.moveLength = mi.moveLength;
  if(mi.side)            m.side = mi.side;
  if(mi.hitFrom>=0.f && mi.hitTo>mi.hitFrom) { m.hitFrom = mi.hitFrom; m.hitTo = mi.hitTo; }
  }

}
