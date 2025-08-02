#include <Arduino.h>
#include <DHT.h>
#include <Wire.h>
#include <ccs811.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110x.h>
#include <AirQuality.h>
#include <Correction.h>
#include <GasSensor.h>
#include <SensorDefinitions.h>
#include <Wifi.h>

#define ADC_BIT_RESU (12)

namespace SensorConfig
{
  static constexpr uint8_t DHT_PIN = 4;
  static constexpr uint8_t DHT_TYPE = DHT22;
  static constexpr unsigned long DHT_INTERVAL = 2000;

  static constexpr unsigned long CCS_INTERVAL = 1000;

  static constexpr uint8_t OLED_ADDRESS = 0x3c;
  static constexpr uint8_t SCREEN_WIDTH = 128;
  static constexpr uint8_t SCREEN_HEIGHT = 64;
  static constexpr int8_t OLED_RESET = -1;

  static constexpr unsigned long MQ_INTERVAL = 1000;
  static constexpr size_t NUM_MQ = 4;
  static constexpr uint8_t MQ_PINS[NUM_MQ] = {35, 39, 34, 36};
}

struct SensorData
{
  int16_t temperature;
  int16_t humidity;
  uint16_t eCO2;
  uint16_t eTVOC;
  float mq[SensorConfig::NUM_MQ];
};

SensorData dataset;

DHT dht(SensorConfig::DHT_PIN, SensorConfig::DHT_TYPE);
CCS811 ccs811;
Adafruit_SH1106G display = Adafruit_SH1106G(SensorConfig::SCREEN_WIDTH, SensorConfig::SCREEN_HEIGHT, &Wire, SensorConfig::OLED_RESET);

static const char *MQ_MODELS[SensorConfig::NUM_MQ] = {"MQ135", "MQ136", "MQ137", "MQ138"};
GasSensor mqSensors[SensorConfig::NUM_MQ] = {
    {ADC_BIT_RESU, SensorConfig::MQ_PINS[0]},
    {ADC_BIT_RESU, SensorConfig::MQ_PINS[1]},
    {ADC_BIT_RESU, SensorConfig::MQ_PINS[2]},
    {ADC_BIT_RESU, SensorConfig::MQ_PINS[3]}};

SensorModel *mqModels[SensorConfig::NUM_MQ];
float mqValues[SensorConfig::NUM_MQ];
String mode;
float correction, Air, ppm;
static constexpr unsigned long MQ_INTERVAL = 2000;

static unsigned long lastDHT = 0, lastCCS = 0, lastMQ = 0;
static uint8_t dhtFailures = 0;

const char *ssid = "Magpakabit ka ng sarili mo";
const char *password = "itanongmokaylola";

WiFiServer server(80);
String header;

String output17State = "off";
const int output17 = 17;

// Current time
unsigned long currentTime = millis();
// Previous time
unsigned long previousTime = 0;
// Define timeout time in milliseconds (example: 2000ms = 2s)
const long timeoutTime = 2000;

void readAndReportDHT();
void readAndReportCCS();
void updateDisplay();

void setup()
{
  // Initialize the built‑in LED pin as an output
  Serial.begin(115200);

  while (!Serial)
  {
    delay(10);
  }

  analogSetWidth(ADC_BIT_RESU);
  for (size_t i = 0; i < SensorConfig::NUM_MQ; i++)
  {
    analogSetPinAttenuation(SensorConfig::MQ_PINS[i], ADC_11db);
  }

  Wire.begin();
  dht.begin();

  for (size_t i = 0; i < SensorConfig::NUM_MQ; i++)
  {
    mqSensors[i].begin();
    mqModels[i] = getSensorModel(MQ_MODELS[i]);
    if (!mqModels[i])
    {
      // Serial.printf("Mode %s not found!\n", MQ_MODELS[i]);
      while (true)
        ;
    }
  }

  if (!ccs811.begin() || !ccs811.start(CCS811_MODE_1SEC))
  {
    // Serial.println("ERROR: CCS811 init failed");
  }

  if (!display.begin())
  {
    // Serial.println("OLED init failed");
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SH110X_WHITE);

  pinMode(output17, OUTPUT);
  digitalWrite(output17, HIGH);

  // Serial.print("Connecting to ");
  // Serial.println(ssid);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    // Serial.print(".");
  }
  // Print local IP address and start web server
  // Serial.println("");
  // Serial.println("WiFi connected.");
  // Serial.println("IP address: ");
  // Serial.println(WiFi.localIP());
  server.begin();
}

