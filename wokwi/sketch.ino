/*
  Projet 1 - Station météo autonome sur batterie (ESP32)

  Cycle de fonctionnement :
    1. réveil (deep sleep terminé)
    2. alimentation des capteurs par une GPIO, mesure température / humidité / lumière / batterie
    3. coupure de l'alimentation des capteurs
    4. la mesure est rangée dans la mémoire RTC (elle survit au deep sleep)
    5. tous les TAILLE_LOT cycles seulement : connexion Wi-Fi + envoi MQTT du lot complet
    6. retour en deep sleep pour SOMMEIL_S secondes

  Format du message MQTT (identique à celui du simulateur Python) :
    [{"ts":1766300000,"temp":24.5,"hum":55.0,"lux":420,"vbat":3.91}, ...]

  Réglage SIMULATION :
    1 = Wokwi (DHT22 simulé, réseau Wokwi-GUEST, broker public HiveMQ)
    0 = vraie carte (DHT11, votre Wi-Fi, broker Mosquitto de votre ordinateur)
*/

#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>
#include <time.h>
#include <sys/time.h>
#include <driver/gpio.h>
#include <esp_sleep.h>

// ============================== RÉGLAGES ==============================
#define SIMULATION 1

#if SIMULATION
  #define DHTTYPE DHT22                       // Wokwi ne simule que le DHT22
  const char*    WIFI_SSID  = "Wokwi-GUEST";
  const char*    WIFI_PASS  = "";
  const int      WIFI_CANAL = 6;              // canal du réseau virtuel de Wokwi
  const char*    MQTT_HOTE  = "broker.hivemq.com";
  // IMPORTANT : le broker est public, choisissez un nom unique (ex : votre nom + chiffres)
  const char*    SUJET_MQTT = "supcom-iot-CHANGEZ-MOI/station1/data";
  const uint32_t SOMMEIL_S  = 10;             // durée du deep sleep (court pour tester vite)
  const int      TAILLE_LOT = 5;              // mesures par envoi
  const uint32_t DELAI_CAPTEURS_MS = 2000;    // temps de démarrage des capteurs
#else
  #define DHTTYPE DHT11
  const char*    WIFI_SSID  = "VOTRE_WIFI";
  const char*    WIFI_PASS  = "VOTRE_MOT_DE_PASSE";
  const int      WIFI_CANAL = 0;              // 0 = automatique
  const char*    MQTT_HOTE  = "192.168.1.50"; // adresse IP de l'ordinateur qui fait tourner Docker
  const char*    SUJET_MQTT = "station/station1/data";
  const uint32_t SOMMEIL_S  = 300;            // 5 minutes
  const int      TAILLE_LOT = 6;              // un envoi toutes les 30 minutes
  const uint32_t DELAI_CAPTEURS_MS = 1000;
#endif

const uint16_t MQTT_PORT = 1883;

// Broches (toutes sur ADC1 pour la lecture analogique : l'ADC2 est inutilisable quand le Wi-Fi est actif)
const int PIN_ALIM_CAPTEURS = 25;   // alimente le DHT et la LDR : coupée pendant le sommeil
const int PIN_DHT           = 15;
const int PIN_LDR           = 33;
const int PIN_VBAT          = 34;   // sortie du diviseur de tension de la batterie
const float DIVISEUR        = 2.0;  // 2 résistances égales : tension batterie = 2 x tension lue

const int NTP_TOUS_LES_N_ENVOIS = 10;  // resynchronisation de l'heure
// =====================================================================

// --- Mémoire RTC : conservée pendant le deep sleep, perdue à la mise sous tension ---
struct Mesure {
  uint32_t ts;      // heure Unix (0 = inconnue au moment de la mesure)
  float    temp;
  float    hum;
  uint16_t lux;     // valeur brute de l'ADC (0-4095)
  float    vbat;
};

const int MAX_TAMPON = 24;
RTC_DATA_ATTR Mesure   tampon[MAX_TAMPON];
RTC_DATA_ATTR int      nbTampon     = 0;
RTC_DATA_ATTR uint32_t numCycle     = 0;
RTC_DATA_ATTR uint32_t nbEnvois     = 0;
RTC_DATA_ATTR bool     heureSynchro = false;
RTC_DATA_ATTR uint32_t epochRef     = 0;   // dernière heure connue, pour restaurer l'horloge au réveil

