// Include necessary libraries
#include <WiFi.h>                    // ESP32 WiFi library for network connectivity
#include <HTTPClient.h>              // HTTP client for sending data to cloud server
#include <ArduinoJson.h>             // JSON processing library for data formatting
#include <DHT.h>                     // DHT sensor library for temperature/humidity reading
#include <WebServer.h>               // HTTP server library for RESTful API endpoints
#include <time.h>                    // timestamp generation
#include <mbedtls/aes.h>             // AES encryption functions from mbedTLS library
#include <mbedtls/base64.h>          // Base64 encoding for secure data transmission

// GPIO pin 4 connected to DHT11 data line (can change pin if needed)
#define DHTPIN 4              
#define DHTTYPE DHT11

// To initialize DHT sensor with specified pin and type
DHT dht(DHTPIN, DHTTYPE);

// WebServer on port 80 for RESTful API
WebServer server(80);

// Variables for user input to enter wifi credentials and server info for data upload
String ssid;
String wifiPassword;
String serverUrl;  // e.g., "http://192.168.1.100:8888/post-data"
String teamNumber;

// Configurable settings (can be updated via /config)
bool encryptEnabled = true;  // Encryption flag
long uploadInterval = 5000; // Upload every 5 seconds

// Global flag to control monitoring state and data upload
bool monitoring = false;

// Latest sensor readings (for /sensor endpoint)
float lastTemperature = 0.0;
float lastHumidity = 0.0;
String lastTimestamp = "";

// NTP settings for Unix timestamp
const char* ntpServer = "pool.ntp.org";
long gmtOffset_sec = 0;   // UTC for Unix time
int daylightOffset_sec = 0;

// 16-byte encryption key for AES-128-CBC (must match server.py exactly)
const unsigned char encryptionKey[16] = {
    'M', 'y', 'S', 'e', 'c', 'r', 'e', 't', 'K', 'e', 'y', '1', '2', '3', '4', '5'
};

// Function to wait for user input from serial monitor with timeout
void waitForSerialInput(String &input, String fieldName) {
  unsigned long timeout = millis() + 30000; // 30 second timeout
  input = "";   //to clear input string
  
  // Main input collection loop with timeout check, also to check for data and to remove white spaces.
  // Even to validate non-empty input and it confirms once the input is received.
  while (millis() < timeout) {
    if (Serial.available() > 0) {
      input = Serial.readStringUntil('\n');
      input.trim();
      if (input.length() > 0) {
        Serial.println("Received: " + input);
        return;
      }
    }
    delay(100);
    if ((millis() % 5000) < 100) { // Print '.' every 5 seconds
      Serial.print(".");
    }
  }
  
  // Timeout - restart setup process
  Serial.println("\nTimeout! No input received for " + fieldName + ".");
  Serial.println("Restarting setup process...");
  Serial.println("Please restart the device and provide input within 30 seconds.");
  ESP.restart(); // Restart the ESP32 to begin setup again
}

