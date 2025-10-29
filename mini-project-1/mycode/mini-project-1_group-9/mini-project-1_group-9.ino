#include <DHT.h>

// Pin and sensor setup
#define DHT_PIN 4
#define LED_PIN 2
#define SENSOR_TYPE DHT11

// Default threshold ranges for both temperature and humidity
float low_threshold = 15.0;
float temp_high_threshold = 30.0;
float low_humdy_threshold = 30.0;
float high_humdy_threshold = 70.0;

// System controls
bool monitoring = false;
bool calibrated = false;
unsigned long last_reading = 0;

// LED control
int led_indication = 0;  // 0: off, 1: on, 2: blink
unsigned long last_LED_blink = 0;
bool light_state = false;

// Calibration variables -- to improve accuracy of DHT11 sensor
float tmp_corec = 0.0;
float humd_corec = 0.0;
float past_temp_average = 25.0;
float past_humd_average = 50.0;
float adaptive_tmp_tolerance = 2.0;  // Minimum difference needed to apply correction
float adaptive_humd_tolerance = 5.0;
const int CALIB_SAMPLE_READINGS = 10;  // Number of readings to take during calibration
const unsigned long TRAD_TIME_GAP = 2000; // Minimum time gap between sensor readings in (ms)

// Initialize DHT sensor and functions
DHT dht(DHT_PIN, SENSOR_TYPE);

void setup() {
  Serial.begin(115200);       // Start serial communication at 115200 baud rate
  pinMode(LED_PIN, OUTPUT);   //led pin as output
  digitalWrite(LED_PIN, LOW); 
  dht.begin();                // Initialize DHT11 sensor
  showMenu();                 // Display menu on startup
  Serial.println("Environment monitor is ready. Please Enter 'm' for options.");
}

void loop() {
    // Check for serial input from user
  if (Serial.available() > 0) {
    handleCommands();
  }
  
  // If monitoring is on, read sensor data at defined intervals
  if (monitoring && (millis() - last_reading > TRAD_TIME_GAP)) {
    readAndProcessSensor();
    last_reading = millis();
  }
  
  // Manage LED blinking based on blink mode
  manageLED();
}

// To handle user commands from serial input
void handleCommands() {
  String input = Serial.readStringUntil('\n');
  input.trim(); //To remove white spaces

  if (input.length() == 0) return; // Ignore empty input
  
  char cmd = input.charAt(0);
  String value = (input.length() > 2) ? input.substring(2) : "";
  
  // Process commands
  switch (cmd) {
    case 's':
      monitoring = true;
      Serial.println("Monitoring temperature & humidity started.");
      break;
    case 't':
      monitoring = false;
      led_indication = 0; // Turn off LED indication
      digitalWrite(LED_PIN, LOW);
      Serial.println("Monitoring stopped.");
      break;
    case 'c':
      calibrateSensor();
      break;
    case 'h':
      if (value.toFloat() > 0) {
        high_humdy_threshold = value.toFloat();
        Serial.println("Humidity high threshold: " + String(high_humdy_threshold) + "%");
      } else {
        Serial.println("Invalid humidity high threshold.");
      }
      break;
    case 'L':
      if (value.toFloat() > 0 && value.toFloat() < high_humdy_threshold) {
        low_humdy_threshold = value.toFloat();
        Serial.println("Humidity low threshold: " + String(low_humdy_threshold) + "%");
      } else {
        Serial.println("Invalid humidity low threshold.");
      }
      break;
    case 'l':
      if (value.toFloat() > 0 && value.toFloat() < temp_high_threshold) {
        low_threshold = value.toFloat();
        Serial.println("Temperature low threshold: " + String(low_threshold) + "°C");
      } else {
        Serial.println("Invalid temperature low threshold.");
      }
      break;
    case 'u':
      if (value.toFloat() > low_threshold) {
        temp_high_threshold = value.toFloat();
        Serial.println("Temperature high threshold: " + String(temp_high_threshold) + "°C");
      } else {
        Serial.println("Invalid temperature high threshold.");
      }
      break;
    case 'm':
      showMenu();
      break;
    default:
      Serial.println("Unknown command. Enter 'm' for menu.");
  }
}