const uint32_t EPOCH_MIN = 1700000000UL;   // en dessous : l'heure n'est pas réglée

DHT dht(PIN_DHT, DHTTYPE);
static char json[2048];

// ---------------------------------------------------------------------
// Heure
// ---------------------------------------------------------------------
bool heureValide() {
  return time(nullptr) > (time_t)EPOCH_MIN;
}

// Si l'horloge système a été perdue pendant le sommeil, on la reconstruit
// à partir de la dernière heure connue + la durée du sommeil.
void restaurerHeure() {
  if (heureValide() || epochRef == 0) return;
  struct timeval tv = { (time_t)(epochRef + SOMMEIL_S), 0 };
  settimeofday(&tv, nullptr);
}

bool synchroniserHeure() {
  struct timeval zero = { 0, 0 };
  settimeofday(&zero, nullptr);              // force une vraie synchronisation
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  uint32_t t0 = millis();
  while (!heureValide()) {
    if (millis() - t0 > 8000) return false;
    delay(100);
  }
  return true;
}

// ---------------------------------------------------------------------
// Capteurs
// ---------------------------------------------------------------------
bool lireDHT(float &t, float &h) {
  for (int essai = 0; essai < 3; essai++) {
    h = dht.readHumidity();
    t = dht.readTemperature();
    if (!isnan(h) && !isnan(t)) return true;
    delay(2100);                             // le DHT demande 1 à 2 s entre deux lectures
  }
  return false;
}

uint16_t lireLumiere() {
  analogSetPinAttenuation(PIN_LDR, ADC_11db);
  return (uint16_t)analogRead(PIN_LDR);
}

// Tension de la batterie : moyenne de 16 lectures, puis multiplication par le rapport du diviseur.
// Sur une vraie carte l'ADC de l'ESP32 n'est pas parfaitement linéaire : on calibrera avec le multimètre.
float lireBatterie() {
  analogSetPinAttenuation(PIN_VBAT, ADC_11db);
  uint32_t somme = 0;
  for (int i = 0; i < 16; i++) {
    somme += analogRead(PIN_VBAT);
    delayMicroseconds(200);
  }
  float brut = somme / 16.0;
  return (brut * 3.3 / 4095.0) * DIVISEUR;
}

// ---------------------------------------------------------------------
// Réseau
// ---------------------------------------------------------------------
bool connecterWifi(uint32_t delaiMs = 10000) {
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.begin(WIFI_SSID, WIFI_PASS, WIFI_CANAL);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - t0 > delaiMs) return false;
    delay(50);
  }
  return true;
}

void couperWifi() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

int construireJson(time_t maintenant, bool heureOk) {
  int n = 0;
  n += snprintf(json + n, sizeof(json) - n, "[");
  for (int i = 0; i < nbTampon; i++) {
    Mesure &m = tampon[i];
    uint32_t ts = m.ts;
    // Mesure faite avant que l'heure soit connue : on l'estime à partir de l'heure actuelle
    if (ts == 0 && heureOk) {
      ts = (uint32_t)maintenant - (uint32_t)(nbTampon - 1 - i) * (SOMMEIL_S + 2);
    }
    n += snprintf(json + n, sizeof(json) - n, "%s{", i ? "," : "");
    if (ts) n += snprintf(json + n, sizeof(json) - n, "\"ts\":%lu,", (unsigned long)ts);
    n += snprintf(json + n, sizeof(json) - n,
                  "\"temp\":%.1f,\"hum\":%.1f,\"lux\":%u,\"vbat\":%.3f}",
                  m.temp, m.hum, (unsigned)m.lux, m.vbat);
  }
  n += snprintf(json + n, sizeof(json) - n, "]");
  return n;
}

