//============ Copyright (c) Valve Corporation, All rights reserved. ============
#include "virtual_hmd_driver.h"
#include "driverlog.h"
#include "vrmath.h"
#include <string.h>
#include <cstdint>

// Settings section names
static const char *virtual_hmd_settings_section = "driver_virtualdevices";
static const char *virtual_hmd_display_settings_section = "virtualdevices_display";
static const char *virtual_hmd_universe_id_setting = "hmd_universe_id";
static const char *virtual_hmd_display_frequency_setting = "display_frequency";
static const char *virtual_hmd_vsync_to_photons_setting = "vsync_to_photons";

namespace
{
vr::HmdQuaternion_t NormalizeQuaternion(const vr::HmdQuaternion_t &q)
{
    const double magnitude = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (magnitude <= 0.0)
    {
        return {1.0, 0.0, 0.0, 0.0};
    }

    return {q.w / magnitude, q.x / magnitude, q.y / magnitude, q.z / magnitude};
}

vr::HmdQuaternion_t ConjugateQuaternion(const vr::HmdQuaternion_t &q)
{
    return {q.w, -q.x, -q.y, -q.z};
}

vr::HmdQuaternion_t MultiplyQuaternion(const vr::HmdQuaternion_t &lhs, const vr::HmdQuaternion_t &rhs)
{
    return {
        lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z,
        lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y,
        lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x,
        lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w,
    };
}

vr::HmdVector3d_t RotateVectorByQuaternion(const vr::HmdVector3d_t &vector, const vr::HmdQuaternion_t &rotation)
{
    const vr::HmdQuaternion_t normalized = NormalizeQuaternion(rotation);
    const vr::HmdQuaternion_t inverse = ConjugateQuaternion(normalized);
    const vr::HmdQuaternion_t as_quaternion = {0.0, vector.v[0], vector.v[1], vector.v[2]};
    const vr::HmdQuaternion_t rotated = MultiplyQuaternion(MultiplyQuaternion(normalized, as_quaternion), inverse);
    return {rotated.x, rotated.y, rotated.z};
}
} // namespace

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
    : configured_universe_id_(1),
      is_active_(false),
      device_index_(vr::k_unTrackedDeviceIndexInvalid),
      last_external_pose_update_time_(std::chrono::steady_clock::now()),
      last_pose_health_log_time_(std::chrono::steady_clock::now()),
      has_latest_input_pose_(false),
      latest_input_orientation_({1.0, 0.0, 0.0, 0.0}),
      latest_input_position_({0.0, 0.0, 0.0}),
      origin_reset_active_(false),
      origin_inverse_rotation_({1.0, 0.0, 0.0, 0.0}),
      origin_position_({0.0, 0.0, 0.0})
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

    ResetPoseToKnownGoodBaseline();
    DriverLog("Virtual HMD constructor initialized known-good baseline pose");
}

VirtualHMDDriver::~VirtualHMDDriver()
{
}

