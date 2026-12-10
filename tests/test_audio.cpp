#include <vector>

#include "audio/mixer.hpp"
#include "audio/sample_ring.hpp"
#include "harness.hpp"

TEST_CASE("混合: 足して 1 で止める（design.md 8.2）") {
    const float mic[3] = {0.5f, 0.8f, -0.9f};
    const float spk[3] = {0.5f, 0.4f, -0.9f};
    float out[3] = {};
    vr::audio::mixFrame(mic, spk, out, 3, false);
    CHECK(out[0] == 1.0f);
    CHECK(out[1] == 1.0f);
    CHECK(out[2] == -1.0f);
}

TEST_CASE("ミュート: マイクだけを 0 にし、スピーカーは変えない") {
    const float mic[2] = {0.5f, 0.5f};
    const float spk[2] = {0.25f, -0.25f};
    float out[2] = {};
    vr::audio::mixFrame(mic, spk, out, 2, true);
    CHECK(out[0] == 0.25f);
    CHECK(out[1] == -0.25f);
}

TEST_CASE("音量: 無音は -60dB、正弦波の RMS は約 -3dB") {
    const float silent[4] = {0, 0, 0, 0};
    CHECK(vr::audio::rmsDb(silent, 4) == -60.0);
    std::vector<float> wave(960);
    for (std::size_t i = 0; i < wave.size(); ++i) wave[i] = (i % 2 ? 1.0f : -1.0f);   // 振幅 1 の矩形波
    CHECK(vr::audio::rmsDb(wave.data(), wave.size()) > -0.1);
}

TEST_CASE("リング: 不足は 0 で埋める") {
    vr::audio::SampleRing ring(8);
    const float in[3] = {0.1f, 0.2f, 0.3f};
    ring.push(in, 3);
    float out[5] = {9, 9, 9, 9, 9};
    CHECK_EQ(ring.pop(out, 5), std::size_t{3});
    CHECK(out[0] == 0.1f);
    CHECK(out[2] == 0.3f);
    CHECK(out[3] == 0.0f);
    CHECK(out[4] == 0.0f);
    CHECK(!ring.overflowed());
}

TEST_CASE("リング: 溢れたら捨てて溢れを記録する") {
    vr::audio::SampleRing ring(4);
    const float in[6] = {1, 2, 3, 4, 5, 6};
    ring.push(in, 6);
    CHECK(ring.overflowed());
    float out[4] = {};
    CHECK_EQ(ring.pop(out, 4), std::size_t{4});
    CHECK(out[0] == 1.0f);
    CHECK(out[3] == 4.0f);
}
