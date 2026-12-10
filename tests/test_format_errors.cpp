#include <cstdint>
#include <string>

#include "app/errors.hpp"
#include "app/format.hpp"
#include "strings.hpp"
#include "harness.hpp"

TEST_CASE("経過時間の書式（F-007）") {
    CHECK_EQ(vr::formatElapsedMs(0), std::string("0:00:00.0"));
    CHECK_EQ(vr::formatElapsedMs(62700), std::string("0:01:02.7"));
    CHECK_EQ(vr::formatElapsedMs(3600000), std::string("1:00:00.0"));
    CHECK_EQ(vr::formatElapsedMs(3599999), std::string("0:59:59.9"));
    CHECK_EQ(vr::formatElapsedMs(-5), std::string("0:00:00.0"));
}

TEST_CASE("dB とバーの割合（F-008、F-009）") {
    CHECK_EQ(vr::dbFromRms(0.0), -60.0);
    CHECK_EQ(vr::dbFromRms(1.0), 0.0);
    CHECK_EQ(vr::dbFromRms(1e-12), -60.0);
    CHECK_EQ(vr::formatDb(-17.64), std::string("-17.6 dB"));
    CHECK_EQ(vr::formatDb(-60.0), std::string("-60.0 dB"));
    CHECK_EQ(vr::meterPercent(-60.0), 0.0);
    CHECK_EQ(vr::meterPercent(0.0), 100.0);
    CHECK_EQ(vr::meterPercent(-30.0), 50.0);
}

TEST_CASE("エラーの文言（F-012、F-033）") {
    CHECK_EQ(vr::errorMessage(vr::RecorderError::MicDenied),
             std::string(vr::text::kErrMicDenied));
    CHECK_EQ(vr::errorMessage(vr::RecorderError::NoMicDevices),
             std::string(vr::text::kErrNoMicDevices));
    CHECK_EQ(vr::errorMessage(vr::RecorderError::CaptureDenied),
             std::string(vr::text::kErrCaptureDenied));
    CHECK_EQ(vr::errorMessage(vr::RecorderError::Other, "x"),
             std::string(vr::text::kErrOtherPrefix) + "x");
}

TEST_CASE("省略記号（UTF-8 の文字数で数える）") {
    CHECK_EQ(vr::truncateWithEllipsis("あいうえお", 3), std::string("あい…"));
    CHECK_EQ(vr::truncateWithEllipsis("あいう", 3), std::string("あいう"));
    CHECK_EQ(vr::truncateWithEllipsis("abcdef", 4), std::string("abc…"));
    CHECK_EQ(vr::truncateWithEllipsis("abc", 0), std::string(""));
}
