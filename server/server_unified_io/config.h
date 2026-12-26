/*
 * config.h - Configuração de hardware e rede do Controlador Universal (UC) MoveUFF
 *
 * Todos os valores que dependem da placa ou da rede ficam aqui.
 * Para trocar um pino, porta ou endereço, altere apenas este arquivo
 * e recompile com "make clean && make".
 */

#ifndef MOVEUFF_CONFIG_H
#define MOVEUFF_CONFIG_H

/* ================= RELÉS (numeração wiringPi da Orange Pi Zero 2W) =================
 * Lógica Active-LOW: LOW liga o relé, HIGH desliga.
 */
#define RELAY_MOT_PIN   24  /* wPi 24 = pino físico 12 (Motor BLDC)          -> B1EBK/MOTXSWI1  */
#define RELAY_ALM_PIN   9   /* wPi 9  = pino físico 16 (Alarme de segurança) -> B1EBK/ALMXSWI1  */
#define RELAY_XSWI_PIN  10  /* wPi 10 = pino físico 18 (Trava da bateria)    -> B1STG/XSWI1     */
#define RELAY_CEL_PIN   21  /* wPi 21 = pino físico 31 (Célula de H2)        -> B1HYD/CELXSWI1  */
#define RELAY_TNK_PIN   8   /* wPi 8  = pino físico 15 (Tanque de H2)        -> B1HYD/TNKXSWI1  */
#define RELAY_LANT_PIN  23  /* wPi 23 = pino físico 22 (Lanterna)            -> B1EBK/LANTXSWI1 */

/* Válvula de H2: pino físico 10, número wiringPi ainda a definir.
 * Descomente e preencha quando o pino for confirmado:
 * #define RELAY_VLV_PIN  ??
 */

/* ================= SERVIDOR MMS (IEC 61850) ================= */
#define MMS_DEFAULT_PORT        102   /* Porta padrão do MMS; pode ser trocada pelo 1º argumento */

/* ================= GPS (UART, sentenças NMEA) ================= */
#define GPS_SERIAL_DEVICE       "/dev/ttyS5"
#define GPS_SERIAL_BAUD         9600

/* ================= INSTRUMENTAÇÃO (fluxo JSON via TCP) =================
 * O UC é cliente TCP do processo de instrumentação que roda na mesma placa.
 */
#define INSTRUMENTATION_HOST    "127.0.0.1"
#define INSTRUMENTATION_PORT    2026
#define INSTRUMENTATION_RETRY_MS 2000 /* Espera entre tentativas de reconexão */


/* Modo simulação (make SIMULACAO=1): percurso gravado que substitui o GPS.
 * Pode ser trocado em tempo de execução pela variável MOVEUFF_PERCURSO. */
#define GPS_SIM_FILE "../../sim/percurso_exemplo.nmea"

#endif /* MOVEUFF_CONFIG_H */
