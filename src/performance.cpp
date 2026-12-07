#include "performance.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <limits>
#include <sstream>

#if defined(__ANDROID__)
#include <dlfcn.h>
#include <jni.h>
#endif

namespace performance {

void Frames::frame(uint64_t ms) {
  ++count;
  elapsedMs += ms;
  ++histogram[size_t(std::min<uint64_t>(ms,1000))];
  if(ms>33) ++over33;
  if(ms>50) ++over50;
  maxMs = std::max(maxMs,ms);
  }

void Frames::stream(uint64_t us, bool loaded) {
  streamUs += us;
  streamMaxUs = std::max(streamMaxUs,us);
  if(loaded) ++loadedCells;
  }

uint32_t Frames::percentile(unsigned percent) const {
  if(count==0) return 0;
  const uint64_t threshold = (count*std::min(percent,100u)+99)/100;
  uint64_t cumulative = 0;
  for(size_t i=0; i<histogram.size(); ++i) {
    cumulative += histogram[i];
    if(cumulative>=threshold) return uint32_t(i);
    }
  return 1000;
  }

std::string Frames::report() const {
  if(count==0 || elapsedMs==0) return "profile: no gameplay frame samples";
  std::ostringstream s;
  s.precision(1);
  s << std::fixed << "profile: frames=" << count << " window_ms=" << elapsedMs
    << " fps=" << (1000.0*double(count)/double(elapsedMs))
    << " frame_ms_p95=" << percentile(95) << " p99=" << percentile(99)
    << " max=" << maxMs << " over33=" << over33 << " over50=" << over50
    << " stream_cells=" << loadedCells << " stream_update_ms=" << double(streamUs)/1000.0
    << " stream_max_ms=" << double(streamMaxUs)/1000.0;
  if(maxMs>=1000) s << " (percentiles capped at 1000 ms)";
  return s.str();
  }

Memory readMemory() {
  Memory result;
#if defined(__linux__)
  std::ifstream f("/proc/self/status");
  std::string line;
  while(std::getline(f,line)) {
    std::istringstream s(line);
    std::string key, unit;
    int64_t value = -1;
    if(s >> key >> value >> unit && unit=="kB") {
      if(key=="VmRSS:") result.rssKiB = value;
      if(key=="VmHWM:") result.peakKiB = value;
      }
    }
#endif
  return result;
  }

#if defined(__ANDROID__)
namespace {
std::atomic<int> batteryTenths{std::numeric_limits<int>::min()};
std::atomic<int64_t> batteryAtMs{0};
int64_t monotonicMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
  }

struct Thermal {
  using Acquire = void* (*)();
  using Release = void (*)(void*);
  using Status = int (*)(void*);
  void* library = nullptr;
  void* manager = nullptr;
  Release release = nullptr;
  Status status = nullptr;
  Thermal() {
    library = dlopen("libandroid.so",RTLD_NOW | RTLD_LOCAL);
    if(!library) return;
    auto acquire = reinterpret_cast<Acquire>(dlsym(library,"AThermal_acquireManager"));
    release = reinterpret_cast<Release>(dlsym(library,"AThermal_releaseManager"));
    status = reinterpret_cast<Status>(dlsym(library,"AThermal_getCurrentThermalStatus"));
    if(acquire && release && status) manager = acquire();
    }
  ~Thermal() {
    if(manager) release(manager);
    if(library) dlclose(library);
    }
  };
}

extern "C" JNIEXPORT void JNICALL
Java_org_gothic3_android_GameActivity_onBatteryTemperature(JNIEnv*, jclass, jint tenths) {
  batteryAtMs.store(monotonicMs());
  batteryTenths.store(tenths);
  }
#endif

std::string deviceReport() {
  const Memory memory = readMemory();
  std::ostringstream s;
  s << "profile: process_rss_kib=";
  if(memory.rssKiB>=0) s << memory.rssKiB; else s << "unavailable";
  s << " process_peak_rss_kib=";
  if(memory.peakKiB>=0) s << memory.peakKiB; else s << "unavailable";
#if defined(__ANDROID__)
  static Thermal thermal;
  s << " android_thermal_status=";
  const int status = thermal.manager ? thermal.status(thermal.manager) : -1;
  if(status>=0 && status<=6) s << status; else s << "unavailable";
  s << " battery_temp_c=";
  const int temp = batteryTenths.load();
  if(temp!=std::numeric_limits<int>::min()) {
    s.precision(1);
    s << std::fixed << double(temp)/10.0 << " battery_sample_age_s="
      << std::max<int64_t>(0,monotonicMs()-batteryAtMs.load())/1000;
    }
  else s << "unavailable";
#else
  s << " android_thermal_status=unavailable battery_temp_c=unavailable";
#endif
  return s.str();
  }

}
