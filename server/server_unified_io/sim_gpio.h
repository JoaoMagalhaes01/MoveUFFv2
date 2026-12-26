/*
 * sim_gpio.h - substitui o wiringPi no modo simulação (make SIMULACAO=1).
 *
 * Permite compilar e rodar o servidor num PC comum, sem a Orange Pi:
 * os relés não existem, então cada acionamento só aparece no terminal.
 */
#ifndef SIM_GPIO_H
#define SIM_GPIO_H

#include <stdio.h>

#define HIGH   1
#define LOW    0
#define OUTPUT 1

static inline int  wiringPiSetup(void) { return 0; }
static inline void pinMode(int pino, int modo) { (void)pino; (void)modo; }
static inline void digitalWrite(int pino, int valor) {
    /* Relés Active-LOW: LOW = ligado */
    fprintf(stderr, "[GPIO-SIM] pino %d -> %s\n", pino, valor == LOW ? "LOW (rele ligado)" : "HIGH (rele desligado)");
}

#endif
