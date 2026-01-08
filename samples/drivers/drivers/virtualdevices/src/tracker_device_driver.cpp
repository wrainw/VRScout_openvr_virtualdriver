//============ Copyright (c) Valve Corporation, All rights reserved. ============
#include "tracker_device_driver.h"

#include "driverlog.h"
#include "vrmath.h"
#include <mutex>

static vr::HmdMatrix34_t Matrix34FromQuatPos(const vr::HmdQuaternion_t& q,
                                             const double px, const double py, const double pz)
{
    // q: w,x,y,z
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

MyTrackerDeviceDriver::MyTrackerDeviceDriver( unsigned int my_tracker_id )
{
	// Set a member to keep track of whether we've activated yet or not
	is_active_ = false;

	my_tracker_id_ = my_tracker_id;

	my_device_model_number_ = "Vive Tracker Pro MV";
	my_device_serial_number_ = "VIVE_TRACKER_" + std::to_string( my_tracker_id_ );

	// Here's an example of how to use our logging wrapper around IVRDriverLog
	// In SteamVR logs (SteamVR Hamburger Menu > Developer Settings > Web console) drivers have a prefix of
	// "<driver_name>:". You can search this in the top search bar to find the info that you've logged.
	DriverLog( "My Tracker Model Number: %s", my_device_model_number_.c_str() );
	DriverLog( "My Tracker Serial Number: %s", my_device_serial_number_.c_str() );

	// Initialize pose data
    vr::DriverPose_t current_pose_ = {};

    // These need to be set to be valid quaternions. The device won't appear otherwise.
    current_pose_.qWorldFromDriverRotation.w = 1.f;
    current_pose_.qDriverFromHeadRotation.w = 1.f;
    current_pose_.qRotation.w = 1.f;
    
    current_pose_.poseIsValid = true;
    current_pose_.deviceIsConnected = true;
}

//-----------------------------------------------------------------------------
// Purpose: This is called by vrserver after our
//  IServerTrackedDeviceProvider calls IVRServerDriverHost::TrackedDeviceAdded.
//-----------------------------------------------------------------------------
vr::EVRInitError MyTrackerDeviceDriver::Activate( uint32_t unObjectId )
{
	// Set an member to keep track of whether we've activated yet or not
	is_active_ = true;

	// Let's keep track of our device index. It'll be useful later.
	my_device_index_ = unObjectId;

	// Properties are stored in containers, usually one container per device index. We need to get this container to set
	// The properties we want, so we call this to retrieve a handle to it.
	vr::PropertyContainerHandle_t container = vr::VRProperties()->TrackedDeviceToPropertyContainer( my_device_index_ );

	// Let's begin setting up the properties now we've got our container.
	// A list of properties available is contained in vr::ETrackedDeviceProperty.

	// First, let's set the model number.
	vr::VRProperties()->SetStringProperty(container, vr::Prop_TrackingSystemName_String, "lighthouse");
	vr::VRProperties()->SetStringProperty( container, vr::Prop_ModelNumber_String, "Vive Tracker Pro MV");
	vr::VRProperties()->SetStringProperty(container, vr::Prop_ControllerType_String, "vive_tracker");
	vr::VRProperties()->SetStringProperty(container, vr::Prop_RenderModelName_String, "{htc}/rendermodels/vr_tracker_vive_1_0");
	vr::VRProperties()->SetStringProperty(container, vr::Prop_ManufacturerName_String, "HTC");
	vr::VRProperties()->SetStringProperty(container, vr::Prop_HardwareRevision_String, "1.0");
	vr::VRProperties()->SetInt32Property(container, vr::Prop_DeviceClass_Int32, vr::TrackedDeviceClass_GenericTracker);
	vr::VRProperties()->SetInt32Property(container, vr::Prop_ControllerRoleHint_Int32, vr::TrackedControllerRole_Invalid);


	// Now let's set up our inputs

	// This tells the UI what to show the user for bindings for this controller,
	// As well as what default bindings should be for legacy apps.
	// Note, we can use the wildcard {<driver_name>} to match the root folder location
	// of our driver.
	vr::VRProperties()->SetStringProperty(container, vr::Prop_InputProfilePath_String, "{virtualdevices}/input/vive_tracker_profile.json");

	// vr::VRDriverInput()->CreatePoseComponent(container,"/pose/raw", &poseComponent);

	vr::EVRInputError poseErr =
		vr::VRDriverInput()->CreatePoseComponent(
			container,
			"/pose/raw",
			&poseComponent
		);

	DriverLog(
		"[Tracker %u] CreatePoseComponent('/pose/raw') err=%d handle=0x%llx container=0x%llx this=%p",
		int(my_device_index_),                       // 你构造函数里传的 i
		poseErr,
		(unsigned long long)poseComponent,
		(unsigned long long)container,
		this
	);


	my_pose_update_thread_ = std::thread( &MyTrackerDeviceDriver::MyPoseUpdateThread, this );

	// We've activated everything successfully!
	// Let's tell SteamVR that by saying we don't have any errors.
	return vr::VRInitError_None;
}

//-----------------------------------------------------------------------------
// Purpose: If you're an HMD, this is where you would return an implementation
// of vr::IVRDisplayComponent, vr::IVRVirtualDisplay or vr::IVRDirectModeComponent.
//
// But this a simple example to demo for a controller, so we'll just return nullptr here.
//-----------------------------------------------------------------------------
void *MyTrackerDeviceDriver::GetComponent( const char *pchComponentNameAndVersion )
{
	return nullptr;
}

//-----------------------------------------------------------------------------
// Purpose: This is called by vrserver when a debug request has been made from an application to the driver.
// What is in the response and request is up to the application and driver to figure out themselves.
//-----------------------------------------------------------------------------
void MyTrackerDeviceDriver::DebugRequest(
	const char *pchRequest, char *pchResponseBuffer, uint32_t unResponseBufferSize )
{
	if ( unResponseBufferSize >= 1 )
		pchResponseBuffer[ 0 ] = 0;
}

//-----------------------------------------------------------------------------
// Purpose: This is never called by vrserver in recent OpenVR versions,
// but is useful for giving data to vr::VRServerDriverHost::TrackedDevicePoseUpdated.
//-----------------------------------------------------------------------------
vr::DriverPose_t MyTrackerDeviceDriver::GetPose()
{
	std::lock_guard<std::mutex> lock(pose_mutex_);
    return current_pose_;
}

void MyTrackerDeviceDriver::MyPoseUpdateThread()
{
	// while ( is_active_ )
	// {
	// 	// Inform the vrserver that our tracked device's pose has updated, giving it the pose returned by our GetPose().
	// 	vr::VRServerDriverHost()->TrackedDevicePoseUpdated( my_device_index_, GetPose(), sizeof( vr::DriverPose_t ) );

	// 	// Update our pose every five milliseconds.
	// 	// In reality, you should update the pose whenever you have new data from your device.
	// 	std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
	// }
}

//-----------------------------------------------------------------------------
// Purpose: This is called by vrserver when the device should enter standby mode.
// The device should be put into whatever low power mode it has.
// We don't really have anything to do here, so let's just log something.
//-----------------------------------------------------------------------------
void MyTrackerDeviceDriver::EnterStandby()
{
	DriverLog( "Tracker has been put into standby" );
}

//-----------------------------------------------------------------------------
// Purpose: This is called by vrserver when the device should deactivate.
// This is typically at the end of a session
// The device should free any resources it has allocated here.
//-----------------------------------------------------------------------------
void MyTrackerDeviceDriver::Deactivate()
{
	// Let's join our pose thread that's running
	// by first checking then setting is_active_ to false to break out
	// of the while loop, if it's running, then call .join() on the thread
	if ( is_active_.exchange( false ) )
	{
		my_pose_update_thread_.join();
	}

	// unassign our controller index (we don't want to be calling vrserver anymore after Deactivate() has been called
	my_device_index_ = vr::k_unTrackedDeviceIndexInvalid;
}


//-----------------------------------------------------------------------------
// Purpose: This is called by our IServerTrackedDeviceProvider when its RunFrame() method gets called.
// It's not part of the ITrackedDeviceServerDriver interface, we created it ourselves.
//-----------------------------------------------------------------------------
void MyTrackerDeviceDriver::MyRunFrame()
{
	// A Vive Tracker has no inputs, so this is intentionally empty
}


//-----------------------------------------------------------------------------
// Purpose: This is called by our IServerTrackedDeviceProvider when it pops an event off the event queue.
// It's not part of the ITrackedDeviceServerDriver interface, we created it ourselves.
//-----------------------------------------------------------------------------
void MyTrackerDeviceDriver::MyProcessEvent( const vr::VREvent_t &vrevent )
{
	// Our tracker doesn't have any events it wants to process.
}

//-----------------------------------------------------------------------------
// Purpose: Our IServerTrackedDeviceProvider needs our serial number to add us to vrserver.
// It's not part of the ITrackedDeviceServerDriver interface, we created it ourselves.
//-----------------------------------------------------------------------------
const std::string &MyTrackerDeviceDriver::MyGetSerialNumber()
{
	return my_device_serial_number_;
}

void MyTrackerDeviceDriver::UpdatePose(const vr::HmdQuaternion_t &orientation, const vr::HmdVector3d_t &position, 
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
    
	current_pose_.qWorldFromDriverRotation = {1,0,0,0};
	current_pose_.qDriverFromHeadRotation  = {1,0,0,0};
	current_pose_.vecWorldFromDriverTranslation[0] = 0;
	current_pose_.vecWorldFromDriverTranslation[1] = 0;
	current_pose_.vecWorldFromDriverTranslation[2] = 0;
	current_pose_.vecDriverFromHeadTranslation[0] = 0;
	current_pose_.vecDriverFromHeadTranslation[1] = 0;
	current_pose_.vecDriverFromHeadTranslation[2] = 0;

    // Mark the pose as valid
    current_pose_.poseIsValid = true;
    current_pose_.deviceIsConnected = true;
    current_pose_.result = vr::TrackingResult_Running_OK;

	// Inform the vrserver that our tracked device's pose has updated, giving it the pose returned by our GetPose().
	vr::VRServerDriverHost()->TrackedDevicePoseUpdated( my_device_index_, current_pose_, sizeof( vr::DriverPose_t ) );
    
	// Feed SteamVR Input pose (for OpenXR action pose)
	vr::HmdMatrix34_t m = Matrix34FromQuatPos(
		orientation,
		position.v[0], position.v[1], position.v[2]
	);

	if (poseComponent != vr::k_ulInvalidInputComponentHandle)
	{
		// timeOffset = 0.0 means "now"
		vr::VRDriverInput()->UpdatePoseComponent(poseComponent, &m, 0.0);
	}


    // Log a warning if the device is not active
    if (is_active_ == false)
    {
        DriverLog("Warning: Tracker pose updated while device is not active!");
    }
}