// setup function to initialize all system components and collect user wifi configuration details
void setup() {
  // Start serial communication at 115200 baud rate
  Serial.begin(115200);
  delay(5000); // Wait for serial to initialize
  Serial.println("ESP32 Mini-Project #2 Starting...");
  Serial.println("Waiting for serial input...");

  // Scan for available networks first
  Serial.println("Scanning for available networks...");
  int n = WiFi.scanNetworks();    // Scan for available WiFi networks
  Serial.println("Found " + String(n) + " networks:");
  // Display all discovered networks with signal strength
  for (int i = 0; i < n; i++) {
    Serial.println(String(i+1) + ": " + WiFi.SSID(i) + " (RSSI: " + WiFi.RSSI(i) + ")");
  }
  
  // Prompt user to select network by number or enter SSID manually
  Serial.println("\nSelect WiFi network:");
  Serial.println("Option 1: Enter network number (1-" + String(n) + ")");
  Serial.println("Option 2: Enter full SSID manually");
  Serial.print("Your choice: ");
  
  String choice = "";   // Variable to store user's network selection
  unsigned long timeout = millis() + 30000;   // 30-second timeout for selection
  
  // Loop to collect network selection with timeout
  while (millis() < timeout) {
    if (Serial.available() > 0) {
      choice = Serial.readStringUntil('\n');
      choice.trim();
      if (choice.length() > 0) {
        Serial.println("Received: " + choice);
        break;
      }
    }
    delay(100);
  }
  
  // To identify if user entered number or SSID
  bool isNumber = true;
  for (int i = 0; i < choice.length(); i++) {
    if (!isDigit(choice.charAt(i))) {
      isNumber = false;
      break;
    }
  }
  
  // Process network selection based on input type
  if (isNumber && choice.toInt() >= 1 && choice.toInt() <= n) {
    // User selected by number
    int networkIndex = choice.toInt() - 1;
    ssid = WiFi.SSID(networkIndex);      // Get SSID from scanned networks
    Serial.println("Selected network: " + ssid);
  } else {
    // User entered SSID manually
    ssid = choice;
    Serial.println("Using SSID: " + ssid);
  }

  // Get wifi password, server URL, and team number from user
  Serial.print("Enter WiFi Password: ");
  waitForSerialInput(wifiPassword, "WiFi Password");

  Serial.print("Enter Server URL (e.g., http://192.168.1.100:8888/post-data): ");
  waitForSerialInput(serverUrl, "Server URL");

  Serial.print("Enter Team Number: ");
  waitForSerialInput(teamNumber, "Team Number");
  
  // Connect to WiFi with timeout
  WiFi.begin(ssid.c_str(), wifiPassword.c_str());
  Serial.print("Connecting to WiFi...");
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(1000);
    Serial.print(".");
    attempts++;
    
    // Display connection status every 10 attempts
    if (attempts % 10 == 0) {
      Serial.println("\nWiFi Status: " + String(WiFi.status()));
    }
  }
  
  // To handle the connection results
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nConnected to WiFi");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nWiFi connection failed!");
    Serial.println("Final status: " + String(WiFi.status()));
    Serial.println("Status codes: 0=IDLE, 1=NO_SSID, 3=CONNECTED, 4=FAILED, 6=DISCONNECTED");
    Serial.println("Status 5 = Connection timeout/authentication failure");
    Serial.println("Continuing with setup...");
  }

  // Initialize NTP for timestamp
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
  Serial.println("NTP time synchronized");

  // Initialize DHT11 sensor communication
  dht.begin();
  
  // Setup RESTful API endpoints (extra credit)
  setupRestApi();

  // Show menu on startup (i.e., once the connection is established then immediately it will show the menu)
  showMenu();
  Serial.println("Environment monitor is ready. Please Enter 'm' for options.");

  Serial.println("Setup complete. Starting loop...");
}

// Main loop function to handle serial input, web server, and periodic tasks
void loop() {
  // Check for serial input from user
  if (Serial.available() > 0) {
    handleCommands();
  }
  
  // Handle web server requests
  server.handleClient();

  // Upload data and read sensor every 5 seconds (only when monitoring and WiFi connected)
  static unsigned long lastCycle = 0;
  if (monitoring && WiFi.status() == WL_CONNECTED && (millis() - lastCycle > uploadInterval)) {
    uploadData(); // This will also read sensor and display data
    lastCycle = millis();
  }

  // Display sensor readings every 5 seconds (only when monitoring is active)
  static unsigned long lastDisplay = 0;
  if (monitoring && (millis() - lastDisplay > uploadInterval)) {
    displaySensorReading();     // Read sensor and upload to server
    lastDisplay = millis();
  }

  delay(100);  // Small delay to avoid overloading
}


