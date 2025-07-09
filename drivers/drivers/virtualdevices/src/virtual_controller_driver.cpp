//============ Copyright (c) Valve Corporation, All rights reserved. ============
#include "virtual_controller_driver.h"
#include "driverlog.h"
#include "vrmath.h"
#include <string.h>

// Settings section names
static const char *virtual_controller_main_settings_section = "driver_virtualdevices";
static const char *virtual_controller_left_settings_section = "virtualdevices_left_controller";
static const char *virtual_controller_right_settings_section = "virtualdevices_right_controller";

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

	// Let's create our haptic component.
	// These are global across the device, and you can only have one per device.
	vr::VRDriverInput()->CreateHapticComponent( container, "/output/haptic", &input_handles_[ MyComponent_haptic ] );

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
    is_active_ = false;
    controller_index_ = vr::k_unTrackedDeviceIndexInvalid;
}

const std::string &VirtualControllerDriver::GetSerialNumber() const
{
    return serial_number_;
}

void VirtualControllerDriver::RunFrame()
{
    if (!is_active_) {
        return;
    }

    // Update all input components with their current values
    std::lock_guard<std::mutex> lock(input_mutex_);
    
    // Update button states
    vr::VRDriverInput()->UpdateBooleanComponent(input_handles_[MyComponent_a_touch], button_states_[MyComponent_a_touch], 0);
    vr::VRDriverInput()->UpdateBooleanComponent(input_handles_[MyComponent_a_click], button_states_[MyComponent_a_click], 0);
    vr::VRDriverInput()->UpdateBooleanComponent(input_handles_[MyComponent_trigger_click], button_states_[MyComponent_trigger_click], 0);
    
    // Update analog values
    vr::VRDriverInput()->UpdateScalarComponent(input_handles_[MyComponent_trigger_value], analog_values_[MyComponent_trigger_value], 0);
}

void VirtualControllerDriver::ProcessEvent(const vr::VREvent_t &vrevent)
{
    // Handle haptic events
    if (vrevent.eventType == vr::VREvent_Input_HapticVibration)
    {
        if (vrevent.data.hapticVibration.componentHandle == input_handles_[MyComponent_haptic])
        {
            float duration = vrevent.data.hapticVibration.fDurationSeconds;
            float frequency = vrevent.data.hapticVibration.fFrequency;
            float amplitude = vrevent.data.hapticVibration.fAmplitude;

            DriverLog("Haptic event for %s controller. Duration: %.2f, Frequency: %.2f, Amplitude: %.2f",
                controller_role_ == vr::TrackedControllerRole_LeftHand ? "left" : "right",
                duration, frequency, amplitude);
            
            // Here you could forward this haptic event to your external control program
        }
    }
}

void VirtualControllerDriver::UpdatePose(const vr::HmdQuaternion_t &orientation, const vr::HmdVector3d_t &position,
                                       const vr::HmdVector3d_t &velocity, const vr::HmdVector3d_t &angularVelocity)
{
    std::lock_guard<std::mutex> lock(pose_mutex_);
    
    // Update pose with the provided data
    current_pose_.qRotation = orientation;
    
    current_pose_.vecPosition[0] = position.v[0];
    current_pose_.vecPosition[1] = position.v[1];
    current_pose_.vecPosition[2] = position.v[2];
    
    current_pose_.vecVelocity[0] = velocity.v[0];
    current_pose_.vecVelocity[1] = velocity.v[1];
    current_pose_.vecVelocity[2] = velocity.v[2];
    
    current_pose_.vecAngularVelocity[0] = angularVelocity.v[0];
    current_pose_.vecAngularVelocity[1] = angularVelocity.v[1];
    current_pose_.vecAngularVelocity[2] = angularVelocity.v[2];

    current_pose_.result = vr::TrackingResult_Running_OK;
    
    // Submit updated pose to SteamVR
    if (is_active_ && controller_index_ != vr::k_unTrackedDeviceIndexInvalid)
    {
        vr::VRServerDriverHost()->TrackedDevicePoseUpdated(controller_index_, current_pose_, sizeof(vr::DriverPose_t));
    }
}

void VirtualControllerDriver::UpdateButtonState(VirtualControllerComponent component, bool state)
{
    if (component >= MyComponent_MAX) {
        return;
    }
    
    std::lock_guard<std::mutex> lock(input_mutex_);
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
