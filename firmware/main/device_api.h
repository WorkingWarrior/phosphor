#pragma once

// The UI task's side of DeviceApi (src/core/DeviceApi.h), called from the main loop in main.cpp.

void DeviceApi_Run();      // runs the commands queued by other tasks
void DeviceApi_Publish();  // publishes the state /status reports, when it changed
