#include "video.h"

#include <Tempest/Application>
#include <Tempest/Log>

#include <algorithm>
#include <cstring>

#include "bink/video.h"

using namespace Tempest;

struct VideoPlayer::Input : Bink::Video::Input {
  std::ifstream f;
  explicit Input(const std::string& file):f(file,std::ios::binary) {}
  void read(void* dest, size_t count) override {
    f.read(reinterpret_cast<char*>(dest),std::streamsize(count));
    if(size_t(f.gcount())!=count) throw std::runtime_error("video: end of file");
    }
  void seek(size_t pos) override { f.clear(); f.seekg(std::streamoff(pos),std::ios::beg); }
  void skip(size_t count) override { f.seekg(std::streamoff(count),std::ios::cur); }
  };

// the sound of a track: the decoded samples waiting, handed to the sound device as it asks
struct VideoPlayer::Audio : SoundProducer {
  std::shared_ptr<Queue> q;
  size_t                 channels;
  Audio(std::shared_ptr<Queue> q, uint16_t rate, bool mono):SoundProducer(rate,mono ? 1 : 2),q(std::move(q)),channels(mono ? 1 : 2) {}
  void renderSound(int16_t* out, size_t n) override {
    n *= channels;
    std::lock_guard<std::mutex> g(q->sync);
    const size_t have = std::min(n,q->samples.size());
    for(size_t i=0; i<have; ++i) {
      const float v = std::clamp(q->samples[i],-1.f,1.f);
      out[i] = int16_t(v*32767.f);
      }
    for(size_t i=have; i<n; ++i)
      out[i] = 0;
    q->samples.erase(q->samples.begin(),q->samples.begin()+std::ptrdiff_t(have));
    }
  };

VideoPlayer::VideoPlayer(Device& device, SoundDevice* sound):device(device),sound(sound) {}

VideoPlayer::~VideoPlayer() {
  close();
  }

bool VideoPlayer::open(const std::string& file) {
  close();
  try {
    in = std::make_unique<Input>(file);
    if(!in->f)
      { in.reset(); return false; }
    vid = std::make_unique<Bink::Video>(in.get());
    }
  catch(const std::exception& e) {
    Log::e("video ",file,": ",e.what());
    vid.reset();
    in.reset();
    return false;
    }
  if(sound!=nullptr) {
    for(size_t i=0; i<vid->audioCount(); ++i) {
      auto& a = vid->audio(uint8_t(i));
      auto q  = std::make_shared<Queue>();
      queues.push_back(q);
      voices.push_back(sound->load(std::unique_ptr<SoundProducer>(new Audio(q,a.sampleRate,a.isMono))));
      voices.back().play();
      }
    }
  start = Application::tickCount();
  done  = vid->frameCount()==0;
  shown = false;
  return true;
  }

void VideoPlayer::close() {
  voices.clear();
  queues.clear();
  vid.reset();
  in.reset();
  done = true;
  shown = false;
  }

void VideoPlayer::update(Encoder<CommandBuffer>& enc, uint8_t frameId, const RenderPipeline& pso) {
  if(vid==nullptr || done)
    return;
  // the frames due by now (from the frame rate); behind by more than a few: the rest next time
  const auto& fr = vid->fps();
  const uint64_t ms = Application::tickCount()-start;
  const size_t due = size_t(ms*fr.num/(1000ull*std::max<uint32_t>(1,fr.den)));
  const Bink::Frame* f = nullptr;
  int n = 0;
  try {
    while(vid->currentFrame()<=due && vid->currentFrame()<vid->frameCount() && n<3) {
      f = &vid->nextFrame();
      for(size_t i=0; i<queues.size() && i<f->audioCount(); ++i) {
        auto& s = f->audio(uint8_t(i)).samples;
        std::lock_guard<std::mutex> g(queues[i]->sync);
        queues[i]->samples.insert(queues[i]->samples.end(),s.begin(),s.end());
        }
      ++n;
      }
    }
  catch(const std::exception& e) {
    Log::e("video: ",e.what());
    done = true;
    return;
    }
  if(vid->currentFrame()>=vid->frameCount()) {
    // the end: when its sound has played out too
    bool left = false;
    for(auto& q:queues) { std::lock_guard<std::mutex> g(q->sync); if(q->samples.size()>2048) left = true; }
    if(!left && f==nullptr) done = true;
    }
  if(f==nullptr)
    return;
  w = f->width();
  h = f->height();
  if(img.isEmpty() || uint32_t(img.w())!=w || uint32_t(img.h())!=h) {
    retired[frameId%2] = std::move(img);   // the last frames in flight may still show the old one
    img = device.attachment(TextureFormat::RGBA8,w,h);
    }
  auto align = [](size_t s, size_t a) { return (s+a-1) & ~(a-1); };
  const size_t a = std::max<size_t>(device.properties().ssbo.offsetAlign,4);
  auto& Y = f->plane(0); auto& U = f->plane(1); auto& V = f->plane(2);
  const size_t sy = align(size_t(h)*Y.stride(),a), su = align(size_t(h/2)*U.stride(),a), sv = align(size_t(h/2)*V.stride(),a);
  auto& st = staging[frameId%2];
  if(st.byteSize()!=sy+su+sv)
    st = device.ssbo(BufferHeap::Upload,Uninitialized,sy+su+sv);
  st.update(Y.data(),0,size_t(h)*Y.stride());
  st.update(U.data(),sy,size_t(h/2)*U.stride());
  st.update(V.data(),sy+su,size_t(h/2)*V.stride());
  struct Push { uint32_t y, u, v; } push = {Y.stride(),U.stride(),V.stride()};
  enc.setFramebuffer({{img,Vec4(0,0,0,1),Tempest::Preserve}});
  enc.setPushData(push);
  enc.setBinding(0,st,0);
  enc.setBinding(1,st,sy);
  enc.setBinding(2,st,sy+su);
  enc.setPipeline(pso);
  enc.draw(nullptr,0,3);
  shown = true;
  }
