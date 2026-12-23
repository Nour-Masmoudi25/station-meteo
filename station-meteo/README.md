# Projet 1 : Station météo autonome sur batterie (phase simulation)

Pile serveur Docker (Mosquitto, InfluxDB, Telegraf, Grafana) et simulateur de station en Python.
Quand l'ESP32 arrivera, on remplacera seulement le simulateur : tout le reste ne change pas.

```
simulateur Python (ou ESP32)
        |  MQTT, topic station/<id>/data, lots JSON
        v
   Mosquitto (1883)  -->  Telegraf  -->  InfluxDB (8086)  -->  Grafana (3000)
```

## Démarrage

1. Lancer la pile (depuis ce dossier) :
   ```
   docker compose up -d
   docker compose ps
   ```
   Les 4 conteneurs doivent être « running ». Le premier lancement télécharge les images.

2. Lancer le simulateur dans un autre terminal :
   ```
   pip install paho-mqtt
   python simulateur/station_sim.py
   ```
   Il envoie un lot de 6 mesures toutes les 30 s (1 mesure / 5 s).
   Pour tester plus vite : `python simulateur/station_sim.py --intervalle 1 --lot 5`

3. Ouvrir Grafana : http://localhost:3000
   Identifiants : voir `.env` (`admin` / `admin12345`).
   Le tableau de bord « Station météo autonome » est déjà installé.
   Mettez la plage de temps sur « Last 15 minutes ».

## Vérifications si ça ne marche pas

| Problème | Vérification |
|---|---|
| Rien dans Grafana | `docker compose logs telegraf` : cherchez des erreurs de connexion ou de JSON |
| Le message arrive-t-il dans Mosquitto ? | `docker compose exec mosquitto mosquitto_sub -t "station/#" -v` |
| Les données sont-elles dans InfluxDB ? | http://localhost:8086 (admin / motdepasse-influx-123), onglet Data Explorer, bucket `meteo` |
| Le simulateur n'arrive pas à se connecter | port 1883 déjà utilisé, ou pare-feu qui le bloque |
| Grafana dit « datasource error » | `docker compose logs grafana`, vérifiez que le token dans `.env` n'a pas été modifié après le premier lancement |

Pour repartir de zéro (efface toutes les données) : `docker compose down -v`

## Format des messages (à respecter dans le firmware ESP32)

Topic : `station/<id>/data`. Contenu : un tableau JSON, une entrée par mesure.

```json
[{"ts": 1766300000, "temp": 24.5, "hum": 55.0, "lux": 420, "vbat": 3.91}]
```

- `ts` : horodatage Unix en secondes (le firmware devra se synchroniser en NTP au moment de l'envoi)
- `temp` en °C, `hum` en %, `lux` : valeur brute de l'ADC (0 à 4095), `vbat` en volts

## Pour le vrai ESP32

Dans le code Arduino, remplacer l'adresse du broker par l'adresse IP de l'ordinateur qui fait tourner Docker
(`ipconfig` sous Windows, `ifconfig` sous Mac/Linux). L'ordinateur et l'ESP32 doivent être sur le même réseau Wi-Fi,
et le pare-feu doit autoriser le port TCP 1883.

## Sécurité

Les mots de passe de `.env` sont des valeurs de développement. Mosquitto accepte les connexions anonymes :
ce n'est pas un problème pour ce projet (la sécurité MQTT est le sujet 4), mais ne l'exposez pas sur Internet.
