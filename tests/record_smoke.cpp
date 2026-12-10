// 実機で録画を試す（DISPLAY と音声サーバーが必要）。使い方: vr_record_smoke [秒数]
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "app/recorder.hpp"

int main(int argc, char** argv) {
    const int seconds = argc > 1 ? std::atoi(argv[1]) : 5;
    vr::Recorder rec;
    vr::RecordOptions opt;
    vr::RecorderError err{};
    std::string detail;
    if (!rec.start(opt, err, detail)) {
        std::printf("start failed: %s (%s)\n", vr::errorMessage(err, detail).c_str(), detail.c_str());
        return 1;
    }
    std::printf("recording to %s, encoder=%s, speaker=%d\n", rec.recordingDir().c_str(),
                rec.encoderName().c_str(), rec.speakerAvailable() ? 1 : 0);
    std::fflush(stdout);
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    std::printf("frames=%llu level=%.1f dB\n", static_cast<unsigned long long>(rec.framesRecorded()), rec.levelDb());

    std::filesystem::path saved;
    if (!rec.stop(err, detail, saved)) {
        std::printf("stop failed: %s (%s)\n", vr::errorMessage(err, detail).c_str(), detail.c_str());
        return 2;
    }
    std::printf("saved: %s\n", saved.c_str());
    return 0;
}
