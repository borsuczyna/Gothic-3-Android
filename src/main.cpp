#include <Tempest/Application>
#include <Tempest/Device>
#include <Tempest/Log>
#include <Tempest/VulkanApi>
#if defined(__ANDROID__)
#include <Tempest/AndroidApi>
#endif

#include <csignal>
#include <cstdio>
#include <exception>
#include <cstdlib>
#include <cstring>
#include <map>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "g3/pak.h"
#include "debuglog.h"
#include "viewer.h"
#include "world.h"

using namespace Tempest;
namespace fs = std::filesystem;

namespace {

// a copy of the log next to the data, readable with any file manager
FILE* logFile = nullptr;

template<class... A>
void log(const A&... a) {
  Log::i(a...);
  std::string s;
  ((s += [&]{ if constexpr(std::is_arithmetic_v<A>) return std::to_string(a); else return std::string(a); }()), ...);
  dbg::log(s);       // the Log tab of the debug panel of the console
  if(logFile!=nullptr) {
    std::fprintf(logFile,"%s\n",s.c_str());
    std::fflush(logFile);
    }
  }

// what the program was doing, written to the log when it crashes
const char* step = "start";

void onCrash(int sig) {
  if(logFile!=nullptr) {
    std::fprintf(logFile,"CRASH: signal %d during: %s\n",sig,step);
    std::fflush(logFile);
    }
  Log::e("crash: signal ",sig," during: ",step);
  std::signal(sig,SIG_DFL);
  std::raise(sig);
  }

void installCrashLog() {
  for(int s:{SIGSEGV,SIGABRT,SIGBUS,SIGFPE,SIGILL})
    std::signal(s,onCrash);
  std::set_terminate([]{
    if(logFile!=nullptr) {
      std::fprintf(logFile,"CRASH: unhandled exception during: %s\n",step);
      if(auto e = std::current_exception()) {
        try { std::rethrow_exception(e); }
        catch(const std::exception& ex) { std::fprintf(logFile,"  %s\n",ex.what()); }
        catch(...) {}
        }
      std::fflush(logFile);
      }
    std::abort();
    });
  }

bool hasPaks(const fs::path& p) {
  std::error_code ec;
  return fs::exists(p/"_compiledMesh.pak",ec) || fs::exists(p/"_compiledmesh.pak",ec);
  }

// The Data folder of Gothic 3: the path in g3path.txt, then a few usual places.
fs::path findData(int argc, char** argv, const fs::path& appDir) {
  std::vector<fs::path> candidates;
  if(argc>1)
    candidates.emplace_back(argv[1]);
  for(auto cfg:{appDir/"g3path.txt", fs::path("g3path.txt")}) {
    std::ifstream in(cfg);
    std::string   line;
    if(in && std::getline(in,line)) {
      while(!line.empty() && (line.back()=='\r' || line.back()==' '))
        line.pop_back();
      candidates.emplace_back(line);
      }
    }
#if defined(__ANDROID__)
  const fs::path sd = "/storage/emulated/0";
  for(auto p:{sd/"Gothic3", sd/"Gothic 3", sd/"Download/Gothic3", sd/"Download/Gothic 3",
              sd/"Download/Gry/steamapps/common/Gothic 3", sd/"Download/Gry/Gothic 3", appDir})
    candidates.push_back(p);
#else
  candidates.emplace_back(".");
#endif
  for(auto& c:candidates) {
    if(hasPaks(c))
      return c;
    if(hasPaks(c/"Data"))
      return c/"Data";
    }
  return {};
  }

}

