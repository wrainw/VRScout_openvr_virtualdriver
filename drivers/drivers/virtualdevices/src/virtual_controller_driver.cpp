//============ Copyright (c) Valve Corporation, All rights reserved. ============
#include "virtual_controller_driver.h"
#include "driverlog.h"
#include "vrmath.h"
#include <string.h>

// Settings section names
static const char *virtual_controller_main_settings_section = "driver_virtualdevices";
static const char *virtual_controller_left_settings_section = "virtualdevices_left_controller";
static const char *virtual_controller_right_settings_section = "virtualdevices_right_controller";

// Track pose update frequency for controllers
static std::chrono::steady_clock::time_point s_lastLeftControllerPoseUpdate = std::chrono::steady_clock::now();
static std::chrono::steady_clock::time_point s_lastRightControllerPoseUpdate = std::chrono::steady_clock::now();
static int s_leftControllerPoseUpdateCount = 0;
static int s_rightControllerPoseUpdateCount = 0;

VirtualControllerDriver::VirtualControllerDriver(vr::ETrackedControllerRole role)
    : controller_index_(vr::k_unTrackedDeviceIndexInvalid), controller_role_(role), is_active_(false)
{
    // Get model number from settings
    char model_number[1024];
    vr::VRSettings()->GetString(virtual_controller_main_settings_section, "controller_model_number", model_number, sizeof(model_number));
    model_number_ = model_number;

    // Get serial number based on controller role
    char serial_number[1024];
    vr::VRSettings()->GetString(
        controller_role_ == vr::TrackedControllerRole_LeftHand ? virtual_controller_left_settings_section : virtual_controller_right_settings_section,
        "controller_serial_number", serial_number, sizeof(serial_number));
    serial_number_ = serial_number;

    DriverLog("Virtual %s Controller Model Number: %s", 
        controller_role_ == vr::TrackedControllerRole_LeftHand ? "Left" : "Right", 
        model_number_.c_str());
    DriverLog("Virtual %s Controller Serial Number: %s", 
        controller_role_ == vr::TrackedControllerRole_LeftHand ? "Left" : "Right", 
        serial_number_.c_str());

    // Initialize pose data
    vr::DriverPose_t current_pose_ = { 0 };
    
    // These need to be set to be valid quaternions. The device won't appear otherwise.
    current_pose_.qWorldFromDriverRotation.w = 1.f;
    current_pose_.qDriverFromHeadRotation.w = 1.f;
    
    current_pose_.poseIsValid = true;
    current_pose_.deviceIsConnected = true;

    // Initialize button and analog states
    for (int i = 0; i < MyComponent_MAX; i++) {
        button_states_[i] = false;
        analog_values_[i] = 0.0f;
    }
}

VirtualControllerDriver::~VirtualControllerDriver()
{
}

