//============ Copyright (c) Valve Corporation, All rights reserved. ============
#pragma once

#include <array>
#include <string>
#include <atomic>
#include <thread>
#include <mutex>

#include "openvr_driver.h"

// Forward declarations
class IPCServer;

struct VirtualHMDDisplayConfig
{
    int32_t window_x;
    int32_t window_y;
    int32_t window_width;
    int32_t window_height;
    int32_t render_width;
    int32_t render_height;
};

class VirtualHMDDisplayComponent : public vr::IVRDisplayComponent
{
public:
    explicit VirtualHMDDisplayComponent(const VirtualHMDDisplayConfig &config);

    // IVRDisplayComponent interface
    bool IsDisplayOnDesktop() override;
    bool IsDisplayRealDisplay() override;
    void GetRecommendedRenderTargetSize(uint32_t *pnWidth, uint32_t *pnHeight) override;
    void GetEyeOutputViewport(vr::EVREye eEye, uint32_t *pnX, uint32_t *pnY, uint32_t *pnWidth, uint32_t *pnHeight) override;
    void GetProjectionRaw(vr::EVREye eEye, float *pfLeft, float *pfRight, float *pfTop, float *pfBottom) override;
    vr::DistortionCoordinates_t ComputeDistortion(vr::EVREye eEye, float fU, float fV) override;
    bool ComputeInverseDistortion(vr::HmdVector2_t *pResult, vr::EVREye eEye, uint32_t unChannel, float fU, float fV) override;
    void GetWindowBounds(int32_t *pnX, int32_t *pnY, uint32_t *pnWidth, uint32_t *pnHeight) override;

private:
    VirtualHMDDisplayConfig config_;
};

//-----------------------------------------------------------------------------
// Purpose: Represents a virtual HMD device that can be controlled externally
//-----------------------------------------------------------------------------
class VirtualHMDDriver : public vr::ITrackedDeviceServerDriver
{
public:
    VirtualHMDDriver();
    virtual ~VirtualHMDDriver();

    // ITrackedDeviceServerDriver interface
    vr::EVRInitError Activate(uint32_t unObjectId) override;
    void EnterStandby() override;
    void *GetComponent(const char *pchComponentNameAndVersion) override;
    void DebugRequest(const char *pchRequest, char *pchResponseBuffer, uint32_t unResponseBufferSize) override;
    vr::DriverPose_t GetPose() override;
    void Deactivate() override;

    // Custom methods
    const std::string &GetSerialNumber() const;
    uint32_t GetDeviceIndex() const { return device_index_; }
    bool IsActive() const { return is_active_; }
    void RunFrame();
    void ProcessEvent(const vr::VREvent_t &vrevent);
    
    // Methods for external control
    void UpdatePose(const vr::HmdQuaternion_t &orientation, const vr::HmdVector3d_t &position, 
                   const vr::HmdVector3d_t &velocity = {0, 0, 0}, 
                   const vr::HmdVector3d_t &angularVelocity = {0, 0, 0});

private:
    vr::VRInputComponentHandle_t system_click_handle_ = vr::k_ulInvalidInputComponentHandle;
    vr::VRInputComponentHandle_t system_touch_handle_ = vr::k_ulInvalidInputComponentHandle;
    vr::VRInputComponentHandle_t raw_pose_handle_ = vr::k_ulInvalidInputComponentHandle;

    std::unique_ptr<VirtualHMDDisplayComponent> display_component_;
    std::string model_number_;
    std::string serial_number_;
    
    std::atomic<bool> is_active_;
    std::atomic<uint32_t> device_index_;
    
    // Pose data with mutex for thread safety
    std::mutex pose_mutex_;
    vr::DriverPose_t current_pose_;
    
    // Thread for pose updates
    std::thread pose_update_thread_;
    void PoseUpdateThread();
};