void loop()
{
  WiFiClient client = server.available(); // Listen for incoming clients

  if (client)
  { // If a new client connects,
    currentTime = millis();
    previousTime = currentTime;
    // Serial.println("New Client."); // print a message out in the serial port
    String currentLine = ""; // make a String to hold incoming data from the client
    while (client.connected() && currentTime - previousTime <= timeoutTime)
    { // loop while the client's connected
      currentTime = millis();
      if (client.available())
      {                         // if there's bytes to read from the client,
        char c = client.read(); // read a byte, then
        Serial.write(c);        // print it out the serial monitor
        header += c;
        if (c == '\n')
        { // if the byte is a newline character
          // if the current line is blank, you got two newline characters in a row.
          // that's the end of the client HTTP request, so send a response:
          if (currentLine.length() == 0)
          {
            // HTTP headers always start with a response code (e.g. HTTP/1.1 200 OK)
            // and a content-type so the client knows what's coming, then a blank line:
            client.println("HTTP/1.1 200 OK");
            client.println("Content-type:text/html");
            client.println("Connection: close");
            client.println();

            // turns the GPIOs on and off
            if (header.indexOf("GET /17/on") >= 0)
            {
              // Serial.println("GPIO 26 on");
              output17State = "on";
              digitalWrite(output17, LOW);
            }
            else if (header.indexOf("GET /17/off") >= 0)
            {
              // Serial.println("GPIO 17 off");
              output17State = "off";
              digitalWrite(output17, HIGH);
            }

            // Display the HTML web page
            client.println("<!DOCTYPE html><html>");
            client.println("<head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">");
            client.println("<link rel=\"icon\" href=\"data:,\">");
            // CSS to style the on/off buttons
            // Feel free to change the background-color and font-size attributes to fit your preferences
            client.println("<style>html { font-family: Helvetica; display: inline-block; margin: 0px auto; text-align: center;}");
            client.println(".button { background-color: #4CAF50; border: none; color: white; padding: 16px 40px;");
            client.println("text-decoration: none; font-size: 30px; margin: 2px; cursor: pointer;}");
            client.println(".button2 {background-color: #555555;}</style></head>");

            // Web Page Heading
            client.println("<body><h1>ESP32 Web Server</h1>");

            // Display current state, and ON/OFF buttons for GPIO 26
            client.println("<p>GPIO 17 - State " + output17State + "</p>");
            // If the output26State is off, it displays the ON button
            if (output17State == "off")
            {
              client.println("<p><a href=\"/17/on\"><button class=\"button\">ON</button></a></p>");
            }
            else
            {
              client.println("<p><a href=\"/17/off\"><button class=\"button button2\">OFF</button></a></p>");
            }

            // New: Sensor readings
            client.println("<hr>");
            client.println("<h2>Sensor Readings</h2>");

            // Temperature & Humidity
            client.print("<p>Temperature: ");
            client.print(dataset.temperature / 10.0f);
            client.println(" °C</p>");

            client.print("<p>Humidity: ");
            client.print(dataset.humidity / 10.0f);
            client.println(" % RH</p>");

            // CCS811
            client.print("<p>eCO₂: ");
            client.print(dataset.eCO2);
            client.println(" ppm</p>");

            client.print("<p>eTVOC: ");
            client.print(dataset.eTVOC);
            client.println(" ppb</p>");

            // MQ sensors
            for (uint8_t i = 0; i < SensorConfig::NUM_MQ; i++)
            {
              client.print("<p>");
              client.print(MQ_MODELS[i]);
              client.print(" raw: ");
              client.print(dataset.mq[i], 2);
              client.println("</p>");
            }

            client.println("<hr>");

            client.println("</body></html>");

            // The HTTP response ends with another blank line
            client.println();
            // Break out of the while loop
            break;
          }
          else
          { // if you got a newline, then clear currentLine
            currentLine = "";
          }
        }
        else if (c != '\r')
        {                   // if you got anything else but a carriage return character,
          currentLine += c; // add it to the end of the currentLine
        }
      }
    }
    // Clear the header variable
    header = "";
    // Close the connection
    client.stop();
    // Serial.println("Client disconnected.");
    // Serial.println("");
  }

  unsigned long now = millis();
  bool dataUpdated = false;

  if (now - lastDHT >= SensorConfig::DHT_INTERVAL)
  {
    readAndReportDHT();
    lastDHT = now;
    dataUpdated = true;
  }

  if (now - lastCCS >= SensorConfig::CCS_INTERVAL)
  {
    readAndReportCCS();
    lastCCS = now;
    dataUpdated = true;
  }

  if (now - lastMQ >= SensorConfig::MQ_INTERVAL)
  {
    for (size_t k = 0; k < SensorConfig::NUM_MQ; k++)
    {
      float raw = mqSensors[k].read();
      // Serial.print("[ ");
      // Serial.print(now);
      // Serial.print(" ]");
      // Serial.printf("%s raw ADC: %.2f ", MQ_MODELS[k], raw);
      // Serial.print("raw: ");
      // Serial.println(analogRead(SensorConfig::MQ_PINS[k]));

      // Serial.println(MQ_MODELS[k]);
      mode = mqModels[k]->model;
      dataset.mq[k] = raw;
      correction = mqModels[k]->useCorrection ? calculateCorrection(dataset.temperature, dataset.temperature, MQ_MODELS[k]) : 1.0;

      Air = dataset.mq[k] > 0 && mode != "MQ307A" ? airConcentration(mode, dataset.mq[k]) * correction : 0;

      // Serial.print("Air: ");
      // Serial.print(Air);
      // Serial.print(" ppm");
      // Serial.println();
      // Serial.print("Correction Coefficient: "); // This value indicates the accuracy of the sensor due to environmental conditions.
      // Serial.print(correction, 4);              // writes decimal part and the first four digits of the decimal part
      // Serial.println();

      for (byte i = 0; i < mqModels[k]->gasCount; i++)
      {
        const GasModel &gasType = mqModels[k]->gasList[i];

        float RsRocalValue = mqSensors[k].calculateCalValue1(gasType.a, gasType.b, mqModels[k]->calibrateAir, gasType.minPpm, gasType.maxPpm);
        ppm = mqSensors[k].calculateRsRoPPM(dataset.mq[k], correction, gasType.a, gasType.b, RsRocalValue, mqModels[k]->air, mqModels[k]->rlcal, gasType.maxPpm);

        // Serial.print(gasType.gasName);
        // Serial.print(": ");
        // Serial.print(ppm);
        // Serial.println(" ppm");
      }
    }

    lastMQ = now;
  }

  if (dataUpdated)
  {
    updateDisplay();

    Serial.printf("%lu,%.1f,%.1f,%u,%u,%.2f,%.2f,%.2f,%.2f\n",
                  now,
                  dataset.temperature / 10.0f,
                  dataset.humidity / 10.0f,
                  dataset.eCO2,
                  dataset.eTVOC,
                  dataset.mq[0],
                  dataset.mq[1],
                  dataset.mq[2],
                  dataset.mq[3]);
  }
}

void readAndReportCCS()
{
  uint16_t eco2, etvoc, errstat, raw;
  ccs811.read(&eco2, &etvoc, &errstat, &raw);

  if (errstat == CCS811_ERRSTAT_OK)
  {
    // Serial.printf("CCS → eCO₂=%uppm  eTVOC=%uppb\n", eco2, etvoc);
    dataset.eCO2 = eco2;
    dataset.eTVOC = etvoc;
  }
  else
  {
    // Serial.print("CCS811 error bits: 0x");
    // Serial.println(errstat & 0xFF, HEX);
    if (errstat & CCS811_ERRSTAT_WRITE_REG_INVALID)
      // Serial.println(" ▶ WRITE_REG_INVALID");
      if (errstat & CCS811_ERRSTAT_READ_REG_INVALID)
        // Serial.println(" ▶ READ_REG_INVALID");
        if (errstat & CCS811_ERRSTAT_MEASMODE_INVALID)
          // Serial.println(" ▶ MEASMODE_INVALID");
          if (errstat & CCS811_ERRSTAT_MAX_RESISTANCE)
            // Serial.println(" ▶ MAX_RESISTANCE");
            if (errstat & CCS811_ERRSTAT_HEATER_FAULT)
              // Serial.println(" ▶ HEATER_FAULT");
              if (errstat & CCS811_ERRSTAT_HEATER_SUPPLY)
              {
              }
  }
}

void readAndReportDHT()
{
  float humi = dht.readHumidity();
  float temp = dht.readTemperature();

  if (isnan(humi) || isnan(temp))
  {
    // Serial.println("DHT read failed!");
    return;
  }

  dataset.temperature = int16_t(temp * 10);
  dataset.humidity = int16_t(humi * 10);

  ccs811.set_envdata(temp, humi);
  // Serial.printf("Humidity: %.1f%%  Temp: %.1f°C\n", humi, temp);
}

void updateDisplay()
{
  display.clearDisplay();

  display.setCursor(0, 0);
  display.printf("T:%.1fC H:%.1f%%\n", dataset.temperature / 10.0f, dataset.humidity / 10.0f);
  display.printf("CO2: %u ppm TVOC: %u ppb\n", dataset.eCO2, dataset.eTVOC);

  display.display();
}