void VirtualHMDDriver::ResetPoseToKnownGoodBaseline()
{
    std::lock_guard<std::mutex> lock(pose_mutex_);

    current_pose_ = {};
    current_pose_.poseTimeOffset = 0.0;

    current_pose_.qWorldFromDriverRotation = {1.0, 0.0, 0.0, 0.0};
    current_pose_.vecWorldFromDriverTranslation[0] = 0.0;
    current_pose_.vecWorldFromDriverTranslation[1] = 0.0;
    current_pose_.vecWorldFromDriverTranslation[2] = 0.0;

    current_pose_.qDriverFromHeadRotation = {1.0, 0.0, 0.0, 0.0};
    current_pose_.vecDriverFromHeadTranslation[0] = 0.0;
    current_pose_.vecDriverFromHeadTranslation[1] = 0.0;
    current_pose_.vecDriverFromHeadTranslation[2] = 0.0;

    current_pose_.vecPosition[0] = 0.0;
    current_pose_.vecPosition[1] = 1.6;
    current_pose_.vecPosition[2] = 0.0;
    current_pose_.qRotation = {1.0, 0.0, 0.0, 0.0};

    current_pose_.vecVelocity[0] = 0.0;
    current_pose_.vecVelocity[1] = 0.0;
    current_pose_.vecVelocity[2] = 0.0;
    current_pose_.vecAngularVelocity[0] = 0.0;
    current_pose_.vecAngularVelocity[1] = 0.0;
    current_pose_.vecAngularVelocity[2] = 0.0;

    current_pose_.vecAcceleration[0] = 0.0;
    current_pose_.vecAcceleration[1] = 0.0;
    current_pose_.vecAcceleration[2] = 0.0;
    current_pose_.vecAngularAcceleration[0] = 0.0;
    current_pose_.vecAngularAcceleration[1] = 0.0;
    current_pose_.vecAngularAcceleration[2] = 0.0;

    current_pose_.result = vr::TrackingResult_Running_OK;
    current_pose_.poseIsValid = true;
    current_pose_.deviceIsConnected = true;

    current_pose_.willDriftInYaw = false;
    current_pose_.shouldApplyHeadModel = true;

    has_latest_input_pose_ = false;
    latest_input_orientation_ = {1.0, 0.0, 0.0, 0.0};
    latest_input_position_ = {0.0, 0.0, 0.0};

    origin_reset_active_ = false;
    origin_inverse_rotation_ = {1.0, 0.0, 0.0, 0.0};
    origin_position_ = {0.0, 0.0, 0.0};
}

void VirtualHMDDriver::LogPoseSnapshot(const char *context, const vr::DriverPose_t &pose) const
{
    DriverLog(
        "Virtual HMD %s: universe=%llu poseValid=%s connected=%s result=%d pos=[%.3f %.3f %.3f] vel=[%.3f %.3f %.3f]",
        context,
        static_cast<unsigned long long>(configured_universe_id_),
        pose.poseIsValid ? "true" : "false",
        pose.deviceIsConnected ? "true" : "false",
        static_cast<int>(pose.result),
        pose.vecPosition[0],
        pose.vecPosition[1],
        pose.vecPosition[2],
        pose.vecVelocity[0],
        pose.vecVelocity[1],
        pose.vecVelocity[2]);
}

