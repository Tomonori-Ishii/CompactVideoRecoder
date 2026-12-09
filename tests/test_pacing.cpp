#include <string>

#include "app/cpu_pacing.hpp"
#include "harness.hpp"
#include "storage/state_file.hpp"

TEST_CASE("CPU 使用率は全コア数で割った値（全体基準）") {
    // 1 秒間に 0.5 秒分の CPU を使い、4 コアなら全体で 12.5%
    CHECK_EQ(vr::pacing::cpuPercent(0.5, 1.0, 4), 12.5);
    CHECK_EQ(vr::pacing::cpuPercent(0.0, 1.0, 4), 0.0);
    CHECK_EQ(vr::pacing::cpuPercent(0.5, 0.0, 4), 0.0);   // 区間が 0 なら 0
}

TEST_CASE("10% を超えたら一段下げ、戻さない（設計 6.3 章）") {
    using vr::pacing::nextLevel;
    CHECK_EQ(nextLevel(0, 9.9), 0);      // 上限以下は変えない
    CHECK_EQ(nextLevel(0, 10.0), 0);     // ちょうど 10% は超えていない
    CHECK_EQ(nextLevel(0, 10.1), 1);     // 10 → 8fps
    CHECK_EQ(nextLevel(1, 50.0), 2);     // 8 → 5fps
    CHECK_EQ(nextLevel(2, 99.0), 2);     // 5fps より下には行かない
    CHECK_EQ(nextLevel(1, 1.0), 1);      // 下がったあとは、低くても戻さない（段は変えない）
}

TEST_CASE("1 フレームの長さは時間の単位（40）で整数になる") {
    CHECK_EQ(vr::pacing::frameStepTicks(10), 4);
    CHECK_EQ(vr::pacing::frameStepTicks(8), 5);
    CHECK_EQ(vr::pacing::frameStepTicks(5), 8);
}

TEST_CASE("state.json に fps と変更の記録を書く（設計 6.3 章）") {
    vr::StateInfo info;
    info.state = "stopping";
    info.fps = 5;
    info.fpsChanges = {{1200, 8}, {3600, 5}};
    const std::string json = vr::toJson(info);
    CHECK_EQ(json.find("\"fps\": 5") != std::string::npos, true);
    CHECK_EQ(json.find("\"fpsChanges\": [[1200, 8], [3600, 5]]") != std::string::npos, true);
}
