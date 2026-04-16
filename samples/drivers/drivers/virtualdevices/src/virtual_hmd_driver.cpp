//============ Copyright (c) Valve Corporation, All rights reserved. ============
#include "virtual_hmd_driver.h"
#include "driverlog.h"
#include "vrmath.h"
#include <string.h>

// Settings section names
static const char *virtual_hmd_settings_section = "driver_virtualdevices";
static const char *virtual_hmd_display_settings_section = "virtualdevices_display";

static vr::HmdMatrix34_t Matrix34FromQuatPos(const vr::HmdQuaternion_t &q,
                                             const double px, const double py, const double pz)
{
    const double w = q.w, x = q.x, y = q.y, z = q.z;
    const double xx = x * x, yy = y * y, zz = z * z;
    const double xy = x * y, xz = x * z, yz = y * z;
    const double wx = w * x, wy = w * y, wz = w * z;

    vr::HmdMatrix34_t m{};
    m.m[0][0] = float(1.0 - 2.0 * (yy + zz));
    m.m[0][1] = float(2.0 * (xy - wz));
    m.m[0][2] = float(2.0 * (xz + wy));
    m.m[0][3] = float(px);

    m.m[1][0] = float(2.0 * (xy + wz));
    m.m[1][1] = float(1.0 - 2.0 * (xx + zz));
    m.m[1][2] = float(2.0 * (yz - wx));
    m.m[1][3] = float(py);

    m.m[2][0] = float(2.0 * (xz - wy));
    m.m[2][1] = float(2.0 * (yz + wx));
    m.m[2][2] = float(1.0 - 2.0 * (xx + yy));
    m.m[2][3] = float(pz);

    return m;
}

//-----------------------------------------------------------------------------
// VirtualHMDDisplayComponent Implementation
//-----------------------------------------------------------------------------

VirtualHMDDisplayComponent::VirtualHMDDisplayComponent(const VirtualHMDDisplayConfig &config)
    : config_(config)
{
}

bool VirtualHMDDisplayComponent::IsDisplayOnDesktop()
{
    return true;
}

bool VirtualHMDDisplayComponent::IsDisplayRealDisplay()
{
    return false;
}

void VirtualHMDDisplayComponent::GetRecommendedRenderTargetSize(uint32_t *pnWidth, uint32_t *pnHeight)
{
    *pnWidth = config_.render_width;
    *pnHeight = config_.render_height;
}

void VirtualHMDDisplayComponent::GetEyeOutputViewport(vr::EVREye eEye, uint32_t *pnX, uint32_t *pnY, uint32_t *pnWidth, uint32_t *pnHeight)
{
    *pnY = 0;

    // Each eye will have half the window
    *pnWidth = config_.window_width / 2;

    // Each eye will have the full height
    *pnHeight = config_.window_height;

    if (eEye == vr::Eye_Left)
    {
        // Left eye viewport on the left half of the window
        *pnX = 0;
    }
    else
    {
        // Right eye viewport on the right half of the window
        *pnX = config_.window_width / 2;
    }
}

void VirtualHMDDisplayComponent::GetProjectionRaw(vr::EVREye eEye, float *pfLeft, float *pfRight, float *pfTop, float *pfBottom)
{
    *pfLeft = -1.0;
    *pfRight = 1.0;
    *pfTop = -1.0;
    *pfBottom = 1.0;
}

vr::DistortionCoordinates_t VirtualHMDDisplayComponent::ComputeDistortion(vr::EVREye eEye, float fU, float fV)
{
    vr::DistortionCoordinates_t coordinates{};
    coordinates.rfBlue[0] = fU;
    coordinates.rfBlue[1] = fV;
    coordinates.rfGreen[0] = fU;
    coordinates.rfGreen[1] = fV;
    coordinates.rfRed[0] = fU;
    coordinates.rfRed[1] = fV;
    return coordinates;
}

