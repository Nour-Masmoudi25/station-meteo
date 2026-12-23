#!/usr/bin/env python3
"""
Analyse du texte copié depuis le moniteur série de Wokwi.

Calcule, pour un essai (par exemple TAILLE_LOT = 5 ou 1) :
  - le nombre de mesures et d'envois MQTT,
  - les octets envoyés (charge utile JSON),
  - le temps éveillé total et par mesure.

Usage :
  python analyse_logs.py essai_lot5.txt essai_lot1.txt

Remarque : les cycles où l'ESP32 se synchronise en NTP (premier envoi, puis un envoi sur 10)
durent beaucoup plus longtemps. Ils sont repérés par un temps éveillé supérieur à --seuil-ntp
et exclus de la moyenne « hors NTP », pour ne pas fausser la comparaison.

Attention : dans Wokwi les durées de Wi-Fi sont simulées. Elles donnent un ordre de grandeur
de la comparaison, pas la consommation réelle (qui se mesurera avec le multimètre).
"""
import argparse
import re
import sys

RE_CYCLE = re.compile(r"=== Cycle (\d+) \(tampon (\d+)/(\d+)\)")
RE_MESURE = re.compile(r"^\s*Mesure :")
RE_ENVOI = re.compile(r"MQTT : envoye \((\d+) mesures, (\d+) octets\)")
RE_EVEILLE = re.compile(r"Eveille pendant (\d+) ms")


def lire_cycles(chemin):
    cycles = []
    courant = None
    with open(chemin, encoding="utf-8", errors="replace") as f:
        for ligne in f:
            m = RE_CYCLE.search(ligne)
            if m:
                if courant:
                    cycles.append(courant)
                courant = {"num": int(m.group(1)), "mesure": False, "envoi": False,
                           "octets": 0, "mesures_envoyees": 0, "eveille": None}
                continue
            if courant is None:
                continue
            if RE_MESURE.search(ligne):
                courant["mesure"] = True
            m = RE_ENVOI.search(ligne)
            if m:
                courant["envoi"] = True
                courant["mesures_envoyees"] = int(m.group(1))
                courant["octets"] = int(m.group(2))
            m = RE_EVEILLE.search(ligne)
            if m:
                courant["eveille"] = int(m.group(1))
    if courant:
        cycles.append(courant)
    # on ignore un dernier cycle coupé en cours de route
    return [c for c in cycles if c["eveille"] is not None]


def analyser(chemin, seuil_ntp):
    cycles = lire_cycles(chemin)
    if not cycles:
        print(f"{chemin} : aucun cycle trouvé (avez-vous copié tout le moniteur série ?)")
        return None

    mesures = sum(1 for c in cycles if c["mesure"])
    envois = [c for c in cycles if c["envoi"]]
    octets = sum(c["octets"] for c in envois)
    mesures_envoyees = sum(c["mesures_envoyees"] for c in envois)
    eveil_total = sum(c["eveille"] for c in cycles)

    ntp = [c for c in cycles if c["eveille"] > seuil_ntp]
    normaux = [c for c in cycles if c["eveille"] <= seuil_ntp]
    eveil_normal = sum(c["eveille"] for c in normaux)

    r = {
        "fichier": chemin,
        "cycles": len(cycles),
        "mesures": mesures,
        "envois": len(envois),
        "octets": octets,
        "mesures_envoyees": mesures_envoyees,
        "octets_par_mesure": octets / mesures_envoyees if mesures_envoyees else 0,
        "eveil_total_ms": eveil_total,
        "eveil_par_mesure_ms": eveil_total / len(cycles),
        "cycles_ntp": len(ntp),
        "eveil_par_mesure_hors_ntp_ms": eveil_normal / len(normaux) if normaux else 0,
    }
    return r


def afficher(resultats):
    lignes = [
        ("Cycles analysés", "cycles", "{}"),
        ("Mesures enregistrées", "mesures", "{}"),
        ("Envois MQTT (connexions Wi-Fi + MQTT)", "envois", "{}"),
        ("Mesures réellement envoyées", "mesures_envoyees", "{}"),
        ("Octets de charge utile envoyés", "octets", "{}"),
        ("Octets par mesure envoyée", "octets_par_mesure", "{:.1f}"),
        ("Temps éveillé total (ms)", "eveil_total_ms", "{}"),
        ("Temps éveillé moyen par mesure (ms)", "eveil_par_mesure_ms", "{:.0f}"),
        ("Cycles NTP exclus de la moyenne suivante", "cycles_ntp", "{}"),
        ("Temps éveillé moyen par mesure, hors NTP (ms)", "eveil_par_mesure_hors_ntp_ms", "{:.0f}"),
    ]
    largeur = max(len(t) for t, _, _ in lignes) + 2
    entete = "".ljust(largeur) + "".join(r["fichier"][-22:].rjust(24) for r in resultats)
    print(entete)
    print("-" * len(entete))
    for titre, cle, fmt in lignes:
        print(titre.ljust(largeur) + "".join(fmt.format(r[cle]).rjust(24) for r in resultats))


def main():
    p = argparse.ArgumentParser(description="Compare des essais Wokwi (texte du moniteur série)")
    p.add_argument("fichiers", nargs="+", help="un ou plusieurs fichiers .txt")
    p.add_argument("--seuil-ntp", type=int, default=6000,
                   help="durée éveillée (ms) au-delà de laquelle un cycle est considéré comme NTP")
    args = p.parse_args()

    resultats = [r for r in (analyser(f, args.seuil_ntp) for f in args.fichiers) if r]
    if not resultats:
        sys.exit(1)
    afficher(resultats)


if __name__ == "__main__":
    main()
