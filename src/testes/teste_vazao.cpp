/**
 * @file teste_vazao.cpp
 * @brief Diagnóstico do sensor de vazão YF-B6 em PIN_FLUX_SENSOR (GPIO 32).
 *
 * Mostra no serial, a cada 1 s:
 *  - nivel:     estado atual do pino (1 = alto, 0 = baixo)
 *  - irq:       pulsos contados pela interrupção (FALLING), como no firmware
 *  - polling:   mudanças de nível vistas lendo o pino direto no loop (sem interrupção)
 *  - Hz e L/min calculados a partir de irq (f = 6.6 × Q)
 *
 * O display 16x2 mostra o mesmo, atualizado a cada 1 s:
 *   V  5.6L/m 37.0Hz   <- vazão e frequência
 *   N1 P  37 M  74     <- nível do pino, pulsos (irq) e mudanças (polling) no último segundo
 *
 * Como interpretar (girando a turbina com água, soprando ou com o dedo):
 *  - nivel muda e irq/polling sobem    -> sensor e ESP OK
 *  - polling sobe mas irq fica em 0    -> problema na interrupção (não no sensor)
 *  - nivel nunca muda (preso em 1)     -> sem sinal: fiação, alimentação ou fio errado
 *  - nivel preso em 0                  -> sinal em curto com GND ou fio trocado
 *
 *   pio run -e teste_vazao -t upload
 *   pio device monitor -b 115200
 */

#include <Arduino.h>
#include <LiquidCrystal_I2C.h>

#include "config.h"

namespace {
    constexpr uint8_t PIN = Config::PIN_FLUX_SENSOR; // GPIO 32

    volatile uint32_t pulsos_irq = 0;
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

    LiquidCrystal_I2C display(Config::LCD_ADDR, Config::COLUNAS_DISPLAY, Config::LINHAS_DISPLAY);

    uint32_t mudancas_polling = 0;
    int ultimo_nivel = -1;
    unsigned long ultimo_print = 0;

    void IRAM_ATTR contarPulso(){
        portENTER_CRITICAL_ISR(&mux);
        pulsos_irq++;
        portEXIT_CRITICAL_ISR(&mux);
    }
}

void setup(){
    Serial.begin(115200);

    display.init();
    display.backlight();
    display.setCursor(0, 0);
    display.print("Teste de vazao");
    display.setCursor(0, 1);
    display.print("Gire a turbina");
    pinMode(PIN, INPUT); // sem pull-up: o divisor de tensão (R2 ao GND) já define o nível do pino
    attachInterrupt(PIN, contarPulso, FALLING);
    ultimo_nivel = digitalRead(PIN);
    Serial.printf("Diagnostico do sensor de vazao no GPIO %d. Gire a turbina.\n", PIN);
}

void loop(){
    // polling rápido: detecta o sinal mesmo se a interrupção não funcionar
    const int nivel = digitalRead(PIN);
    if (nivel != ultimo_nivel){
        mudancas_polling++;
        ultimo_nivel = nivel;
    }

    const unsigned long agora = millis();
    if (agora - ultimo_print >= 1000){
        const unsigned long decorrido = agora - ultimo_print;
        ultimo_print = agora;

        portENTER_CRITICAL(&mux);
        const uint32_t pulsos = pulsos_irq;
        pulsos_irq = 0;
        portEXIT_CRITICAL(&mux);

        const float hz = pulsos * 1000.0f / decorrido;
        Serial.printf("nivel: %d | irq: %4lu pulsos | polling: %4lu mudancas | %6.1f Hz | %5.1f L/min\n",
                      nivel, (unsigned long)pulsos, (unsigned long)mudancas_polling, hz, hz / 6.6f);

        // sobrescreve as 16 colunas em vez de display.clear(), que causa flicker
        char linha[Config::COLUNAS_DISPLAY + 1];
        snprintf(linha, sizeof(linha), "V%5.1fL/m%5.1fHz", hz / 6.6f, constrain(hz, 0.0f, 999.9f));
        display.setCursor(0, 0);
        display.print(linha);
        snprintf(linha, sizeof(linha), "N%d P%4lu M%4lu  ", nivel,
                 (unsigned long)min<uint32_t>(pulsos, 9999), (unsigned long)min<uint32_t>(mudancas_polling, 9999));
        display.setCursor(0, 1);
        display.print(linha);

        mudancas_polling = 0;
    }
}
