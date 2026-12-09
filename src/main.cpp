#include <Arduino.h>

#include <SoftwareSerial.h>
SoftwareSerial StoveSerial;
#define SERIAL_MODE SWSERIAL_8N2 // 8 data bits, parity none, 2 stop bits
#define ENABLE_RX D8
#define RX_PIN D5
#define TX_PIN D6

//OTA
#include <ArduinoOTA.h>

// Wifi// MQTT
#include <ESP8266WiFi.h>
#include <PubSubClient.h>

#include "config.h"

const uint8_t delayPublish = 200;
WiFiClient espPoele;
PubSubClient client(espPoele);

// VL53L0X
#include <Wire.h>
#include <VL53L0X.h>

VL53L0X sensor;

#define PIN_SDA D1
#define PIN_SCL D2

uint16_t distance;

// GPIO
#define THERMPIN D7
#define BOUTON D3
#define RESETPIN D0

// GetState
const uint16_t delayRefresh = 60000;
uint32_t previousMillis;

// Blink LED
#define NbchangementEtat 10
#define blinkTime 150
#define blinkTimeSlow 500
#define LED_ACTIVE_LEVEL LOW
#define LED_IDLE_LEVEL HIGH
uint32_t lastChange = 0;
uint8_t changementEtat = 0;
uint8_t lastEtat = LED_IDLE_LEVEL;
uint8_t demandeBlinkLED = 0;

// Bouton
#include "OneButtonTiny.h"
OneButtonTiny button(BOUTON, true);

#define antiRebond 100
uint32_t lastappui = 0;
uint8_t lastEtatbouton = 1;
uint32_t lastCheck = 0;

// DeepSleep
uint8_t deepSleep = 0;
uint16_t delayDeepSleep = 60000;

// Topic
#define mqtt_topic "Poele"

#define pong_topic mqtt_topic "/pong"
#define state_topic mqtt_topic "/state"
#define onoff_topic mqtt_topic "/onoff"
#define ambtemp_topic mqtt_topic "/ambtemp"
#define fumetemp_topic mqtt_topic "/fumetemp"
#define flame_topic mqtt_topic "/flamepower"
#define fumesRPM_topic mqtt_topic "/fumesRPM"
#define ventPower_topic mqtt_topic "/ventPower"
#define cyclePellet_topic mqtt_topic "/cyclePellet"
#define pellet_topic mqtt_topic "/pellet"
#define distance_topic mqtt_topic "/distance"
#define conso_topic mqtt_topic "/conso"
#define puissance_topic mqtt_topic "/puissanceChauffe"
#define sacvide_topic mqtt_topic "/sacvide"
#define thermostat_topic mqtt_topic "/thermostat" // état du contact thermostat (consigne ON/OFF), publié aussitôt la commande reçue

// Topics de commande - un topic dédié par contrôle Home Assistant (toggle, slider, bouton...)
#define set_onoff_topic       mqtt_topic "/set/onoff"       // payload "ON" / "OFF"
#define set_puissance_topic   mqtt_topic "/set/puissance"   // payload "1".."5"
#define set_ventilation_topic mqtt_topic "/set/ventilation" // payload "1".."5"
#define set_led_topic         mqtt_topic "/set/led"         // payload "0"=off "1"=on "2"=blink lent
#define set_blinkfast_topic   mqtt_topic "/set/blink_rapide" // n'importe quel payload = déclenche
#define set_reset_topic       mqtt_topic "/set/reset"        // n'importe quel payload = déclenche
#define set_wildcard_topic    mqtt_topic "/set/#"

// 0 - OFF, 1 - Starting, 2 - Pellet loading, 3 - Ignition, 4 - Work, 5 - Brazier cleaning, 6 - Final cleaning, 7 - Standby, 8 - Pellet missing alarm, 9 - Ignition failure alarm, 10 - Alarms (to be investigated)

// Checksum: Code+Address+Value on hexadecimal calculator

