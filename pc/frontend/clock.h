// clock.h: the program's clock, for main.cpp and ui.cpp.
#pragma once

// (tests, --record) The time shown while the pictures go to a file: it stands still but for each
// picture written, however long that takes. Below zero: the real clock.
inline double recordClock = -1;
