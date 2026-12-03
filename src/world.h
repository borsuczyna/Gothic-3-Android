#pragma once

#include <Tempest/Device>
#include <Tempest/Encoder>
#include <Tempest/IndexBuffer>
#include <Tempest/RenderPipeline>
#include <Tempest/Texture2d>
#include <Tempest/VertexBuffer>

#include <array>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "g3/assets.h"
#include "g3/mesh.h"
#include "g3/pak.h"
#include "mat.h"

// GPU side of the loaded part of the world: unique meshes, their textures and the placed instances.
class World {
  public:
    World(Tempest::Device& device, const g3::Vfs& vfs);

    // Finds the cells of the world and the objects of the locations; loads the low detail world for the horizon.
    void init();
    // Streams the cells around the camera: loads at most one missing cell per call, frees far ones.
    // Returns true when something was loaded.
    bool update(const Float3& camPos);
    // Loads all cells around a point at once (start, screenshots).
    void loadAll(const Float3& camPos);

    void draw(Tempest::Encoder<Tempest::CommandBuffer>& enc, const Tempest::RenderPipeline& pso,
              const Tempest::RenderPipeline& water, const Mat4& viewProj, const Float3& camPos, float drawDistance);

    struct Stats {
      size_t sectors = 0, objects = 0, meshes = 0, textures = 0, cells = 0;
      size_t missingMeshes = 0, badMeshes = 0;
      size_t drawn = 0;
      };
    const Stats& stats() const { return st; }

    std::function<void(const std::string&)> onLog;  // progress messages (the log file of the application)

  private:
    struct Part {
      uint32_t                 first = 0, count = 0;
      const Tempest::Texture2d* tex   = nullptr;
      const Tempest::Texture2d* tex2  = nullptr;  // second texture of blended terrain, nullptr = none
      float                    cutoff  = 0;
      float                    uvScale = 1;
      bool                     water   = false;  // drawn translucent, after everything else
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
      Float3         center;    // bounding sphere in the world
      float          radius = 0;
      float          maxDist = 0;  // > 0: drawn only closer than that (vegetation)
      };

    const GpuMesh*            mesh(const std::string& name);
    const Tempest::Texture2d* texture(const std::string& name);
    std::unique_ptr<GpuMesh>  makeTree(const std::string& sptName);
    // leaf atlas of SpeedTree: the texture and the rectangles (uv) of its leaf clusters
    struct LeafAtlas { const Tempest::Texture2d* tex = nullptr; std::vector<std::array<float,4>> clusters; };
    const LeafAtlas&          leafAtlas(const std::string& name);
    std::unordered_map<std::string, LeafAtlas> atlases;
    Tempest::Texture2d        bark, leaves;
    struct Cell;
    void                      addObject(Cell& cell, const std::string& mesh, const float* m, float maxDist = 0);
    void                      loadCell(int64_t key, Cell& cell);
    static int64_t            cellKey(int x, int z) { return (int64_t(x)<<32) ^ int64_t(uint32_t(z)); }
    static int                cellCentre(float v);

    Tempest::Device&  device;
    const g3::Vfs&    vfs;
    Tempest::Texture2d white;

    std::unordered_map<std::string, std::unique_ptr<GpuMesh>>            meshes;
    std::unordered_map<std::string, std::unique_ptr<Tempest::Texture2d>> textures;
    struct MaterialRef { std::string texture; float cutoff = 0; float uvScale = 1; bool water = false; std::string texture2; };
    std::unordered_map<std::string, MaterialRef> materials;
    std::unordered_set<std::string> cutoutTextures;
    std::unordered_set<std::string> alphaTextures;
    // the world is a grid of 10000 x 10000 cells, named by their centre (G3_World_01_x-55000y0z45000_CStat.node)
    struct Cell {
      int                              x = 0, z = 0;
      std::string                      file;       // _CStat.node, may be empty
      std::vector<g3::PlacedObject>    locations;  // objects of the locations (cities, camps) in this cell
      std::vector<Instance>            instances;
      bool                             loaded = false;
      };
    std::unordered_map<int64_t, Cell> cells;
    std::vector<Instance>             horizon;      // low detail world, drawn beyond the loaded cells
    float                             loadRadius = 20000.f;
    Stats                 st;
  };
