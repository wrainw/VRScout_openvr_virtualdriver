//============ Copyright (c) Valve Corporation, All rights reserved. ============
#include "ipc_server.h"
#include "driverlog.h"
#include "virtual_hmd_driver.h"
#include "virtual_controller_driver.h"
#include "tracker_device_driver.h"

#include <Windows.h>
#include <sstream>
#include <thread>
#include <chrono>

// Helper function to convert Windows error codes to readable messages
std::string GetLastErrorAsString(DWORD errorMessageID)
{
    if (errorMessageID == 0) {
        return "No error";
    }
    
    LPSTR messageBuffer = nullptr;
    size_t size = FormatMessageA(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        NULL,
        errorMessageID,
        MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        (LPSTR)&messageBuffer,
        0,
        NULL
    );
    
    std::string message(messageBuffer, size);
    LocalFree(messageBuffer);
    
    return message;
}

// Simple JSON parsing - in a real implementation, you might want to use a proper JSON library
#include <string>
#include <map>
#include <vector>

// Named pipe parameters
const char* PIPE_NAME = "\\\\.\\pipe\\VirtualDevicesControlPipe";
const int BUFFER_SIZE = 4096;

IPCServer::IPCServer(VirtualHMDDriver* hmd, 
                   VirtualControllerDriver* left_controller,
                   VirtualControllerDriver* right_controller,
                   const std::vector<MyTrackerDeviceDriver*>& trackers)
    : hmd_(hmd), left_controller_(left_controller), right_controller_(right_controller), trackers_(trackers),
      running_(false), ipc_handle_(INVALID_HANDLE_VALUE)
{
    buffer_.resize(BUFFER_SIZE);
}

IPCServer::~IPCServer()
{
    Stop();
}

bool IPCServer::Start()
{
    if (running_)
    {
        return true; // Already running
    }

    // Create named pipe
    ipc_handle_ = CreateNamedPipeA(
        PIPE_NAME,
        PIPE_ACCESS_INBOUND,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
        1,                  // Max instances
        0,                  // Output buffer size (not used)
        BUFFER_SIZE,        // Input buffer size
        0,                  // Default timeout
        NULL                // Security attributes
    );

    if (ipc_handle_ == INVALID_HANDLE_VALUE)
    {
        DriverLog("Failed to create named pipe: %d", GetLastError());
        return false;
    }

    // Start server thread
    running_ = true;
    server_thread_ = std::thread(&IPCServer::ServerThread, this);
    
    DriverLog("IPC Server started on pipe: %s", PIPE_NAME);
    return true;
}

void IPCServer::Stop()
{
    if (!running_)
    {
        return;
    }

    // Signal thread to stop
    running_ = false;
    
    // Wait for thread to finish
    if (server_thread_.joinable())
    {
        server_thread_.join();
    }

    // Close pipe handle
    if (ipc_handle_ != INVALID_HANDLE_VALUE)
    {
        CloseHandle(ipc_handle_);
        ipc_handle_ = INVALID_HANDLE_VALUE;
    }
    
    DriverLog("IPC Server stopped");
}

void IPCServer::ProcessMessages()
{
    // This is called from the main thread in RunFrame
    // We don't need to do anything here since the server thread handles message processing
}