vr::EVRInitError VirtualControllerDriver::Activate(uint32_t unObjectId)
{
    controller_index_ = unObjectId;
    is_active_ = true;

    // Get property container for this device
    vr::PropertyContainerHandle_t container = vr::VRProperties()->TrackedDeviceToPropertyContainer(controller_index_);

    // Set up properties
    vr::VRProperties()->SetStringProperty(container, vr::Prop_ModelNumber_String, model_number_.c_str());

    // Set controller role
    vr::VRProperties()->SetInt32Property(container, vr::Prop_ControllerRoleHint_Int32, controller_role_);

    // Set controller profile
    vr::VRProperties()->SetStringProperty(container, vr::Prop_InputProfilePath_String, "{virtualdevices}/input/virtualcontroller_profile.json");

    // Create all the input components
    // Let's set up our "A" button. We've defined it to have a touch and a click component.
	vr::VRDriverInput()->CreateBooleanComponent( container, "/input/a/touch", &input_handles_[ MyComponent_a_touch ] );
	vr::VRDriverInput()->CreateBooleanComponent( container, "/input/a/click", &input_handles_[ MyComponent_a_click ] );

	// Let's set up our trigger. We've defined it to have a value and click component.

	// CreateScalarComponent requires:
	// EVRScalarType - whether the device can give an absolute position, or just one relative to where it was last. We
	// can do it absolute.
	// EVRScalarUnits - whether the devices has two "sides", like a joystick. This makes the range of valid inputs -1
	// to 1. Otherwise, it's 0 to 1. We only have one "side", so ours is onesided.
	vr::VRDriverInput()->CreateScalarComponent( container, "/input/trigger/value", &input_handles_[ MyComponent_trigger_value ], vr::VRScalarType_Absolute, vr::VRScalarUnits_NormalizedOneSided );
	vr::VRDriverInput()->CreateBooleanComponent( container, "/input/trigger/click", &input_handles_[ MyComponent_trigger_click ] );
    
    // Add grip, system, and menu buttons
    vr::VRDriverInput()->CreateBooleanComponent( container, "/input/grip/click", &input_handles_[ MyComponent_grip_click ] );
    vr::VRDriverInput()->CreateBooleanComponent( container, "/input/system/click", &input_handles_[ MyComponent_system_click ] );
    vr::VRDriverInput()->CreateBooleanComponent( container, "/input/menu/click", &input_handles_[ MyComponent_menu_click ] );

	// Let's create our haptic component.
	// These are global across the device, and you can only have one per device.
	vr::VRDriverInput()->CreateHapticComponent( container, "/output/haptic", &input_handles_[ MyComponent_haptic ] );
    
    // Initialize pose with default values
    current_pose_ = {};
    current_pose_.poseIsValid = true;
    current_pose_.deviceIsConnected = true;
    current_pose_.result = vr::TrackingResult_Running_OK;
    current_pose_.qWorldFromDriverRotation = { 1.0, 0.0, 0.0, 0.0 };
    current_pose_.qDriverFromHeadRotation = { 1.0, 0.0, 0.0, 0.0 };
    
    // Start the pose update thread
    pose_update_thread_ = std::thread(&VirtualControllerDriver::PoseUpdateThread, this);

    return vr::VRInitError_None;
}

void VirtualControllerDriver::EnterStandby()
{
    DriverLog("Virtual %s Controller entering standby", 
        controller_role_ == vr::TrackedControllerRole_LeftHand ? "Left" : "Right");
}

void *VirtualControllerDriver::GetComponent(const char *pchComponentNameAndVersion)
{
    // Controller doesn't have any special components
    return nullptr;
}

void VirtualControllerDriver::DebugRequest(const char *pchRequest, char *pchResponseBuffer, uint32_t unResponseBufferSize)
{
    if (unResponseBufferSize >= 1) {
        pchResponseBuffer[0] = 0;
    }
}

vr::DriverPose_t VirtualControllerDriver::GetPose()
{
    std::lock_guard<std::mutex> lock(pose_mutex_);
    return current_pose_;
}

void VirtualControllerDriver::Deactivate()
{
    // Set is_active_ to false to signal the pose update thread to exit
    is_active_ = false;
    
    // Wait for the pose update thread to finish if it's running
    if (pose_update_thread_.joinable())
    {
        pose_update_thread_.join();
    }
    
    controller_index_ = vr::k_unTrackedDeviceIndexInvalid;
}

const std::string &VirtualControllerDriver::GetSerialNumber() const
{
    return serial_number_;
}

// Track input update frequency
static std::chrono::steady_clock::time_point s_lastInputUpdateLog = std::chrono::steady_clock::now();
static int s_inputUpdateCount = 0;

