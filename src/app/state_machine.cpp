#include "app/state_machine.hpp"

namespace vr {

std::optional<RecState> nextState(RecState state, RecEvent event) {
    switch (state) {
        case RecState::Idle:
            if (event == RecEvent::Start) return RecState::Recording;
            return std::nullopt;
        case RecState::Recording:
            if (event == RecEvent::Pause) return RecState::Paused;
            if (event == RecEvent::Stop) return RecState::Stopping;
            return std::nullopt;
        case RecState::Paused:
            if (event == RecEvent::Resume) return RecState::Recording;
            if (event == RecEvent::Stop) return RecState::Stopping;
            return std::nullopt;
        case RecState::Stopping:
            if (event == RecEvent::StopFinished || event == RecEvent::StopFailed) {
                return RecState::Idle;
            }
            return std::nullopt;
    }
    return std::nullopt;
}

Enablement enablementFor(RecState state) {
    switch (state) {
        case RecState::Idle:
            return {true, false, false, false, true};
        case RecState::Recording:
            return {false, true, true, true, false};
        case RecState::Paused:
            return {false, true, true, true, false};
        case RecState::Stopping:
            return {false, false, false, false, false};
    }
    return {false, false, false, false, false};
}

}  // namespace vr
