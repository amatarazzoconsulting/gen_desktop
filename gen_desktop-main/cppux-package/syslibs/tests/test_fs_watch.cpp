#include "../plugins/fs/backend.cpp"

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

int main() {
  namespace fs = std::filesystem;
  using namespace std::chrono_literals;

  const auto directory = fs::temp_directory_path() /
    ("cppux-fs-watch-" + std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count()));
  const auto file = directory / "created.txt";
  fs::create_directories(directory);

  {
    auto startup_watcher = do_watch(directory.string(), [](cppux::abi::value) {});
    if (!startup_watcher.get("ok").as_bool()) {
      std::cerr << "filesystem watcher did not start during immediate teardown test\n";
      std::error_code error;
      fs::remove_all(directory, error);
      return 1;
    }
  }

  std::mutex mutex;
  std::condition_variable changed;
  unsigned file_events = 0;
  cppux::sys::event_sink sink = [&](cppux::abi::value event) {
    const auto path = event.get("path").as_str();
    if (path.find("created.txt") != std::string::npos) {
      std::lock_guard<std::mutex> lock(mutex);
      ++file_events;
      changed.notify_one();
    }
  };

  bool watch_started = false;
  {
    auto watcher = do_watch(directory.string(), std::move(sink));
    watch_started = watcher.get("ok").as_bool();
    if (watch_started) {
      std::this_thread::sleep_for(250ms);
      std::ofstream output(file);
      output << "watch";
      output.close();

      std::unique_lock<std::mutex> lock(mutex);
      changed.wait_for(lock, 10s, [&] { return file_events > 0; });
    }
  }

  unsigned initial_events = 0;
  {
    std::lock_guard<std::mutex> lock(mutex);
    initial_events = file_events;
  }
  {
    std::ofstream output(directory / "after-stop.txt");
    output << "stopped";
  }
  std::this_thread::sleep_for(500ms);
  std::error_code error;
  fs::remove_all(directory, error);
  if (!watch_started) {
    std::cerr << "filesystem watcher did not start\n";
    return 1;
  }
  if (initial_events == 0) {
    std::cerr << "filesystem watcher did not report the created file\n";
    return 1;
  }
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (file_events != initial_events) {
      std::cerr << "filesystem watcher remained active after its handle was released\n";
      return 1;
    }
  }
  return 0;
}