bool envoyerLot() {
  Serial.println("Envoi du lot...");
  if (!connecterWifi()) {
    Serial.println("Wi-Fi : echec, on garde les mesures pour la prochaine fois");
    couperWifi();
    return false;
  }

  if (!heureSynchro || (nbEnvois % NTP_TOUS_LES_N_ENVOIS) == 0) {
    if (synchroniserHeure()) heureSynchro = true;
    else Serial.println("NTP : echec (les mesures seront horodatees a la reception)");
  }

  time_t maintenant = time(nullptr);
  bool heureOk = maintenant > (time_t)EPOCH_MIN;
  int n = construireJson(maintenant, heureOk);

  WiFiClient reseau;
  PubSubClient mqtt(reseau);
  mqtt.setServer(MQTT_HOTE, MQTT_PORT);
  mqtt.setBufferSize(2300);                  // 256 octets par défaut : trop petit pour un lot

  // Identifiant aléatoire : sur un broker public, deux clients de même nom se chassent mutuellement
  char idClient[32];
  snprintf(idClient, sizeof(idClient), "esp32-meteo-%06lx", (unsigned long)(esp_random() & 0xFFFFFF));

  if (!mqtt.connect(idClient)) {
    Serial.printf("MQTT : connexion impossible (code %d)\n", mqtt.state());
    couperWifi();
    return false;
  }

  bool ok = mqtt.publish(SUJET_MQTT, json);
  mqtt.loop();
  delay(50);                                 // laisse partir le paquet avant de couper
  mqtt.disconnect();
  couperWifi();

  Serial.printf("MQTT : %s (%d mesures, %d octets) -> %s\n",
                ok ? "envoye" : "ECHEC", nbTampon, n, SUJET_MQTT);
  if (ok) nbEnvois++;
  return ok;
}

// ---------------------------------------------------------------------
// Sommeil
// ---------------------------------------------------------------------
void dormir(uint32_t debut) {
  time_t maintenant = time(nullptr);
  if (maintenant > (time_t)EPOCH_MIN) epochRef = (uint32_t)maintenant;

  Serial.printf("Eveille pendant %lu ms. Deep sleep %lu s.\n",
                (unsigned long)(millis() - debut), (unsigned long)SOMMEIL_S);
  Serial.flush();

  // Garde la broche d'alimentation des capteurs à l'état bas pendant le sommeil
  gpio_hold_en((gpio_num_t)PIN_ALIM_CAPTEURS);
  gpio_deep_sleep_hold_en();

  esp_sleep_enable_timer_wakeup((uint64_t)SOMMEIL_S * 1000000ULL);
  esp_deep_sleep_start();
}

// ---------------------------------------------------------------------
// Programme principal : tout se passe dans setup(), loop() n'est jamais atteinte
// ---------------------------------------------------------------------
void setup() {
  uint32_t debut = millis();
  Serial.begin(115200);

  // Au réveil, on libère la broche gardée pendant le sommeil
  gpio_hold_dis((gpio_num_t)PIN_ALIM_CAPTEURS);
  gpio_deep_sleep_hold_dis();

  restaurerHeure();
  numCycle++;
  Serial.printf("\n=== Cycle %lu (tampon %d/%d) ===\n",
                (unsigned long)numCycle, nbTampon, TAILLE_LOT);

  // Alimente les capteurs et attend qu'ils démarrent
  pinMode(PIN_ALIM_CAPTEURS, OUTPUT);
  digitalWrite(PIN_ALIM_CAPTEURS, HIGH);
  dht.begin();
  delay(DELAI_CAPTEURS_MS);

  float t = NAN, h = NAN;
  bool dhtOk = lireDHT(t, h);
  uint16_t lux = lireLumiere();
  float vbat = lireBatterie();

  digitalWrite(PIN_ALIM_CAPTEURS, LOW);      // capteurs coupés : plus de courant de veille

  if (dhtOk) {
    if (nbTampon >= MAX_TAMPON) {            // tampon plein : on oublie la plus ancienne
      memmove(&tampon[0], &tampon[1], sizeof(Mesure) * (MAX_TAMPON - 1));
      nbTampon = MAX_TAMPON - 1;
    }
    tampon[nbTampon++] = { heureValide() ? (uint32_t)time(nullptr) : 0, t, h, lux, vbat };
    Serial.printf("Mesure : %.1f C, %.1f %%, lux=%u, vbat=%.3f V\n", t, h, (unsigned)lux, vbat);
  } else {
    Serial.println("DHT : lecture impossible, mesure ignoree");
  }

  if (nbTampon >= TAILLE_LOT) {
    if (envoyerLot()) nbTampon = 0;
  }

  dormir(debut);
}

void loop() {
  // jamais atteinte : l'ESP32 redémarre à chaque réveil
}