void VirtualControllerDriver::RunFrame()
{
    if (!is_active_) {
        return;
    }

    // Update all input components with their current values
    std::lock_guard<std::mutex> lock(input_mutex_);
    
    // Track input updates
    s_inputUpdateCount++;
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - s_lastInputUpdateLog).count();
    
    // Log input update frequency every 5 seconds
    if (elapsed >= 5) {
        bool isLeft = (serial_number_.find("CTRL_L") != std::string::npos);
        DriverLog("%s controller input update frequency: %d updates in %d seconds (%.2f Hz)", 
                  isLeft ? "Left" : "Right",
                  s_inputUpdateCount, elapsed, 
                  static_cast<float>(s_inputUpdateCount) / elapsed);
        
        // Log current button and analog states
        DriverLog("%s controller button states - a_touch: %s, a_click: %s, trigger_click: %s",
                  isLeft ? "Left" : "Right",
                  button_states_[MyComponent_a_touch] ? "true" : "false",
                  button_states_[MyComponent_a_click] ? "true" : "false",
                  button_states_[MyComponent_trigger_click] ? "true" : "false");
        
        DriverLog("%s controller analog values - trigger_value: %.3f",
                  isLeft ? "Left" : "Right",
                  analog_values_[MyComponent_trigger_value]);
        
        s_inputUpdateCount = 0;
        s_lastInputUpdateLog = now;
    }
    
    // Update button states
    bool isLeft = (serial_number_.find("CTRL_L") != std::string::npos);
    
    // Log the device index and validity
    if (s_inputUpdateCount % 100 == 0) { // Log every 100 updates
        // Get the actual value from the atomic variable
        uint32_t device_index = controller_index_.load();
        bool active = is_active_.load();
        
        DriverLog("%s controller device index: %u, is active: %s", 
                 isLeft ? "Left" : "Right",
                 device_index,
                 active ? "true" : "false");
        
        // Verify input handles are valid
        DriverLog("%s controller input handles - a_touch: %p, a_click: %p, trigger_click: %p",
                  isLeft ? "Left" : "Right",
                  input_handles_[MyComponent_a_touch],
                  input_handles_[MyComponent_a_click],
                  input_handles_[MyComponent_trigger_click]);
    }
    
    // Make sure input handles are valid before updating
    if (input_handles_[MyComponent_a_touch] != vr::k_ulInvalidInputComponentHandle) {
        vr::VRDriverInput()->UpdateBooleanComponent(input_handles_[MyComponent_a_touch], button_states_[MyComponent_a_touch], 0);
    }
    
    if (input_handles_[MyComponent_a_click] != vr::k_ulInvalidInputComponentHandle) {
        vr::VRDriverInput()->UpdateBooleanComponent(input_handles_[MyComponent_a_click], button_states_[MyComponent_a_click], 0);
    }
    
    if (input_handles_[MyComponent_trigger_click] != vr::k_ulInvalidInputComponentHandle) {
        vr::VRDriverInput()->UpdateBooleanComponent(input_handles_[MyComponent_trigger_click], button_states_[MyComponent_trigger_click], 0);
    }
    
    if (input_handles_[MyComponent_grip_click] != vr::k_ulInvalidInputComponentHandle) {
        vr::VRDriverInput()->UpdateBooleanComponent(input_handles_[MyComponent_grip_click], button_states_[MyComponent_grip_click], 0);
    }
    
    if (input_handles_[MyComponent_system_click] != vr::k_ulInvalidInputComponentHandle) {
        vr::VRDriverInput()->UpdateBooleanComponent(input_handles_[MyComponent_system_click], button_states_[MyComponent_system_click], 0);
    }
    
    if (input_handles_[MyComponent_menu_click] != vr::k_ulInvalidInputComponentHandle) {
        vr::VRDriverInput()->UpdateBooleanComponent(input_handles_[MyComponent_menu_click], button_states_[MyComponent_menu_click], 0);
    }
    
    // Update analog values
    vr::VRDriverInput()->UpdateScalarComponent(input_handles_[MyComponent_trigger_value], analog_values_[MyComponent_trigger_value], 0);
}

void VirtualControllerDriver::ProcessEvent(const vr::VREvent_t &vrevent)
{
    // Process any events relevant to the controller
    switch (vrevent.eventType) {
        case vr::VREvent_Input_HapticVibration:
            {
                // Handle haptic feedback
                if (vrevent.data.hapticVibration.componentHandle == input_handles_[MyComponent_haptic]) {
                    float amplitude = vrevent.data.hapticVibration.fAmplitude;
                    float frequency = vrevent.data.hapticVibration.fFrequency;
                    float duration = vrevent.data.hapticVibration.fDurationSeconds;
                    
                    bool isLeft = (serial_number_.find("CTRL_L") != std::string::npos);
                    DriverLog("%s controller haptic feedback: Amplitude %.2f, Frequency %.2f, Duration %.2f",
                             isLeft ? "Left" : "Right", amplitude, frequency, duration);
                }
            }
            break;
    }
}

