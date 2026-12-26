#!/usr/bin/env python3
"""
Gera um percurso de teste em NMEA (sentenças $GPRMC, uma por segundo) para o
modo simulação do servidor MoveUFF.

A bike dá voltas num quarteirão retangular, acelera, anda em velocidade de
cruzeiro e para alguns segundos em cada esquina (como num semáforo).
As coordenadas são só para teste: troque o centro com --lat e --lon.

Uso:
    python3 gera_percurso.py                      # gera percurso_exemplo.nmea
    python3 gera_percurso.py --lat -22.90 --lon -43.13 --voltas 3 -o meu.nmea
"""
import argparse
import math
import datetime

R_TERRA = 6371000.0


def nmea_coord(valor, eh_lat):
    hemis = ("N" if valor >= 0 else "S") if eh_lat else ("E" if valor >= 0 else "W")
    valor = abs(valor)
    graus = int(valor)
    minutos = (valor - graus) * 60
    if eh_lat:
        return f"{graus:02d}{minutos:07.4f}", hemis
    return f"{graus:03d}{minutos:07.4f}", hemis


def checksum(corpo):
    cs = 0
    for c in corpo:
        cs ^= ord(c)
    return f"{cs:02X}"


def rmc(t, lat, lon, vel_ms, rumo):
    la, ns = nmea_coord(lat, True)
    lo, ew = nmea_coord(lon, False)
    corpo = (f"GPRMC,{t:%H%M%S}.00,A,{la},{ns},{lo},{ew},"
             f"{vel_ms / 0.514444:.2f},{rumo:.1f},{t:%d%m%y},,,A")
    return f"${corpo}*{checksum(corpo)}"


def desloca(lat, lon, norte_m, leste_m):
    dlat = norte_m / R_TERRA
    dlon = leste_m / (R_TERRA * math.cos(math.radians(lat)))
    return lat + math.degrees(dlat), lon + math.degrees(dlon)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lat", type=float, default=-22.9035, help="latitude do centro do quarteirão")
    ap.add_argument("--lon", type=float, default=-43.1260, help="longitude do centro do quarteirão")
    ap.add_argument("--largura", type=float, default=300.0, help="lado leste-oeste do quarteirão (m)")
    ap.add_argument("--altura", type=float, default=200.0, help="lado norte-sul do quarteirão (m)")
    ap.add_argument("--vel", type=float, default=20.0, help="velocidade de cruzeiro (km/h)")
    ap.add_argument("--parada", type=int, default=8, help="segundos parado em cada esquina")
    ap.add_argument("--voltas", type=int, default=2)
    ap.add_argument("-o", "--saida", default="percurso_exemplo.nmea")
    a = ap.parse_args()

    # Esquinas do quarteirão, em metros a partir do centro (norte, leste), sentido horário
    w, h = a.largura / 2, a.altura / 2
    esquinas = [(h, -w), (h, w), (-h, w), (-h, -w)]
    v_cruzeiro = a.vel / 3.6
    acel = 1.0  # m/s²

    t = datetime.datetime(2027, 1, 18, 9, 0, 0)  # data só ilustrativa
    linhas = []
    for _ in range(a.voltas):
        for i in range(4):
            (n0, e0), (n1, e1) = esquinas[i], esquinas[(i + 1) % 4]
            comp = math.hypot(n1 - n0, e1 - e0)
            rumo = (math.degrees(math.atan2(e1 - e0, n1 - n0)) + 360) % 360
            # parado na esquina
            for _ in range(a.parada):
                lat, lon = desloca(a.lat, a.lon, n0, e0)
                linhas.append(rmc(t, lat, lon, 0.0, rumo))
                t += datetime.timedelta(seconds=1)
            # anda até a próxima esquina: acelera, cruza e freia
            s, v = 0.0, 0.0
            while s < comp:
                falta = comp - s
                if v * v / (2 * acel) >= falta:
                    v = max(v - acel, 1.0)
                else:
                    v = min(v + acel, v_cruzeiro)
                s = min(s + v, comp)
                f = s / comp
                lat, lon = desloca(a.lat, a.lon, n0 + f * (n1 - n0), e0 + f * (e1 - e0))
                linhas.append(rmc(t, lat, lon, v, rumo))
                t += datetime.timedelta(seconds=1)

    with open(a.saida, "w") as arq:
        arq.write("\n".join(linhas) + "\n")
    print(f"{len(linhas)} sentenças ({len(linhas) // 60} min {len(linhas) % 60} s) gravadas em {a.saida}")


if __name__ == "__main__":
    main()
