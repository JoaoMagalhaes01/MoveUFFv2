/*
 * ponte_mms.c - ponte entre o IED do MoveUFF e o supervisório web (gêmeo digital).
 *
 * Conecta no servidor IEC 61850 da bike como cliente MMS, habilita o report
 * "urcbGemeo" (DataSet dsGemeo) e, a cada report recebido, escreve uma linha
 * JSON na saída padrão. O servidor web lê essas linhas e repassa à tela.
 *
 * Uso: ./ponte_mms [ip] [porta]        (padrão: 127.0.0.1 102)
 */
#include "iec61850_client.h"
#include "hal_thread.h"
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>

#define LD_BIKE  "MoveUFF_GeralB1EBK"
#define RCB_BASE LD_BIKE "/LLN0.RP.urcbGemeo"

static volatile int rodando = 1;
static void parar(int s) { (void)s; rodando = 0; }

/* Ordem das entradas do dsGemeo (ver moveuff_v2.icd) */
enum { E_GEOLOC, E_VEL, E_VBAT, E_IBAT, E_PBAT, E_SOC, E_VCEL, E_ICEL, E_PH2, E_NIVH2,
       E_LANT, E_MOT, E_ALM, E_CEL, E_TNK, E_TRAVA, N_ENTRADAS };

static float mv_float(MmsValue* mv) {       /* MV com FC MX: instMag, mag, q, t -> mag.f */
    if (mv == NULL || MmsValue_getType(mv) != MMS_STRUCTURE) return 0.0f;
    MmsValue* mag = MmsValue_getElement(mv, 1);
    if (mag && MmsValue_getType(mag) == MMS_STRUCTURE) mag = MmsValue_getElement(mag, 0);
    return (mag && MmsValue_getType(mag) == MMS_FLOAT) ? MmsValue_toFloat(mag) : 0.0f;
}

static uint64_t mv_tempo(MmsValue* mv, int indice) {
    MmsValue* t = (mv && MmsValue_getType(mv) == MMS_STRUCTURE) ? MmsValue_getElement(mv, indice) : NULL;
    return (t && MmsValue_getType(t) == MMS_UTC_TIME) ? MmsValue_getUtcTimeInMs(t) : 0;
}

static int dpc_ligado(MmsValue* dpc) {      /* DPC com FC ST: stVal (Dbpos), q, t */
    MmsValue* st = (dpc && MmsValue_getType(dpc) == MMS_STRUCTURE) ? MmsValue_getElement(dpc, 0) : NULL;
    if (st == NULL) return 0;
    if (MmsValue_getType(st) == MMS_BIT_STRING) return MmsValue_getBitStringAsIntegerBigEndian(st) == 2;
    if (MmsValue_getType(st) == MMS_BOOLEAN) return MmsValue_getBoolean(st);
    if (MmsValue_getType(st) == MMS_INTEGER) return MmsValue_toInt32(st) > 0;
    return 0;
}

static void ao_receber(void* param, ClientReport rpt) {
    (void)param;
    MmsValue* v = ClientReport_getDataSetValues(rpt);
    if (v == NULL || MmsValue_getArraySize(v) < N_ENTRADAS) return;
    uint64_t agora = Hal_getTimeInMs();

    MmsValue* geo = MmsValue_getElement(v, E_GEOLOC);   /* VSS com FC ST: latitude, longitude, general, q, t */
    float lat = MmsValue_toFloat(MmsValue_getElement(geo, 0));
    float lon = MmsValue_toFloat(MmsValue_getElement(geo, 1));

    printf("{\"rx_ms\":%llu,\"gps_ms\":%llu,\"bat_ms\":%llu,"
           "\"lat\":%.6f,\"lon\":%.6f,\"vel_ms\":%.2f,"
           "\"vbat\":%.2f,\"ibat\":%.2f,\"pbat\":%.1f,\"soc\":%.2f,"
           "\"vcel\":%.2f,\"icel\":%.2f,\"ph2\":%.2f,\"nivel_h2\":%.1f,"
           "\"reles\":{\"lanterna\":%d,\"motor\":%d,\"alarme\":%d,\"celula\":%d,\"tanque\":%d,\"trava\":%d}}\n",
           (unsigned long long)agora,
           (unsigned long long)mv_tempo(geo, 4),
           (unsigned long long)mv_tempo(MmsValue_getElement(v, E_VBAT), 3),
           lat, lon, mv_float(MmsValue_getElement(v, E_VEL)),
           mv_float(MmsValue_getElement(v, E_VBAT)), mv_float(MmsValue_getElement(v, E_IBAT)),
           mv_float(MmsValue_getElement(v, E_PBAT)), mv_float(MmsValue_getElement(v, E_SOC)),
           mv_float(MmsValue_getElement(v, E_VCEL)), mv_float(MmsValue_getElement(v, E_ICEL)),
           mv_float(MmsValue_getElement(v, E_PH2)), mv_float(MmsValue_getElement(v, E_NIVH2)),
           dpc_ligado(MmsValue_getElement(v, E_LANT)), dpc_ligado(MmsValue_getElement(v, E_MOT)),
           dpc_ligado(MmsValue_getElement(v, E_ALM)), dpc_ligado(MmsValue_getElement(v, E_CEL)),
           dpc_ligado(MmsValue_getElement(v, E_TNK)), dpc_ligado(MmsValue_getElement(v, E_TRAVA)));
    fflush(stdout);
}

