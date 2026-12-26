#!/usr/bin/env python3
"""
Simula o processo de instrumentação (o fluxo JSON na porta 2026) para o modo
simulação do servidor MoveUFF.

Diferente do teste2026.py, este script é o SERVIDOR TCP da porta 2026, como o
processo real: o servidor IEC 61850 conecta nele como cliente e recebe o JSON.

Os valores seguem a velocidade do mesmo percurso NMEA usado pelo GPS simulado:
mais velocidade e mais aceleração pedem mais corrente da bateria. Os números
são só ilustrativos, não são um modelo calibrado da bike.

Uso:
    python3 instrumentacao_sim.py                         # percurso_exemplo.nmea, porta 2026
    python3 instrumentacao_sim.py --percurso meu.nmea --porta 2026
"""
import argparse
import json
import random
import socket
import time

CAPACIDADE_AH = 10.0     # capacidade suposta da bateria (ilustrativa)
V_NOMINAL = 36.0         # LiFePO4 36 V


def velocidades(percurso):
    v = []
    with open(percurso) as f:
        for linha in f:
            campos = linha.strip().split(",")
            if len(campos) > 7 and campos[0].endswith("RMC") and campos[2] == "A":
                v.append(float(campos[7] or 0) * 0.514444)  # nós -> m/s
    return v or [0.0]


def medida(id_, valor, unidade, derivada=False):
    return {"id": id_, "derived": derivada, "value": round(valor, 6), "unit": unidade}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--percurso", default="percurso_exemplo.nmea")
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--porta", type=int, default=2026)
    ap.add_argument("--periodo", type=float, default=0.5, help="segundos entre pacotes")
    a = ap.parse_args()

    vels = velocidades(a.percurso)
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((a.host, a.porta))
    srv.listen(1)
    print(f"[SIM] Instrumentação simulada ouvindo em {a.host}:{a.porta} ({len(vels)} s de percurso)")

    soc = 100.0
    while True:
        con, end = srv.accept()
        print(f"[SIM] Servidor IEC 61850 conectado: {end[0]}:{end[1]}")
        t0 = time.time()
        try:
            while True:
                k = int(time.time() - t0) % len(vels)
                v, v_ant = vels[k], vels[k - 1]
                acel = v - v_ant
                # potência pedida: base dos eletrônicos + rolamento/arrasto + aceleração
                p = 15 + 9.0 * v + 0.35 * v ** 3 + max(acel, 0) * 120
                tensao = V_NOMINAL + 2.5 * (soc / 100) - 0.02 * p / 10 + random.gauss(0, 0.03)
                corrente = p / tensao + random.gauss(0, 0.05)
                soc = max(soc - corrente * a.periodo / 3600 / CAPACIDADE_AH * 100, 0)
                i_cel = 2.0 + random.gauss(0, 0.05)
                pacote = {
                    "timestamp": int(time.time()),
                    "measurements": [
                        medida("Corrente_Bateria_Principal", corrente, "A"),
                        medida("Corrente_Celula_Hidrogenio", i_cel, "A"),
                        medida("Tensao_Bateria_Principal", tensao, "V"),
                        medida("Tensao_Celula_Hidrogenio", 24.0 + random.gauss(0, 0.05), "V"),
                        medida("Pressao_Cilindro_Hidrogenio", 10.0 + random.gauss(0, 0.02), "bar"),
                        medida("Tensao_Barramento_Auxiliar", 12.0 + random.gauss(0, 0.02), "V"),
                        medida("Nivel_Cilindro_Hidrogenio", 80.0, "%", True),
                        medida("SoC_percent", soc, "%", True),
                    ],
                    "gps": {},
                }
                con.sendall(json.dumps(pacote, separators=(",", ":")).encode())  # sem espaços: o servidor procura "id":"..."
                time.sleep(a.periodo)
        except (BrokenPipeError, ConnectionResetError):
            print("[SIM] Conexão encerrada; aguardando nova conexão...")
            con.close()


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\n[SIM] Encerrado.")
