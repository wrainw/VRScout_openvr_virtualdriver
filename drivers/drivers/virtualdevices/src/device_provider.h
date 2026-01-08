//============ Copyright (c) Valve Corporation, All rights reserved. ============
#pragma once

#include <memory>

#include "virtual_hmd_driver.h"
#include "virtual_controller_driver.h"
#include "tracker_device_driver.h"
#include "ipc_server.h"
#include "openvr_driver.h"

class VirtualDeviceProvider : public vr::IServerTrackedDeviceProvider
{
public:
    VirtualDeviceProvider();
    virtual ~VirtualDeviceProvider();

    // IServerTrackedDeviceProvider interface
    vr::EVRInitError Init(vr::IVRDriverContext *pDriverContext) override;
    const char *const *GetInterfaceVersions() override;
    void RunFrame() override;
    bool ShouldBlockStandbyMode() override;
    void EnterStandby() override;
    void LeaveStandby() override;
    void Cleanup() override;

private:
    std::unique_ptr<VirtualHMDDriver> hmd_device_;
    std::unique_ptr<VirtualControllerDriver> left_controller_device_;
    std::unique_ptr<VirtualControllerDriver> right_controller_device_;
    std::vector< std::unique_ptr< MyTrackerDeviceDriver > > my_tracker_devices_;
    std::unique_ptr<IPCServer> ipc_server_;
};