int main(int argc, char** argv) {
    const char* ip = (argc > 1) ? argv[1] : "127.0.0.1";
    int porta = (argc > 2) ? atoi(argv[2]) : 102;
    signal(SIGINT, parar);
    signal(SIGTERM, parar);

    while (rodando) {
        IedClientError erro;
        IedConnection con = IedConnection_create();
        IedConnection_connect(con, &erro, ip, porta);
        if (erro != IED_ERROR_OK) {
            fprintf(stderr, "[PONTE] Sem conexao com %s:%d (erro %d). Tentando de novo em 2 s...\n", ip, porta, erro);
            IedConnection_destroy(con);
            Thread_sleep(2000);
            continue;
        }
        fprintf(stderr, "[PONTE] Conectado ao IED %s:%d\n", ip, porta);

        /* Usa a primeira instância livre do report (urcbGemeo01..04) */
        ClientReportControlBlock rcb = NULL;
        char ref[80];
        for (int i = 1; i <= 4 && rcb == NULL; i++) {
            snprintf(ref, sizeof(ref), RCB_BASE "%02d", i);
            ClientReportControlBlock r = IedConnection_getRCBValues(con, &erro, ref, NULL);
            if (erro != IED_ERROR_OK || r == NULL) continue;
            if (ClientReportControlBlock_getRptEna(r)) { ClientReportControlBlock_destroy(r); continue; }
            IedConnection_installReportHandler(con, ref, ClientReportControlBlock_getRptId(r), ao_receber, NULL);
            ClientReportControlBlock_setRptEna(r, true);
            ClientReportControlBlock_setGI(r, true);   /* pede uma foto completa logo de início */
            IedConnection_setRCBValues(con, &erro, r, RCB_ELEMENT_RPT_ENA | RCB_ELEMENT_GI, true);
            if (erro == IED_ERROR_OK) rcb = r;
            else { IedConnection_uninstallReportHandler(con, ref); ClientReportControlBlock_destroy(r); }
        }
        if (rcb == NULL) {
            fprintf(stderr, "[PONTE] Nenhuma instancia do report urcbGemeo disponivel. Tentando de novo em 2 s...\n");
            IedConnection_close(con);
            IedConnection_destroy(con);
            Thread_sleep(2000);
            continue;
        }
        fprintf(stderr, "[PONTE] Report %s habilitado\n", ref);

        while (rodando && IedConnection_getState(con) == IED_STATE_CONNECTED)
            Thread_sleep(100);

        if (IedConnection_getState(con) == IED_STATE_CONNECTED) {
            ClientReportControlBlock_setRptEna(rcb, false);
            IedConnection_setRCBValues(con, &erro, rcb, RCB_ELEMENT_RPT_ENA, true);
            IedConnection_close(con);
        } else {
            fprintf(stderr, "[PONTE] Conexao perdida. Reconectando...\n");
        }
        ClientReportControlBlock_destroy(rcb);
        IedConnection_destroy(con);
    }
    return 0;
}
