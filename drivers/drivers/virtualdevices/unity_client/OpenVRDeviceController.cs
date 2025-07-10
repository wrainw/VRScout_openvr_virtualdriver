using UnityEngine;
using System;
using System.IO;
using System.IO.Pipes;
using System.Text;
using System.Threading;
using System.Collections.Generic;

/// <summary>
/// Unity client for OpenVR virtual devices driver
/// Connects to the IPC server and sends pose data for HMD and controllers
/// </summary>
public class OpenVRDeviceController : MonoBehaviour
{
    [Header("Device Transforms")]
    [Tooltip("Transform that represents the HMD position and rotation")]
    public Transform hmdTransform;
    
    [Tooltip("Transform that represents the left controller position and rotation")]
    public Transform leftControllerTransform;
    
    [Tooltip("Transform that represents the right controller position and rotation")]
    public Transform rightControllerTransform;

    [Header("Connection Settings")]
    [Tooltip("Name of the pipe to connect to")]
    public string pipeName = "VirtualDevicesControlPipe";
    
    [Tooltip("How often to send pose updates (in seconds)")]
    public float updateInterval = 0.01f; // 100Hz update rate
    
    [Tooltip("Maximum frame rate (0 for unlimited)")]
    public int maxFrameRate = 90; // Default to 90 FPS cap

    [Header("Debug")]
    public bool showDebugLogs = true;
    public bool sendTestButtonPresses = false;

    // Private variables
    private NamedPipeClientStream pipeClient;
    private StreamWriter pipeWriter;
    private Thread connectionThread;
    private bool isConnected = false;
    private bool shouldConnect = true;
    private float lastUpdateTime = 0f;
    
    // Variables to track current button states
    private bool leftTriggerClick = false;
    private bool leftATouch = false;
    private bool leftAClick = false;
    private bool leftGripClick = false;
    private bool leftSystemClick = false;
    private bool leftMenuClick = false;
    
    private bool rightTriggerClick = false;
    private bool rightATouch = false;
    private bool rightAClick = false;
    private bool rightGripClick = false;
    private bool rightSystemClick = false;
    private bool rightMenuClick = false;
    
    // Variables to track previous button states for change detection
    private bool prevLeftTriggerClick = false;
    private bool prevLeftATouch = false;
    private bool prevLeftAClick = false;
    private bool prevLeftGripClick = false;
    private bool prevLeftSystemClick = false;
    private bool prevLeftMenuClick = false;
    
    private bool prevRightTriggerClick = false;
    private bool prevRightATouch = false;
    private bool prevRightAClick = false;
    private bool prevRightGripClick = false;
    private bool prevRightSystemClick = false;
    private bool prevRightMenuClick = false;
    
    // Controller targeting
    private bool isLeftControllerTarget = true; // Default to left controller
    
    [Header("Input Keys")]
    public KeyCode triggerClickKey = KeyCode.Space;
    public KeyCode switchControllerKey = KeyCode.Tab; // Key to switch between left and right controller

    // Start is called before the first frame update
    void Start()
    {
        // Apply frame rate limit if specified
        if (maxFrameRate > 0)
        {
            Application.targetFrameRate = maxFrameRate;
            LogDebug($"Frame rate limited to {maxFrameRate} FPS");
        }
        
        // Start connection thread
        connectionThread = new Thread(ConnectionThreadFunction);
        connectionThread.IsBackground = true;
        connectionThread.Start();
    }

    // Update is called once per frame
    void Update()
    {
        // Check if it's time to send an update
        if (isConnected && Time.time - lastUpdateTime >= updateInterval)
        {
            lastUpdateTime = Time.time;

            // Send HMD pose if available
            if (hmdTransform != null)
            {
                SendHMDPose(hmdTransform);
            }

            // Send left controller pose if available
            if (leftControllerTransform != null)
            {
                SendControllerPose(leftControllerTransform, true);
            }

            // Send right controller pose if available
            if (rightControllerTransform != null)
            {
                SendControllerPose(rightControllerTransform, false);
            }

            // Send test button presses if enabled
            if (sendTestButtonPresses)
            {
                SendTestButtonInputs();
            }
        }
    }

    // Clean up when the script is destroyed
    void OnDestroy()
    {
        shouldConnect = false;
        DisconnectFromServer();
        
        if (connectionThread != null && connectionThread.IsAlive)
        {
            connectionThread.Join(1000); // Wait up to 1 second for thread to finish
        }
    }

    // Thread function to handle connection and reconnection
    private void ConnectionThreadFunction()
    {
        while (shouldConnect)
        {
            if (!isConnected)
            {
                TryConnect();
            }

            // Sleep to avoid busy waiting
            Thread.Sleep(1000);
        }
    }

