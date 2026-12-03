#pragma once

#include <Tempest/Device>
#include <Tempest/Encoder>
#include <Tempest/IndexBuffer>
#include <Tempest/RenderPipeline>
#include <Tempest/Texture2d>
#include <Tempest/VertexBuffer>

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "g3/mesh.h"
#include "g3/pak.h"
#include "mat.h"

// GPU side of the loaded part of the world: unique meshes, their textures and the placed instances.
class World {
  public:
    World(Tempest::Device& device, const g3::Vfs& vfs);

    // Loads the sectors around a point (game units). Returns the number of placed objects.
    size_t loadAround(const Float3& center, float radius);

    void draw(Tempest::Encoder<Tempest::CommandBuffer>& enc, const Tempest::RenderPipeline& pso,
              const Mat4& viewProj, const Float3& camPos, float drawDistance);

    struct Stats {
      size_t sectors = 0, objects = 0, meshes = 0, textures = 0;
      size_t missingMeshes = 0, badMeshes = 0;
      size_t drawn = 0;
      };
    const Stats& stats() const { return st; }

    std::function<void(const std::string&)> onLog;  // progress messages (the log file of the application)

  private:
    struct Part {
      uint32_t                 first = 0, count = 0;
      const Tempest::Texture2d* tex   = nullptr;
      float                    cutoff  = 0;
      float                    uvScale = 1;
      };
    struct GpuMesh {
      Tempest::VertexBuffer<g3::Vertex> vbo;
      Tempest::IndexBuffer<uint32_t>    ibo;
      std::vector<Part>                 parts;
      Float3                              center;
      float                             radius = 0;
      };
    struct Instance {
      const GpuMesh* mesh = nullptr;
      Mat4           model;     // game matrix, row vectors
      Float3           center;    // bounding sphere in the world
      float          radius = 0;
      };

    const GpuMesh*            mesh(const std::string& name);
    const Tempest::Texture2d* texture(const std::string& name);
    void                      loadSector(const std::string& file, const Float3& center, float minDist, float maxDist);

    Tempest::Device&  device;
    const g3::Vfs&    vfs;
    Tempest::Texture2d white;

    std::unordered_map<std::string, std::unique_ptr<GpuMesh>>            meshes;
    std::unordered_map<std::string, std::unique_ptr<Tempest::Texture2d>> textures;
    struct MaterialRef { std::string texture; float cutoff = 0; float uvScale = 1; };
    std::unordered_map<std::string, MaterialRef> materials;
    std::unordered_set<std::string> cutoutTextures;
    std::vector<Instance> instances;
    Stats                 st;
  };
