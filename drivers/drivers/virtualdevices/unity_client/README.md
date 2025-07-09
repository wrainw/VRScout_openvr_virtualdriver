# OpenVR Virtual Devices Unity Client

This Unity client connects to the OpenVR virtual devices driver and allows you to control HMD and controller poses from Unity.

## Setup Instructions

1. Add the `OpenVRDeviceController.cs` script to your Unity project.
2. Create a new GameObject in your scene and attach the `OpenVRDeviceController` script to it.
3. Assign transforms to represent the HMD and controllers:
   - Assign a GameObject transform to `hmdTransform` for the HMD position and rotation
   - Assign a GameObject transform to `leftControllerTransform` for the left controller
   - Assign a GameObject transform to `rightControllerTransform` for the right controller
4. Make sure the OpenVR virtual devices driver is running on your system.

## How It Works

The script connects to the virtual devices driver through a named pipe (`VirtualDevicesControlPipe`) and sends JSON messages to update device poses and states.

### Features

- Sends position, rotation, velocity, and angular velocity for HMD and controllers
- Supports controller button states (trigger, grip, menu, system, trackpad)
- Supports controller analog inputs (trigger value, trackpad x/y position)
- Automatic reconnection if the connection is lost
- Debug options for testing

## Configuration Options

- **Device Transforms**:
  - `hmdTransform`: Transform that represents the HMD position and rotation
  - `leftControllerTransform`: Transform for the left controller
  - `rightControllerTransform`: Transform for the right controller

- **Connection Settings**:
  - `pipeName`: Name of the pipe to connect to (default: "VirtualDevicesControlPipe")
  - `updateInterval`: How often to send pose updates in seconds (default: 0.01 = 100Hz)

- **Debug**:
  - `showDebugLogs`: Enable/disable debug logging
  - `sendTestButtonPresses`: Enable to send test button presses and analog values

## Public Methods

You can manually control button states and analog values from other scripts:

```csharp
// Get reference to the controller
OpenVRDeviceController controller = FindObjectOfType<OpenVRDeviceController>();

// Button states
controller.SetTriggerClick(true, true);      // Left controller, trigger pressed
controller.SetGripClick(false, true);        // Right controller, grip pressed
controller.SetMenuClick(true, false);        // Left controller, menu released
controller.SetSystemClick(false, false);     // Right controller, system released
controller.SetTrackpadTouch(true, true);     // Left controller, trackpad touched
controller.SetTrackpadClick(false, true);    // Right controller, trackpad clicked

// Analog values
controller.SetTriggerValue(true, 0.5f);      // Left controller, trigger half-pressed
controller.SetTrackpadPosition(false, 0.7f, -0.3f); // Right controller, trackpad position
```

## Example Usage

1. Create a scene with camera and hand objects
2. Add the `OpenVRDeviceController` script to an empty GameObject
3. Assign the camera transform to `hmdTransform`
4. Assign hand object transforms to `leftControllerTransform` and `rightControllerTransform`
5. Run the scene and the poses will be sent to the OpenVR driver

## Troubleshooting

- If the connection fails, make sure the OpenVR driver is running
- Check the Unity console for debug messages (if `showDebugLogs` is enabled)
- If you're not seeing any movement in VR, make sure the transforms are moving in Unity
- For controller input testing, enable `sendTestButtonPresses`