void IPCServer::ServerThread()
{
    DriverLog("IPC Server thread started");
    
    while (running_)
    {
        // Wait for client connection
        DriverLog("Waiting for client connection on pipe: %s", PIPE_NAME);
        BOOL connected = ConnectNamedPipe(ipc_handle_, NULL);
        
        if (!connected && GetLastError() != ERROR_PIPE_CONNECTED)
        {
            DWORD error = GetLastError();
            DriverLog("Failed to connect to client. Error code: %d, Error message: %s", error, GetLastErrorAsString(error).c_str());
            
            // Recreate the pipe
            DriverLog("Recreating the named pipe...");
            CloseHandle(ipc_handle_);
            ipc_handle_ = CreateNamedPipeA(
                PIPE_NAME,
                PIPE_ACCESS_INBOUND,
                PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                1, 0, BUFFER_SIZE, 0, NULL
            );
            
            if (ipc_handle_ == INVALID_HANDLE_VALUE)
            {
                error = GetLastError();
                DriverLog("Failed to recreate named pipe. Error code: %d, Error message: %s", 
                          error, GetLastErrorAsString(error).c_str());
                break;
            }
            
            continue;
        }
        
        DriverLog("Client connected successfully! Checking device status:");
        // Log the status of all devices
        if (hmd_) {
            DriverLog("HMD status - Active: %s, Device Index: %u", 
                      hmd_->IsActive() ? "true" : "false", hmd_->GetDeviceIndex());
        } else {
            DriverLog("HMD is null!");
        }
        
        if (left_controller_) {
            DriverLog("Left controller status - Active: %s, Device Index: %u", 
                      left_controller_->IsActive() ? "true" : "false", left_controller_->GetDeviceIndex());
        } else {
            DriverLog("Left controller is null!");
        }
        
        if (right_controller_) {
            DriverLog("Right controller status - Active: %s, Device Index: %u", 
                      right_controller_->IsActive() ? "true" : "false", right_controller_->GetDeviceIndex());
        } else {
            DriverLog("Right controller is null!");
        }
        
        // Read messages from client
        while (running_)
        {
            DWORD bytesRead = 0;
            BOOL success = ReadFile(
                ipc_handle_,
                buffer_.data(),
                static_cast<DWORD>(buffer_.size()),
                &bytesRead,
                NULL
            );
            
            if (!success || bytesRead == 0)
            {
                DWORD error = GetLastError();
                if (error == ERROR_BROKEN_PIPE)
                {
                    DriverLog("Client disconnected. Checking device status after disconnect:");
                    // Log the status of all devices after disconnect
                    if (hmd_) {
                        DriverLog("HMD status - Active: %s, Device Index: %u", 
                                  hmd_->IsActive() ? "true" : "false", hmd_->GetDeviceIndex());
                    }
                    
                    if (left_controller_) {
                        DriverLog("Left controller status - Active: %s, Device Index: %u", 
                                  left_controller_->IsActive() ? "true" : "false", left_controller_->GetDeviceIndex());
                    }
                    
                    if (right_controller_) {
                        DriverLog("Right controller status - Active: %s, Device Index: %u", 
                                  right_controller_->IsActive() ? "true" : "false", right_controller_->GetDeviceIndex());
                    }
                }
                else
                {
                    DriverLog("ReadFile failed: %d", error);
                }
                break;
            }
            
            // Process the message
            std::string message(buffer_.data(), bytesRead);
            HandleMessage(message);
        }
        
        // Disconnect client
        DisconnectNamedPipe(ipc_handle_);
    }
    
    DriverLog("IPC Server thread stopped");
}

// Very simple JSON parsing - in a real implementation, use a proper JSON library
std::string ExtractJsonValue(const std::string& json, const std::string& key)
{
    std::string keyPattern = "\"" + key + "\"";
    size_t keyPos = json.find(keyPattern);
    if (keyPos == std::string::npos)
        return "";
    
    size_t colonPos = json.find(':', keyPos);
    if (colonPos == std::string::npos)
        return "";
    
    size_t valueStart = json.find_first_not_of(" \t\r\n", colonPos + 1);
    if (valueStart == std::string::npos)
        return "";
    
    if (json[valueStart] == '"')
    {
        // String value
        size_t valueEnd = json.find('"', valueStart + 1);
        if (valueEnd == std::string::npos)
            return "";
        return json.substr(valueStart + 1, valueEnd - valueStart - 1);
    }
    else if (json[valueStart] == '{' || json[valueStart] == '[')
    {
        // Object or array - not handling nested structures in this simple parser
        return "";
    }
    else
    {
        // Number or boolean
        size_t valueEnd = json.find_first_of(",}\r\n", valueStart);
        if (valueEnd == std::string::npos)
            valueEnd = json.length();
        return json.substr(valueStart, valueEnd - valueStart);
    }
}