// Display the menu options
void showMenu() {
  Serial.println("\n--- Menu ---");
  Serial.println("s - Start monitoring");
  Serial.println("t - Stop monitoring");
  Serial.println("c - Calibrate sensor");
  Serial.println("h <value> - Humidity high threshold");
  Serial.println("L <value> - Humidity low threshold");
  Serial.println("l <value> - Temperature low threshold");
  Serial.println("u <value> - Temperature high threshold");
  Serial.println("m - Show menu");
  Serial.println("Thresholds - Temp: " + String(low_threshold) + "-" + String(temp_high_threshold) + "°C, Hum: " + String(low_humdy_threshold) + "-" + String(high_humdy_threshold) + "%");
  Serial.println("Calibrated: " + String(calibrated ? "Yes" : "No"));
  Serial.println("---\n");
}

// To read sensor data, apply calibration, and control LED based on thresholds
void readAndProcessSensor() {
  float raw_temp = dht.readTemperature();
  float raw_hum = dht.readHumidity();
  
  // To validate sensor readings
  if (isnan(raw_temp) || isnan(raw_hum)) {
    Serial.println("Raw Temp: " + String(raw_temp) + "°C, Raw Hum: " + String(raw_hum) + "%");
    Serial.println("Sensor read failed!");
    return;
  }
  
  // Apply calibration if available
  float temp = calibrated ? raw_temp + tmp_corec : raw_temp;
  float hum = calibrated ? raw_hum + humd_corec : raw_hum;
  
  Serial.println("Temp: " + String(temp) + "°C, Hum: " + String(hum) + "%");
  //Serial.printf("T=%.2f C (raw=%.2f), H=%.2f %% (raw=%.2f)\n", temp, raw_temp, hum, raw_hum);
  //Serial.println("Temp: " + String(temp) + "°C (raw " + String(raw_temp) + "), Hum: " + String(hum) + "% (raw " + String(raw_hum) + ")");
  controlLED(temp, hum); // Control LED based on thresholds
}

void controlLED(float temp, float hum) {
  int new_mode = 0; // Default to Off
  if (temp > temp_high_threshold || hum > high_humdy_threshold) {
    new_mode = 1;  // On
  } else if (temp < low_threshold || hum < low_humdy_threshold) {
    new_mode = 2;  // Blink
  } else {
    new_mode = 0;  // Off
  }
  
  // Change LED mode if it has changed
  if (new_mode != led_indication) {
    led_indication = new_mode;
    if (led_indication == 0) {
      Serial.println("LED will turn OFF (Temp " + String(low_threshold) + "°C-" + String(temp_high_threshold) + "°C and Hum " + String(low_humdy_threshold) + "%-" + String(high_humdy_threshold) + "%)");
      digitalWrite(LED_PIN, LOW);
    } else if (led_indication == 1) {
      Serial.println("LED will turn ON (Temp > " + String(temp_high_threshold) + "°C or Hum > " + String(high_humdy_threshold) + "%)");
      digitalWrite(LED_PIN, HIGH);
    } else {  // Blink start
      Serial.println("LED will blink (Temp < " + String(low_threshold) + "°C or Hum < " + String(low_humdy_threshold) + "%)");
      last_LED_blink = millis();
      light_state = true;
      digitalWrite(LED_PIN, HIGH);
    }
  }
}

// To manage LED blinking
void manageLED() {
  if (led_indication != 2) return;
  
  // Blink every 500ms
  if (millis() - last_LED_blink > 500) {
    last_LED_blink = millis();
    light_state = !light_state;
    digitalWrite(LED_PIN, light_state ? HIGH : LOW);
  }
}