// Below is the function to handle user commands from serial input
void handleCommands() {
  String input = Serial.readStringUntil('\n');     //To read complete command line
  input.trim(); //To remove white spaces

  if (input.length() == 0) return; // Ignore empty input
  
  char cmd = input.charAt(0);
  String value = (input.length() > 2) ? input.substring(2) : "";
  
  // Process commands using switch statement for efficiency
  switch (cmd) {
    case 's':   // Start monitoring command
      monitoring = true;
      Serial.println("Monitoring temperature & humidity started.");
      break;
    case 't':  // Stop monitoring command
      monitoring = false;
      Serial.println("Monitoring stopped.");
      break;
    case 'e':  // Toggle encryption command
      encryptEnabled = !encryptEnabled;
      Serial.println("Encryption " + String(encryptEnabled ? "enabled" : "disabled"));
      break;
    case 'w':    // Change WiFi settings command
      changeWiFiSettings();
      break;
    case 'i':    // Show current info command
      showCurrentInfo();
      break;
    case 'n':     // Set team number command
      if (value.length() > 0) {
        teamNumber = value;
        Serial.println("Team number set to: " + teamNumber);
      } else {
        Serial.println("Usage: n <number> - Set team number");
        Serial.println("Example: n 9");
      }
      break;
    case 'm':   // Show menu command
      showMenu();
      break;
    default:    // To handle unknown commands
      Serial.println("Unknown command. Enter 'm' for menu.");
  }
}

// Display the menu options to the user with current system status
void showMenu() {
  Serial.println("\n--- Menu ---");
  Serial.println("s - Start monitoring");
  Serial.println("t - Stop monitoring");
  Serial.println("e - Toggle encryption");
  Serial.println("w - Change WiFi settings");
  Serial.println("i - Show current info");
  Serial.println("n <number> - Set team number");
  Serial.println("m - Show menu");
  Serial.println("Monitoring: " + String(monitoring ? "Active" : "Stopped"));
  Serial.println("WiFi: " + String(WiFi.status() == WL_CONNECTED ? "Connected" : "Disconnected"));
  Serial.println("Encryption: " + String(encryptEnabled ? "Enabled" : "Disabled"));
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("RESTful API: http://" + WiFi.localIP().toString());
  }
  Serial.println("---\n");
}

// Function to dynamically change WiFi network without restarting device
void changeWiFiSettings() {
  Serial.println("\n=== CHANGE WiFi SETTINGS ===");
  
  // Discunnect from current WiFi connection
  WiFi.disconnect();
  Serial.println("Disconnected from current WiFi network.");
  
  // Scan for available networks which is same as mentioned in initial setup
  Serial.println("Scanning for available networks...");
  int n = WiFi.scanNetworks();
  Serial.println("Found " + String(n) + " networks:");
  for (int i = 0; i < n; i++) {
    Serial.println(String(i+1) + ": " + WiFi.SSID(i) + " (RSSI: " + WiFi.RSSI(i) + ")");
  }
  
  // Collect new network selection
  Serial.println("\nSelect WiFi network:");
  Serial.println("Option 1: Enter network number (1-" + String(n) + ")");
  Serial.println("Option 2: Enter full SSID manually");
  Serial.print("Your choice: ");
  
  String choice = "";
  unsigned long timeout = millis() + 30000;
  while (millis() < timeout) {
    if (Serial.available() > 0) {
      choice = Serial.readStringUntil('\n');
      choice.trim();
      if (choice.length() > 0) {
        Serial.println("Received: " + choice);
        break;
      }
    }
    delay(100);
  }
  
  // Determine if user entered number or SSID and this is same as mentioned in initial setup
  bool isNumber = true;
  for (int i = 0; i < choice.length(); i++) {
    if (!isDigit(choice.charAt(i))) {
      isNumber = false;
      break;
    }
  }
  
  if (isNumber && choice.toInt() >= 1 && choice.toInt() <= n) {
    // User selected by number
    int networkIndex = choice.toInt() - 1;
    ssid = WiFi.SSID(networkIndex);
    Serial.println("Selected network: " + ssid);
  } else {
    // User entered SSID manually
    ssid = choice;
    Serial.println("Using SSID: " + ssid);
  }

  // Get new password
  Serial.print("Enter WiFi Password: ");
  waitForSerialInput(wifiPassword, "WiFi Password");

  // Get new server URL
  Serial.print("Enter Server URL (e.g., http://192.168.1.100:8888/post-data): ");
  waitForSerialInput(serverUrl, "Server URL");

  // Attempt to connect to new network
  Serial.println("Connecting to new WiFi network...");
  WiFi.begin(ssid.c_str(), wifiPassword.c_str());
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(1000);
    Serial.print(".");
    attempts++;
  }
  
  // Below is to display the new connection results
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nConnected to new WiFi network!");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
    Serial.println("WiFi settings updated successfully.");
  } else {
    Serial.println("\nFailed to connect to new WiFi network!");
    Serial.println("Final status: " + String(WiFi.status()));
    Serial.println("Status codes: 0=IDLE, 1=NO_SSID, 3=CONNECTED, 4=FAILED, 6=DISCONNECTED");
    Serial.println("Status 5 = Connection timeout/authentication failure");
  }
  
  Serial.println("===============================\n");
}