double ExtractJsonDouble(const std::string& json, const std::string& key, double defaultValue = 0.0)
{
    std::string value = ExtractJsonValue(json, key);
    if (value.empty())
        return defaultValue;
    
    try {
        return std::stod(value);
    }
    catch (...) {
        return defaultValue;
    }
}

bool ExtractJsonBool(const std::string& json, const std::string& key, bool defaultValue = false)
{
    std::string value = ExtractJsonValue(json, key);
    if (value.empty()) return defaultValue;
    return (value == "true") || (value == "1");
}

void IPCServer::HandleMessage(const std::string& message)
{
    // Extract command type
    std::string commandType = ExtractJsonValue(message, "command");
    
    // Log the received message
    DriverLog("Received message: %s", message.c_str());
    
    if (commandType == "hmd_pose")
    {
        DriverLog("Processing HMD pose update");
        HandleHMDPoseUpdate(message);
    }
    else if (commandType == "hmd_reset_origin" || commandType == "hmd_origin_reset")
    {
        DriverLog("Processing HMD origin reset request");
        HandleHMDOriginReset(message);
    }
    else if (commandType == "left_controller_pose")
    {
        DriverLog("Processing left controller pose update");
        HandleControllerPoseUpdate(message, true);
    }
    else if (commandType == "right_controller_pose")
    {
        DriverLog("Processing right controller pose update");
        HandleControllerPoseUpdate(message, false);
    }
    else if (commandType == "left_controller_input")
    {
        DriverLog("Processing left controller button update");
        HandleControllerButtonUpdate(message, true);
    }
    else if (commandType == "right_controller_input")
    {
        DriverLog("Processing right controller button update");
        HandleControllerButtonUpdate(message, false);
    }
    else if (commandType == "left_controller_analog")
    {
        DriverLog("Processing left controller analog update");
        HandleControllerAnalogUpdate(message, true);
    }
    else if (commandType == "right_controller_analog")
    {
        DriverLog("Processing right controller analog update");
        HandleControllerAnalogUpdate(message, false);
    }
    else if (commandType == "tracker_pose")
    {
        DriverLog("Processing tracker pose update");
        HandleTrackerPoseUpdate(message);
    }
    else
    {
        DriverLog("Unknown command type: %s", commandType.c_str());
    }
}

void IPCServer::HandleHMDPoseUpdate(const std::string& json_data)
{
    if (!hmd_)
    {
        DriverLog("Error: HMD is null for pose update");
        return;
    }
    
    // Extract position
    double pos_x = ExtractJsonDouble(json_data, "pos_x");
    double pos_y = ExtractJsonDouble(json_data, "pos_y");
    double pos_z = ExtractJsonDouble(json_data, "pos_z");
    
    // Extract orientation (quaternion)
    double quat_w = ExtractJsonDouble(json_data, "quat_w", 1.0);
    double quat_x = ExtractJsonDouble(json_data, "quat_x");
    double quat_y = ExtractJsonDouble(json_data, "quat_y");
    double quat_z = ExtractJsonDouble(json_data, "quat_z");
    
    // Extract velocity (optional)
    double vel_x = ExtractJsonDouble(json_data, "vel_x");
    double vel_y = ExtractJsonDouble(json_data, "vel_y");
    double vel_z = ExtractJsonDouble(json_data, "vel_z");
    
    // Extract angular velocity (optional)
    double ang_vel_x = ExtractJsonDouble(json_data, "ang_vel_x");
    double ang_vel_y = ExtractJsonDouble(json_data, "ang_vel_y");
    double ang_vel_z = ExtractJsonDouble(json_data, "ang_vel_z");
    
    // Log the extracted pose data
    DriverLog("HMD pose - Position: [%.3f, %.3f, %.3f], Orientation: [%.3f, %.3f, %.3f, %.3f]",
              pos_x, pos_y, pos_z,
              quat_w, quat_x, quat_y, quat_z);
    
    // Create data structures for the HMD driver
    vr::HmdQuaternion_t orientation = {quat_w, quat_x, quat_y, quat_z};
    vr::HmdVector3d_t position = {pos_x, pos_y, pos_z};
    vr::HmdVector3d_t velocity = {vel_x, vel_y, vel_z};
    vr::HmdVector3d_t angularVelocity = {ang_vel_x, ang_vel_y, ang_vel_z};
    
    // Update HMD pose
    hmd_->UpdatePose(orientation, position, velocity, angularVelocity);
    
    // Log the device index to verify it's valid
    DriverLog("HMD device index: %u", hmd_->GetDeviceIndex());
}

