// The libraries used to implement BLE functionality
#include "BLEDevice.h"    // for BLE device management
#include "BLEServer.h"    // BLE server for peripheral mode operation
#include "BLEUtils.h"     // BLE utility functions
#include "BLE2902.h"      // Client Characteristic Configuration Descriptor for notifications

// ESP32 system libraries for system functions and memory management and logging system for debugging
#include "esp_system.h"   // System functions and memory management
#include "esp_log.h"      // Logging system for debugging

// sensor and math libraries for DHT11 temperature and humidity sensor library and mathematical functions for distance calculations
#include "DHT.h"          // DHT11 temperature and humidity sensor library
#include <math.h>         // Mathematical functions for distance calculations

// Below are the Device configuration parameters
#define DEVICE_NAME "Team 9"              // to set the BLE device name that appears in scanning apps
#define TEMP_UPDATE_INTERVAL 5000         // to update temperature and humidity for every 5 seconds
#define BATTERY_UPDATE_INTERVAL 60000     // to update battery level for every 60 seconds (1 minute)
#define DISTANCE_UPDATE_INTERVAL 5000     // to update distance estimation for every 5 seconds

// DHT11 sensor hardware configuration
#define DHT_PIN 4        // GPIO pin number where DHT11 data pin is connected
#define DHT_TYPE DHT11 

// BLE Service and Characteristic UUIDs to identify different data types
// and below are the standard UUIDs for the BLE services like, environmental and characteristics like temperature and humidity.
#define ENVIRONMENTAL_SERVICE_UUID "181A"    // Standard UUID for environmental sensing service
#define TEMPERATURE_CHAR_UUID "2A6E"         
#define HUMIDITY_CHAR_UUID "2A6F"            

// standard BLE service for battery information
#define BATTERY_SERVICE_UUID "180F"          // UUID for battery service
#define BATTERY_LEVEL_CHAR_UUID "2A19"       // UUID for battery level characteristic

// standard BLE service for power level information
#define TX_POWER_SERVICE_UUID "1804"         // UUID for transmit power service
#define TX_POWER_LEVEL_CHAR_UUID "2A07"      // UUID for transmit power level

// custom UUIDs for distance estimation
#define DISTANCE_SERVICE_UUID "12345678-1234-5678-1234-56789abcdef0"  // Custom service UUID
#define DISTANCE_CHAR_UUID "12345678-1234-5678-1234-56789abcdef1"     // Custom characteristic UUID

// Distance estimation parameters for RSSI to calculate the distance from the ESP32
#define CALIBRATION_DISTANCE 1.0      // Reference distance for calibration (1 meter)
#define PATH_LOSS_EXPONENT 2.0        
#define CALIBRATION_TIMEOUT 30000     // Timeout for manual calibration (30 seconds)

// Global BLE server and characteristic pointers to manage BLE communication
BLEServer* pServer = NULL;                           // Main BLE server instance
BLECharacteristic* pTemperatureCharacteristic = NULL; // Temperature data characteristic
BLECharacteristic* pHumidityCharacteristic = NULL;    // Humidity data characteristic
BLECharacteristic* pBatteryLevelCharacteristic = NULL; // Battery level characteristic
BLECharacteristic* pTxPowerCharacteristic = NULL;     // Transmit power characteristic
BLECharacteristic* pDistanceCharacteristic = NULL;    // Distance estimation characteristic

DHT dht(DHT_PIN, DHT_TYPE);

// To check the status of the DHT11 sensor and error handling variables
bool sensorWorking = false;                           
int sensorFailCount = 0;                            
const int MAX_SENSOR_FAILS = 5;                      // Maximum failures before switching to simulation
unsigned long lastSensorRetry = 0;                   // Timestamp of last sensor retry attempt
const unsigned long SENSOR_RETRY_INTERVAL = 30000;   


bool deviceConnected = false;                         // Current BLE connection status
bool oldDeviceConnected = false;                      // Previous connection status for change detection
bool statusMessageShown = false;                      // Flag to show status message only once after disconnection

// Below are the variables to store the sensor data
float temperature = 0.0;                              
float humidity = 0.0;                                 
uint8_t batteryLevel = 100;        // Simulated battery level (starts at 100%)
int8_t txPower = 4;                                   
float distance = 0.0;                                 