// Function to show current system status and configuration
void showCurrentInfo() {
  Serial.println("\n=== CURRENT SYSTEM INFO ===");
  Serial.println("WiFi SSID: " + ssid);
  Serial.println("WiFi Status: " + String(WiFi.status() == WL_CONNECTED ? "Connected" : "Disconnected"));
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("IP Address: " + WiFi.localIP().toString());
    Serial.println("RESTful API: http://" + WiFi.localIP().toString());
  }
  Serial.println("Server URL: " + serverUrl);
  Serial.println("Team Number: " + teamNumber);
  Serial.println("Monitoring: " + String(monitoring ? "Active" : "Stopped"));
  Serial.println("Encryption: " + String(encryptEnabled ? "Enabled" : "Disabled"));
  Serial.println("Upload Interval: " + String(uploadInterval/1000) + " seconds");
  Serial.println("===========================\n");
}

// Function to read and display current sensor data in serial monitor
void displaySensorReading() {
  float humidity = dht.readHumidity();
  float temperature = dht.readTemperature();

  // Validate sensor readings
  if (isnan(humidity) || isnan(temperature)) {
    Serial.println("Failed to read from DHT sensor!");
    return;
  }

  // Display current sensor data
  Serial.println("--- CURRENT SENSOR DATA (Every 5s) ---");
  Serial.println("Temperature: " + String(temperature, 1) + "°C");
  Serial.println("Humidity: " + String(humidity, 1) + "%");
  Serial.println("WiFi: " + String(WiFi.status() == WL_CONNECTED ? "Connected" : "Disconnected"));
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("IP Address: " + WiFi.localIP().toString());
    Serial.println("RESTful API: http://" + WiFi.localIP().toString());
  }
  Serial.println("--------------------------------------");
}


