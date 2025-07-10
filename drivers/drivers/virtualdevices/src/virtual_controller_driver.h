//============ Copyright (c) Valve Corporation, All rights reserved. ============
#pragma once

#include <array>
#include <string>
#include <atomic>
#include <thread>
#include <mutex>

#include "openvr_driver.h"

// Controller input components
enum VirtualControllerComponent
{
    MyComponent_a_touch = 0,
    MyComponent_a_click = 1,
    MyComponent_trigger_click = 2,
    MyComponent_trigger_value = 3,
    MyComponent_grip_click = 4,
    MyComponent_system_click = 5,
    MyComponent_menu_click = 6,
    MyComponent_haptic = 7,
    MyComponent_MAX
};

//-----------------------------------------------------------------------------
// Purpose: Represents a virtual controller device that can be controlled externally
//-----------------------------------------------------------------------------
class VirtualControllerDriver : public vr::ITrackedDeviceServerDriver
{
public:
    VirtualControllerDriver(vr::ETrackedControllerRole role);
    virtual ~VirtualControllerDriver();

    // ITrackedDeviceServerDriver interface
    vr::EVRInitError Activate(uint32_t unObjectId) override;
    void EnterStandby() override;
    void *GetComponent(const char *pchComponentNameAndVersion) override;
    void DebugRequest(const char *pchRequest, char *pchResponseBuffer, uint32_t unResponseBufferSize) override;
    vr::DriverPose_t GetPose() override;
    void Deactivate() override;

    // Custom methods
    const std::string &GetSerialNumber() const;
    uint32_t GetDeviceIndex() const { return controller_index_; }
    bool IsActive() const { return is_active_; }
    void RunFrame();
    void ProcessEvent(const vr::VREvent_t &vrevent);
    
    // Methods for external control
    void UpdatePose(const vr::HmdQuaternion_t &orientation, const vr::HmdVector3d_t &position, 
                   const vr::HmdVector3d_t &velocity = {0, 0, 0}, 
                   const vr::HmdVector3d_t &angularVelocity = {0, 0, 0});
                   
    void UpdateButtonState(VirtualControllerComponent component, bool state);
    void UpdateAnalogValue(VirtualControllerComponent component, float value);

private:
    std::atomic<vr::TrackedDeviceIndex_t> controller_index_;
    vr::ETrackedControllerRole controller_role_;
    
    std::string model_number_;
    std::string serial_number_;
    
    std::array<vr::VRInputComponentHandle_t, MyComponent_MAX> input_handles_;
    
    std::atomic<bool> is_active_;
    
    // Pose data with mutex for thread safety
    std::mutex pose_mutex_;
    vr::DriverPose_t current_pose_;
    
    // Thread for pose updates
    std::thread pose_update_thread_;
    void PoseUpdateThread();
    
    // Button and analog state with mutex for thread safety
    std::mutex input_mutex_;
    std::array<bool, MyComponent_MAX> button_states_;
    std::array<float, MyComponent_MAX> analog_values_;
};