void IPCServer::HandleHMDOriginReset(const std::string& json_data)
{
    if (!hmd_)
    {
        DriverLog("Error: HMD is null for origin reset");
        return;
    }

    (void)json_data;

    const bool reset_applied = hmd_->ResetOrigin();
    DriverLog("HMD origin reset %s", reset_applied ? "applied" : "ignored");
}

void IPCServer::HandleControllerPoseUpdate(const std::string& json_data, bool is_left)
{
    VirtualControllerDriver* controller = is_left ? left_controller_ : right_controller_;
    if (!controller)
    {
        DriverLog("Error: %s controller is null for pose update", is_left ? "Left" : "Right");
        return;
    }
    
    // Extract position
    double pos_x = ExtractJsonDouble(json_data, "pos_x");
    double pos_y = ExtractJsonDouble(json_data, "pos_y");
    double pos_z = ExtractJsonDouble(json_data, "pos_z");
    
    // Extract orientation (quaternion)
    double quat_w = ExtractJsonDouble(json_data, "quat_w", 1.0);
    double quat_x = ExtractJsonDouble(json_data, "quat_x");
    double quat_y = ExtractJsonDouble(json_data, "quat_y");
    double quat_z = ExtractJsonDouble(json_data, "quat_z");
    
    // Extract velocity (optional)
    double vel_x = ExtractJsonDouble(json_data, "vel_x");
    double vel_y = ExtractJsonDouble(json_data, "vel_y");
    double vel_z = ExtractJsonDouble(json_data, "vel_z");
    
    // Extract angular velocity (optional)
    double ang_vel_x = ExtractJsonDouble(json_data, "ang_vel_x");
    double ang_vel_y = ExtractJsonDouble(json_data, "ang_vel_y");
    double ang_vel_z = ExtractJsonDouble(json_data, "ang_vel_z");
    
    // Log the extracted pose data
    DriverLog("%s controller pose - Position: [%.3f, %.3f, %.3f], Orientation: [%.3f, %.3f, %.3f, %.3f]",
              is_left ? "Left" : "Right",
              pos_x, pos_y, pos_z,
              quat_w, quat_x, quat_y, quat_z);
    
    // Create data structures for the controller driver
    vr::HmdQuaternion_t orientation = {quat_w, quat_x, quat_y, quat_z};
    vr::HmdVector3d_t position = {pos_x, pos_y, pos_z};
    vr::HmdVector3d_t velocity = {vel_x, vel_y, vel_z};
    vr::HmdVector3d_t angularVelocity = {ang_vel_x, ang_vel_y, ang_vel_z};
    
    // Update controller pose
    controller->UpdatePose(orientation, position, velocity, angularVelocity);
    
    // Log the device index and tracking status
    DriverLog("%s controller index for pose update: %u", 
              is_left ? "Left" : "Right", 
              controller->GetDeviceIndex());
}

// Track persistent button states for each controller
static struct {
    // A/X button
    bool a_touch = false;
    bool a_click = false;
    
    // B/Y button
    bool b_touch = false;
    bool b_click = false;
    
    // Trigger
    bool trigger_touch = false;
    bool trigger_click = false;
    float trigger_value = 0.0f;
    
