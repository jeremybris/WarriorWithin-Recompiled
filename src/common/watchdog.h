// What a report needs that the game cannot say for itself: which release wrote the log, and where every thread was
// when the picture stopped.
#pragma once

namespace watchdog {

void Init();   // GameInfo::init: logs the version, starts the watch
void Frame();  // each frame the game shows

}  // namespace watchdog
