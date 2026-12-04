#pragma once

#include <Tempest/Device>
#include <Tempest/Encoder>
#include <Tempest/CommandBuffer>
#include <Tempest/RenderPipeline>
#include <Tempest/StorageBuffer>
#include <Tempest/Attachment>
#include <Tempest/SoundDevice>
#include <Tempest/SoundEffect>

#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Bink { class Video; class Frame; }

// A Bink video of the game (Data/Video/*.bik): the frames turned to RGB on the GPU into an image, the sound
// through the sound device. The decoder: lib/bink (from OpenGothic).
class VideoPlayer {
  public:
    VideoPlayer(Tempest::Device& device, Tempest::SoundDevice* sound);
    ~VideoPlayer();

    bool open(const std::string& file);   // false: missing or not readable
    void close();
    bool playing() const { return vid!=nullptr && !done; }
    // the frames that are due now: decoded; the last one drawn into image() (framesInFlight: buffers per frame)
    void update(Tempest::Encoder<Tempest::CommandBuffer>& enc, uint8_t frameId, const Tempest::RenderPipeline& pso);
    const Tempest::Attachment& image() const { return img; }
    bool hasImage() const { return !img.isEmpty() && shown; }
    uint32_t width() const { return w; }
    uint32_t height() const { return h; }

  private:
    struct Input;
    struct Audio;
    struct Queue {
      std::mutex         sync;
      std::vector<float> samples;
      };
    Tempest::Device&                   device;
    Tempest::SoundDevice*              sound = nullptr;
    std::unique_ptr<Input>             in;
    std::unique_ptr<Bink::Video>       vid;
    std::vector<std::shared_ptr<Queue>> queues;
    std::vector<Tempest::SoundEffect>  voices;
    Tempest::Attachment                img, retired[2];
    Tempest::StorageBuffer             staging[2];
    uint64_t                           start = 0;
    uint32_t                           w = 0, h = 0;
    bool                               done = false, shown = false;
  };
