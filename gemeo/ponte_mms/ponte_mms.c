/*
 * ponte_mms.c - ponte entre o IED do MoveUFF e o supervisório web (gêmeo digital).
 *
 * Conecta no servidor IEC 61850 da bike como cliente MMS, habilita o report
 * "urcbGemeo" (DataSet dsGemeo) e, a cada report recebido, escreve uma linha
 * JSON na saída padrão. O servidor web lê essas linhas e repassa à tela.
 *
 * Comandos: cada linha recebida na entrada padrão no formato
 *     CMD <rele> <0|1>      (rele: lanterna, motor, alarme, celula, tanque, trava)
 * vira um Operate IEC 61850 no XSWI.Pos correspondente. O resultado sai como
 * uma linha JSON {"cmd":...,"ligar":...,"ok":...}.
 *
 * Uso: ./ponte_mms [ip] [porta]        (padrão: 127.0.0.1 102)
 */
#include "iec61850_client.h"
#include "hal_thread.h"
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>
#include <pthread.h>

#define LD_BIKE  "MoveUFF_GeralB1EBK"
#define RCB_BASE LD_BIKE "/LLN0.RP.urcbGemeo"

static volatile int rodando = 1;
static IedConnection con_atual = NULL;          /* conexão ativa (NULL se caiu) */
static pthread_mutex_t trava_con = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t trava_saida = PTHREAD_MUTEX_INITIALIZER;

/* Relés que o supervisório pode comandar (lista fechada) */
static const struct { const char* nome; const char* ref; } RELES[] = {
    { "lanterna", "MoveUFF_GeralB1EBK/LANTXSWI1.Pos" },
    { "motor",    "MoveUFF_GeralB1EBK/MOTXSWI1.Pos" },
    { "alarme",   "MoveUFF_GeralB1EBK/ALMXSWI1.Pos" },
    { "celula",   "MoveUFF_GeralB1HYD/CELXSWI1.Pos" },
    { "tanque",   "MoveUFF_GeralB1HYD/TNKXSWI1.Pos" },
    { "trava",    "MoveUFF_GeralB1STG/XSWI1.Pos" },
};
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
    if (MmsValue_getType(st) == MMS_BIT_STRING) return MmsValue_getBitStringAsInteger(st) == 2;  /* Dbpos: 2 = ligado */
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

    pthread_mutex_lock(&trava_saida);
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
    pthread_mutex_unlock(&trava_saida);
}

/* Lê comandos da entrada padrão e manda o Operate ao IED */
static void* le_comandos(void* arg) {
    (void)arg;
    char linha[128], nome[32];
    int ligar;
    while (rodando && fgets(linha, sizeof(linha), stdin) != NULL) {
        if (sscanf(linha, "CMD %31s %d", nome, &ligar) != 2) continue;
        const char* ref = NULL;
        for (size_t i = 0; i < sizeof(RELES) / sizeof(RELES[0]); i++)
            if (strcmp(nome, RELES[i].nome) == 0) ref = RELES[i].ref;
        bool ok = false;
        if (ref != NULL) {
            pthread_mutex_lock(&trava_con);
            if (con_atual != NULL) {
                ControlObjectClient ctl = ControlObjectClient_create(ref, con_atual);
                if (ctl != NULL) {
                    /* No moveuff_v2.icd o ctlVal do DPC é Dbpos (2 bits): 2 = ligado, 1 = desligado,
                     * o mesmo que o controlHandler do servidor espera. */
                    MmsValue* val = MmsValue_newBitString(2);
                    MmsValue_setBitStringFromInteger(val, ligar ? 2 : 1);
                    ok = ControlObjectClient_operate(ctl, val, 0);
                    MmsValue_delete(val);
                    ControlObjectClient_destroy(ctl);
                }
            }
            pthread_mutex_unlock(&trava_con);
        }
        pthread_mutex_lock(&trava_saida);
        printf("{\"cmd\":\"%s\",\"ligar\":%d,\"ok\":%s}\n", nome, ligar != 0, ok ? "true" : "false");
        fflush(stdout);
        pthread_mutex_unlock(&trava_saida);
    }
    return NULL;
}

int main(int argc, char** argv) {
    const char* ip = (argc > 1) ? argv[1] : "127.0.0.1";
    int porta = (argc > 2) ? atoi(argv[2]) : 102;
    signal(SIGINT, parar);
    signal(SIGTERM, parar);
    pthread_t t_cmd;
    pthread_create(&t_cmd, NULL, le_comandos, NULL);
    pthread_detach(t_cmd);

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
        pthread_mutex_lock(&trava_con);
        con_atual = con;
        pthread_mutex_unlock(&trava_con);

        while (rodando && IedConnection_getState(con) == IED_STATE_CONNECTED)
            Thread_sleep(100);

        pthread_mutex_lock(&trava_con);
        con_atual = NULL;
        pthread_mutex_unlock(&trava_con);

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