    // Try to connect to the named pipe
    private void TryConnect()
    {
        try
        {
            // Create the pipe client
            pipeClient = new NamedPipeClientStream(".", pipeName, PipeDirection.Out);
            
            LogDebug("Attempting to connect to pipe...");
            pipeClient.Connect(1000); // 1 second timeout
            
            // Create writer for sending messages
            pipeWriter = new StreamWriter(pipeClient);
            pipeWriter.AutoFlush = true;
            
            isConnected = true;
            LogDebug("Connected to pipe server successfully!");
        }
        catch (Exception e)
        {
            LogDebug($"Failed to connect to pipe: {e.Message}");
            DisconnectFromServer();
        }
    }

    // Disconnect from the server
    private void DisconnectFromServer()
    {
        isConnected = false;
        
        if (pipeWriter != null)
        {
            pipeWriter.Close();
            pipeWriter = null;
        }
        
        if (pipeClient != null)
        {
            pipeClient.Close();
            pipeClient = null;
        }
    }

    // Send HMD pose to the server
    private void SendHMDPose(Transform hmdTransform)
    {
        if (!isConnected) return;

        try
        {
            // Get position and rotation
            Vector3 position = hmdTransform.position;
            Quaternion rotation = hmdTransform.rotation;
            
            // Ensure quaternion is valid (not NaN)
            if (!IsQuaternionValid(rotation))
            {
                rotation = Quaternion.identity;
                LogDebug("Invalid HMD quaternion detected, using identity instead");
            }
            
            // Get velocity and angular velocity (if available via Rigidbody)
            Vector3 velocity = Vector3.zero;
            Vector3 angularVelocity = Vector3.zero;
            
            Rigidbody rb = hmdTransform.GetComponent<Rigidbody>();
            if (rb != null)
            {
                velocity = rb.velocity;
                angularVelocity = rb.angularVelocity;
            }
            
            // Create JSON message
            string json = $"{{\"command\":\"hmd_pose\"," +
                          $"\"pos_x\":{position.x},\"pos_y\":{position.y},\"pos_z\":{position.z}," +
                          $"\"quat_w\":{rotation.w},\"quat_x\":{rotation.x},\"quat_y\":{rotation.y},\"quat_z\":{rotation.z}," +
                          $"\"vel_x\":{velocity.x},\"vel_y\":{velocity.y},\"vel_z\":{velocity.z}," +
                          $"\"ang_vel_x\":{angularVelocity.x},\"ang_vel_y\":{angularVelocity.y},\"ang_vel_z\":{angularVelocity.z}" +
                          $"}}";
            
            // Send message
            pipeWriter.WriteLine(json);
        }
        catch (Exception e)
        {
            LogDebug($"Error sending HMD pose: {e.Message}");
            DisconnectFromServer();
        }
    }

    // Send controller pose to the server
    private void SendControllerPose(Transform controllerTransform, bool isLeft)
    {
        if (!isConnected) return;

        try
        {
            // Get position and rotation
            Vector3 position = controllerTransform.position;
            Quaternion rotation = controllerTransform.rotation;
            
            // Ensure quaternion is valid (not NaN)
            if (!IsQuaternionValid(rotation))
            {
                rotation = Quaternion.identity;
                LogDebug($"Invalid {(isLeft ? "left" : "right")} controller quaternion detected, using identity instead");
            }
            
            // Get velocity and angular velocity (if available via Rigidbody)
            Vector3 velocity = Vector3.zero;
            Vector3 angularVelocity = Vector3.zero;
            
            Rigidbody rb = controllerTransform.GetComponent<Rigidbody>();
            if (rb != null)
            {
                velocity = rb.velocity;
                angularVelocity = rb.angularVelocity;
            }
            
            // Create JSON message
            string controllerType = isLeft ? "left_controller_pose" : "right_controller_pose";
            string json = $"{{\"command\":\"{controllerType}\"," +
                          $"\"pos_x\":{position.x},\"pos_y\":{position.y},\"pos_z\":{position.z}," +
                          $"\"quat_w\":{rotation.w},\"quat_x\":{rotation.x},\"quat_y\":{rotation.y},\"quat_z\":{rotation.z}," +
                          $"\"vel_x\":{velocity.x},\"vel_y\":{velocity.y},\"vel_z\":{velocity.z}," +
                          $"\"ang_vel_x\":{angularVelocity.x},\"ang_vel_y\":{angularVelocity.y},\"ang_vel_z\":{angularVelocity.z}" +
                          $"}}";
            
            // Send message
            pipeWriter.WriteLine(json);
        }
        catch (Exception e)
        {
            LogDebug($"Error sending controller pose: {e.Message}");
            DisconnectFromServer();
        }
    }

