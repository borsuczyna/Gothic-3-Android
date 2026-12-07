#include "performance.h"

#include <cstdio>
#include <limits>
#include <string>

#if defined(__ANDROID__)
#include <jni.h>
namespace performance {
extern "C" JNIEXPORT void JNICALL Java_org_gothic3_android_GameActivity_onBatteryTemperature(JNIEnv*, jclass, jint);
}
#endif

int main() {
  performance::Frames f;
  for(int i=0; i<95; ++i) f.frame(16);
  for(int i=0; i<5; ++i) f.frame(80);
  f.stream(2500,true);
  f.stream(500,false);
  if(f.count!=100 || f.elapsedMs!=1920 || f.percentile(95)!=16 || f.percentile(99)!=80 ||
     f.over33!=5 || f.over50!=5 || f.maxMs!=80 || f.loadedCells!=1 ||
     f.streamUs!=3000 || f.streamMaxUs!=2500) {
    std::fprintf(stderr,"frame or streaming statistics are incorrect\n");
    return 1;
    }
  const std::string report = f.report();
  if(report.find("fps=52.1")==std::string::npos ||
     report.find("stream_update_ms=3.0")==std::string::npos) {
    std::fprintf(stderr,"profile report is incorrect: %s\n",report.c_str());
    return 1;
    }
  f.frame(1300);
  if(f.maxMs!=1300 || f.percentile(100)!=1000 ||
     f.report().find("percentiles capped")==std::string::npos) {
    std::fprintf(stderr,"long frame or histogram cap is incorrect\n");
    return 1;
    }
  performance::Frames empty;
  if(empty.report()!="profile: no gameplay frame samples") return 1;
#if defined(__linux__)
  const auto mem = performance::readMemory();
  if(mem.rssKiB<=0 || mem.peakKiB<mem.rssKiB) {
    std::fprintf(stderr,"process memory is unavailable or invalid\n");
    return 1;
    }
#endif
#if defined(__ANDROID__)
  performance::Java_org_gothic3_android_GameActivity_onBatteryTemperature(nullptr,nullptr,382);
  if(performance::deviceReport().find("battery_temp_c=38.2")==std::string::npos) {
    std::fprintf(stderr,"battery temperature conversion is incorrect\n");
    return 1;
    }
  performance::Java_org_gothic3_android_GameActivity_onBatteryTemperature(nullptr,nullptr,std::numeric_limits<int>::min());
  if(performance::deviceReport().find("battery_temp_c=unavailable")==std::string::npos) return 1;
#endif
  std::puts("performance checks passed");
  }