// Function to read sensor data, format as JSON, encrypt if enabled, and upload to server
void uploadData() {
  // Read temperature and humidity
  float temperature = dht.readTemperature();
  float humidity = dht.readHumidity();

  // To check if readings are valid
  if (isnan(temperature) || isnan(humidity)) {
    Serial.println("Failed to read from DHT sensor!");
    return;
  }

  // To store latest readings for API endpoint access
  lastTemperature = temperature;
  lastHumidity = humidity;

  // Display sensor readings in Serial Monitor
  Serial.println("=== SENSOR READING & UPLOAD ===");
  Serial.println("Temperature: " + String(temperature, 1) + "°C");
  Serial.println("Humidity: " + String(humidity, 1) + "%");
  Serial.println("Timestamp: " + lastTimestamp);
  Serial.println("WiFi Status: " + String(WiFi.status() == WL_CONNECTED ? "Connected" : "Disconnected"));
  Serial.println("Encryption: " + String(encryptEnabled ? "Enabled" : "Disabled"));
  Serial.println("===============================");

  // Check WiFi connection for upload
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected. Data displayed above, skipping upload.");
    return;
  }

  // Get Unix timestamp
  time_t now;
  time(&now);
  lastTimestamp = String(now);

  // Create JSON object
  StaticJsonDocument<200> doc;      // Create JSON document with 200-byte capacity
  doc["temperature"] = String(temperature, 1);
  doc["humidity"] = String(humidity, 1);
  doc["timestamp"] = lastTimestamp;

  String jsonStr;       // String to store serialized JSON
  serializeJson(doc, jsonStr);

  String encryptedData = "";      // Variable for encrypted data
  if (encryptEnabled) {
    // Pad JSON string to multiple of 16 bytes for AES-CBC compatibility
    size_t len = jsonStr.length();
    size_t padLen = ((len / 16) + 1) * 16;  // Round up
    if (len % 16 == 0) padLen = len;   // No padding needed if already aligned

    unsigned char padded[padLen];
    memcpy(padded, jsonStr.c_str(), len);
    for (size_t i = len; i < padLen; i++) padded[i] = 0;

    // IV all zeros
    unsigned char iv[16] = {0};

    // Encrypt with AES-128-CBC
    unsigned char ciphertext[padLen];
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, encryptionKey, 128);
    mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, padLen, iv, padded, ciphertext);
    mbedtls_aes_free(&aes);

    // Encode encrypted data as Base64 for HTTP transmission
    size_t base64Len;
    unsigned char base64Out[ ((padLen * 4) / 3) + 4 ];
    mbedtls_base64_encode(base64Out, sizeof(base64Out), &base64Len, ciphertext, padLen);
    base64Out[base64Len] = 0;  // Null terminate
    encryptedData = String((char*)base64Out);
  }

  // Prepare HTTP POST and send data to server (initialize with server URL)
  HTTPClient http;
  http.begin(serverUrl);
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  // Validate team number for data integrity
  if (teamNumber.length() == 0) {
    Serial.println("ERROR: Invalid team number: '" + teamNumber + "'");
    Serial.println("Please use 'w' command to set proper team number");
    http.end();
    return;
  }

  // Build encoded data string for HTTP POST
  String postData = "team_number=" + teamNumber +
                    "&temperature=" + String(temperature, 1) +
                    "&humidity=" + String(humidity, 1) +
                    "&timestamp=" + lastTimestamp +
                    "&is_encrypted=" + (encryptEnabled ? "true" : "false");
  if (encryptEnabled) {
    postData += "&encrypted_data=" + encryptedData;
  }

  // Debug: Print what we're sending
  Serial.println("Uploading data:");
  Serial.println("Team Number: " + teamNumber);
  Serial.println("Server URL: " + serverUrl);
  Serial.println("POST Data: " + postData);

  // Send POST request and get response code
  int httpCode = http.POST(postData);
  if (httpCode > 0) {
    String response = http.getString();
    Serial.println("Server response: " + response);
  } else {
    Serial.println("HTTP POST failed, error: " + String(http.errorToString(httpCode).c_str()));
  }
  http.end();
}