    // Send controller button state to the server
    private void SendControllerButtonState(bool isLeft, bool trigger_click, bool a_touch, 
                                        bool a_click, bool gripClick, bool systemClick, bool menuClick)
    {
        if (!isConnected) return;

        try
        {
            // Create JSON message
            string controllerType = isLeft ? "left_controller_input" : "right_controller_input";
            
            // Use parameter names that directly match what the IPC server expects
            // Include all button states in every message to ensure consistency
            string json = $"{{\"command\":\"{controllerType}\"," +
                        $"\"a_touch\":{a_touch.ToString().ToLower()}," +
                        $"\"a_click\":{a_click.ToString().ToLower()}," +
                        $"\"trigger_click\":{trigger_click.ToString().ToLower()}," +
                        $"\"grip_click\":{gripClick.ToString().ToLower()}," +
                        $"\"system_click\":{systemClick.ToString().ToLower()}," +
                        $"\"menu_click\":{menuClick.ToString().ToLower()}" +
                        $"}}";
            
            // Send message
            pipeWriter.WriteLine(json);
            pipeWriter.Flush(); // Ensure the message is sent immediately
            LogDebug($"Sent button state: {json}");
        }
        catch (Exception e)
        {
            LogDebug($"Error sending controller button state: {e.Message}");
            DisconnectFromServer();
        }
    }

    // Send controller analog values to the server
    private void SendControllerAnalogValues(bool isLeft, float triggerValue, float trackpadX, float trackpadY)
    {
        if (!isConnected) return;

        try
        {
            // Create JSON message
            string controllerType = isLeft ? "left_controller_analog" : "right_controller_analog";
            
            // The IPC server only processes "trigger_value", so we'll only send that
            string json = $"{{\"command\":\"{controllerType}\"," +
                          $"\"trigger_value\":{triggerValue}" +
                          $"}}";
            
            // Send message
            pipeWriter.WriteLine(json);
            LogDebug($"Sent analog values: {json}");
        }
        catch (Exception e)
        {
            LogDebug($"Error sending controller analog values: {e.Message}");
            DisconnectFromServer();
        }
    }
    
    // Send test button inputs (for debugging)
    private void SendTestButtonInputs()
    {
        // Check for controller switch key
        if (Input.GetKeyDown(switchControllerKey))
        {
            isLeftControllerTarget = !isLeftControllerTarget;
            LogDebug($"Switched to {(isLeftControllerTarget ? "LEFT" : "RIGHT")} controller");
        }
        
        // Toggle button states on key down events (not continuous press)
        if (isLeftControllerTarget)
        {
            // Toggle trigger click
            if (Input.GetKeyDown(triggerClickKey))
            {
                leftTriggerClick = !leftTriggerClick;
                LogDebug($"LEFT trigger click toggled to: {leftTriggerClick}");
            }
            
            // Toggle other button states
            if (Input.GetKeyDown(KeyCode.T)) { leftATouch = !leftATouch; LogDebug($"LEFT A touch toggled to: {leftATouch}"); }
            if (Input.GetKeyDown(KeyCode.C)) { leftAClick = !leftAClick; LogDebug($"LEFT A click toggled to: {leftAClick}"); }
            if (Input.GetKeyDown(KeyCode.G)) { leftGripClick = !leftGripClick; LogDebug($"LEFT grip click toggled to: {leftGripClick}"); }
            if (Input.GetKeyDown(KeyCode.S)) { leftSystemClick = !leftSystemClick; LogDebug($"LEFT system click toggled to: {leftSystemClick}"); }
            if (Input.GetKeyDown(KeyCode.M)) { leftMenuClick = !leftMenuClick; LogDebug($"LEFT menu click toggled to: {leftMenuClick}"); }
            
            // Check if left controller button states have changed from what was previously sent
            bool leftChanged = (leftTriggerClick != prevLeftTriggerClick) ||
                              (leftATouch != prevLeftATouch) ||
                              (leftAClick != prevLeftAClick) ||
                              (leftGripClick != prevLeftGripClick) ||
                              (leftSystemClick != prevLeftSystemClick) ||
                              (leftMenuClick != prevLeftMenuClick);
            
            // Only send button states if they've changed
            if (leftChanged)
            {
                SendControllerButtonState(true, leftTriggerClick, leftATouch, leftAClick, leftGripClick, leftSystemClick, leftMenuClick);
                
                // Update previous states
                prevLeftTriggerClick = leftTriggerClick;
                prevLeftATouch = leftATouch;
                prevLeftAClick = leftAClick;
                prevLeftGripClick = leftGripClick;
                prevLeftSystemClick = leftSystemClick;
                prevLeftMenuClick = leftMenuClick;
            }
        }
        else // Right controller is targeted
        {
            // Toggle trigger click
            if (Input.GetKeyDown(triggerClickKey))
            {
                rightTriggerClick = !rightTriggerClick;
                LogDebug($"RIGHT trigger click toggled to: {rightTriggerClick}");
            }
            
            // Toggle other button states
            if (Input.GetKeyDown(KeyCode.T)) { rightATouch = !rightATouch; LogDebug($"RIGHT A touch toggled to: {rightATouch}"); }
            if (Input.GetKeyDown(KeyCode.C)) { rightAClick = !rightAClick; LogDebug($"RIGHT A click toggled to: {rightAClick}"); }
            if (Input.GetKeyDown(KeyCode.G)) { rightGripClick = !rightGripClick; LogDebug($"RIGHT grip click toggled to: {rightGripClick}"); }
            if (Input.GetKeyDown(KeyCode.S)) { rightSystemClick = !rightSystemClick; LogDebug($"RIGHT system click toggled to: {rightSystemClick}"); }
            if (Input.GetKeyDown(KeyCode.M)) { rightMenuClick = !rightMenuClick; LogDebug($"RIGHT menu click toggled to: {rightMenuClick}"); }
            
            // Check if right controller button states have changed
            bool rightChanged = (rightTriggerClick != prevRightTriggerClick) ||
                               (rightATouch != prevRightATouch) ||
                               (rightAClick != prevRightAClick) ||
                               (rightGripClick != prevRightGripClick) ||
                               (rightSystemClick != prevRightSystemClick) ||
                               (rightMenuClick != prevRightMenuClick);
            
            // Only send button states if they've changed
            if (rightChanged)
            {
                SendControllerButtonState(false, rightTriggerClick, rightATouch, rightAClick, rightGripClick, rightSystemClick, rightMenuClick);
                
                // Update previous states
                prevRightTriggerClick = rightTriggerClick;
                prevRightATouch = rightATouch;
                prevRightAClick = rightAClick;
                prevRightGripClick = rightGripClick;
                prevRightSystemClick = rightSystemClick;
                prevRightMenuClick = rightMenuClick;
            }
        }
        
        // Send analog values
        // SendControllerAnalogValues(true, trigger_click ? 1.0f : triggerValue, trackpadX, trackpadY);
        // SendControllerAnalogValues(false, trigger_click ? 1.0f : triggerValue, -trackpadX, -trackpadY);
    }

