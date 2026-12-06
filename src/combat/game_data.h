#pragma once
// Where the data of the fight comes from: one adapter per archive of the game's Data folder. The module asks only
// these interfaces; the port implements them on its readers (src/g3) and leaves a method returning false where a
// format is not decoded yet - the assembler then falls back to a value derived from what is known, and says so in
// the provenance line written to the log. No layout of a file is guessed here.
//
//   _compiledPhysic.pak    -> IPhysicShapeSource   the collision shape of a character (eCCollisionShape_PS)
//   _compiledAnimation.pak -> IMotionSource        a motion: duration, carry, side, the harmful window
//   _compiledMesh.pak      -> IMeshSource          the bounds of a mesh (the blade of a weapon)
//   Projects_compiled.*    -> ITemplateSource      the properties of a template (eCRigidBody_PS TotalMass)
//
// The names below are those of Engine.dll (its strings and exports); the numbers of the enums are not read yet,
// so they are not given.

#include "combat/data.h"

#include <string>

namespace combat {

// ---- _compiledPhysic.pak: eCCollisionShape_PS (ShapeType: eECollisionShapeType_*; the group: eEShapeGroup_*,
// a character moves with eEShapeGroup_Movement, its weapon is eEShapeGroup_MeleeWeapon, the parade
// eEShapeGroup_ParadeSphere). INTEGRATION POINT: the cooked shapes of the archive are not decoded by the port.
enum class ShapeType : uint8_t { Unknown, Box, TriMesh, ConvexHull, None, Plane, Capsule, Sphere, Point };
struct CollisionShapeInfo {
  ShapeType type = ShapeType::Unknown;
  float     radius = 0, height = 0;       // capsule / sphere (cm)
  Vec3      halfExtents;                  // box (cm)
  };
class IPhysicShapeSource {
  public:
    virtual ~IPhysicShapeSource() = default;
    // the shape a character moves with (its entity / template name); false: not known
    virtual bool movementShape(const std::string& name, CollisionShapeInfo& out) const = 0;
  };

// ---- Projects_compiled.cpt/.p00 and the .tple templates: the properties of a template. eCRigidBody_PS has
// TotalMass, LinearDamping, AngularDamping, CenterOfMass, PhysicMaterial (names from Engine.dll); a character
// template may or may not carry one - the log says which do.
struct TemplatePhysics {
  float totalMass = -1.f;                 // kg; < 0: the template has none
  };
class ITemplateSource {
  public:
    virtual ~ITemplateSource() = default;
    virtual bool physics(const std::string& templ, TemplatePhysics& out) const = 0;
  };

// ---- _compiledAnimation.pak: a motion (.xmot) as g3::loadMotion reads it. The port already builds MoveSet from
// these (World::loadHeroMotions, motionsOf); the harmful window of a _Hit_ motion is the open point: not in the
// parts we read (hitFrom/hitTo < 0: not known, MoveData keeps its own).
struct MotionInfo {
  float duration = -1.f, moveLength = -1.f;
  char  side = 0;
  float hitFrom = -1.f, hitTo = -1.f;
  };
class IMotionSource {
  public:
    virtual ~IMotionSource() = default;
    virtual bool motion(const std::string& file, MotionInfo& out) const = 0;
  };

// ---- _compiledMesh.pak (+ .p00): the bounds of a mesh (.xcmsh, eCResourceMeshComplex_PS - read by g3::loadMesh)
struct MeshBounds { Vec3 min, max; };
class IMeshSource {
  public:
    virtual ~IMeshSource() = default;
    virtual bool bounds(const std::string& mesh, MeshBounds& out) const = 0;
  };

// Puts the data of one fighter together from the sources (any may be null), each value with where it came from.
class CombatDataAssembler {
  public:
    CombatDataAssembler(const IPhysicShapeSource* shapes, const ITemplateSource* templates,
                        const IMeshSource* meshes, const IMotionSource* motions)
      : shapes_(shapes), templates_(templates), meshes_(meshes), motions_(motions) {}

    // the body: its capsule (the shape, else what the caller set in d) and its mass (the template, else from the
    // volume of the capsule against a man of 80 kg, 40 cm, 180 cm - GUESSED); why: one line for the log
    void body(const std::string& name, const std::string& templ, FighterData& d, std::string* why = nullptr) const;
    // the blade of a weapon from its mesh when its template has no eCStrip_PS: along the longest side of its
    // bounds (it is drawn for the contact point only: the reach stays that of the scripts)
    void weapon(const std::string& mesh, WeaponData& w, std::string* why = nullptr) const;
    // a motion: what the source knows replaces what MoveData has
    void motion(const std::string& file, MoveData& m) const;

  private:
    const IPhysicShapeSource* shapes_;
    const ITemplateSource*    templates_;
    const IMeshSource*        meshes_;
    const IMotionSource*      motions_;
  };

// a mass from the capsule: the volume against a man of 80 kg (r 40, h 180)
float massOfCapsule(float radius, float height);

}