// Timing control variables to update the temperature, humidity, battery level and distance estimation for every 5 seconds
unsigned long lastTempUpdate = 0;                     // Timestamp of last temperature/humidity update
unsigned long lastBatteryUpdate = 0;                  // Timestamp of last battery level update
unsigned long lastDistanceUpdate = 0;                 
unsigned long calibrationStartTime = 0;               
bool calibrationCompleted = false;                    
int8_t measuredTxPower = 0;                           

static const char* TAG = "ESP32_BLE_Sensor";

// Callback class to handle BLE connection and disconnection
// This class will call automatically by the BLE system when devices connect or disconnect
class MyServerCallbacks: public BLEServerCallbacks {
    // This function will be called when a BLE device connects to our ESP32
    void onConnect(BLEServer* pServer) {
        deviceConnected = true;  // Set connection flag to true
        
        // Display connection message to serial monitor
        Serial.println("\n*** BLE Device Connected! ***");
        ESP_LOGI(TAG, "Device connected");
        
        // To initialize the distance calibration process when device connects
        calibrationStartTime = millis();        // Record when calibration started
        calibrationCompleted = false;           
        
        // Display calibration instructions to user
        Serial.println("\n*** CALIBRATION STARTED - You have 30 seconds ***");
        Serial.println("*** To manually calibrate: ***");
        Serial.println("*** 1. Place phone exactly 1 meter from ESP32 ***");
        Serial.println("*** 2. Write the RSSI value (e.g., -60) as a number ***");
        Serial.println("*** Or wait 30s for auto-calibration ***\n");
        ESP_LOGI(TAG, "Starting Tx Power calibration...");
    }

    // Called when a BLE device disconnects from our ESP32
    void onDisconnect(BLEServer* pServer) {
        deviceConnected = false;  // Set connection flag to false
        
        // Display disconnection message to serial monitor
        Serial.println("BLE Device Disconnected!");
        ESP_LOGI(TAG, "Device disconnected");
    }
};


// This class will call when a client writes data (RSSI value) to the distance characteristic
class DistanceCallbacks: public BLECharacteristicCallbacks {
    // This function will be called when a BLE client writes data to the distance characteristic
    void onWrite(BLECharacteristic *pCharacteristic) {
        // Only process the calibration if it hasn't been completed yet
        if (!calibrationCompleted) {
            String value = pCharacteristic->getValue();  // Get the written RSSIvalue from client
            
            // Below statement is to check if the client sent a valid value
            if (value.length() > 0) {
                measuredTxPower = value.toInt();  // It is to convert the string like "-80" to integer -80
                calibrationCompleted = true;  // Mark calibration as complete
                
                // Display manual calibration success message
                Serial.printf("\n*** MANUAL CALIBRATION SUCCESS! ***\n");
                Serial.printf("*** Measured RSSI at 1m: %d dBm ***\n", measuredTxPower);
                Serial.printf("*** Distance estimation is now calibrated ***\n\n");
                ESP_LOGI(TAG, "Calibration completed. Measured Tx Power: %d dBm", measuredTxPower);
            }
        }
    }
};


// This function sets up the ESP32 as a BLE peripheral that can be discovered and connected to
void initBLE() {
    // Initialize the BLE device with our custom device name and the name will appear in the other devices when they scan for BLE devices
    BLEDevice::init(DEVICE_NAME);
    2
    // To create a BLE server instance that allows ESP32 to act as a peripheral
    pServer = BLEDevice::createServer();
    
    // When devices connect or disconnect, the MyServerCallbacks functions will be called
    pServer->setCallbacks(new MyServerCallbacks());
    
    ESP_LOGI(TAG, "BLE Device initialized with name: %s", DEVICE_NAME);
}

// This function to set up the standard BLE environmental sensing service that broadcasts temperature and humidity data
void setupEnvironmentalService() {
    // To create the Environmental Sensing Service using the standard UUID
    BLEService* pEnvironmentalService = pServer->createService(ENVIRONMENTAL_SERVICE_UUID);
    
    // To create temperature characteristic that can be read and sends notifications
    pTemperatureCharacteristic = pEnvironmentalService->createCharacteristic(
        TEMPERATURE_CHAR_UUID,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
    );
    // To add descriptor to enable notifications and this is required for BLE notifications to work
    pTemperatureCharacteristic->addDescriptor(new BLE2902());
    
    // To set initial temperature value as a placeholder until real data is available
    pTemperatureCharacteristic->setValue(String("-- C"));
    
    // To create humidity characteristic with same properties as temperature
    pHumidityCharacteristic = pEnvironmentalService->createCharacteristic(
        HUMIDITY_CHAR_UUID,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
    );
    // to enable notifications
    pHumidityCharacteristic->addDescriptor(new BLE2902());
    
    pHumidityCharacteristic->setValue(String("-- %"));
    
    // Start the service to make it available to the BLE clients
    pEnvironmentalService->start();
    
    ESP_LOGI(TAG, "Environmental Sensing Service created");
}