    // Grip
    bool grip_touch = false;
    bool grip_click = false;
    float grip_value = 0.0f;
    
    // System button
    bool system_touch = false;
    bool system_click = false;
    
    // Joystick
    float joystick_x = 0.0f;
    float joystick_y = 0.0f;
    bool joystick_click = false;
    bool joystick_touch = false;
    
    // Thumbrest
    bool thumbrest_touch = false;
} left_button_state, right_button_state;

void IPCServer::HandleControllerButtonUpdate(const std::string& json_data, bool is_left)
{
    VirtualControllerDriver* controller = is_left ? left_controller_ : right_controller_;
    if (!controller)
    {
        DriverLog("Error: %s controller is null", is_left ? "Left" : "Right");
        return;
    }
    
    // Get reference to the appropriate persistent state
    auto& button_state = is_left ? left_button_state : right_button_state;
    
    // Update states that are explicitly included in the message
    // A/X button
    button_state.a_touch = ExtractJsonBool(json_data, "a_touch", button_state.a_touch);
    button_state.a_click = ExtractJsonBool(json_data, "a_click", button_state.a_click);
    
    // B/Y button (may not be in older messages)
    button_state.b_touch = ExtractJsonBool(json_data, "b_touch", button_state.b_touch);
    button_state.b_click = ExtractJsonBool(json_data, "b_click", button_state.b_click);
    
    // Trigger
    button_state.trigger_touch = ExtractJsonBool(json_data, "trigger_touch", button_state.trigger_touch);
    button_state.trigger_click = ExtractJsonBool(json_data, "trigger_click", button_state.trigger_click);
    
    // Grip
    button_state.grip_touch = ExtractJsonBool(json_data, "grip_touch", button_state.grip_touch);
    button_state.grip_click = ExtractJsonBool(json_data, "grip_click", button_state.grip_click);
    
    // System button
    button_state.system_touch = ExtractJsonBool(json_data, "system_touch", button_state.system_touch);
    button_state.system_click = ExtractJsonBool(json_data, "system_click", button_state.system_click);
    
    // Joystick
    button_state.joystick_click = ExtractJsonBool(json_data, "joystick_click", button_state.joystick_click);
    button_state.joystick_touch = ExtractJsonBool(json_data, "joystick_touch", button_state.joystick_touch);
    
    // Thumbrest
    button_state.thumbrest_touch = ExtractJsonBool(json_data, "thumbrest_touch", button_state.thumbrest_touch);
    
    // Log the current button states (simplified to avoid too much logging)
    DriverLog("%s controller button update received", is_left ? "Left" : "Right");
    
    // Update controller button states with persistent values
    // A/X button
    if (is_left) {
        controller->UpdateButtonState(MyComponent_a_touch, button_state.a_touch); // X touch
        controller->UpdateButtonState(MyComponent_a_click, button_state.a_click); // X click
        controller->UpdateButtonState(MyComponent_b_touch, button_state.b_touch); // Y touch
        controller->UpdateButtonState(MyComponent_b_click, button_state.b_click); // Y click
    } else {
        controller->UpdateButtonState(MyComponent_a_touch, button_state.a_touch); // A touch
        controller->UpdateButtonState(MyComponent_a_click, button_state.a_click); // A click
        controller->UpdateButtonState(MyComponent_b_touch, button_state.b_touch); // B touch
        controller->UpdateButtonState(MyComponent_b_click, button_state.b_click); // B click
    }
    
    // Trigger
    controller->UpdateButtonState(MyComponent_trigger_touch, button_state.trigger_touch);
    controller->UpdateButtonState(MyComponent_trigger_click, button_state.trigger_click);
    
    // Grip
    controller->UpdateButtonState(MyComponent_grip_touch, button_state.grip_touch);
    controller->UpdateButtonState(MyComponent_grip_click, button_state.grip_click);
    
    // System button (only on left controller)
    if (is_left) {
        controller->UpdateButtonState(MyComponent_system_touch, button_state.system_touch);
        controller->UpdateButtonState(MyComponent_system_click, button_state.system_click);
    }
    
    // Joystick
    controller->UpdateButtonState(MyComponent_joystick_click, button_state.joystick_click);
    controller->UpdateButtonState(MyComponent_joystick_touch, button_state.joystick_touch);
    
    // Thumbrest
    controller->UpdateButtonState(MyComponent_thumbrest_touch, button_state.thumbrest_touch);
    
    // Log the device index to verify it's valid
    DriverLog("%s controller index: %u", 
              is_left ? "Left" : "Right", 
              controller->GetDeviceIndex());
}

