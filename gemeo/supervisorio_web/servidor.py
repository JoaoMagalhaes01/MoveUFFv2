#!/usr/bin/env python3
"""
Supervisório web piloto do gêmeo digital MoveUFF.

Roda a ponte MMS (gemeo/ponte_mms), que assina o report IEC 61850 do IED, e
repassa cada atualização ao navegador por Server-Sent Events (SSE). Comandos
dos relés chegam por POST /comando e viram um Operate IEC 61850 na ponte.

Só usa a biblioteca padrão do Python: nada para instalar além do python3.

Uso:
    python3 servidor.py                                   # IED em 127.0.0.1:102, página em :8080
    python3 servidor.py --ied 127.0.0.1 --porta-ied 10102 --http 8080
    python3 servidor.py --sem-comandos                    # só monitoramento
"""
import argparse
import json
import os
import queue
import subprocess
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

AQUI = os.path.dirname(os.path.abspath(__file__))
PONTE = os.path.join(AQUI, "..", "ponte_mms", "ponte_mms")
RELES = {"lanterna", "motor", "alarme", "celula", "tanque", "trava"}
MAX_RASTRO = 3000          # pontos do percurso guardados para quem abrir a página depois

estado = {"ultimo": None, "rastro": [], "ied": "desconectado"}
trava = threading.Lock()
clientes = set()           # filas dos navegadores conectados
ponte_proc = None


def transmite(evento, dados):
    msg = f"event: {evento}\ndata: {json.dumps(dados, separators=(',', ':'))}\n\n".encode()
    with trava:
        alvos = list(clientes)
    for q in alvos:
        try:
            q.put_nowait(msg)
        except queue.Full:
            pass


def roda_ponte(ied, porta):
    """Mantém a ponte rodando e lê o que ela escreve."""
    global ponte_proc
    while True:
        if not os.path.exists(PONTE):
            print(f"[WEB] Ponte não encontrada em {PONTE}. Compile com: cd gemeo/ponte_mms && make")
            time.sleep(5)
            continue
        ponte_proc = subprocess.Popen([PONTE, ied, str(porta)], stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                      text=True, bufsize=1)
        threading.Thread(target=le_erros, args=(ponte_proc,), daemon=True).start()
        for linha in ponte_proc.stdout:
            try:
                d = json.loads(linha)
            except ValueError:
                continue
            if "rx_ms" in d:
                d["srv_ms"] = int(time.time() * 1000)
                with trava:
                    estado["ultimo"] = d
                    if d["lat"] or d["lon"]:
                        r = estado["rastro"]
                        if not r or r[-1] != [d["lat"], d["lon"]]:
                            r.append([d["lat"], d["lon"]])
                            del r[:-MAX_RASTRO]
                transmite("dados", d)
            elif "cmd" in d:
                transmite("comando", d)
        ponte_proc.wait()
        print("[WEB] A ponte terminou; reiniciando em 2 s...")
        muda_ied("desconectado")
        time.sleep(2)


def muda_ied(situacao):
    with trava:
        estado["ied"] = situacao
    transmite("ied", {"situacao": situacao})


def le_erros(proc):
    for linha in proc.stderr:
        linha = linha.strip()
        print(linha)
        if "habilitado" in linha:
            muda_ied("conectado")
        elif "Sem conexao" in linha or "perdida" in linha:
            muda_ied("desconectado")


class Pagina(BaseHTTPRequestHandler):
    sem_comandos = False

    def log_message(self, *a):
        pass

    def _json(self, codigo, obj):
        corpo = json.dumps(obj).encode()
        self.send_response(codigo)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(corpo)))
        self.end_headers()
        self.wfile.write(corpo)

    def do_GET(self):
        if self.path in ("/", "/index.html"):
            with open(os.path.join(AQUI, "index.html"), "rb") as f:
                corpo = f.read()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(corpo)))
            self.end_headers()
            self.wfile.write(corpo)
        elif self.path == "/estado":
            with trava:
                self._json(200, dict(estado, comandos=not self.sem_comandos))
        elif self.path == "/eventos":
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Cache-Control", "no-cache")
            self.end_headers()
            q = queue.Queue(maxsize=200)
            with trava:
                clientes.add(q)
            try:
                while True:
                    try:
                        msg = q.get(timeout=15)
                    except queue.Empty:
                        msg = b": ping\n\n"          # mantém a conexão aberta
                    self.wfile.write(msg)
                    self.wfile.flush()
            except (BrokenPipeError, ConnectionResetError):
                pass
            finally:
                with trava:
                    clientes.discard(q)
        else:
            self.send_error(404)

    def do_POST(self):
        if self.path != "/comando":
            return self.send_error(404)
        if self.sem_comandos:
            return self._json(403, {"erro": "servidor iniciado com --sem-comandos"})
        try:
            n = int(self.headers.get("Content-Length", 0))
            d = json.loads(self.rfile.read(n) or b"{}")
            rele, ligar = d["rele"], bool(d["ligar"])
        except (ValueError, KeyError):
            return self._json(400, {"erro": "esperado {\"rele\": ..., \"ligar\": true|false}"})
        if rele not in RELES:
            return self._json(400, {"erro": f"relé desconhecido: {rele}"})
        if ponte_proc is None or ponte_proc.poll() is not None:
            return self._json(503, {"erro": "ponte MMS fora do ar"})
        ponte_proc.stdin.write(f"CMD {rele} {int(ligar)}\n")
        ponte_proc.stdin.flush()
        self._json(202, {"enviado": True})


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ied", default="127.0.0.1", help="IP do IED (Orange Pi)")
    ap.add_argument("--porta-ied", type=int, default=102, help="porta MMS do IED")
    ap.add_argument("--http", type=int, default=8080, help="porta da página web")
    ap.add_argument("--sem-comandos", action="store_true", help="desliga os comandos dos relés")
    a = ap.parse_args()

    Pagina.sem_comandos = a.sem_comandos
    threading.Thread(target=roda_ponte, args=(a.ied, a.porta_ied), daemon=True).start()
    srv = ThreadingHTTPServer(("0.0.0.0", a.http), Pagina)
    srv.daemon_threads = True
    print(f"[WEB] Supervisório em http://localhost:{a.http}  (IED {a.ied}:{a.porta_ied}"
          f"{', só monitoramento' if a.sem_comandos else ''})")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        if ponte_proc and ponte_proc.poll() is None:
            ponte_proc.terminate()


if __name__ == "__main__":
    main()