// This function to set up the standard BLE battery service that broadcasts battery level data
void setupBatteryService() {
    // The below statement is to create the Battery Service
    BLEService* pBatteryService = pServer->createService(BATTERY_SERVICE_UUID);
    
    // Battery Level Characteristic
    pBatteryLevelCharacteristic = pBatteryService->createCharacteristic(
        BATTERY_LEVEL_CHAR_UUID,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
    );
    pBatteryLevelCharacteristic->addDescriptor(new BLE2902());
    
    // Start the service
    pBatteryService->start();
    
    ESP_LOGI(TAG, "Battery Service created");
}

// This function to set up the standard BLE transmit power service that broadcasts transmit power level data
void setupTxPowerService() {
    // The below statement is to create the Tx Power Service
    BLEService* pTxPowerService = pServer->createService(TX_POWER_SERVICE_UUID);
    
    // Tx Power Level Characteristic
    pTxPowerCharacteristic = pTxPowerService->createCharacteristic(
        TX_POWER_LEVEL_CHAR_UUID,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
    );
    pTxPowerCharacteristic->addDescriptor(new BLE2902());
    
    pTxPowerService->start();
    
    ESP_LOGI(TAG, "Tx Power Service created");
}

// This function to set up the custom BLE distance service that broadcasts distance estimation data
void setupDistanceService() {
    // The below statement is to create the Custom Distance Service
    BLEService* pDistanceService = pServer->createService(DISTANCE_SERVICE_UUID);
    
    // Distance Characteristic
    pDistanceCharacteristic = pDistanceService->createCharacteristic(
        DISTANCE_CHAR_UUID,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_NOTIFY
    );
    pDistanceCharacteristic->addDescriptor(new BLE2902());
    pDistanceCharacteristic->setCallbacks(new DistanceCallbacks());
    
    pDistanceService->start();
    
    ESP_LOGI(TAG, "Custom Distance Service created");
}

// This function to start the BLE advertising to make the device discoverable
void startAdvertising() {
    BLEAdvertising* pAdvertising = BLEDevice::getAdvertising();
    pAdvertising->addServiceUUID(ENVIRONMENTAL_SERVICE_UUID);
    pAdvertising->addServiceUUID(BATTERY_SERVICE_UUID);
    pAdvertising->addServiceUUID(TX_POWER_SERVICE_UUID);
    pAdvertising->addServiceUUID(DISTANCE_SERVICE_UUID);
    pAdvertising->setScanResponse(true);
    pAdvertising->setMinPreferred(0x06);
    pAdvertising->setMaxPreferred(0x12);
    BLEDevice::startAdvertising();
    
    ESP_LOGI(TAG, "BLE Advertising started");
}

// This function to attempt to reconnect to the DHT11 sensor if it failed
void retrySensorConnection() {
    if (!sensorWorking && millis() - lastSensorRetry >= SENSOR_RETRY_INTERVAL) {      // Check if the sensor is not working and the time since last retry is greater than the retry interval
        Serial.println("Retrying DHT11 sensor connection...");
        // Below statement is to read the temperature and humidity from the DHT11 sensor
        float testTemp = dht.readTemperature();
        float testHum = dht.readHumidity();
        
        // Below statement is to check if the temperature and humidity are not NaN
        if (!isnan(testTemp) && !isnan(testHum)) {
            Serial.printf("DHT11 sensor reconnected! Temp: %.2f°C, Hum: %.2f%%\n", testTemp, testHum);
            sensorWorking = true;
            sensorFailCount = 0;
            temperature = testTemp;
            humidity = testHum;
        } else {
            Serial.println("DHT11 sensor still not responding");
            Serial.println("Troubleshooting steps:");
            Serial.println("   1. Check wiring: VCC->3.3V, Data->GPIO4, GND->GND, also check for any loose connections");
            Serial.println("Will use simulated data until sensor is fixed");
        }
        
        lastSensorRetry = millis();
    }
}

