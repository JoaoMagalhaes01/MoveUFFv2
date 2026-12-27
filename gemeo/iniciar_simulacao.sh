#!/usr/bin/env bash
# Sobe o gêmeo digital inteiro em modo simulação (Linux ou WSL), sem a bike:
#   instrumentação simulada (porta 2026) -> IED em modo simulação (porta 10102)
#   -> ponte MMS -> supervisório web (http://localhost:8080)
# Ctrl+C encerra tudo.
set -e
RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
PORTA_IED=10102
PORTA_WEB=8080

echo "== Compilando (só o que faltar) =="
[ -f "$RAIZ/build/libiec61850.a" ] || (cd "$RAIZ" && make)
(cd "$RAIZ/server/server_unified_io" && make clean >/dev/null && make SIMULACAO=1 >/dev/null)
(cd "$RAIZ/gemeo/ponte_mms" && make >/dev/null)

PIDS=()
encerra() { echo; echo "== Encerrando =="; kill "${PIDS[@]}" 2>/dev/null || true; wait 2>/dev/null; }
trap encerra EXIT INT TERM

echo "== Instrumentação simulada (porta 2026) =="
(cd "$RAIZ/sim" && exec python3 instrumentacao_sim.py) &
PIDS+=($!)
sleep 1

echo "== IED em modo simulação (porta $PORTA_IED) =="
(cd "$RAIZ/server/server_unified_io" && exec ./server_example_basic_io $PORTA_IED > /tmp/moveuff_ied.log 2>&1) &
PIDS+=($!)
sleep 2

echo "== Supervisório web: abra http://localhost:$PORTA_WEB no navegador =="
python3 "$RAIZ/gemeo/supervisorio_web/servidor.py" --porta-ied $PORTA_IED --http $PORTA_WEB &
PIDS+=($!)
echo "(log do IED em /tmp/moveuff_ied.log)"
wait
