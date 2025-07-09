//============ Copyright (c) Valve Corporation, All rights reserved. ============
#pragma once

#include "openvr_driver.h"

// Initialize the driver log with the provided driver log interface
bool InitDriverLog(vr::IVRDriverLog *pDriverLog);

// Clean up the driver log
void CleanupDriverLog();

// Log a message to the driver log
void DriverLog(const char *pchFormat, ...);