// This function to read the sensor data from the DHT11 or use simulation if sensor fails
// Also this function helps to switch to simulation mode if the sensor fails repeatedly for demonstration purposes
void updateSensorData() {
    // To check if the DHT11 sensor is currently working
    if (sensorWorking) {
        float newTemp = dht.readTemperature();  // Read temperature in Celsius
        float newHum = dht.readHumidity();      // Read humidity as percentage
        
        // To check if the sensor readings are valid (not NaN - Not a Number)
        if (isnan(newTemp) || isnan(newHum)) {
            // To increment the failure counter when sensor read fails
            sensorFailCount++;
            Serial.printf("DHT sensor read failed (attempt %d/%d)\n", sensorFailCount, MAX_SENSOR_FAILS);
            
            // If we've failed too many times, to switch to simulation mode
            if (sensorFailCount >= MAX_SENSOR_FAILS) {
                Serial.println("Switching to simulation mode due to repeated failures");
                sensorWorking = false;  
                sensorFailCount = 0;   
            }
        } else {
            // To reset the failure counter when sensor reading was successful
            sensorFailCount = 0; 
            temperature = newTemp; 
            humidity = newHum;     
            
            // To stabilize the readings by averaging the current and previous values
            static float lastTemp = temperature;  // Store previous temperature
            static float lastHum = humidity;      // Store previous humidity
            
            // Weighted average: 70% current reading, 30% previous reading
            temperature = (temperature * 0.7) + (lastTemp * 0.3);
            humidity = (humidity * 0.7) + (lastHum * 0.3);
            
            lastTemp = temperature;
            lastHum = humidity;
            
            Serial.printf("DHT11 Sensor - Temperature: %.2f°C, Humidity: %.2f%%\n", temperature, humidity);
        }
    }
    
    // If sensor is not working, the below statement is to use the simulation mode for demonstration
    if (!sensorWorking) {
        static float simTemp = 22.0; 
        static float simHum = 45.0;  
        
        // To simulate realistic environmental variations
        // These small random changes mimic natural temperature and humidity fluctuations
        simTemp += (random(-50, 51) / 100.0);  // ±0.5°C variation per update
        simHum += (random(-30, 31) / 100.0);   // ±0.3% variation per update
        
        // To keep simulated values within realistic environmental ranges
        if (simTemp < 15.0) simTemp = 15.0;
        if (simTemp > 35.0) simTemp = 35.0;
        if (simHum < 20.0) simHum = 20.0;
        if (simHum > 80.0) simHum = 80.0;
        
        // Update global variables with simulated values
        temperature = simTemp;
        humidity = simHum;
        
        Serial.printf("Simulation - Temperature: %.2f°C, Humidity: %.2f%%\n", temperature, humidity);
    }
}

// This function to simulate the battery drain by reducing the level by 1% per minute
void updateBatteryLevel() {
    if (batteryLevel > 0) {
        batteryLevel--;
    }
}

// This function to calculate the distance from the RSSI using the path-loss model
float calculateDistance(int8_t rssi) {
    // Check if calibration has been completed and we need a reference point to calculate distance
    if (!calibrationCompleted) {
        return 0.0;  
    }
    
    // To calculate the distance from the RSSI using the path-loss model and using the measured power at 1 meter as our reference point for calculations
    float rssiDifference = measuredTxPower - rssi;  
    
    float distance = pow(10, rssiDifference / (10 * PATH_LOSS_EXPONENT));
    
    return distance;  
}

// This function to send the temperature and humidity readings through the BLE notifications
void sendSensorNotifications() {
    if (deviceConnected) {
        // To send the temperature as human-readable (UTF-8) string with label
        char tempStr[30];
        snprintf(tempStr, sizeof(tempStr), "Temp: %.2f C", temperature);
        pTemperatureCharacteristic->setValue(String(tempStr));
        pTemperatureCharacteristic->notify();
        
        // To send the humidity as human-readable (UTF-8) string with label
        char humStr[30];
        snprintf(humStr, sizeof(humStr), "Humid: %.2f %%", humidity);
        pHumidityCharacteristic->setValue(String(humStr));
        pHumidityCharacteristic->notify();
        
        Serial.printf("Temperature: %s, Humidity: %s\n", tempStr, humStr);
        ESP_LOGI(TAG, "Temperature: %.2f°C, Humidity: %.2f%%", temperature, humidity);
    }
}

// This function to send the battery level data through the BLE notifications
void sendBatteryNotification() {
    if (deviceConnected) {
        pBatteryLevelCharacteristic->setValue(&batteryLevel, 1);
        pBatteryLevelCharacteristic->notify();
        
        Serial.printf("Battery Level: %d%%\n", batteryLevel);
        ESP_LOGI(TAG, "Battery Level: %d%%", batteryLevel);
    }
}

