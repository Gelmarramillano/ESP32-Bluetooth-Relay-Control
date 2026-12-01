#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

constexpr uint8_t OUTPUT_PIN = 23;
constexpr uint8_t BUTTON_PIN = 32;

// Keep true for your active-HIGH LED test.
// Set false later if you use a LOW-trigger relay module.
constexpr bool OUTPUT_ACTIVE_HIGH = true;
constexpr uint8_t OUTPUT_ON_LEVEL = OUTPUT_ACTIVE_HIGH ? HIGH : LOW;
constexpr uint8_t OUTPUT_OFF_LEVEL = OUTPUT_ACTIVE_HIGH ? LOW : HIGH;

constexpr uint32_t DEBOUNCE_MS = 35;

constexpr char DEVICE_NAME[] = "Gelmar_ESP32";
constexpr char SERVICE_UUID[] = "6a4b0001-2ef1-4b8f-9d35-51179b2f4e10";
constexpr char COMMAND_UUID[] = "6a4b0002-2ef1-4b8f-9d35-51179b2f4e10";

enum class OutputCommand : uint8_t {
  Start,
  Stop
};

QueueHandle_t commandQueue = nullptr;

bool outputOn = false;
int lastButtonReading = HIGH;
int stableButtonState = HIGH;
uint32_t lastButtonChangeAt = 0;

void setOutput(bool on) {
  outputOn = on;
  digitalWrite(OUTPUT_PIN, on ? OUTPUT_ON_LEVEL : OUTPUT_OFF_LEVEL);
  Serial.println(on ? "GPIO23 output ON." : "GPIO23 output OFF.");
}

class CommandCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* characteristic) override {
    const auto value = characteristic->getValue();
    String text(value.c_str());
    text.trim();
    text.toUpperCase();

    OutputCommand command;
    if (text == "START") {
      command = OutputCommand::Start;
    } else if (text == "STOP") {
      command = OutputCommand::Stop;
    } else {
      Serial.println("Unknown BLE command. Send START or STOP.");
      return;
    }

    if (xQueueSend(commandQueue, &command, 0) != pdTRUE) {
      Serial.println("BLE command queue full. Send the command again.");
    }
  }
};

class ServerCallbacks : public BLEServerCallbacks {
  void onDisconnect(BLEServer* server) override {
    server->startAdvertising();
  }
};

CommandCallbacks commandCallbacks;
ServerCallbacks serverCallbacks;

void setup() {
  pinMode(OUTPUT_PIN, OUTPUT);
  digitalWrite(OUTPUT_PIN, OUTPUT_OFF_LEVEL);

  Serial.begin(115200);

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  lastButtonReading = digitalRead(BUTTON_PIN);
  stableButtonState = lastButtonReading;

  Serial.println(stableButtonState == HIGH
                     ? "GPIO32 at startup: HIGH."
                     : "GPIO32 at startup: LOW. Release the button.");

  commandQueue = xQueueCreate(8, sizeof(OutputCommand));
  if (commandQueue == nullptr) {
    Serial.println("Could not initialize BLE. Button control is available.");
    return;
  }

  BLEDevice::init(DEVICE_NAME);

  BLEServer* server = BLEDevice::createServer();
  server->setCallbacks(&serverCallbacks);

  BLEService* service = server->createService(SERVICE_UUID);
  BLECharacteristic* commandCharacteristic =
      service->createCharacteristic(
          COMMAND_UUID,
          BLECharacteristic::PROPERTY_WRITE |
          BLECharacteristic::PROPERTY_WRITE_NR);

  commandCharacteristic->setCallbacks(&commandCallbacks);
  service->start();

  BLEAdvertising* advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(SERVICE_UUID);
  advertising->setScanResponse(true);
  advertising->start();

  Serial.println("BLE ready. Scan for Gelmar_ESP32.");
}

void loop() {
  if (commandQueue != nullptr) {
    OutputCommand command;
    while (xQueueReceive(commandQueue, &command, 0) == pdTRUE) {
      Serial.println(command == OutputCommand::Start
                         ? "BLE START received."
                         : "BLE STOP received.");
      setOutput(command == OutputCommand::Start);
    }
  }

  const uint32_t now = millis();
  const int buttonReading = digitalRead(BUTTON_PIN);

  if (buttonReading != lastButtonReading) {
    lastButtonReading = buttonReading;
    lastButtonChangeAt = now;
    Serial.println(buttonReading == LOW ? "GPIO32 LOW." : "GPIO32 HIGH.");
  }

  if (buttonReading != stableButtonState &&
      now - lastButtonChangeAt >= DEBOUNCE_MS) {
    stableButtonState = buttonReading;

    if (stableButtonState == LOW) {
      Serial.println("Button press accepted.");
      setOutput(!outputOn);
    }
  }

  delay(5);
}