// Adresses
#define ReadRAM 0x00
#define ReadROM 0x20
#define WriteRAM 0x80
#define WriteROM 0xA0
#define stoveStateAddr 0x21
#define fumesRPMAddr 0x37
#define cyclePelletAddr 0x0C
#define pelletAddr 0x0D
#define ambTempAddr 0x01
#define fumesTempAddr 0x65
#define ventPowerAddr 0x7E  // ROM
#define flamePowerAddr 0x7F // ROM

const uint8_t grPelletMin = 50; //  debit vis sans fin poele en gr/min

uint8_t stoveState, fumesTemp, ventPower, flamePower, locCheksum;
uint16_t fumesRPM;
float ambTemp, cyclePellet, pellet, consoPellet, puissanceChauffe;
char stoveRxData[2]; // When the heater is sending data, it sends two bytes: a checksum and the value

void setup_wifi() // Setup WiFiManager and connect to WiFi
{
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED)
  {
    delay(100);
    if (millis() > 15000)
    {
      Serial.println("Wifi HS Deep Sleep");
      ESP.deepSleepInstant(delayDeepSleep);
    }
  }
}

void reconnect()
{
  while (!client.connected())
  {
    if (client.connect("espPoele", mqtt_user, mqtt_password))
    {
      delay(100);
      if (millis() > 15000)
      {
        Serial.println("MQTT HS Deep Sleep");
        ESP.deepSleepInstant(delayDeepSleep);
      }
    }
  }
}

void setup_mqtt()
{
  client.setServer(mqtt_server, mqtt_port);
  reconnect();
}

void checkStoveReply()
{
  digitalWrite(ENABLE_RX, HIGH);
  delay(80);
  uint8_t rxCount = 0;
  stoveRxData[0] = 0x00;
  stoveRxData[1] = 0x00;
  while (StoveSerial.available()) // It has to be exactly 2 bytes, otherwise it's an error
  {
    stoveRxData[rxCount] = StoveSerial.read();
    rxCount++;
  }
  digitalWrite(ENABLE_RX, LOW);
  if (rxCount == 2)
  {
    uint8_t val = stoveRxData[1];
    uint8_t checksum = stoveRxData[0];
    uint8_t param = checksum - val - locCheksum;
    Serial.printf("Param=%01x value=%01x ", param, val);
    switch (param)
    {
    case stoveStateAddr:
      stoveState = val;
      switch (stoveState)
      {
      case 0:
        client.publish(state_topic, "Off", true);
        delay(delayPublish);
        client.publish(onoff_topic, "OFF", true);
        break;
      case 1:
        client.publish(state_topic, "Starting", true);
        delay(delayPublish);
        client.publish(onoff_topic, "ON", true);
        break;
      case 2:
        client.publish(state_topic, "Pellet loading", true);
        delay(delayPublish);
        client.publish(onoff_topic, "ON", true);
        break;
      case 3:
        client.publish(state_topic, "Ignition", true);
        delay(delayPublish);
        client.publish(onoff_topic, "ON", true);
        break;
      case 4:
        client.publish(state_topic, "Working", true);
        delay(delayPublish);
        client.publish(onoff_topic, "ON", true);
        break;
      case 5:
        client.publish(state_topic, "Brazier cleaning", true);
        break;
      case 6:
        client.publish(state_topic, "Final cleaning", true);
        delay(delayPublish);
        client.publish(onoff_topic, "OFF", true);
        break;
      case 7:
        client.publish(state_topic, "Standby", true);
        delay(delayPublish);
        client.publish(onoff_topic, "OFF", true);
        break;
      case 8:
        client.publish(state_topic, "Pellet missing", true);
        break;
      case 9:
        client.publish(state_topic, "Ignition failure", true);
        delay(delayPublish);
        client.publish(onoff_topic, "OFF", true);
        break;
      case 10:
        client.publish(state_topic, "Alarm", true);
        break;
      }
      Serial.printf("Stove %s\n", stoveState ? "ON" : "OFF");
      break;
    case ambTempAddr:
      ambTemp = (float)val / 2;
      client.publish(ambtemp_topic, String(ambTemp).c_str(), 0);
      Serial.print("T. amb. ");
      Serial.println(ambTemp);
      break;
    case fumesTempAddr:
      fumesTemp = val;
      client.publish(fumetemp_topic, String(fumesTemp).c_str(), 0);
      Serial.printf("T. fumes %d\n", fumesTemp);
      break;
    case flamePowerAddr:
      flamePower = val;
      client.publish(flame_topic, String(flamePower).c_str(), 0);
      Serial.printf("Fire %d\n", flamePower);
      break;
    case fumesRPMAddr:
      fumesRPM = val * 10 + 250;
      if (fumesRPM <= 250)
      {
        fumesRPM = 0;
      }
      client.publish(fumesRPM_topic, String(fumesRPM).c_str(), 0);
      Serial.printf("fumesRPM %d\n", fumesRPM);
      break;
    case ventPowerAddr:
      ventPower = val;
      client.publish(ventPower_topic, String(ventPower).c_str(), 0);
      Serial.printf("ventPower %d\n", ventPower);
      break;
    case cyclePelletAddr:
      cyclePellet = (float)val / 10;
      client.publish(cyclePellet_topic, String(cyclePellet).c_str(), 0);
      Serial.print("cyclePellet ");
      Serial.println(cyclePellet);
      break;
    case pelletAddr:
      pellet = (float)val / 10;
      client.publish(pellet_topic, String(pellet).c_str(), 0);
      Serial.print("pellet ");
      Serial.println(pellet);
      consoPellet = pellet / cyclePellet * grPelletMin; // Conso en gr/min
      client.publish(conso_topic, String(consoPellet).c_str(), 0);
      Serial.print("consoPellet ");
      Serial.println(consoPellet);
      puissanceChauffe = consoPellet * 60 * 5; // Puissance en W/h
      client.publish(puissance_topic, String(puissanceChauffe).c_str(), 0);
      Serial.print("puissanceChauffe ");
      Serial.println(puissanceChauffe);
      break;
    }
  }
}