// Calibration function to adjust sensor readings based on historical data
void calibrateSensor() {
  Serial.println("Calibrating... Collecting " + String(CALIB_SAMPLE_READINGS) + " readings.");
  
  // Arrays to save readings
  float temp_readings[CALIB_SAMPLE_READINGS];
  float hum_readings[CALIB_SAMPLE_READINGS];
  int valid_count = 0;
  
  // Collect readings
  for (int i = 0; i < CALIB_SAMPLE_READINGS; i++) {
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    if (!isnan(t) && !isnan(h)) { // Only store valid readings
      temp_readings[valid_count] = t;
      hum_readings[valid_count] = h;
      valid_count++;
    }
    delay(2400); //
  }
  
  // To verify enough valid readings
  if (valid_count < 3) {
    Serial.println("Too few valid sensor readings obtained..");
    return;
  }
  
  // Calculate mean and standard deviation
  float tmp_total = 0, humd_total = 0;
  for (int i = 0; i < valid_count; i++) {
    tmp_total += temp_readings[i];
    humd_total += hum_readings[i];
  }
  float tmp_avg = tmp_total / valid_count;
  float humd_avg = humd_total / valid_count;
  
  // Calculate standard deviation for outlier detection
  float temp_var = 0, hum_var = 0;
  for (int i = 0; i < valid_count; i++) {
    temp_var += pow(temp_readings[i] - tmp_avg, 2);
    hum_var += pow(hum_readings[i] - humd_avg, 2);
  }
  float temp_std = sqrt(temp_var / valid_count);
  float hum_std = sqrt(hum_var / valid_count);
  
  // To remove outliers beyond 2 standard deviations
  tmp_total = 0; humd_total = 0; int clean_count = 0;
  for (int i = 0; i < valid_count; i++) {
    if (abs(temp_readings[i] - tmp_avg) <= 2 * temp_std &&
        abs(hum_readings[i] - humd_avg) <= 2 * hum_std) {
      tmp_total += temp_readings[i];
      humd_total += hum_readings[i];
      clean_count++;
    }
  }

  //To get final averages after outlier removal
  float recent_temp_avg = tmp_total / clean_count;
  float recent_hum_avg = humd_total / clean_count;
  
  Serial.println("Recent avg - Temp: " + String(recent_temp_avg) + "°C, Hum: " + String(recent_hum_avg) + "%");
  Serial.println("Historical avg - Temp: " + String(past_temp_average) + "°C, Hum: " + String(past_humd_average) + "%");
  
  // To calculate deviation from historical averages
  float temp_offset = recent_temp_avg - past_temp_average;
  float hum_offset = recent_hum_avg - past_humd_average;
  
  // Apply corrections if deviation exceeds threshold
  if (abs(temp_offset) > adaptive_tmp_tolerance) {
    tmp_corec += temp_offset;
    Serial.println("Temp correction: " + String(temp_offset) + "°C");
  }
  if (abs(hum_offset) > adaptive_humd_tolerance) {
    humd_corec += hum_offset;
    Serial.println("Hum correction: " + String(hum_offset) + "%");
  }
  
  past_temp_average = past_temp_average * 0.7 + recent_temp_avg * 0.3;
  past_humd_average = past_humd_average * 0.7 + recent_hum_avg * 0.3;
  
  adaptive_tmp_tolerance *= (1 + temp_std / 10.0);
  adaptive_humd_tolerance *= (1 + hum_std / 10.0);
  
  // Limit maximum thresholds to prevent excessive tolerance
  if (adaptive_tmp_tolerance > 5.0) adaptive_tmp_tolerance = 5.0;
  if (adaptive_humd_tolerance > 10.0) adaptive_humd_tolerance = 10.0;
  
  calibrated = true;
  Serial.println("Calibration complete. Corrections - Temp: " + String(tmp_corec) + ", Hum: " + String(humd_corec));
  Serial.println("Adaptive thresholds - Temp: " + String(adaptive_tmp_tolerance) + "°C, Hum: " + String(adaptive_humd_tolerance) + "%");
}