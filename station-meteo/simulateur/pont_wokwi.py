#!/usr/bin/env python3
"""
Pont MQTT : recopie les messages que Wokwi publie sur un broker public
vers le Mosquitto local (celui de Docker), pour qu'ils apparaissent dans Grafana.

  Wokwi --> broker.hivemq.com --(ce script)--> localhost:1883 --> Telegraf --> InfluxDB --> Grafana

Usage :
  python pont_wokwi.py --sujet supcom-iot-MONNOM123/station1/data
(le sujet doit être le même que SUJET_MQTT dans sketch.ino)
"""
import argparse

import paho.mqtt.client as mqtt


def creer_client(nom):
    try:
        return mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=nom)
    except AttributeError:  # paho-mqtt 1.x
        return mqtt.Client(client_id=nom)


def main():
    p = argparse.ArgumentParser(description="Pont broker public -> Mosquitto local")
    p.add_argument("--sujet", required=True, help="topic public utilisé par Wokwi (SUJET_MQTT)")
    p.add_argument("--hote-public", default="broker.hivemq.com")
    p.add_argument("--hote-local", default="localhost")
    p.add_argument("--station", default="wokwi1", help="nom de la station dans Grafana")
    args = p.parse_args()

    sujet_local = f"station/{args.station}/data"

    local = creer_client("pont-local")
    local.connect(args.hote_local, 1883, keepalive=60)
    local.loop_start()

    def a_la_connexion(client, userdata, flags, rc, *suite):
        print(f"Connecté au broker public {args.hote_public}, écoute de {args.sujet}")
        client.subscribe(args.sujet, qos=1)

    def a_la_reception(client, userdata, msg):
        info = local.publish(sujet_local, msg.payload, qos=1)
        info.wait_for_publish(timeout=5)
        print(f"Message recopié ({len(msg.payload)} octets) -> {sujet_local}")

    public = creer_client("pont-public")
    public.on_connect = a_la_connexion
    public.on_message = a_la_reception
    public.connect(args.hote_public, 1883, keepalive=60)

    print("Pont lancé. Ctrl+C pour arrêter.")
    try:
        public.loop_forever()
    except KeyboardInterrupt:
        print("\nArrêt demandé.")
    finally:
        local.loop_stop()
        local.disconnect()


if __name__ == "__main__":
    main()
