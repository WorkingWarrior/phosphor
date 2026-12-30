#pragma once

// The main loop sleeps between rounds (main/main.cpp) until its next poll or frame is due, or one of these wakes it.
// From an interrupt: a touch, a button.
void Loop_WakeFromIsr();
// From a task: an HTTP request that changed something.
void Loop_Wake();
