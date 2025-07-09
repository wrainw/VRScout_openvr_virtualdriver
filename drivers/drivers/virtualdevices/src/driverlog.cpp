//============ Copyright (c) Valve Corporation, All rights reserved. ============
#include "driverlog.h"

#include <stdio.h>
#include <stdarg.h>
#include "openvr_driver.h"

static vr::IVRDriverLog *s_pLogFile = nullptr;

bool InitDriverLog(vr::IVRDriverLog *pDriverLog)
{
    if (s_pLogFile)
        return false;
    s_pLogFile = pDriverLog;
    return true;
}

void CleanupDriverLog()
{
    s_pLogFile = nullptr;
}

void DriverLog(const char *pchFormat, ...)
{
    if (!s_pLogFile)
        return;

    char buf[1024];
    va_list args;
    va_start(args, pchFormat);
    vsnprintf_s(buf, sizeof(buf), pchFormat, args);
    va_end(args);

    s_pLogFile->Log(buf);
}
