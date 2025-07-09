//============ Copyright (c) Valve Corporation, All rights reserved. ============
#include "device_provider.h"
#include "driverlog.h"

VirtualDeviceProvider::VirtualDeviceProvider()
{
}

VirtualDeviceProvider::~VirtualDeviceProvider()
{
}

vr::EVRInitError VirtualDeviceProvider::Init(vr::IVRDriverContext *pDriverContext)
{
    // Initialize the driver context
    VR_INIT_SERVER_DRIVER_CONTEXT(pDriverContext);

    // Initialize driver log
    if (vr::VRDriverLog() == nullptr)
    {
        return vr::VRInitError_Driver_Failed;
    }
    
    DriverLog("Initializing VirtualDevices Driver");

    // Create our virtual devices
    hmd_device_ = std::make_unique<VirtualHMDDriver>();
    left_controller_device_ = std::make_unique<VirtualControllerDriver>(vr::TrackedControllerRole_LeftHand);
    right_controller_device_ = std::make_unique<VirtualControllerDriver>(vr::TrackedControllerRole_RightHand);

    // Add HMD to SteamVR
    if (!vr::VRServerDriverHost()->TrackedDeviceAdded(
            hmd_device_->GetSerialNumber().c_str(), 
            vr::TrackedDeviceClass_HMD, 
            hmd_device_.get()))
    {
        DriverLog("Failed to add HMD to SteamVR");
        return vr::VRInitError_Driver_Failed;
    }

    // Add left controller to SteamVR
    if (!vr::VRServerDriverHost()->TrackedDeviceAdded(
            left_controller_device_->GetSerialNumber().c_str(), 
            vr::TrackedDeviceClass_Controller, 
            left_controller_device_.get()))
    {
        DriverLog("Failed to add left controller to SteamVR");
        return vr::VRInitError_Driver_Failed;
    }

    // Add right controller to SteamVR
    if (!vr::VRServerDriverHost()->TrackedDeviceAdded(
            right_controller_device_->GetSerialNumber().c_str(), 
            vr::TrackedDeviceClass_Controller, 
            right_controller_device_.get()))
    {
        DriverLog("Failed to add right controller to SteamVR");
        return vr::VRInitError_Driver_Failed;
    }

    // Initialize IPC server
    ipc_server_ = std::make_unique<IPCServer>(
        hmd_device_.get(), 
        left_controller_device_.get(), 
        right_controller_device_.get());
    
    if (!ipc_server_->Start())
    {
        DriverLog("Failed to start IPC server");
        return vr::VRInitError_Driver_Failed;
    }

    DriverLog("VirtualDevices Driver initialized successfully");
    return vr::VRInitError_None;
}

const char *const *VirtualDeviceProvider::GetInterfaceVersions()
{
    return vr::k_InterfaceVersions;
}

void VirtualDeviceProvider::RunFrame()
{
    // Process any pending IPC messages
    if (ipc_server_)
    {
        ipc_server_->ProcessMessages();
    }

    // Update device states
    if (hmd_device_)
    {
        hmd_device_->RunFrame();
    }

    if (left_controller_device_)
    {
        left_controller_device_->RunFrame();
    }

    if (right_controller_device_)
    {
        right_controller_device_->RunFrame();
    }

    // Process SteamVR events
    vr::VREvent_t vrevent{};
    while (vr::VRServerDriverHost()->PollNextEvent(&vrevent, sizeof(vr::VREvent_t)))
    {
        if (hmd_device_)
        {
            hmd_device_->ProcessEvent(vrevent);
        }

        if (left_controller_device_)
        {
            left_controller_device_->ProcessEvent(vrevent);
        }

        if (right_controller_device_)
        {
            right_controller_device_->ProcessEvent(vrevent);
        }
    }
}

bool VirtualDeviceProvider::ShouldBlockStandbyMode()
{
    return false;
}

void VirtualDeviceProvider::EnterStandby()
{
    DriverLog("VirtualDevices Driver entering standby");
}

void VirtualDeviceProvider::LeaveStandby()
{
    DriverLog("VirtualDevices Driver leaving standby");
}

void VirtualDeviceProvider::Cleanup()
{
    DriverLog("VirtualDevices Driver cleaning up");
    
    // Stop IPC server first
    if (ipc_server_)
    {
        ipc_server_->Stop();
        ipc_server_.reset();
    }

    // Clean up devices
    hmd_device_.reset();
    left_controller_device_.reset();
    right_controller_device_.reset();
}
