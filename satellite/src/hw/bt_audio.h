#pragma once
#include <atomic>
#include <thread>
#include <mutex>
#include <deque>
#include <string>
#include <cstdint>
namespace cs {
class BtAudio {
 public:
  ~BtAudio();
  enum class Command { Toggle, Play, Pause, Next, Previous };
  bool playing() const { return playing_; }
  bool routed() const { return routed_; }
  bool connected() const { return connected_; }
  void command(Command cmd);
  void start(float volume);
  void volume(float v);
  int changed() { return remote_.exchange(-1); }
 private:
  void run();
  std::thread worker_;
  std::atomic<bool> stop_{false};
  std::atomic<int> local_{-1},remote_{-1},level_{0};
  std::atomic<bool> playing_{false}, routed_{false};
  std::atomic<bool> connected_{false};
  std::mutex queue_mu_;
  std::deque<Command> queue_;
};
}