int main(int argc, char** argv) {
  Application app;
  // how long each step of the start takes (the log: what to make faster after "Graj")
  const uint64_t t0 = Application::tickCount();
  uint64_t tStep = t0;
  auto took = [&](const char* what) {
    const uint64_t now = Application::tickCount();
    log("start: ",what," ",std::to_string(now-tStep)," ms (",std::to_string(now-t0)," ms from the start)");
    tStep = now;
    };
#if defined(__ANDROID__)
  fs::path appDir = AndroidApi::externalDataPath();
#else
  fs::path appDir = fs::current_path();
#endif
  logFile = std::fopen((appDir/"log.txt").string().c_str(),"w");
#if defined(__ANDROID__)
  // the folder of the application is hidden from file managers on new Android versions: Download is not
  if(FILE* f = std::fopen("/storage/emulated/0/Download/Gothic3-log.txt","w")) {
    if(logFile!=nullptr)
      std::fclose(logFile);
    logFile = f;
    }
#endif
  installCrashLog();
  log("Gothic-3-Android viewer, app folder: ",appDir.string());

  step = "Vulkan device";
  VulkanApi api;
  Device    device(api);
  log("GPU: ",device.properties().name);
  took("Vulkan");

  g3::Vfs  vfs;
  fs::path data = findData(argc,argv,appDir);
  fs::path userDir;
  std::unique_ptr<World> world;
  // the beginning of the game: Ardea, where PC_Hero stands in SysDyn_{9A103CC2-...}.lrentdat (read with
  // tools/encja.py); the entity read from the world itself replaces it below
  Float3 start{87985.f, 5146.f, -10197.f};
  float startYaw = 2.080f;
  if(data.empty()) {
    log("Gothic 3 Data folder not found. Put its path into ",(appDir/"g3path.txt").string(),
        " or copy the game to /storage/emulated/0/Gothic3 (the folder with Data inside).");
    } else {
    log("data: ",data.string());
    // the log and the saved games in the folder of the game (next to Data): Gothic3Android/ - easy to find and kept
    // when the app is removed. Saves of the app folder are copied there once. Not writable: they stay where they were
    {
      std::error_code ec;
      const fs::path user = data.parent_path()/"Gothic3Android";
      fs::create_directories(user/"saves",ec);
      const fs::path probe = user/"Gothic3-log.txt";
      if(!ec) {
        if(FILE* f = std::fopen(probe.string().c_str(),"w")) {
          std::fprintf(f,"Gothic-3-Android viewer, app folder: %s\nlog and saves: %s\ndata: %s\n",
                       appDir.string().c_str(),user.string().c_str(),data.string().c_str());
          if(logFile!=nullptr) {
            std::fprintf(logFile,"the log goes on in %s\n",probe.string().c_str());
            std::fclose(logFile);
            }
          logFile = f;
          userDir = user;
          // the saves made before (in the folder of the application): copied over, not overwritten
          for(const fs::path old:{appDir/"saves"}) {
            if(!fs::is_directory(old,ec)) continue;
            for(auto& e:fs::directory_iterator(old,ec)) {
              const fs::path to = user/"saves"/e.path().filename();
              if(!fs::exists(to,ec)) fs::copy_file(e.path(),to,ec);
              }
            }
          }
        else
          log("cannot write to ",user.string(),": the log and the saves stay in the app folder");
        }
      else
        log("cannot make ",user.string(),": ",ec.message());
    }
    try {
      step = "reading the archives";
      vfs.addDataFolder(data.string(),{"Projects_compiled","_compiledMesh","_compiledMaterial","_compiledImage","Speedtrees","gui","Music","_compiledAnimation","Sound","Templates","Strings","Speech*","Infos*","Quests*",
                                         "Library"});   // Library: g3.efm, the effects (Fix 495)
      log("archives: ",vfs.archives(),", files: ",vfs.files(),", voices (polish): ",vfs.find("_polish.ogg").size());
      // _compiledPhysic.pak: not decoded yet (the collision shapes of the fight come from the port: the capsules of
      // the people, the meshes of the world). What it holds, by the endings of its files, for the reader to come
      try {
        const fs::path phys = data/"_compiledPhysic.pak";
        if(fs::exists(phys)) {
          g3::Pak pak(phys.string());
          std::map<std::string,size_t> ext;
          for(auto& e:pak.entries()) {
            const auto dot = e.path.find_last_of('.');
            ++ext[dot==std::string::npos ? std::string("(none)") : g3::lowerName(e.path.substr(dot))];
            }
          std::string line;
          for(auto& [k,v]:ext) line += " " + k + " " + std::to_string(v);
          log("_compiledPhysic.pak: ",pak.entries().size()," files:",line," (not read yet: fight shapes from the port)");
          }
        else log("_compiledPhysic.pak: not in Data");
        }
      catch(...) { log("_compiledPhysic.pak: not readable"); }
      took("archives");
      world = std::make_unique<World>(device,vfs);
      took("world (people, items, dialogues)");
      world->onLog = [](const std::string& s){ log(s); };
      if(!world->heroLog.empty())
        log(world->heroLog);
      // the game's own settings (Gothic 3/Ini/ge3.ini, imagequality.ini) and the texture quality of our options
      {
        int quality = 2;
        for(const fs::path s:{userDir/"settings.ini",appDir/"settings.ini"}) {
          if(userDir.empty() && s==userDir/"settings.ini") continue;
          if(FILE* f = std::fopen(s.string().c_str(),"r")) {
            char line[256];
            while(std::fgets(line,sizeof(line),f)!=nullptr)
              if(std::strncmp(line,"textures=",9)==0) quality = std::clamp(std::atoi(line+9),0,2);
            std::fclose(f);
            break;
            }
          }
        world->readGameIni((data.parent_path()/"Ini").string(),quality);
      }
      step = "loading the world";
      world->init();      // the cells load behind the loading screen (Viewer)
      took("world init");
      }
    catch(const std::exception& e) {
      log("error: ",e.what());
      world.reset();
      }
    }

  // the hero begins where the files of the world have his entity (PC_Hero); else at its place written above
  if(world && world->heroStartFound) {
    start    = world->heroStart;
    startYaw = world->heroStartYaw;
    log("hero start: PC_Hero ",std::to_string(int(start.x)),",",std::to_string(int(start.y)),",",std::to_string(int(start.z)),
        " facing ",std::to_string(startYaw));
    }
  else if(world)
    log("hero start: no PC_Hero entity read, its place from the files written in");
  step = "creating the window";
  Viewer viewer(device,world.get(),start,startYaw);
  // the settings too in Gothic3Android (the ones of the app folder copied there once)
  {
    fs::path settings = appDir/"settings.ini";
    if(!userDir.empty()) {
      std::error_code ec;
      const fs::path to = userDir/"settings.ini";
      if(!fs::exists(to,ec) && fs::exists(settings,ec)) fs::copy_file(settings,to,ec);
      settings = to;
      }
    viewer.setSettingsFile(settings.string());
  }
  took("window");
  viewer.setDataDir(data.string());
  if(!userDir.empty())
    viewer.setSaveDir(userDir.string());
  // G3_SHOT="file.png x y z yaw pitch": one frame into a file, then exit (tests)
  if(const char* shot = std::getenv("G3_SHOT")) {
    char  file[512] = {};
    float x=start.x, y=start.y, z=start.z, yaw=0, pitch=-0.15f;
    std::sscanf(shot,"%511s %f %f %f %f %f",file,&x,&y,&z,&yaw,&pitch);
    if(world)
      world->loadAll(Float3{x,y,z});
    viewer.screenshot(file,1280,720,Float3{x,y,z},yaw,pitch);
    log("screenshot: ",std::string(file));
    if(logFile!=nullptr)
      std::fclose(logFile);
    return 0;
    }
  step = "rendering";
  log("rendering");
  if(world)
    viewer.playStartVideos();
  int ret = app.exec();
  if(logFile!=nullptr)
    std::fclose(logFile);
  return ret;
  }