// Configure all RESTful API endpoints for remote system control
void setupRestApi() {
  // GET /health
  server.on("/health", HTTP_GET, []() {
    String json = "{\"ok\": true, \"uptime_s\": " + String(millis() / 1000) + "}";
    server.send(200, "application/json", json);
  });

  // GET /sensor - Returns encrypted JSON if encryption enabled, plain JSON otherwise
  server.on("/sensor", HTTP_GET, []() {
    StaticJsonDocument<200> doc;
    doc["temperature"] = String(lastTemperature, 1);
    doc["humidity"] = String(lastHumidity, 1);
    doc["timestamp"] = lastTimestamp;
    doc["team_number"] = teamNumber;
    String jsonStr;
    serializeJson(doc, jsonStr);
    
    // Return encrypted or plain data based on encryption setting
    if (encryptEnabled) {
      // Encrypt and return Base64 encoded data
      size_t len = jsonStr.length();
      size_t padLen = ((len / 16) + 1) * 16;
      if (len % 16 == 0) padLen = len;
      unsigned char padded[padLen];
      memcpy(padded, jsonStr.c_str(), len);
      for (size_t i = len; i < padLen; i++) padded[i] = 0;

      unsigned char iv[16] = {0};
      unsigned char ciphertext[padLen];
      mbedtls_aes_context aes;
      mbedtls_aes_init(&aes);
      mbedtls_aes_setkey_enc(&aes, encryptionKey, 128);
      mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, padLen, iv, padded, ciphertext);
      mbedtls_aes_free(&aes);

      size_t base64Len;
      unsigned char base64Out[ ((padLen * 4) / 3) + 4 ];
      mbedtls_base64_encode(base64Out, sizeof(base64Out), &base64Len, ciphertext, padLen);
      base64Out[base64Len] = 0;
      server.send(200, "text/plain", String((char*)base64Out));
    } else {
      // Return plain JSON
      server.send(200, "application/json", jsonStr);
    }
  });

  // GET /config - To Retrieve Current Configuration
  server.on("/config", HTTP_GET, []() {
    StaticJsonDocument<200> responseDoc;
    responseDoc["upload_interval"] = uploadInterval;
    responseDoc["encryption_enabled"] = encryptEnabled;
    responseDoc["team_number"] = teamNumber;
    responseDoc["server_url"] = serverUrl;
    responseDoc["monitoring"] = monitoring;
    String response;
    serializeJson(responseDoc, response);
    server.send(200, "application/json", response);
  });

  // POST /config - To Update Configuration Settings
  server.on("/config", HTTP_POST, []() {
    if (server.hasArg("plain")) {
      String body = server.arg("plain");
      StaticJsonDocument<200> doc;
      DeserializationError error = deserializeJson(doc, body);
      // Process only valid JSON input
      if (!error) {
        if (doc.containsKey("upload_interval")) {
          uploadInterval = doc["upload_interval"].as<long>();
        }
        if (doc.containsKey("encryption_enabled")) {
          encryptEnabled = doc["encryption_enabled"].as<bool>();
        }
        if (doc.containsKey("team_number")) {
          teamNumber = doc["team_number"].as<String>();
        }
        if (doc.containsKey("server_url")) {
          serverUrl = doc["server_url"].as<String>();
        }
      }
    }
    // Respond with updated config
    StaticJsonDocument<200> responseDoc;
    responseDoc["upload_interval"] = uploadInterval;
    responseDoc["encryption_enabled"] = encryptEnabled;
    responseDoc["team_number"] = teamNumber;
    responseDoc["server_url"] = serverUrl;
    responseDoc["monitoring"] = monitoring;
    String response;
    serializeJson(responseDoc, response);
    server.send(200, "application/json", response);
  });

  // POST /push-now - Immediately push current sensor data to cloud
  server.on("/push-now", HTTP_POST, []() {
    uploadData();
    server.send(200, "text/plain", "Data pushed to cloud");
  });

  // POST /start - Start monitoring
  server.on("/start", HTTP_POST, []() {
    monitoring = true;
    StaticJsonDocument<200> responseDoc;
    responseDoc["status"] = "success";
    responseDoc["message"] = "Monitoring started";
    String response;
    serializeJson(responseDoc, response);
    server.send(200, "application/json", response);
  });

  // POST /stop - Stop monitoring
  server.on("/stop", HTTP_POST, []() {
    monitoring = false;
    StaticJsonDocument<200> responseDoc;
    responseDoc["status"] = "success";
    responseDoc["message"] = "Monitoring stopped";
    String response;
    serializeJson(responseDoc, response);
    server.send(200, "application/json", response);
  });

  // GET /status - Get current system status
  server.on("/status", HTTP_GET, []() {
    StaticJsonDocument<200> responseDoc;
    responseDoc["monitoring"] = monitoring;
    responseDoc["wifi_connected"] = (WiFi.status() == WL_CONNECTED);
    responseDoc["ip_address"] = WiFi.localIP().toString();
    responseDoc["encryption_enabled"] = encryptEnabled;
    responseDoc["team_number"] = teamNumber;
    responseDoc["upload_interval"] = uploadInterval;
    String response;
    serializeJson(responseDoc, response);
    server.send(200, "application/json", response);
  });

  // POST /toggle-encryption - Toggle encryption setting
  server.on("/toggle-encryption", HTTP_POST, []() {
    encryptEnabled = !encryptEnabled;
    StaticJsonDocument<200> responseDoc;
    responseDoc["status"] = "success";
    responseDoc["encryption_enabled"] = encryptEnabled;
    responseDoc["message"] = "Encryption toggled";
    String response;
    serializeJson(responseDoc, response);
    server.send(200, "application/json", response);
  });

  // Start the server
  server.begin();
  Serial.println("RESTful API server started");
}