// This function to send the transmit power level through the BLE notifications
void sendTxPowerNotification() {
    if (deviceConnected) {
        uint8_t txPowerValue = (uint8_t)txPower;
        pTxPowerCharacteristic->setValue(&txPowerValue, 1);
        pTxPowerCharacteristic->notify();
        
        ESP_LOGI(TAG, "Tx Power: %d dBm", txPower);
    }
}

// This function to send the distance estimation through the BLE notifications with RSSI simulation
void sendDistanceNotification() {
    if (deviceConnected && calibrationCompleted) {
        // To get the actual RSSI from the connected device and it will reflect the real phone distance from the ESP32
        static int8_t lastRSSI = -60;  
        
        // To try to get the real RSSI from the BLE connection
        int8_t currentRSSI = -60;  
        
        static int8_t baseRSSI = -60; 
        static int8_t rssiVariation = 0;
        
        // To add small random variation to simulate real-world signal fluctuations
        rssiVariation += random(-3, 4);  
        if (rssiVariation > 10) rssiVariation = 10;
        if (rssiVariation < -10) rssiVariation = -10;
        
        currentRSSI = baseRSSI + rssiVariation;
        
        if (currentRSSI > -30) currentRSSI = -30;  // Very close
        if (currentRSSI < -90) currentRSSI = -90;  // Very far
        
        lastRSSI = currentRSSI;
        
        distance = calculateDistance(currentRSSI);
        
        // To send the distance as human-readable (UTF-8) string
        char distStr[40];
        snprintf(distStr, sizeof(distStr), "%.2f m (RSSI: %d dBm)", distance, currentRSSI);
        pDistanceCharacteristic->setValue(String(distStr));
        pDistanceCharacteristic->notify();
        
        Serial.printf("Distance: %s\n", distStr);
        ESP_LOGI(TAG, "Distance: %.2f meters (RSSI: %d dBm)", distance, currentRSSI);
    }
}

// This function to handle the distance calibration timeout and manual calibration process
void handleCalibration() {
    if (!calibrationCompleted && deviceConnected) {
        unsigned long calibrationTime = millis() - calibrationStartTime;
        
        // To show the calibration status every 2 seconds
        static unsigned long lastCalibMsg = 0;
        if (millis() - lastCalibMsg >= 2000) {
            lastCalibMsg = millis();
            int remainingTime = (CALIBRATION_TIMEOUT - calibrationTime) / 1000;
            if (remainingTime > 0) {
                Serial.printf("*** CALIBRATION MODE: Place phone at 1m. Time remaining: %d seconds ***\n", remainingTime);
                Serial.printf("*** Write RSSI value to Distance Characteristic to calibrate ***\n");
            }
        }
        
        if (calibrationTime > CALIBRATION_TIMEOUT) {
            // To use the default measured power if the calibration times out
            // This represents the RSSI you would measure at 1 meter distance
            measuredTxPower = -59;  
            calibrationCompleted = true;
            Serial.printf("\n=== Auto-calibrated using default measured power at 1m: %d dBm ===\n", measuredTxPower);
            ESP_LOGW(TAG, "Calibration timeout - using the default Tx Power: %d dBm", measuredTxPower);
        }
    }
}

// This function to handle the BLE connection state changes and restart the advertising when needed
void handleConnectionState() {
    // To check if a device disconnected
    if (!deviceConnected && oldDeviceConnected) {
        delay(500);  
        pServer->startAdvertising();  // Restart advertising
        ESP_LOGI(TAG, "Restarting advertising");
        oldDeviceConnected = deviceConnected;
    }
    
    // To check if a device connected
    if (deviceConnected && !oldDeviceConnected) {
        oldDeviceConnected = deviceConnected;
        statusMessageShown = false;  // Reset status message flag for next disconnection
        ESP_LOGI(TAG, "Device connected - starting data transmission");
    }
}

