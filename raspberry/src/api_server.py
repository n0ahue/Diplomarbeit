import json
import os
from http.server import BaseHTTPRequestHandler, HTTPServer

# Pfad zur Flugzeug-Datei (Format wie readsb). Standard: readsb.
# Mit der Umgebungsvariable ADSB_JSON laesst sich z. B. der eigene Decoder einstellen:
#   ADSB_JSON=/run/ownadsb/aircraft.json
READSB_JSON = os.environ.get("ADSB_JSON", "/run/readsb/aircraft.json")
PORT = 8080

# Flugzeuge, deren letzte Positionsmeldung älter ist, werden nicht mehr gesendet.
MAX_AGE_S = 60.0


def get_compact_radar_data():
    """Liest die große Datei und erstellt ein kompaktes Mini-JSON für den ESP32.

    Felder pro Flugzeug:
      hex, call, alt (ft), lat, lon, type
      age : Alter der letzten Positionsmeldung in Sekunden
      spd : Geschwindigkeit in kn      (fehlt, wenn unbekannt)
      hdg : Kurs in Grad               (fehlt, wenn unbekannt)
    Fehlende Werte werden bewusst weggelassen, damit der ESP32 "unbekannt"
    von "0" unterscheiden kann.
    """
    if not os.path.exists(READSB_JSON):
        return {"error": "readsb JSON nicht gefunden. Läuft readsb?"}

    try:
        with open(READSB_JSON, "r") as f:
            data = json.load(f)

        compact_aircraft = []
        for ac in data.get("aircraft", []):
            lat = ac.get("lat")
            lon = ac.get("lon")
            if lat is None or lon is None:
                continue  # nur Flugzeuge mit bekannter Position

            age = ac.get("seen_pos", ac.get("seen", 0.0))
            if age > MAX_AGE_S:
                continue  # zu alt

            alt = ac.get("alt_baro", 0)
            if not isinstance(alt, (int, float)):
                alt = 0  # "ground" o. Ä.

            entry = {
                "hex": ac.get("hex", "000000").upper(),
                "call": ac.get("flight", "").strip() or "N/A",
                "alt": alt,
                "lat": lat,
                "lon": lon,
                "age": round(age, 1),
                "type": ac.get("t", "GENERIC"),
            }
            if ac.get("gs") is not None:
                entry["spd"] = ac["gs"]
            if ac.get("track") is not None:
                entry["hdg"] = ac["track"]
            compact_aircraft.append(entry)

        return {
            "active_count": len(compact_aircraft),
            "data": compact_aircraft
        }
    except Exception as e:
        return {"error": str(e)}


class ESP32RadarAPI(BaseHTTPRequestHandler):
    def do_GET(self):
        # Der ESP32 ruft http://<PI_IP>:8080/api/radar auf
        if self.path == '/api/radar':
            data = get_compact_radar_data()
            json_data = json.dumps(data).encode('utf-8')
            # Bei einem Fehler (z. B. readsb laeuft nicht) HTTP 503 statt 200 senden.
            # Der JSON-Inhalt bleibt unveraendert.
            self.send_response(503 if "error" in data else 200)
            self.send_header('Content-type', 'application/json')
            self.send_header('Content-Length', str(len(json_data)))
            self.send_header('Access-Control-Allow-Origin', '*')
            self.end_headers()
            self.wfile.write(json_data)
        else:
            self.send_response(404)
            self.end_headers()

    # Unterdrücke die Standard-Logs in der Konsole, damit es clean bleibt
    def log_message(self, format, *args):
        pass


def main():
    server_address = ('0.0.0.0', PORT)
    httpd = HTTPServer(server_address, ESP32RadarAPI)
    print("==================================================")
    print(f"API-Server für ESP32 gestartet auf Port {PORT}")
    print("==================================================")
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        print("\nAPI-Server beendet.")
        httpd.server_close()


if __name__ == '__main__':
    main()
