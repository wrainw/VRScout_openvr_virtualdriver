using UnityEngine;

/// <summary>
/// Example script that creates tracked objects and assigns them to the OpenVRDeviceController
/// </summary>
public class ExampleTrackedObjects : MonoBehaviour
{
    // Reference to the OpenVR device controller
    private OpenVRDeviceController deviceController;
    
    // Tracked objects
    private GameObject hmdObject;
    private GameObject leftControllerObject;
    private GameObject rightControllerObject;
    
    // Start is called before the first frame update
    void Start()
    {
        // Create the OpenVR device controller if it doesn't exist
        deviceController = FindObjectOfType<OpenVRDeviceController>();
        if (deviceController == null)
        {
            GameObject controllerObj = new GameObject("OpenVRDeviceController");
            deviceController = controllerObj.AddComponent<OpenVRDeviceController>();
            deviceController.showDebugLogs = true;
        }
        
        // Create tracked objects if they don't exist
        CreateTrackedObjects();
        
        // Assign tracked objects to the device controller
        deviceController.hmdTransform = hmdObject.transform;
        deviceController.leftControllerTransform = leftControllerObject.transform;
        deviceController.rightControllerTransform = rightControllerObject.transform;
    }
    
    // Create tracked objects with visual representations
    private void CreateTrackedObjects()
    {
        // Create HMD object
        hmdObject = CreateVisualObject("HMD", Color.blue, PrimitiveType.Cube);
        hmdObject.transform.localScale = new Vector3(0.2f, 0.1f, 0.1f);
        
        // Create camera as child of HMD
        GameObject cameraObj = new GameObject("Camera");
        cameraObj.AddComponent<Camera>();
        cameraObj.transform.SetParent(hmdObject.transform, false);
        
        // Create left controller
        leftControllerObject = CreateVisualObject("LeftController", Color.red, PrimitiveType.Cylinder);
        leftControllerObject.transform.localScale = new Vector3(0.05f, 0.15f, 0.05f);
        leftControllerObject.transform.position = new Vector3(-0.2f, 1.0f, 0.3f);
        
        // Create right controller
        rightControllerObject = CreateVisualObject("RightController", Color.green, PrimitiveType.Cylinder);
        rightControllerObject.transform.localScale = new Vector3(0.05f, 0.15f, 0.05f);
        rightControllerObject.transform.position = new Vector3(0.2f, 1.0f, 0.3f);
    }
    
    // Create a visual object with the specified shape and color
    private GameObject CreateVisualObject(string name, Color color, PrimitiveType primitiveType)
    {
        GameObject obj = GameObject.CreatePrimitive(primitiveType);
        obj.name = name;
        
        // Set color
        Renderer renderer = obj.GetComponent<Renderer>();
        if (renderer != null)
        {
            renderer.material.color = color;
        }
        
        // Add rigidbody for velocity tracking
        Rigidbody rb = obj.AddComponent<Rigidbody>();
        rb.useGravity = false;
        rb.isKinematic = true;
        
        return obj;
    }
    
    // Update is called once per frame
    void Update()
    {
        // Example: Move HMD with keyboard
        if (hmdObject != null)
        {
            Vector3 moveDirection = Vector3.zero;
            
            if (Input.GetKey(KeyCode.W)) moveDirection.z += 1;
            if (Input.GetKey(KeyCode.S)) moveDirection.z -= 1;
            if (Input.GetKey(KeyCode.A)) moveDirection.x -= 1;
            if (Input.GetKey(KeyCode.D)) moveDirection.x += 1;
            if (Input.GetKey(KeyCode.Q)) moveDirection.y += 1;
            if (Input.GetKey(KeyCode.E)) moveDirection.y -= 1;
            
            float moveSpeed = 1.0f;
            hmdObject.transform.position += moveDirection * moveSpeed * Time.deltaTime;
            
            // Rotate HMD with arrow keys
            float rotateSpeed = 60.0f;
            if (Input.GetKey(KeyCode.LeftArrow)) hmdObject.transform.Rotate(0, -rotateSpeed * Time.deltaTime, 0);
            if (Input.GetKey(KeyCode.RightArrow)) hmdObject.transform.Rotate(0, rotateSpeed * Time.deltaTime, 0);
            if (Input.GetKey(KeyCode.UpArrow)) hmdObject.transform.Rotate(-rotateSpeed * Time.deltaTime, 0, 0);
            if (Input.GetKey(KeyCode.DownArrow)) hmdObject.transform.Rotate(rotateSpeed * Time.deltaTime, 0, 0);
        }
        
        // Example: Move left controller with TFGH keys
        if (leftControllerObject != null)
        {
            Vector3 moveDirection = Vector3.zero;
            
            if (Input.GetKey(KeyCode.T)) moveDirection.z += 1;
            if (Input.GetKey(KeyCode.G)) moveDirection.z -= 1;
            if (Input.GetKey(KeyCode.F)) moveDirection.x -= 1;
            if (Input.GetKey(KeyCode.H)) moveDirection.x += 1;
            if (Input.GetKey(KeyCode.R)) moveDirection.y += 1;
            if (Input.GetKey(KeyCode.Y)) moveDirection.y -= 1;
            
            float moveSpeed = 1.0f;
            leftControllerObject.transform.position += moveDirection * moveSpeed * Time.deltaTime;
            
            // Example: Send button press when Z key is pressed
            if (Input.GetKeyDown(KeyCode.Z))
            {
                deviceController.SetTriggerClick(true, true);
            }
            if (Input.GetKeyUp(KeyCode.Z))
            {
                deviceController.SetTriggerClick(true, false);
            }
        }
        
        // Example: Move right controller with IJKL keys
        if (rightControllerObject != null)
        {
            Vector3 moveDirection = Vector3.zero;
            
            if (Input.GetKey(KeyCode.I)) moveDirection.z += 1;
            if (Input.GetKey(KeyCode.K)) moveDirection.z -= 1;
            if (Input.GetKey(KeyCode.J)) moveDirection.x -= 1;
            if (Input.GetKey(KeyCode.L)) moveDirection.x += 1;
            if (Input.GetKey(KeyCode.U)) moveDirection.y += 1;
            if (Input.GetKey(KeyCode.O)) moveDirection.y -= 1;
            
            float moveSpeed = 1.0f;
            rightControllerObject.transform.position += moveDirection * moveSpeed * Time.deltaTime;
            
            // Example: Send button press when M key is pressed
            if (Input.GetKeyDown(KeyCode.M))
            {
                deviceController.SetTriggerClick(false, true);
            }
            if (Input.GetKeyUp(KeyCode.M))
            {
                deviceController.SetTriggerClick(false, false);
            }
        }
    }
}
