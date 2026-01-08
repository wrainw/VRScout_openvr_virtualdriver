//============ Copyright (c) Valve Corporation, All rights reserved. ============
#pragma once

#include <array>
#include <string>

#include "openvr_driver.h"
#include <atomic>
#include <thread>
#include <mutex>

//-----------------------------------------------------------------------------
// Purpose: Represents a single tracked device in the system.
// What this device actually is (controller, hmd) depends on the
// properties you set within the device (see implementation of Activate)
//-----------------------------------------------------------------------------
class MyTrackerDeviceDriver : public vr::ITrackedDeviceServerDriver
{
public:
	MyTrackerDeviceDriver( unsigned int my_tracker_id );

	vr::EVRInitError Activate( uint32_t unObjectId ) override;

	void EnterStandby() override;

	void *GetComponent( const char *pchComponentNameAndVersion ) override;

	void DebugRequest( const char *pchRequest, char *pchResponseBuffer, uint32_t unResponseBufferSize ) override;

	vr::DriverPose_t GetPose() override;

	void Deactivate() override;

	// ----- Functions we declare ourselves below -----

	const std::string &MyGetSerialNumber();

	void MyRunFrame();
	void MyProcessEvent( const vr::VREvent_t &vrevent );

	// Methods for external control
    void UpdatePose(const vr::HmdQuaternion_t &orientation, const vr::HmdVector3d_t &position, 
                   const vr::HmdVector3d_t &velocity = {0, 0, 0}, 
                   const vr::HmdVector3d_t &angularVelocity = {0, 0, 0});

private:
	unsigned int my_tracker_id_;

	std::atomic< vr::TrackedDeviceIndex_t > my_device_index_;

	std::string my_device_model_number_;
	std::string my_device_serial_number_;

	vr::VRInputComponentHandle_t poseComponent = vr::k_ulInvalidInputComponentHandle;

	// Pose data with mutex for thread safety
    std::mutex pose_mutex_;
    vr::DriverPose_t current_pose_;

	std::atomic< bool > is_active_;
	std::thread my_pose_update_thread_;
	void MyPoseUpdateThread();
};