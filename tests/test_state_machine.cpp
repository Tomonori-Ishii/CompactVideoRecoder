#include "app/state_machine.hpp"
#include "harness.hpp"

using vr::RecEvent;
using vr::RecState;

TEST_CASE("状態遷移（design.md 4 章）") {
    CHECK(vr::nextState(RecState::Idle, RecEvent::Start) == RecState::Recording);
    CHECK(vr::nextState(RecState::Recording, RecEvent::Pause) == RecState::Paused);
    CHECK(vr::nextState(RecState::Paused, RecEvent::Resume) == RecState::Recording);
    CHECK(vr::nextState(RecState::Recording, RecEvent::Stop) == RecState::Stopping);
    CHECK(vr::nextState(RecState::Paused, RecEvent::Stop) == RecState::Stopping);
    CHECK(vr::nextState(RecState::Stopping, RecEvent::StopFinished) == RecState::Idle);
    CHECK(vr::nextState(RecState::Stopping, RecEvent::StopFailed) == RecState::Idle);
}

TEST_CASE("連打や不正な操作は無視される（F-017、F-020）") {
    CHECK(!vr::nextState(RecState::Recording, RecEvent::Start).has_value());
    CHECK(!vr::nextState(RecState::Idle, RecEvent::Pause).has_value());
    CHECK(!vr::nextState(RecState::Idle, RecEvent::Stop).has_value());
    CHECK(!vr::nextState(RecState::Stopping, RecEvent::Pause).has_value());
}

TEST_CASE("ボタンの有効・無効（design.md 2.1、F-041）") {
    auto idle = vr::enablementFor(RecState::Idle);
    CHECK(idle.start);
    CHECK(!idle.stop);
    CHECK(idle.micSelect);
    CHECK(idle.mute);   // 待機中もミュートを押せる（#3）

    auto rec = vr::enablementFor(RecState::Recording);
    CHECK(!rec.start);
    CHECK(rec.pauseResume);
    CHECK(rec.stop);
    CHECK(rec.mute);
    CHECK(!rec.micSelect);

    auto paused = vr::enablementFor(RecState::Paused);
    CHECK(paused.micSelect);   // 一時停止中はマイクを切り替えられる（#4）
    CHECK(paused.mute);

    auto stopping = vr::enablementFor(RecState::Stopping);
    CHECK(!stopping.start);
    CHECK(!stopping.stop);
    CHECK(!stopping.pauseResume);
}