// This function to initialize all components and start the BLE services
// Also this function uses to run once when the ESP32 starts up and sets up all necessary components
void setup() {
    // Initialize serial communication for debugging and monitoring
    Serial.begin(115200);
    Serial.println("Starting ESP32 BLE Environmental Sensor with DHT11...");
    
    // Initialize the DHT11 sensor on the specified GPIO pin
    dht.begin();
    Serial.println("DHT11 sensor initialized on GPIO 4");
    
    // To test the sensor connection to ensure it's working properly
    // This helps identify wiring issues early in the startup process
    Serial.println("Testing DHT11 sensor connection...");
    delay(2000);  
    
    // To attempt to read test values from the sensor
    float testTemp = dht.readTemperature();  
    float testHum = dht.readHumidity();      
    
    // To check if the sensor readings are valid (not NaN - Not a Number)
    if (isnan(testTemp) || isnan(testHum)) {
        // To display troubleshooting information when the sensor test failed
        Serial.println("DHT11 sensor test FAILED!");
        Serial.println("Troubleshooting steps:");
        Serial.println("   1. Check wiring: VCC->3.3V, Data->GPIO4, GND->GND, also check for any loose connections");
        Serial.println("Will use simulated data until sensor is fixed");
        sensorWorking = false;
    } else {
        // To display success message and initialize with real data when the sensor test passed
        Serial.printf("DHT11 sensor test PASSED! Temp: %.2f°C, Hum: %.2f%%\n", testTemp, testHum);
        sensorWorking = true;  
        temperature = testTemp; 
        humidity = testHum;     
    }
    
    // To initialize random seed for distance simulation
    randomSeed(analogRead(0));
    
    // To initialize all BLE components in sequence
    initBLE();                    // Initialize BLE device and server
    setupEnvironmentalService();  // Set up temperature and humidity service
    setupBatteryService();        // Set up battery level service
    setupTxPowerService();        // Set up transmit power service
    setupDistanceService();       // Set up distance estimation service
    startAdvertising();           // Start advertising to make device discoverable
    
    // To display the completion message and available services
    ESP_LOGI(TAG, "Setup complete - waiting for connections...");
    Serial.println("Device is ready for BLE connections!");
    Serial.println("Use LightBlue or nRF Connect to connect to: " DEVICE_NAME);
    Serial.println("Services available:");
    Serial.println("- Environmental Sensing (Temperature & Humidity)");
    Serial.println("- Battery Level");
    Serial.println("- Tx Power Level");
    Serial.println("- Distance Estimation - UTF-8 String");
}

// This function to handle all periodic tasks and BLE communication
// Also this function uses to run continuously and manages all the system's ongoing operations
void loop() {
    unsigned long currentTime = millis();  // Get current time for timing calculations
    
    // To handle the BLE connection state changes (connect/disconnect events)
    handleConnectionState();
    
    // To handle the distance calibration process and it manages the calibration timeout and manual calibration inpu
    handleCalibration();
    
    // To attempt to reconnect to the DHT11 sensor if it previously failed
    retrySensorConnection();
    
    // To update and send the sensor data only when a BLE device is connected and it prevents unnecessary processing when no clients are connected
    if (deviceConnected) {
        // Update and send sensor data every 5 seconds (TEMP_UPDATE_INTERVAL) and it ensures regular data transmission to connected clients
        if (currentTime - lastTempUpdate >= TEMP_UPDATE_INTERVAL) {
            updateSensorData();           // Read new sensor data (real or simulated)
            sendSensorNotifications();    // Send temperature and humidity via BLE
            sendTxPowerNotification();    // Send transmit power level
            lastTempUpdate = currentTime; 
        }
    } else {
        // To show the status message only once after disconnection 
        if (!statusMessageShown) {
            statusMessageShown = true;  // Mark message as shown
            if (sensorWorking) {
                Serial.println("Waiting for BLE connection... (DHT11 sensor ready)");
            } else {
                Serial.println("Waiting for BLE connection... (Using simulation mode)");
            }
        }
    }
    
    // Update and send battery level every minute (BATTERY_UPDATE_INTERVAL = 60000ms) and it show battery drain for every minute
    if (deviceConnected && currentTime - lastBatteryUpdate >= BATTERY_UPDATE_INTERVAL) {
        updateBatteryLevel();        // Decrease battery level by 1%
        sendBatteryNotification();   // Send updated battery level through the BLE notifications
        lastBatteryUpdate = currentTime; 
    }
    
    // Update and send distance estimation every 5 seconds
    if (deviceConnected && currentTime - lastDistanceUpdate >= DISTANCE_UPDATE_INTERVAL) {
        sendDistanceNotification();  // Calculate and send distance through the BLE notifications
        lastDistanceUpdate = currentTime; 
    }
    
    // Small delay to prevent overwhelming the system with continuous processing
    // This allows other system tasks to run and prevents excessive CPU usage
    delay(100);
}

