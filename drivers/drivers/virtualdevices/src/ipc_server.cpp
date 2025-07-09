//============ Copyright (c) Valve Corporation, All rights reserved. ============
#include "ipc_server.h"
#include "driverlog.h"
#include "virtual_hmd_driver.h"
#include "virtual_controller_driver.h"

#include <Windows.h>
#include <sstream>
#include <thread>
#include <chrono>

// Simple JSON parsing - in a real implementation, you might want to use a proper JSON library
#include <string>
#include <map>
#include <vector>

// Named pipe parameters
const char* PIPE_NAME = "\\\\.\\pipe\\VirtualDevicesControlPipe";
const int BUFFER_SIZE = 4096;

IPCServer::IPCServer(VirtualHMDDriver* hmd, 
                   VirtualControllerDriver* left_controller,
                   VirtualControllerDriver* right_controller)
    : hmd_(hmd), left_controller_(left_controller), right_controller_(right_controller),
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
        DriverLog("Waiting for client connection...");
        BOOL connected = ConnectNamedPipe(ipc_handle_, NULL);
        
        if (!connected && GetLastError() != ERROR_PIPE_CONNECTED)
        {
            DriverLog("Failed to connect to client: %d", GetLastError());
            
            // Recreate the pipe
            CloseHandle(ipc_handle_);
            ipc_handle_ = CreateNamedPipeA(
                PIPE_NAME,
                PIPE_ACCESS_INBOUND,
                PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                1, 0, BUFFER_SIZE, 0, NULL
            );
            
            if (ipc_handle_ == INVALID_HANDLE_VALUE)
            {
                DriverLog("Failed to recreate named pipe: %d", GetLastError());
                break;
            }
            
            continue;
        }
        
        DriverLog("Client connected");
        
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
                    DriverLog("Client disconnected");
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
    if (value.empty())
        return defaultValue;
    
    return value == "true" || value == "1";
}

void IPCServer::HandleMessage(const std::string& message)
{
    // Extract command type
    std::string commandType = ExtractJsonValue(message, "command");
    
    if (commandType == "hmd_pose")
    {
        HandleHMDPoseUpdate(message);
    }
    else if (commandType == "left_controller_pose")
    {
        HandleControllerPoseUpdate(message, true);
    }
    else if (commandType == "right_controller_pose")
    {
        HandleControllerPoseUpdate(message, false);
    }
    else if (commandType == "left_controller_input")
    {
        HandleControllerButtonUpdate(message, true);
    }
    else if (commandType == "right_controller_input")
    {
        HandleControllerButtonUpdate(message, false);
    }
    else if (commandType == "left_controller_analog")
    {
        HandleControllerAnalogUpdate(message, true);
    }
    else if (commandType == "right_controller_analog")
    {
        HandleControllerAnalogUpdate(message, false);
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
    
    // Create data structures for the HMD driver
    vr::HmdQuaternion_t orientation = {quat_w, quat_x, quat_y, quat_z};
    vr::HmdVector3d_t position = {pos_x, pos_y, pos_z};
    vr::HmdVector3d_t velocity = {vel_x, vel_y, vel_z};
    vr::HmdVector3d_t angularVelocity = {ang_vel_x, ang_vel_y, ang_vel_z};
    
    // Update HMD pose
    hmd_->UpdatePose(orientation, position, velocity, angularVelocity);
}

void IPCServer::HandleControllerPoseUpdate(const std::string& json_data, bool is_left)
{
    VirtualControllerDriver* controller = is_left ? left_controller_ : right_controller_;
    if (!controller)
    {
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
    
    // Create data structures for the controller driver
    vr::HmdQuaternion_t orientation = {quat_w, quat_x, quat_y, quat_z};
    vr::HmdVector3d_t position = {pos_x, pos_y, pos_z};
    vr::HmdVector3d_t velocity = {vel_x, vel_y, vel_z};
    vr::HmdVector3d_t angularVelocity = {ang_vel_x, ang_vel_y, ang_vel_z};
    
    // Update controller pose
    controller->UpdatePose(orientation, position, velocity, angularVelocity);
}

void IPCServer::HandleControllerButtonUpdate(const std::string& json_data, bool is_left)
{
    VirtualControllerDriver* controller = is_left ? left_controller_ : right_controller_;
    if (!controller)
    {
        return;
    }
    
    // Extract button states
    bool trigger_click = ExtractJsonBool(json_data, "trigger_click");
    bool trackpad_touch = ExtractJsonBool(json_data, "trackpad_touch");
    bool trackpad_click = ExtractJsonBool(json_data, "trackpad_click");
    bool grip_click = ExtractJsonBool(json_data, "grip_click");
    bool system_click = ExtractJsonBool(json_data, "system_click");
    bool menu_click = ExtractJsonBool(json_data, "menu_click");
    
    // Update controller button states
    controller->UpdateButtonState(Component_Trigger_Click, trigger_click);
    controller->UpdateButtonState(Component_Trackpad_Touch, trackpad_touch);
    controller->UpdateButtonState(Component_Trackpad_Click, trackpad_click);
    controller->UpdateButtonState(Component_Grip_Click, grip_click);
    controller->UpdateButtonState(Component_System_Click, system_click);
    controller->UpdateButtonState(Component_ApplicationMenu_Click, menu_click);
}

void IPCServer::HandleControllerAnalogUpdate(const std::string& json_data, bool is_left)
{
    VirtualControllerDriver* controller = is_left ? left_controller_ : right_controller_;
    if (!controller)
    {
        return;
    }
    
    // Extract analog values
    double trigger_value = ExtractJsonDouble(json_data, "trigger_value");
    double trackpad_x = ExtractJsonDouble(json_data, "trackpad_x");
    double trackpad_y = ExtractJsonDouble(json_data, "trackpad_y");
    
    // Update controller analog values
    controller->UpdateAnalogValue(Component_Trigger_Value, static_cast<float>(trigger_value));
    controller->UpdateAnalogValue(Component_Trackpad_X, static_cast<float>(trackpad_x));
    controller->UpdateAnalogValue(Component_Trackpad_Y, static_cast<float>(trackpad_y));
}
