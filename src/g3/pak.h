#pragma once

#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace g3 {

// One file inside a Gothic 3 archive (.pak / .p00 ...), format G3V0. See docs/formats.md.
struct PakEntry {
  uint64_t    offset      = 0;
  uint64_t    sizeStored  = 0;
  uint64_t    sizeRaw     = 0;
  uint32_t    compression = 0;  // 0 = none, 2 = zlib
  std::string path;             // relative path inside the archive
  };

class Pak {
  public:
    explicit Pak(const std::string& file);
    ~Pak();

    Pak(const Pak&) = delete;
    Pak& operator=(const Pak&) = delete;

    const std::vector<PakEntry>& entries() const { return files; }
    std::vector<uint8_t>         read(const PakEntry& e) const;
    const std::string&           name() const { return file; }

  private:
    std::string           file;
    FILE*                 fd = nullptr;
    mutable std::mutex    lock;      // one file read from several threads (the start reads in parallel)
    std::vector<PakEntry> files;
  };

// All archives of the game, looked up by file name (case insensitive, without folders).
// Archives added later override earlier ones (patches .p00, .p01 ...).
class Vfs {
  public:
    // Adds every archive of the Data folder whose name starts with one of the prefixes
    // (e.g. "_compiledMesh" adds _compiledMesh.pak, _compiledMesh.p00 ...).
    size_t addDataFolder(const std::string& dataDir, const std::vector<std::string>& prefixes);
    void   addArchive(const std::string& file);

    bool                 exists(std::string_view name) const;
    std::vector<uint8_t> read(std::string_view name) const;
    // file names (lower case) that contain the given text
    std::vector<std::string> find(std::string_view contains) const;
    // the path of a file inside its archive (lower case, with its folders), empty when there is none
    std::string path(std::string_view name) const;
    // Archive containing the selected (possibly patched) entry, or empty when missing.
    std::string archiveName(std::string_view name) const;

    size_t archives() const { return paks.size(); }
    size_t files()    const { return index.size(); }

  private:
    struct Ref { const Pak* pak; size_t id; };
    std::vector<std::unique_ptr<Pak>>     paks;
    std::unordered_map<std::string, Ref>  index;
  };

std::string lowerName(std::string_view path); // file name without folders, lower case

}
