#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <TinyGPS++.h>
#include <HardwareSerial.h>
#include <SPI.h>
#include <nRF24L01.h>
#include <RF24.h>

//NRF24
RF24 radio(4, 15);  // CE, CSN pins for nRF24L01
const uint8_t address[6] = {'A', 'D', 'D', 'R', '2'};

const int greenLed = 2;      // Green LED pin
const int redLed = 5;         // Red LED pin
const int toggleSwitch = 14;  // Toggle switch pin

const int maxDevices = 5;  // Maximum number of devices
bool deviceStates[maxDevices] = {false};  // Array to store states of all devices
int deviceCount = 0;  // Number of devices currently in the network

struct DeviceState {
  uint8_t deviceID;
  bool state;
};

DeviceState localState = {0, false};  // Local device state

// WiFi credentials
const char* ssid = "UNIVERSAL KINGDOM";
const char* password = "Brown@2004";

// Supabase details
const char* supabaseUrl = "https://nbxclchzijzpvobdufov.supabase.co";
const char* supabaseKey = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJzdXBhYmFzZSIsInJlZiI6Im5ieGNsY2h6aWp6cHZvYmR1Zm92Iiwicm9sZSI6ImFub24iLCJpYXQiOjE3NDkzNjM0MzQsImV4cCI6MjA2NDkzOTQzNH0.za9WEviOnbmf_lpGkec6Ja7BKKzj7qd-X2ghOcB95Oo";  // Replace this

// GPS module connection
HardwareSerial gpsSerial(1); // UART1
TinyGPSPlus gps;

// Pin for status toggle switch
#define STATUS_SWITCH_PIN 25
String status = "normal";

// MAC Address
String vehicleId;

void setup() {
  Serial.begin(115200);
  gpsSerial.begin(9600, SERIAL_8N1, 16, 17); // RX=16, TX=17 for GPS

  //NRF24
  pinMode(greenLed, OUTPUT);
  pinMode(redLed, OUTPUT);
  pinMode(toggleSwitch, INPUT_PULLUP);  // Internal pull-up resistor

  digitalWrite(greenLed, LOW);
  digitalWrite(redLed, LOW);

  Serial.begin(115200);
  radio.begin();
  radio.openWritingPipe(address);
  radio.openReadingPipe(1, address);
  radio.setPALevel(RF24_PA_HIGH);
  radio.startListening();


  pinMode(STATUS_SWITCH_PIN, INPUT_PULLUP);

  // Get MAC address
  // Get the MAC address as raw bytes
  uint8_t macAddr[6];
  WiFi.macAddress(macAddr);

  // Convert the raw bytes to a string
  char macStr[18]; // 17 characters + null terminator
  sprintf(macStr, "%02X:%02X:%02X:%02X:%02X:%02X", macAddr[0], macAddr[1], macAddr[2], macAddr[3], macAddr[4], macAddr[5]);

  vehicleId = macstr;
  Serial.println("Vehicle ID (MAC): " + vehicleId);

  // Connect to WiFi
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(1000);
    Serial.println("Connecting to WiFi...");
  }
  Serial.println("Connected to WiFi");
}

void loop() {
  //NRF24
   // Read the switch state
  localState.state = digitalRead(toggleSwitch) == LOW;

  // Broadcast the state to all devices
  broadcastState();

  // Receive states from other devices
  receiveStates();

  / Apply logic: If any device is in red state, all should be red
  bool anyRed = false;
  for (int i = 0; i < deviceCount; i++) {
    if (deviceStates[i]) {
      anyRed = true;
      break;
    }
  }

  if (anyRed) {
    blinkLed(redLed);
    digitalWrite(greenLed, LOW);
  } else {
    blinkLed(greenLed);
    digitalWrite(redLed, LOW);
  }

  //GPS
  while (gpsSerial.available() > 0) {
    if (gps.encode(gpsSerial.read())) {
      if (gps.location.isValid()) {
        double lat = gps.location.lat();
        double lon = gps.location.lng();

        // Read status from toggle
        int switchState = digitalRead(STATUS_SWITCH_PIN);
        status = (switchState == HIGH) ? "emergency" : "normal";
        Serial.println("Status: " + status);

        manageSupabaseData(lat, lon, vehicleId);
        delay(10000); // Send every 30 seconds
      }
    }
  }
}

void blinkLed(int ledPin) {
  for (int i = 0; i < 3; i++) {
    digitalWrite(ledPin, HIGH);
    delay(200);
    digitalWrite(ledPin, LOW);
    delay(200);
  }
}

void broadcastState() {
  radio.stopListening();
  radio.write(&localState, sizeof(localState));
  radio.startListening();
}

void receiveStates() {
  if (radio.available()) {
    DeviceState receivedState;
    radio.read(&receivedState, sizeof(receivedState));
    if (receivedState.deviceID < maxDevices) {
      deviceStates[receivedState.deviceID] = receivedState.state;
      deviceCount = max(receivedState.deviceID + 1, deviceCount);  // Update device count
    }
  }
}

void manageSupabaseData(double lat, double lon, String vehicleId) {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;

    // Check if vehicle_id exists
    String checkUrl = String(supabaseUrl) + "/rest/v1/ambulance_status?vehicle_id=eq." + vehicleId;
    http.begin(checkUrl);
    http.addHeader("apikey", supabaseKey);
    http.addHeader("Authorization", "Bearer " + String(supabaseKey));

    int httpResponseCode = http.GET();
    String response = http.getString();
    http.end();

    DynamicJsonDocument doc(1024);
    deserializeJson(doc, response);

    if (doc.size() > 0) {
      updateDataInSupabase(lat, lon, vehicleId, status);
    } else {
      insertDataToSupabase(lat, lon, vehicleId, status);
    }
  } else {
    Serial.println("WiFi Disconnected");
  }
}

void insertDataToSupabase(double lat, double lon, String vehicleId, String status) {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;

    String url = String(supabaseUrl) + "/rest/v1/ambulance_status";
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("apikey", supabaseKey);
    http.addHeader("Authorization", "Bearer " + String(supabaseKey));

    StaticJsonDocument<256> doc;
    doc["vehicle_id"] = vehicleId;
    doc["lat"] = lat;
    doc["lon"] = lon;
    doc["status"] = status;
    doc["type_of_vehicle"] = "car";

    String requestBody;
    serializeJson(doc, requestBody);

    int httpResponseCode = http.POST(requestBody);
    Serial.println("Insert Code: " + String(httpResponseCode));
    http.end();
  }
}

void updateDataInSupabase(double lat, double lon, String vehicleId, String status) {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;

    String url = String(supabaseUrl) + "/rest/v1/ambulance_status?vehicle_id=eq." + vehicleId;
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("apikey", supabaseKey);
    http.addHeader("Authorization", "Bearer " + String(supabaseKey));
    http.addHeader("Prefer", "return=minimal");

    StaticJsonDocument<256> doc;
    doc["lat"] = lat;
    doc["lon"] = lon;
    doc["status"] = status;

    String requestBody;
    serializeJson(doc, requestBody);

    int httpResponseCode = http.PATCH(requestBody);
    Serial.println("Update Code: " + String(httpResponseCode));
    http.end();
  }
}