bool VirtualHMDDisplayComponent::ComputeInverseDistortion(vr::HmdVector2_t *pResult, vr::EVREye eEye, uint32_t unChannel, float fU, float fV)
{
    // For a virtual HMD with no distortion, the inverse is the same as the input
    pResult->v[0] = fU;
    pResult->v[1] = fV;
    return true;
}

void VirtualHMDDisplayComponent::GetWindowBounds(int32_t *pnX, int32_t *pnY, uint32_t *pnWidth, uint32_t *pnHeight)
{
    *pnX = config_.window_x;
    *pnY = config_.window_y;
    *pnWidth = config_.window_width;
    *pnHeight = config_.window_height;
}

//-----------------------------------------------------------------------------
// VirtualHMDDriver Implementation
//-----------------------------------------------------------------------------

VirtualHMDDriver::VirtualHMDDriver()
    : is_active_(false), device_index_(vr::k_unTrackedDeviceIndexInvalid)
{
    // Get model number and serial number from settings
    char model_number[1024];
    vr::VRSettings()->GetString(virtual_hmd_settings_section, "model_number", model_number, sizeof(model_number));
    model_number_ = model_number;

    char serial_number[1024];
    vr::VRSettings()->GetString(virtual_hmd_settings_section, "serial_number", serial_number, sizeof(serial_number));
    serial_number_ = serial_number;

    DriverLog("Virtual HMD Model Number: %s", model_number_.c_str());
    DriverLog("Virtual HMD Serial Number: %s", serial_number_.c_str());

    // Initialize display configuration
    VirtualHMDDisplayConfig display_config{};
    display_config.window_x = vr::VRSettings()->GetInt32(virtual_hmd_display_settings_section, "window_x");
    display_config.window_y = vr::VRSettings()->GetInt32(virtual_hmd_display_settings_section, "window_y");
    display_config.window_width = vr::VRSettings()->GetInt32(virtual_hmd_display_settings_section, "window_width");
    display_config.window_height = vr::VRSettings()->GetInt32(virtual_hmd_display_settings_section, "window_height");
    display_config.render_width = vr::VRSettings()->GetInt32(virtual_hmd_display_settings_section, "render_width");
    display_config.render_height = vr::VRSettings()->GetInt32(virtual_hmd_display_settings_section, "render_height");

    // Create display component
    display_component_ = std::make_unique<VirtualHMDDisplayComponent>(display_config);
}

VirtualHMDDriver::~VirtualHMDDriver()
{
}