    // Log debug message if debug logging is enabled
    private void LogDebug(string message)
    {
        if (showDebugLogs)
        {
            Debug.Log($"[OpenVRDeviceController] {message}");
        }
    }
    
    // Check if a quaternion contains any NaN values
    private bool IsQuaternionValid(Quaternion q)
    {
        // Check if any component is NaN
        if (float.IsNaN(q.x) || float.IsNaN(q.y) || float.IsNaN(q.z) || float.IsNaN(q.w))
        {
            return false;
        }
        
        // Check if quaternion is normalized (has a magnitude close to 1)
        float magnitudeSq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
        return !float.IsNaN(magnitudeSq) && Mathf.Abs(magnitudeSq - 1.0f) < 0.01f;
    }

    // Public methods for manually sending button states (can be called from other scripts or UI events)
    
    public void SetTriggerClick(bool isLeft, bool isPressed)
    {
        if (!isConnected) return;
        SendControllerButtonState(isLeft, isPressed, false, false, false, false, false);
    }
    
    public void SetGripClick(bool isLeft, bool isPressed)
    {
        if (!isConnected) return;
        SendControllerButtonState(isLeft, false, false, false, isPressed, false, false);
    }
    
    public void SetMenuClick(bool isLeft, bool isPressed)
    {
        if (!isConnected) return;
        SendControllerButtonState(isLeft, false, false, false, false, false, isPressed);
    }
    
    public void SetSystemClick(bool isLeft, bool isPressed)
    {
        if (!isConnected) return;
        SendControllerButtonState(isLeft, false, false, false, false, isPressed, false);
    }
    
    public void SetTrackpadTouch(bool isLeft, bool isTouched)
    {
        if (!isConnected) return;
        SendControllerButtonState(isLeft, false, isTouched, false, false, false, false);
    }
    
    public void SetTrackpadClick(bool isLeft, bool isPressed)
    {
        if (!isConnected) return;
        SendControllerButtonState(isLeft, false, false, isPressed, false, false, false);
    }
    
    public void SetTriggerValue(bool isLeft, float value)
    {
        if (!isConnected) return;
        SendControllerAnalogValues(isLeft, value, 0, 0);
    }
    
    public void SetTrackpadPosition(bool isLeft, float x, float y)
    {
        if (!isConnected) return;
        SendControllerAnalogValues(isLeft, 0, x, y);
    }
}
