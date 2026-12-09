# Contrôleur MQTT & Télémétrie pour Poêle à Granulés (Carte Micronova N100)

Firmware ESP8266 (NodeMCU v2/v3) permettant de superviser et piloter un poêle à granulés équipé d'une carte électronique **Micronova N100** via **MQTT** sous **Home Assistant**, avec mesure du niveau de granulés par capteur laser **VL53L0X** et mises à jour **OTA**.

---

## Fonctionnalités

- **Communication série bidirectionnelle (1200 bauds, 8N2)** avec la carte Micronova N100 via interface optocouplée (`PC817B`).
- **Lecture de la télémétrie en temps réel (toutes les 60 s)** :
  - État détaillé du poêle (`Off`, `Starting`, `Pellet loading`, `Ignition`, `Working`, `Brazier cleaning`, `Final cleaning`, `Standby`, `Pellet missing`, `Ignition failure`, `Alarm`) et état binaire `ON/OFF`.
  - Température ambiante (`°C`) et température des fumées (`°C`).
  - Vitesse de l'extracteur de fumées (`tr/min`).
  - Temps de cycle et temps d'activation de la vis sans fin (`cyclePellet`, `pellet`).
  - Calcul en direct de la **consommation instantanée de granulés (`g/min`)** et de la **puissance thermique (`W`)**.
  - Niveaux de puissance de flamme (`1` à `5`) et de ventilation (`1` à `5`).
- **Pilotage à distance via MQTT** :
  - Allumage / extinction via émulation du contact thermostat sec (`THERMPIN`) isolé par optocoupleur.
  - Réglage de la puissance de flamme et de la vitesse de ventilation en mémoire ROM.
  - Contrôle de la LED embarquée (éteinte, fixe, clignotement lent, flash rapide) et impulsion de redémarrage matériel (`RESETPIN`).
- **Mesure du niveau de granulés** par capteur Time-of-Flight **VL53L0X** (`mm`) et bouton physique de signalement de sac vide (`OneButtonTiny`).
- **Intégration Home Assistant clé en main** (package YAML complet avec appareil unifié et automatisation compatible *Versatile Thermostat* en mode `over_valve`).
- **Mises à jour sans fil (ArduinoOTA)**.

---

## Matériel et Schéma Électronique

### Liste des composants (BOM)

| Référence | Composant | Rôle |
| :--- | :--- | :--- |
| `NODE2` | **NodeMCU ESP8266** (v2 / v3) | Microcontrôleur principal Wi-Fi |
| `U1, U2, U3, U4` | **4× Optocoupleurs PC817B** | Isolation galvanique bus série (RX/TX), activation RX et contact thermostat |
| `R1` | Résistance **330 Ω** | Tirage/limitation ligne `+5V` sur `U1` |
| `R2, R3, R4` | **3× Résistances 150 Ω** | Limitation de courant LED des optocoupleurs `U1`, `U3`, `U4` |
| `R5, R6` | **2× Résistances 4,7 kΩ** | Pull-up bus I2C (`SDA`, `SCL`) vers `+3.3V` pour le capteur VL53L0X |
| `VL53L0X` | Capteur laser ToF **VL53L0X** | Mesure de distance jusqu'aux granulés dans la trémie |
| `BOUTON` | Bouton poussoir momentané | Déclenchement manuel de l'alerte *"Sac vide"* |

### Brochage ESP8266 (Pinout)