vr::EVRInitError VirtualHMDDriver::Activate(uint32_t unObjectId)
{
    device_index_ = unObjectId;
    is_active_ = true;

    // Get property container for this device
    vr::PropertyContainerHandle_t container = vr::VRProperties()->TrackedDeviceToPropertyContainer(device_index_);

    // Set the model number.
    vr::VRProperties()->SetStringProperty(container, vr::Prop_ModelNumber_String, model_number_.c_str());

    // Mimic Vive HMD identity so apps resolve HMD bindings against Vive-style metadata.
    vr::VRProperties()->SetStringProperty(container, vr::Prop_TrackingSystemName_String, "lighthouse");
    vr::VRProperties()->SetStringProperty(container, vr::Prop_ManufacturerName_String, "HTC");
    vr::VRProperties()->SetStringProperty(container, vr::Prop_ControllerType_String, "vive");
    const std::string registered_device_type = "vive/" + serial_number_;
    vr::VRProperties()->SetStringProperty(container, vr::Prop_RegisteredDeviceType_String, registered_device_type.c_str());

    // Explicitly provide an HMD input profile.
    vr::VRProperties()->SetStringProperty(container, vr::Prop_InputProfilePath_String, "{virtualdevices}/input/virtualdevices_profile.json");

    // Register components exposed by the profile.
    vr::VRDriverInput()->CreateBooleanComponent(container, "/input/system/touch", &system_touch_handle_);
    vr::VRDriverInput()->CreateBooleanComponent(container, "/input/system/click", &system_click_handle_);
    vr::VRDriverInput()->CreatePoseComponent(container, "/pose/raw", &raw_pose_handle_);

    // Get the ipd of the user from SteamVR settings
	const float ipd = vr::VRSettings()->GetFloat( vr::k_pch_SteamVR_Section, vr::k_pch_SteamVR_IPD_Float );
	vr::VRProperties()->SetFloatProperty( container, vr::Prop_UserIpdMeters_Float, ipd );

	// For HMDs, it's required that a refresh rate is set otherwise VRCompositor will fail to start.
	vr::VRProperties()->SetFloatProperty( container, vr::Prop_DisplayFrequency_Float, 0.f );

	// The distance from the user's eyes to the display in meters. This is used for reprojection.
	vr::VRProperties()->SetFloatProperty( container, vr::Prop_UserHeadToEyeDepthMeters_Float, 0.f );

	// How long from the compositor to submit a frame to the time it takes to display it on the screen.
	vr::VRProperties()->SetFloatProperty( container, vr::Prop_SecondsFromVsyncToPhotons_Float, 0.16f );

    // avoid "not fullscreen" warnings from vrmonitor
	vr::VRProperties()->SetBoolProperty(container, vr::Prop_IsOnDesktop_Bool, false);

	vr::VRProperties()->SetBoolProperty(container, vr::Prop_DisplayDebugMode_Bool, true);

    // set proximity sensor to false
    vr::VRProperties()->SetBoolProperty(container, vr::Prop_ContainsProximitySensor_Bool, false);

    // set tracking style to inside out cameras
    vr::VRProperties()->SetInt32Property(container, vr::Prop_HmdTrackingStyle_Int32, vr::HmdTrackingStyle_InsideOutCameras);
    
    // Initialize pose with default values
    current_pose_ = {};

    // These need to be set to be valid quaternions. The device won't appear otherwise.
    current_pose_.qWorldFromDriverRotation.w = 1.f;
    current_pose_.qDriverFromHeadRotation.w = 1.f;
    current_pose_.qRotation.w = 1.f;

    current_pose_.poseIsValid = true;
    current_pose_.deviceIsConnected = true;
    current_pose_.result = vr::TrackingResult_Running_OK;
    current_pose_.shouldApplyHeadModel = true;
    
    // Start the pose update thread
    pose_update_thread_ = std::thread(&VirtualHMDDriver::PoseUpdateThread, this);
    
    return vr::VRInitError_None;
}

void VirtualHMDDriver::EnterStandby()
{
    DriverLog("Virtual HMD entering standby");
}

void *VirtualHMDDriver::GetComponent(const char *pchComponentNameAndVersion)
{
    if (!_stricmp(pchComponentNameAndVersion, vr::IVRDisplayComponent_Version))
    {
        return static_cast<vr::IVRDisplayComponent *>(display_component_.get());
    }
    return nullptr;
}

void VirtualHMDDriver::DebugRequest(const char *pchRequest, char *pchResponseBuffer, uint32_t unResponseBufferSize)
{
    if (unResponseBufferSize >= 1)
    {
        pchResponseBuffer[0] = 0;
    }
}

vr::DriverPose_t VirtualHMDDriver::GetPose()
{
    std::lock_guard<std::mutex> lock(pose_mutex_);
    return current_pose_;
}

void VirtualHMDDriver::Deactivate()
{
    // Set is_active_ to false to signal the pose update thread to exit
    is_active_ = false;
    
    // Wait for the pose update thread to finish if it's running
    if (pose_update_thread_.joinable())
    {
        pose_update_thread_.join();
    }
    
    device_index_ = vr::k_unTrackedDeviceIndexInvalid;
}

const std::string &VirtualHMDDriver::GetSerialNumber() const
{
    return serial_number_;
}

void VirtualHMDDriver::RunFrame()
{
    // Nothing to do here for the HMD in each frame
    // Pose updates come from the IPC server
}

void VirtualHMDDriver::ProcessEvent(const vr::VREvent_t &vrevent)
{
    // Process any events relevant to the HMD
}