vr::EVRInitError VirtualHMDDriver::Activate(uint32_t unObjectId)
{
    device_index_ = unObjectId;
    is_active_ = true;

    // Get property container for this device
    vr::PropertyContainerHandle_t container = vr::VRProperties()->TrackedDeviceToPropertyContainer(device_index_);

    // Set the model number.
    vr::VRProperties()->SetStringProperty(container, vr::Prop_ModelNumber_String, model_number_.c_str());

    // Set tracking metadata and universe to keep SteamVR/OpenXR space graph locatable.
    vr::VRProperties()->SetStringProperty(container, vr::Prop_TrackingSystemName_String, "virtualdevices");
    vr::VRProperties()->SetStringProperty(container, vr::Prop_SerialNumber_String, serial_number_.c_str());

    int32_t configured_universe_id = vr::VRSettings()->GetInt32(virtual_hmd_settings_section, virtual_hmd_universe_id_setting);
    if (configured_universe_id <= 0)
    {
        DriverLog("Virtual HMD setting '%s' is %d. Using safe fallback universe id 1 to avoid invalidUniverseId.",
                  virtual_hmd_universe_id_setting,
                  configured_universe_id);
        configured_universe_id = 1;
    }
    configured_universe_id_ = static_cast<uint64_t>(configured_universe_id);
    vr::VRProperties()->SetUint64Property(container, vr::Prop_CurrentUniverseId_Uint64, configured_universe_id_);

    // Get the ipd of the user from SteamVR settings
	const float ipd = vr::VRSettings()->GetFloat( vr::k_pch_SteamVR_Section, vr::k_pch_SteamVR_IPD_Float );
	vr::VRProperties()->SetFloatProperty( container, vr::Prop_UserIpdMeters_Float, ipd );

	// For HMDs, it's required that a refresh rate is set otherwise VRCompositor will fail to start.
	float display_frequency = vr::VRSettings()->GetFloat(virtual_hmd_display_settings_section, virtual_hmd_display_frequency_setting);
	if (display_frequency <= 0.f)
	{
		display_frequency = 90.f;
	}
	vr::VRProperties()->SetFloatProperty(container, vr::Prop_DisplayFrequency_Float, display_frequency);

	// The distance from the user's eyes to the display in meters. This is used for reprojection.
	vr::VRProperties()->SetFloatProperty( container, vr::Prop_UserHeadToEyeDepthMeters_Float, 0.f );

	// How long from the compositor to submit a frame to the time it takes to display it on the screen.
	float vsync_to_photons = vr::VRSettings()->GetFloat(virtual_hmd_display_settings_section, virtual_hmd_vsync_to_photons_setting);
	if (vsync_to_photons <= 0.f)
	{
		vsync_to_photons = 0.016f;
	}
	vr::VRProperties()->SetFloatProperty(container, vr::Prop_SecondsFromVsyncToPhotons_Float, vsync_to_photons);

    // avoid "not fullscreen" warnings from vrmonitor
	vr::VRProperties()->SetBoolProperty(container, vr::Prop_IsOnDesktop_Bool, false);

	vr::VRProperties()->SetBoolProperty(container, vr::Prop_DisplayDebugMode_Bool, true);

    // set proximity sensor to false
    vr::VRProperties()->SetBoolProperty(container, vr::Prop_ContainsProximitySensor_Bool, false);

    // set tracking style to inside out cameras
    vr::VRProperties()->SetInt32Property(container, vr::Prop_HmdTrackingStyle_Int32, vr::HmdTrackingStyle_InsideOutCameras);
    
    ResetPoseToKnownGoodBaseline();
    last_external_pose_update_time_ = std::chrono::steady_clock::now();
    last_pose_health_log_time_ = last_external_pose_update_time_;

    LogPoseSnapshot("activation-baseline", GetPose());
    DriverLog("Virtual HMD properties set: universe=%llu display_frequency=%.2f vsync_to_photons=%.6f ipd=%.4f",
              static_cast<unsigned long long>(configured_universe_id_),
              display_frequency,
              vsync_to_photons,
              ipd);
    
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

bool VirtualHMDDriver::ResetOrigin()
{
    std::lock_guard<std::mutex> lock(pose_mutex_);

    if (!has_latest_input_pose_)
    {
        DriverLog("Virtual HMD origin reset requested without any input pose. Ignoring.");
        return false;
    }

    origin_position_ = latest_input_position_;
    origin_inverse_rotation_ = ConjugateQuaternion(NormalizeQuaternion(latest_input_orientation_));
    origin_reset_active_ = true;

    current_pose_.vecPosition[0] = 0.0;
    current_pose_.vecPosition[1] = 0.0;
    current_pose_.vecPosition[2] = 0.0;
    current_pose_.qRotation = {1.0, 0.0, 0.0, 0.0};
    current_pose_.vecVelocity[0] = 0.0;
    current_pose_.vecVelocity[1] = 0.0;
    current_pose_.vecVelocity[2] = 0.0;
    current_pose_.vecAngularVelocity[0] = 0.0;
    current_pose_.vecAngularVelocity[1] = 0.0;
    current_pose_.vecAngularVelocity[2] = 0.0;

    DriverLog("Virtual HMD origin reset applied at source pose: pos=[%.3f %.3f %.3f]",
              origin_position_.v[0],
              origin_position_.v[1],
              origin_position_.v[2]);
    return true;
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
        const auto now = std::chrono::steady_clock::now();
        vr::DriverPose_t pose_to_submit{};
        std::chrono::steady_clock::time_point last_external_update_time{};
        {
            std::lock_guard<std::mutex> lock(pose_mutex_);
            pose_to_submit = current_pose_;
            last_external_update_time = last_external_pose_update_time_;
        }

        // Inform the vrserver that our tracked device's pose has updated
        vr::VRServerDriverHost()->TrackedDevicePoseUpdated(device_index_, pose_to_submit, sizeof(vr::DriverPose_t));

        const auto millis_since_external_update =
            std::chrono::duration_cast<std::chrono::milliseconds>(now - last_external_update_time).count();
        const auto seconds_since_health_log =
            std::chrono::duration_cast<std::chrono::seconds>(now - last_pose_health_log_time_).count();

        if (seconds_since_health_log >= 5)
        {
            if (millis_since_external_update > 100)
            {
                DriverLog("Virtual HMD pose source stale for %lld ms. SteamVR may invalidate pose if this persists.",
                          static_cast<long long>(millis_since_external_update));
            }

            LogPoseSnapshot("submit-heartbeat", pose_to_submit);
            last_pose_health_log_time_ = now;
        }

        // Update our pose every five milliseconds
        // In reality, you should update the pose whenever you have new data from your device
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

void VirtualHMDDriver::UpdatePose(const vr::HmdQuaternion_t &orientation, const vr::HmdVector3d_t &position, 
                             const vr::HmdVector3d_t &velocity, const vr::HmdVector3d_t &angularVelocity)
{
    const auto pose_update_time = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(pose_mutex_);

    const vr::HmdQuaternion_t source_orientation = NormalizeQuaternion(orientation);
    const vr::HmdVector3d_t source_position = position;

    latest_input_orientation_ = source_orientation;
    latest_input_position_ = source_position;
    has_latest_input_pose_ = true;

    vr::HmdQuaternion_t transformed_orientation = source_orientation;
    vr::HmdVector3d_t transformed_position = source_position;
    vr::HmdVector3d_t transformed_velocity = velocity;
    vr::HmdVector3d_t transformed_angular_velocity = angularVelocity;

    if (origin_reset_active_)
    {
        transformed_orientation = MultiplyQuaternion(origin_inverse_rotation_, source_orientation);

        const vr::HmdVector3d_t relative_position = {
            source_position.v[0] - origin_position_.v[0],
            source_position.v[1] - origin_position_.v[1],
            source_position.v[2] - origin_position_.v[2],
        };

        transformed_position = RotateVectorByQuaternion(relative_position, origin_inverse_rotation_);
        transformed_velocity = RotateVectorByQuaternion(velocity, origin_inverse_rotation_);
        transformed_angular_velocity = RotateVectorByQuaternion(angularVelocity, origin_inverse_rotation_);
    }
    
    // Update position
    current_pose_.vecPosition[0] = transformed_position.v[0];
    current_pose_.vecPosition[1] = transformed_position.v[1];
    current_pose_.vecPosition[2] = transformed_position.v[2];
    
    // Update orientation
    current_pose_.qRotation.w = transformed_orientation.w;
    current_pose_.qRotation.x = transformed_orientation.x;
    current_pose_.qRotation.y = transformed_orientation.y;
    current_pose_.qRotation.z = transformed_orientation.z;
    
    // Update velocity
    current_pose_.vecVelocity[0] = transformed_velocity.v[0];
    current_pose_.vecVelocity[1] = transformed_velocity.v[1];
    current_pose_.vecVelocity[2] = transformed_velocity.v[2];
    
    // Update angular velocity
    current_pose_.vecAngularVelocity[0] = transformed_angular_velocity.v[0];
    current_pose_.vecAngularVelocity[1] = transformed_angular_velocity.v[1];
    current_pose_.vecAngularVelocity[2] = transformed_angular_velocity.v[2];
    
    // Mark the pose as valid
    current_pose_.poseIsValid = true;
    current_pose_.deviceIsConnected = true;
    current_pose_.result = vr::TrackingResult_Running_OK;
    last_external_pose_update_time_ = pose_update_time;
    
    // Log pose update frequency
    s_hmdPoseUpdateCount++;
    auto stats_now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(stats_now - s_lastHmdPoseUpdate).count();
    if (elapsed >= 5) { // Log every 5 seconds
        DriverLog("HMD pose update frequency: %d updates in %d seconds (%.2f Hz)", 
                  s_hmdPoseUpdateCount, elapsed, 
                  static_cast<float>(s_hmdPoseUpdateCount) / elapsed);
        s_hmdPoseUpdateCount = 0;
        s_lastHmdPoseUpdate = stats_now;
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
