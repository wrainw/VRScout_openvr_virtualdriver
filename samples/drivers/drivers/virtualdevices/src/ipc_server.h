//============ Copyright (c) Valve Corporation, All rights reserved. ============
#pragma once

#include <memory>
#include <thread>
#include <atomic>
#include <mutex>
#include <string>
#include <functional>
#include <vector>

// Forward declarations
class VirtualHMDDriver;
class VirtualControllerDriver;
class MyTrackerDeviceDriver;

// IPC Server class to handle communication with external control programs
class IPCServer
{
public:
    IPCServer(VirtualHMDDriver* hmd, 
              VirtualControllerDriver* left_controller,
              VirtualControllerDriver* right_controller,
              const std::vector<MyTrackerDeviceDriver*>& trackers);
    ~IPCServer();

    // Start and stop the IPC server
    bool Start();
    void Stop();

    // Process any pending messages
    void ProcessMessages();

private:
    // Thread function for IPC server
    void ServerThread();
    
    // Parse and handle incoming JSON messages
    void HandleMessage(const std::string& message);
    
    // Handle specific command types
    void HandleHMDPoseUpdate(const std::string& json_data);
    void HandleHMDOriginReset(const std::string& json_data);
    void HandleControllerPoseUpdate(const std::string& json_data, bool is_left);
    void HandleControllerButtonUpdate(const std::string& json_data, bool is_left);
    void HandleControllerAnalogUpdate(const std::string& json_data, bool is_left);
    void HandleTrackerPoseUpdate(const std::string& json_data);

    // Device references (not owned by this class)
    VirtualHMDDriver* hmd_;
    VirtualControllerDriver* left_controller_;
    VirtualControllerDriver* right_controller_;
    std::vector<MyTrackerDeviceDriver*> trackers_;
    
    // IPC server state
    std::atomic<bool> running_;
    std::thread server_thread_;
    
    // Named pipe or shared memory handle
    void* ipc_handle_;
    
    // Buffer for incoming messages
    std::vector<char> buffer_;
    std::mutex buffer_mutex_;
};