void write(uint8_t loc, uint8_t param, uint8_t data)
{
  uint8_t checksum = loc + param + data;
  StoveSerial.write(loc);
  delay(1);
  StoveSerial.write(param);
  delay(1);
  StoveSerial.write(data);
  delay(1);
  StoveSerial.write(checksum);
  delay(200);
}

void getState(uint8_t loc, uint8_t param)
{
  locCheksum = loc;
  StoveSerial.write(loc);
  delay(1);
  StoveSerial.write(param);
  checkStoveReply();
  locCheksum = 0;
}

void getStates() // Calls all the get…() functions
{
  getState(ReadRAM, stoveStateAddr);
  getState(ReadRAM, fumesRPMAddr);
  getState(ReadRAM, cyclePelletAddr);
  getState(ReadRAM, pelletAddr);
  getState(ReadRAM, ambTempAddr);
  getState(ReadRAM, fumesTempAddr);
  getState(ReadROM, ventPowerAddr);
  getState(ReadROM, flamePowerAddr);
}

void applyLedState(uint8_t mode);

// Reception MQTT : un topic dédié par commande (compatible avec les entités MQTT natives de Home Assistant)
// Chaque slider/toggle/bouton HA publie directement sur son propre topic "Poele/set/xxx"
// -> plus besoin de reconstruire une chaîne combinée comme sous Jeedom.
void callback(char *topic, byte *payload, unsigned int length)
{
  char msg[16];
  uint8_t len = length < sizeof(msg) - 1 ? length : sizeof(msg) - 1;
  memcpy(msg, payload, len);
  msg[len] = '\0';

  Serial.printf("MQTT [%s] = %s\n", topic, msg);

  String t = String(topic);

  if (t == set_onoff_topic) // Toggle on/off
  {
    if (strcmp(msg, "ON") == 0)
    {
      digitalWrite(THERMPIN, HIGH);
      client.publish(thermostat_topic, "ON", true);
    }
    else if (strcmp(msg, "OFF") == 0)
    {
      digitalWrite(THERMPIN, LOW);
      client.publish(thermostat_topic, "OFF", true);
    }
  }
  else if (t == set_puissance_topic) // Slider puissance flamme (1-5)
  {
    uint8_t val = atoi(msg);
    if (val >= 1 && val <= 5 && val != flamePower)
    {
      write(WriteROM, flamePowerAddr, val);
      getState(ReadROM, flamePowerAddr);
    }
  }
  else if (t == set_ventilation_topic) // Slider ventilation (1-5)
  {
    uint8_t val = atoi(msg);
    if (val >= 1 && val <= 5 && val != ventPower)
    {
      write(WriteROM, ventPowerAddr, val);
      getState(ReadROM, ventPowerAddr);
    }
  }
  else if (t == set_led_topic) // Slider LED : 0=off, 1=on, 2=blink lent (continu)
  {
    uint8_t val = atoi(msg);
    if (val == 0)
    {
      applyLedState(0);
    }
    else if (val == 1)
    {
      applyLedState(2);
    }
    else if (val == 2)
    {
      applyLedState(3);
    }
  }
  else if (t == set_blinkfast_topic) // Bouton blink rapide (ponctuel, auto-retour)
  {
    applyLedState(1);
  }
  else if (t == set_reset_topic) // Bouton reset (impulsion, pas besoin de remettre à 0 depuis HA)
  {
    digitalWrite(RESETPIN, LOW);
    delay(200);
    digitalWrite(RESETPIN, HIGH);
  }
}