//-----------------------------------------------------------------------------
// Purpose: Thread function to continuously update the pose
//-----------------------------------------------------------------------------
void VirtualControllerDriver::PoseUpdateThread()
{
    while (is_active_)
    {
        // Inform the vrserver that our tracked device's pose has updated
        vr::VRServerDriverHost()->TrackedDevicePoseUpdated(controller_index_, GetPose(), sizeof(vr::DriverPose_t));

        // Update our pose every five milliseconds
        // In reality, you should update the pose whenever you have new data from your device
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

void VirtualControllerDriver::UpdatePose(const vr::HmdQuaternion_t &orientation, const vr::HmdVector3d_t &position, 
                                       const vr::HmdVector3d_t &velocity, const vr::HmdVector3d_t &angularVelocity)
{
    std::lock_guard<std::mutex> lock(pose_mutex_);
    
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
    current_pose_.result = vr::TrackingResult_Running_OK;
    
    // Log pose update frequency based on controller type (left or right)
    bool isLeft = (serial_number_.find("CTRL_L") != std::string::npos);
    auto now = std::chrono::steady_clock::now();
    
    if (isLeft) {
        s_leftControllerPoseUpdateCount++;
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - s_lastLeftControllerPoseUpdate).count();
        if (elapsed >= 5) { // Log every 5 seconds
            DriverLog("Left controller pose update frequency: %d updates in %d seconds (%.2f Hz)", 
                      s_leftControllerPoseUpdateCount, elapsed, 
                      static_cast<float>(s_leftControllerPoseUpdateCount) / elapsed);
            s_leftControllerPoseUpdateCount = 0;
            s_lastLeftControllerPoseUpdate = now;
        }
    } else {
        s_rightControllerPoseUpdateCount++;
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - s_lastRightControllerPoseUpdate).count();
        if (elapsed >= 5) { // Log every 5 seconds
            DriverLog("Right controller pose update frequency: %d updates in %d seconds (%.2f Hz)", 
                      s_rightControllerPoseUpdateCount, elapsed, 
                      static_cast<float>(s_rightControllerPoseUpdateCount) / elapsed);
            s_rightControllerPoseUpdateCount = 0;
            s_lastRightControllerPoseUpdate = now;
        }
    }
    
    // No need to call TrackedDevicePoseUpdated here as it's now handled by the pose update thread
    
    // Log occasional detailed pose information
    if (is_active_)
    {
        if ((isLeft && s_leftControllerPoseUpdateCount % 100 == 0) || 
            (!isLeft && s_rightControllerPoseUpdateCount % 100 == 0)) { // Log every 100 updates
            DriverLog("%s controller pose detail - Position: [%.3f, %.3f, %.3f], Valid: %s, Result: %d", 
                      isLeft ? "Left" : "Right",
                      position.v[0], position.v[1], position.v[2],
                      current_pose_.poseIsValid ? "true" : "false",
                      current_pose_.result);
        }
    }
    else
    {
        DriverLog("Warning: %s controller pose updated while device is not active!", 
                  isLeft ? "Left" : "Right");
    }
}

void VirtualControllerDriver::UpdateButtonState(VirtualControllerComponent component, bool state)
{
    if (component >= MyComponent_MAX) {
        return;
    }
    
    std::lock_guard<std::mutex> lock(input_mutex_);
    
    // Only log if the state actually changed
    if (button_states_[component] != state) {
        bool isLeft = (serial_number_.find("CTRL_L") != std::string::npos);
        DriverLog("%s controller button %d changed from %s to %s", 
                 isLeft ? "Left" : "Right",
                 component,
                 button_states_[component] ? "true" : "false",
                 state ? "true" : "false");
    }
    
    button_states_[component] = state;
}

void VirtualControllerDriver::UpdateAnalogValue(VirtualControllerComponent component, float value)
{
    if (component >= MyComponent_MAX) {
        return;
    }
    
    std::lock_guard<std::mutex> lock(input_mutex_);
    analog_values_[component] = value;
}