| Broche NodeMCU | GPIO | Constante code | Connexion |
| :--- | :--- | :--- | :--- |
| **D0** | GPIO16 | `RESETPIN` | Impulsion reset matériel (`LOW` 200 ms) |
| **D1** | GPIO5 | `PIN_SCL` | Horloge I2C (`SCL`) — Capteur VL53L0X (pull-up 4,7 kΩ) |
| **D2** | GPIO4 | `PIN_SDA` | Données I2C (`SDA`) — Capteur VL53L0X (pull-up 4,7 kΩ) |
| **D3** | GPIO0 | `BOUTON` | Bouton poussoir (actif à l'état bas avec pull-up interne) |
| **D5** | GPIO14 | `RX_PIN` | Réception série (`DATA` poêle via optocoupleur `U2`) |
| **D6** | GPIO12 | `TX_PIN` | Émission série (`DATA` poêle via optocoupleur `U3`) |
| **D7** | GPIO13 | `THERMPIN` | Commande relais/optocoupleur thermostat (`U4` → `THERM`) |
| **D8** | GPIO15 | `ENABLE_RX` | Activation de l'écoute série (`U1` → `DATA` / `+5V`) |

### Connecteurs PCB

* **`CARTE_POELE` (Header 1×4)** :
  1. `+5V` : Alimentation 5 V issue de la carte Micronova (alimente également `Vin` du NodeMCU)
  2. `DATA` : Bus série demi-duplex 1200 bauds de la carte Micronova N100
  3. `GND` : Masse commune
  4. `THERM` : Entrée contact thermostat sec de la carte poêle (pilotée par `U4`)

* **`VL53L0X` (Header 1×4)** :
  1. `SDA` (`D2`)
  2. `SCL` (`D1`)
  3. `GND`
  4. `+3.3V`

---

## Protocole Série Micronova N100

La liaison s'effectue en **1200 bauds, 8 bits de données, sans parité, 2 bits d'arrêt (`8N2`)** sur un fil unique `DATA` (half-duplex) :
* **Lecture** : envoi de 2 octets `[Zone_Mémoire, Adresse]`, activation de `ENABLE_RX` pendant 80 ms, réception de 2 octets `[Checksum, Valeur]` avec `Checksum = (Zone_Mémoire + Adresse + Valeur) & 0xFF`.
* **Écriture** : envoi de 4 octets `[Zone_Mémoire, Adresse, Valeur, Checksum]`.

### Registres utilisés

| Paramètre | Zone mémoire | Adresse | Formule / Valeur |
| :--- | :--- | :--- | :--- |
| État du poêle | RAM (`0x00`) | `0x21` | `0` à `10` |
| Température ambiante | RAM (`0x00`) | `0x01` | `Valeur / 2` (°C) |
| Température des fumées | RAM (`0x00`) | `0x65` | `Valeur` (°C) |
| Vitesse extracteur fumées | RAM (`0x00`) | `0x37` | `Valeur × 10 + 250` (tr/min, `0` si `≤ 250`) |
| Durée cycle vis sans fin | RAM (`0x00`) | `0x0C` | `Valeur / 10` (s) |
| Temps marche vis sans fin | RAM (`0x00`) | `0x0D` | `Valeur / 10` (s) |
| Puissance ventilation | ROM (`0x20` / `0xA0`) | `0x7E` | `1` à `5` |
| Puissance flamme | ROM (`0x20` / `0xA0`) | `0x7F` | `1` à `5` |

---

## Installation et Compilation (PlatformIO)

### 1. Prérequis

Le projet est configuré pour **PlatformIO** (carte `nodemcuv2`) avec les bibliothèques suivantes :
* `knolleary/PubSubClient@^2.8`
* `pololu/VL53L0X@^1.3.1`
* `mathertel/OneButton@^2.5.0`
* `EspSoftwareSerial` (incluse dans le core ESP8266 Arduino)

### 2. Fichier de configuration `include/config.h`

Créez un fichier `config.h` dans le dossier `include/` (ou `src/`) avant de compiler :

```cpp
#pragma once

// Wi-Fi
const char* ssid = "VOTRE_SSID_WIFI";
const char* password = "VOTRE_MOT_DE_PASSE_WIFI";

// Broker MQTT
const char* mqtt_server = "192.168.0.X";
const uint16_t mqtt_port = 1883;
const char* mqtt_user = "votre_utilisateur_mqtt";
const char* mqtt_password = "votre_mot_de_passe_mqtt";
```

### 3. Calibration de la consommation de granulés

Pour que les estimations de consommation (`Poele/conso`) et de puissance thermique (`Poele/puissanceChauffe`) soient exactes, il est indispensable de **mesurer le débit réel de la vis sans fin de votre poêle sur 1 minute (en grammes)** (en forçant l'alimentation de la vis à froid et en pesant les granulés tombés pendant 60 s).

Renseignez ensuite la valeur mesurée dans le code source :

```cpp
const uint8_t grPelletMin = 50; // Débit de la vis sans fin mesuré sur 1 min (en g/min)
```

*Formules appliquées dans le firmware :*
* $\text{Consommation (g/min)} = \frac{\text{pellet}}{\text{cyclePellet}} \times \text{grPelletMin}$
* $\text{Puissance (W)} = \text{Consommation (g/min)} \times 60 \times 5$ *(sur la base d'un pouvoir calorifique moyen de 5 Wh/g, soit 5 kWh/kg)*

### 4. Téléversement (USB et OTA)

* **Premier flash via USB** :
  ```bash
  pio run -e nodemcuv2 -t upload
  ```
* **Mises à jour suivantes en Wi-Fi (OTA)** — adaptez `upload_port` dans `platformio.ini` avec l'IP de l'ESP8266 :
  ```bash
  pio run -e nodemcuv2OTA -t upload
  ```

---

## Topics MQTT

### Télémétrie (Publication ESP8266 → Broker)

| Topic | Unité / Valeurs | Description |
| :--- | :--- | :--- |
| `Poele/pong` | `"Connected"` | Heartbeat publié toutes les 60 s |
| `Poele/state` | Texte (`Off`, `Working`, etc.) | État détaillé du cycle du poêle |
| `Poele/onoff` | `"ON"` / `"OFF"` | État réel de fonctionnement du poêle |
| `Poele/thermostat` | `"ON"` / `"OFF"` | État du contact thermostat sec (`THERMPIN`) |
| `Poele/ambtemp` | `°C` | Température ambiante lue par la sonde du poêle |
| `Poele/fumetemp` | `°C` | Température des fumées |
| `Poele/fumesRPM` | `tr/min` | Vitesse de l'extracteur de fumées |
| `Poele/flamepower` | `1` à `5` | Niveau de puissance de flamme actif |
| `Poele/ventPower` | `1` à `5` | Niveau de ventilation actif |
| `Poele/cyclePellet` | `s` | Durée totale du cycle de vis sans fin |
| `Poele/pellet` | `s` | Durée d'alimentation en granulés par cycle |
| `Poele/conso` | `g/min` | Consommation instantanée de granulés |
| `Poele/puissanceChauffe` | `W` | Puissance thermique estimée |
| `Poele/distance` | `mm` | Distance mesurée par le capteur VL53L0X (`0` à `800 mm`) |
| `Poele/sacvide` | `"Sac vide"` | Publié lors d'un appui court sur le bouton physique |

### Commandes (Broker → ESP8266)

| Topic | Payload attendu | Action |
| :--- | :--- | :--- |
| `Poele/set/onoff` | `"ON"` / `"OFF"` | Active ou désactive le contact thermostat (`THERMPIN`) |
| `Poele/set/puissance` | `"1"` à `"5"` | Écrit la puissance de flamme en ROM (`0x7F`) |
| `Poele/set/ventilation` | `"1"` à `"5"` | Écrit la vitesse de ventilation en ROM (`0x7E`) |
| `Poele/set/led` | `"0"`, `"1"`, `"2"` | `0` = éteinte, `1` = allumée fixe, `2` = clignotement lent |
| `Poele/set/blink_rapide` | Tout payload (ex: `"1"`) | Déclenche 5 clignotements rapides de la LED |
| `Poele/set/reset` | Tout payload (ex: `"1"`) | Envoie une impulsion `LOW` (200 ms) sur `RESETPIN` |

---

## Intégration Home Assistant

Un package complet est prêt à être placé dans `/config/packages/poele.yaml` (assurez-vous que les packages sont activés dans votre `configuration.yaml` via `packages: !include_dir_named packages`) :

* Crée l'appareil unifié **"Poêle"** regroupant l'ensemble des capteurs, interrupteurs, curseurs et boutons.
* Inclut l'entité `input_number.poele_demande` (`0` à `100 %`) et l'automatisation `poele_appliquer_demande` permettant de piloter le poêle en modulation continue via **Versatile Thermostat** (type `over_valve`) :
  * `< 36 %` → Puissance 1
  * `36 % à 60 %` → Puissance 2
  * `61 % à 85 %` → Puissance 3
  * `≥ 86 %` → Puissance 4 *(le niveau 5 est volontairement bridé)*

---

## Dépannage

* **L'ESP8266 passe en Deep Sleep au démarrage (`Wifi HS Deep Sleep` / `MQTT HS Deep Sleep`)** : si la connexion Wi-Fi ou MQTT échoue pendant plus de 15 s, l'ESP passe en sommeil profond pendant 60 s (`delayDeepSleep`) avant de redémarrer automatiquement.
* **Aucune donnée lue depuis le poêle** : vérifiez le sens des optocoupleurs `U1`, `U2`, `U3` sur le connecteur `CARTE_POELE` et assurez-vous que la liaison série est bien configurée en `1200 8N2`.
* **Erreur capteur VL53L0X au démarrage** : vérifiez la présence des résistances de pull-up `R5` et `R6` (4,7 kΩ) sur `D1`/`D2` ainsi que l'alimentation `+3.3V`.