void applyLedState(uint8_t mode)
{
  demandeBlinkLED = mode;
  switch (mode)
  {
  case 0:
    changementEtat = 0;
    lastChange = millis();
    lastEtat = LED_IDLE_LEVEL;
    digitalWrite(LED_BUILTIN, LED_IDLE_LEVEL);
    break;

  case 1:
    changementEtat = 0;
    lastChange = millis();
    lastEtat = LED_IDLE_LEVEL;
    digitalWrite(LED_BUILTIN, LED_IDLE_LEVEL);
    break;

  case 2:
    changementEtat = 0;
    lastChange = millis();
    lastEtat = LED_ACTIVE_LEVEL;
    digitalWrite(LED_BUILTIN, LED_ACTIVE_LEVEL);
    break;

  case 3:
    changementEtat = 0;
    lastChange = millis();
    lastEtat = LED_IDLE_LEVEL;
    digitalWrite(LED_BUILTIN, LED_IDLE_LEVEL);
    break;

  default:
    break;
  }
}

void blinkLedSlow()
{
  if (millis() - lastChange >= blinkTimeSlow)
  {
    lastChange = millis();
    lastEtat = !lastEtat;
    digitalWrite(LED_BUILTIN, lastEtat);
  }
}

void blinkLED()
{
  if (changementEtat >= NbchangementEtat)
  {
    changementEtat = 0;
    lastChange = millis();
    demandeBlinkLED = 0;
    lastEtat = LED_IDLE_LEVEL;
    digitalWrite(LED_BUILTIN, LED_IDLE_LEVEL);
    return;
  }

  if (millis() - lastChange >= blinkTime)
  {
    lastChange = millis();
    changementEtat++;
    lastEtat = !lastEtat;
    digitalWrite(LED_BUILTIN, lastEtat);
  }
}

void updateLedStatus()
{
  switch (demandeBlinkLED)
  {
  case 0:
    digitalWrite(LED_BUILTIN, LED_IDLE_LEVEL);
    lastEtat = LED_IDLE_LEVEL;
    break;

  case 1:
    blinkLED();
    break;

  case 2:
    digitalWrite(LED_BUILTIN, LED_ACTIVE_LEVEL);
    lastEtat = LED_ACTIVE_LEVEL;
    break;

  case 3:
    blinkLedSlow();
    break;

  default:
    digitalWrite(LED_BUILTIN, LED_IDLE_LEVEL);
    lastEtat = LED_IDLE_LEVEL;
    break;
  }
}

