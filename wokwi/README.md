# Projet 1 : firmware ESP32 dans Wokwi

## 1. Créer le projet dans Wokwi

1. Allez sur https://wokwi.com, bouton **New Project**, choisissez **ESP32**, puis le modèle **Arduino**.
2. Dans l'éditeur, remplacez le contenu de trois fichiers par ceux de ce dossier :
   - `sketch.ino` (onglet du code)
   - `diagram.json` (onglet du schéma)
   - `libraries.txt` (onglet des bibliothèques ; s'il n'existe pas, créez-le avec le bouton « + » des fichiers)
3. **Changez le sujet MQTT** dans `sketch.ino` : la ligne `SUJET_MQTT` contient `supcom-iot-CHANGEZ-MOI`.
   Mettez votre nom et des chiffres (par exemple `supcom-iot-hassene2026`). Le broker est public : si deux personnes ont le même sujet, leurs messages se mélangent.

Si le schéma ne se charge pas à l'identique, câblez à la main (nom de broche ESP32 → composant) :

| ESP32 | Composant |
|---|---|
| GPIO 25 | VCC du DHT22 **et** VCC du capteur de lumière (alimentation coupée pendant le sommeil) |
| GPIO 15 | SDA du DHT22 |
| GPIO 33 | AO du capteur de lumière |
| GPIO 34 | SIG du potentiomètre (il simule la sortie du diviseur de la batterie) |
| 3V3 | VCC du potentiomètre |
| GND | GND de chacun des trois composants |

## 2. Lancer la simulation

Cliquez sur le bouton vert **Play**. Dans le moniteur série, vous devez voir, toutes les 10 secondes environ :

```
=== Cycle 1 (tampon 0/5) ===
Mesure : 24.0 C, 40.0 %, lux=..., vbat=...
Eveille pendant ... ms. Deep sleep 10 s.
```

Au 5e cycle, le lot est envoyé :
```
Envoi du lot...
MQTT : envoye (5 mesures, ... octets) -> supcom-iot-.../station1/data
```

Pour faire varier les valeurs : cliquez sur le DHT22 (température, humidité), sur le capteur de lumière (lux) et tournez le potentiomètre.
Pour une batterie vers 4,0 V, mettez le potentiomètre à environ 60 % (la tension lue est multipliée par 2).

## 3. Voir les messages

**Option rapide (sans rien installer)** : ouvrez https://www.hivemq.com/demos/websocket-client/, cliquez **Connect**, puis **Add New Topic Subscription** avec votre sujet exact. Les lots apparaissent à chaque envoi.

**Option complète (jusque dans Grafana)** : avec la pile Docker du dossier précédent lancée (`docker compose up -d`), lancez le pont dans un terminal (avec le `venv` activé) :

```
python pont_wokwi.py --sujet supcom-iot-hassene2026/station1/data
```

Remplacez le sujet par le vôtre. Le pont recopie chaque lot vers votre Mosquitto local, et la station `wokwi1` apparaît dans Grafana (les courbes de la station `station1` sont celles du simulateur Python).

## 4. Réglages utiles (en haut de `sketch.ino`)

| Constante | Rôle |
|---|---|
| `SOMMEIL_S` | secondes de deep sleep entre deux mesures |
| `TAILLE_LOT` | mesures par envoi. Mettez 1 pour l'envoi à chaque mesure (comparaison demandée par le sujet) |
| `SIMULATION` | 1 = Wokwi, 0 = vraie carte (DHT11, votre Wi-Fi, IP de votre ordinateur) |

## 5. Passage à la vraie carte

1. Mettez `SIMULATION` à 0 et renseignez `WIFI_SSID`, `WIFI_PASS` et `MQTT_HOTE` (IP de l'ordinateur avec Docker).
2. Le sujet devient `station/station1/data` : plus besoin du pont, l'ESP32 publie directement sur votre Mosquitto.
3. Ouvrez le port TCP 1883 dans le pare-feu de l'ordinateur.
4. Le potentiomètre est remplacé par le vrai diviseur (2 résistances égales entre le + de la batterie et la masse, point milieu sur GPIO 34).

## Ce que la simulation ne peut pas montrer

Le courant réel, l'énergie par cycle et l'autonomie : ces mesures se feront avec la carte et le multimètre.
Le temps éveillé affiché à chaque cycle (« Eveille pendant ... ms ») est déjà une première indication, mais dans Wokwi il n'est pas représentatif d'une vraie carte.


voici le lien du projet: https://wokwi.com/projects/484190185328528385