// Track pose update frequency
static std::chrono::steady_clock::time_point s_lastHmdPoseUpdate = std::chrono::steady_clock::now();
static int s_hmdPoseUpdateCount = 0;

//-----------------------------------------------------------------------------
// Purpose: Thread function to continuously update the pose
//-----------------------------------------------------------------------------
void VirtualHMDDriver::PoseUpdateThread()
{
    while (is_active_)
    {
        // Inform the vrserver that our tracked device's pose has updated
        vr::VRServerDriverHost()->TrackedDevicePoseUpdated(device_index_, GetPose(), sizeof(vr::DriverPose_t));

        // Update our pose every five milliseconds
        // In reality, you should update the pose whenever you have new data from your device
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

void VirtualHMDDriver::UpdatePose(const vr::HmdQuaternion_t &orientation, const vr::HmdVector3d_t &position, 
                             const vr::HmdVector3d_t &velocity, const vr::HmdVector3d_t &angularVelocity)
{
    std::lock_guard<std::mutex> lock(pose_mutex_);

    // Keep identity transforms valid for runtime expectations.
    current_pose_.qWorldFromDriverRotation.w = 1.f;
    current_pose_.qDriverFromHeadRotation.w = 1.f;
    
    // Update position
    current_pose_.vecPosition[0] = position.v[0];
    current_pose_.vecPosition[1] = position.v[1];
    current_pose_.vecPosition[2] = position.v[2];
    
    // Update orientation
    current_pose_.qRotation.w = orientation.w;
    current_pose_.qRotation.x = orientation.x;
    current_pose_.qRotation.y = orientation.y;
    current_pose_.qRotation.z = orientation.z;
    
    // Update velocity
    current_pose_.vecVelocity[0] = velocity.v[0];
    current_pose_.vecVelocity[1] = velocity.v[1];
    current_pose_.vecVelocity[2] = velocity.v[2];
    
    // Update angular velocity
    current_pose_.vecAngularVelocity[0] = angularVelocity.v[0];
    current_pose_.vecAngularVelocity[1] = angularVelocity.v[1];
    current_pose_.vecAngularVelocity[2] = angularVelocity.v[2];
    
    // Mark the pose as valid
    current_pose_.poseIsValid = true;
    current_pose_.deviceIsConnected = true;
    current_pose_.result = vr::TrackingResult_Running_OK;
    current_pose_.shouldApplyHeadModel = true;

    if (raw_pose_handle_ != vr::k_ulInvalidInputComponentHandle)
    {
        vr::HmdMatrix34_t pose_matrix = Matrix34FromQuatPos(
            orientation,
            position.v[0],
            position.v[1],
            position.v[2]);
        vr::VRDriverInput()->UpdatePoseComponent(raw_pose_handle_, &pose_matrix, 0.0);
    }
    
    // Log pose update frequency
    s_hmdPoseUpdateCount++;
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - s_lastHmdPoseUpdate).count();
    if (elapsed >= 5) { // Log every 5 seconds
        DriverLog("HMD pose update frequency: %d updates in %d seconds (%.2f Hz)", 
                  s_hmdPoseUpdateCount, elapsed, 
                  static_cast<float>(s_hmdPoseUpdateCount) / elapsed);
        s_hmdPoseUpdateCount = 0;
        s_lastHmdPoseUpdate = now;
    }
    
    // No need to call TrackedDevicePoseUpdated here as it's now handled by the pose update thread
    
    // Log occasional detailed pose information
    if (is_active_)
    {
        if (s_hmdPoseUpdateCount % 100 == 0) { // Log every 100 updates
            DriverLog("HMD pose detail - Position: [%.3f, %.3f, %.3f], Valid: %s, Result: %d", 
                      position.v[0], position.v[1], position.v[2],
                      current_pose_.poseIsValid ? "true" : "false",
                      current_pose_.result);
        }
    }
    else
    {
        DriverLog("Warning: HMD pose updated while device is not active!");
    }
}