void IPCServer::HandleTrackerPoseUpdate(const std::string& json_data)
{
    int tracker_id = std::stoi(ExtractJsonValue(json_data, "tracker_id"));

    if (tracker_id < 0 || tracker_id >= trackers_.size() || !trackers_[tracker_id])
    {
        DriverLog("Error: Invalid tracker ID or tracker is null for pose update");
        return;
    }

    MyTrackerDeviceDriver* tracker = trackers_[tracker_id];

    // Extract position
    double pos_x = ExtractJsonDouble(json_data, "pos_x");
    double pos_y = ExtractJsonDouble(json_data, "pos_y");
    double pos_z = ExtractJsonDouble(json_data, "pos_z");

    // Extract orientation (quaternion)
    double quat_w = ExtractJsonDouble(json_data, "quat_w", 1.0);
    double quat_x = ExtractJsonDouble(json_data, "quat_x");
    double quat_y = ExtractJsonDouble(json_data, "quat_y");
    double quat_z = ExtractJsonDouble(json_data, "quat_z");

    // Create data structures for the tracker driver
    vr::HmdQuaternion_t orientation = { quat_w, quat_x, quat_y, quat_z };
    vr::HmdVector3d_t position = { pos_x, pos_y, pos_z };

    // Update tracker pose
    tracker->UpdatePose(orientation, position);
}

void IPCServer::HandleControllerAnalogUpdate(const std::string& json_data, bool is_left)
{
    VirtualControllerDriver* controller = is_left ? left_controller_ : right_controller_;
    if (!controller)
    {
        DriverLog("Error: %s controller is null for analog update", is_left ? "Left" : "Right");
        return;
    }
    
    // Get reference to the appropriate persistent state
    auto& button_state = is_left ? left_button_state : right_button_state;
    
    // Extract analog values
    double trigger_value = ExtractJsonDouble(json_data, "trigger_value", button_state.trigger_value);
    double grip_value = ExtractJsonDouble(json_data, "grip_value", button_state.grip_value);
    double joystick_x = ExtractJsonDouble(json_data, "joystick_x", button_state.joystick_x);
    double joystick_y = ExtractJsonDouble(json_data, "joystick_y", button_state.joystick_y);
    
    // Update persistent state
    button_state.trigger_value = static_cast<float>(trigger_value);
    button_state.grip_value = static_cast<float>(grip_value);
    button_state.joystick_x = static_cast<float>(joystick_x);
    button_state.joystick_y = static_cast<float>(joystick_y);
    
    // Log the extracted analog values
    DriverLog("%s controller analog update received",
              is_left ? "Left" : "Right");
    
    // Update controller analog values with new component layout
    controller->UpdateAnalogValue(MyComponent_trigger_value, static_cast<float>(trigger_value));
    controller->UpdateAnalogValue(MyComponent_grip_value, static_cast<float>(grip_value));
    controller->UpdateAnalogValue(MyComponent_joystick_x, static_cast<float>(joystick_x));
    controller->UpdateAnalogValue(MyComponent_joystick_y, static_cast<float>(joystick_y));
    
    // Log the device index to verify it's valid
    DriverLog("%s controller index for analog update: %u", 
              is_left ? "Left" : "Right", 
              controller->GetDeviceIndex());
}
