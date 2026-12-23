#!/usr/bin/env python3
"""
Simulateur de la station météo (remplace l'ESP32 tant que le matériel n'est pas là).

Il reproduit le comportement prévu du vrai firmware :
  - une mesure toutes les INTERVALLE secondes (température, humidité, luminosité, batterie) ;
  - les mesures sont mises de côté (comme dans la mémoire RTC de l'ESP32) ;
  - toutes les LOT mesures, un seul message MQTT part avec le lot complet.

Format du message (topic station/<id>/data), un tableau JSON :
  [{"ts": 1766300000, "temp": 24.5, "hum": 55.0, "lux": 420, "vbat": 3.91}, ...]

Usage :
  pip install paho-mqtt
  python station_sim.py                       # 1 mesure / 5 s, lot de 6
  python station_sim.py --lot 1               # envoi à chaque mesure (pour comparer)
  python station_sim.py --intervalle 1 --lot 10
"""
import argparse
import json
import math
import random
import time

import paho.mqtt.client as mqtt


def creer_client(nom):
    # paho-mqtt >= 2.0 demande la version de l'API de rappel ; 1.x ne la connaît pas.
    try:
        return mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=nom)
    except AttributeError:
        return mqtt.Client(client_id=nom)


def mesurer(t0, vbat):
    """Fabrique une mesure plausible : cycle jour/nuit accéléré + un peu de bruit."""
    s = time.time() - t0
    phase = (s / 600.0) * 2 * math.pi  # un « jour » dure 10 minutes pour voir des variations
    temp = 24 + 5 * math.sin(phase - 1.0) + random.uniform(-0.3, 0.3)
    hum = 55 - 15 * math.sin(phase - 1.0) + random.uniform(-1.0, 1.0)
    lux = max(0, 2000 + 1900 * math.sin(phase - 1.5) + random.uniform(-60, 60))
    return {
        "ts": int(time.time()),
        "temp": round(temp, 1),
        "hum": round(min(100, max(0, hum)), 1),
        "lux": int(lux),
        "vbat": round(vbat, 3),
    }


def main():
    p = argparse.ArgumentParser(description="Simulateur de station météo ESP32 -> MQTT")
    p.add_argument("--hote", default="localhost", help="adresse du broker (défaut : localhost)")
    p.add_argument("--port", type=int, default=1883)
    p.add_argument("--station", default="station1", help="identifiant de la station")
    p.add_argument("--intervalle", type=float, default=5.0, help="secondes entre deux mesures")
    p.add_argument("--lot", type=int, default=6, help="nombre de mesures par message")
    args = p.parse_args()

    topic = f"station/{args.station}/data"
    client = creer_client(f"sim-{args.station}")
    client.connect(args.hote, args.port, keepalive=60)
    client.loop_start()

    print(f"Simulateur lancé : topic={topic}, 1 mesure/{args.intervalle}s, lot de {args.lot}")
    print("Ctrl+C pour arrêter.\n")

    t0 = time.time()
    vbat = 4.15
    lot = []
    envois = 0
    try:
        while True:
            m = mesurer(t0, vbat)
            lot.append(m)
            print(f"mesure {len(lot)}/{args.lot} : {m}")
            vbat = max(3.0, vbat - 0.0005)  # la batterie baisse lentement

            if len(lot) >= args.lot:
                info = client.publish(topic, json.dumps(lot), qos=1)
                info.wait_for_publish(timeout=5)
                envois += 1
                print(f">>> message {envois} envoyé ({len(lot)} mesures, "
                      f"{len(json.dumps(lot))} octets)\n")
                lot = []
            time.sleep(args.intervalle)
    except KeyboardInterrupt:
        print("\nArrêt demandé.")
    finally:
        client.loop_stop()
        client.disconnect()


if __name__ == "__main__":
    main()