void myClickFunction()
{
  client.publish(sacvide_topic, "Sac vide");
  applyLedState(1);
}

uint16_t checkDistance()
{
  distance = sensor.readRangeSingleMillimeters() - 20;
  if (distance < 10)
  {
    distance = 0;
  }
  else if (distance > 800)
  {
    // envoi erreur
    Serial.println("Error");
  }
  return distance;
}

void setup()
{
  pinMode(ENABLE_RX, OUTPUT);
  digitalWrite(ENABLE_RX, LOW); // The led of the optocoupler is off
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LED_IDLE_LEVEL);
  pinMode(RESETPIN, OUTPUT);
  digitalWrite(RESETPIN, HIGH);
  pinMode(THERMPIN, OUTPUT);
  digitalWrite(THERMPIN, LOW);
  button.attachClick(myClickFunction);

  Wire.begin(PIN_SDA, PIN_SCL);
  sensor.setTimeout(500);
  while (!sensor.init())
  {
    Wire.begin(PIN_SDA, PIN_SCL);
    sensor.setTimeout(500);
    if (millis() > 5000)
    {
      // envoi erreur et reboot
      Serial.println("Failed to detect and initialize sensor!");
    }
  }
  sensor.setMeasurementTimingBudget(200000);

  // Liaison série
  Serial.begin(115200);
  StoveSerial.begin(1200, SERIAL_MODE, RX_PIN, TX_PIN, false, 256);

  setup_wifi();

  setup_mqtt();
  client.setCallback(callback);
  client.publish(thermostat_topic, "OFF", true); // THERMPIN est à LOW au démarrage
  client.subscribe(set_wildcard_topic);

  // Configuration OTA
    ArduinoOTA.setHostname("ESP8266_OTA");

    ArduinoOTA.onStart([]() { 
#ifdef DEBUG
        Serial.println("🔄 Démarrage OTA...");
#endif
    });

    ArduinoOTA.onEnd([]() { 
#ifdef DEBUG
        Serial.println("\n✅ Mise à jour terminée !");
#endif
    });

    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
#ifdef DEBUG
        Serial.printf("📶 Progression : %u%%\r", (progress / (total / 100)));
#endif
    });

    ArduinoOTA.onError([](ota_error_t error) {
#ifdef DEBUG
        Serial.printf("❌ Erreur OTA [%u] : ", error);
        if (error == OTA_AUTH_ERROR) Serial.println("Erreur d'authentification");
        else if (error == OTA_BEGIN_ERROR) Serial.println("Erreur au démarrage");
        else if (error == OTA_CONNECT_ERROR) Serial.println("Erreur de connexion");
        else if (error == OTA_RECEIVE_ERROR) Serial.println("Erreur de réception");
        else if (error == OTA_END_ERROR) Serial.println("Erreur de finalisation");
#endif
    });

    ArduinoOTA.begin();

    // Force une première lecture/publication dès le 1er passage dans loop(),
    // au lieu d'attendre delayRefresh (60 s) après le démarrage ou le reset.
    previousMillis = millis() - delayRefresh;
}

void loop()
{
  while (WiFi.status() != WL_CONNECTED)
  {
    delay(100);
    if (millis() > 15000)
    {
      Serial.println("Wifi HS Deep Sleep");
      ESP.deepSleepInstant(delayDeepSleep);
    }
  }

  if (!client.connected())
  {
    reconnect();
    client.subscribe(set_wildcard_topic);
  }
  client.loop();

  uint32_t now = millis();
  if (now - previousMillis >= delayRefresh)
  {
    previousMillis = now;
    client.publish(pong_topic, "Connected");
    getStates();
    checkDistance();
    if (distance <= 800)
    {
      client.publish(distance_topic, String(distance).c_str(), 0);
      Serial.println(distance);
    }
  }

  button.tick();
  updateLedStatus();
  ArduinoOTA.handle(); // Gère les mises à jour OTA en arrière-plan
}