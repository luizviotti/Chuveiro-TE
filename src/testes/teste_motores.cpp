/**
 * @file teste_motores.cpp
 * @brief Teste de bancada dos servo motores.
 *
 * Girando o potenciômetro em PIN_FLUX_POT (GPIO 34), os três servos giram juntos
 * para o mesmo ângulo (0–180°):
 *  - PIN_SERVO_QUENTE (GPIO 18) — válvula quente
 *  - PIN_SERVO_FRIA   (GPIO 4)  — válvula fria
 *  - PIN_SERVO_VAZAO  (GPIO 19) — válvula de vazão
 *
 * Os três giram no mesmo sentido (sem a inversão quente/fria do firmware),
 * para conferir fiação, alimentação e torque de cada motor.
 *
 * Compila num ambiente separado, sem o firmware do chuveiro (SSR nunca é acionado):
 *   pio run -e teste_motores -t upload
 *   pio device monitor -b 115200
 */

#include <Arduino.h>
#include <ESP32Servo.h>

#include "config.h"

namespace {
    constexpr uint8_t PIN_POT = Config::PIN_FLUX_POT; // GPIO 34

    constexpr int ANGULO_MAXIMO = 180;
    constexpr int LEITURA_MAXIMA_ADC = 4095;  // ADC de 12 bits
    constexpr int AMOSTRAS_MEDIA = 8;         // média de leituras para reduzir ruído do ADC
    constexpr int ZONA_MORTA_GRAUS = 1;       // evita tremedeira do servo por ruído
    constexpr unsigned long INTERVALO_LOOP_MS = 20; // ~ período do PWM do servo
    constexpr unsigned long INTERVALO_SERIAL_MS = 200;

    Servo servo_quente;
    Servo servo_vazao;
    Servo servo_fria;

    int ultimo_angulo = -1;
    unsigned long ultimo_print = 0;

    int lerPotenciometro(){
        long soma = 0;
        for (int i = 0; i < AMOSTRAS_MEDIA; i++){
            soma += analogRead(PIN_POT);
        }
        return soma / AMOSTRAS_MEDIA;
    }

    void escreverTodos(int angulo){
        servo_quente.write(angulo);
        servo_vazao.write(angulo);
        servo_fria.write(angulo);
    }
}

void setup(){
    Serial.begin(115200);

    analogReadResolution(12);
    analogSetPinAttenuation(PIN_POT, ADC_11db); // faixa completa 0–3,3 V

    ESP32PWM::allocateTimer(0);
    ESP32PWM::allocateTimer(1);
    ESP32PWM::allocateTimer(2);

    servo_quente.setPeriodHertz(50);
    servo_vazao.setPeriodHertz(50);
    servo_fria.setPeriodHertz(50);

    servo_quente.attach(Config::PIN_SERVO_QUENTE);
    servo_vazao.attach(Config::PIN_SERVO_VAZAO);
    servo_fria.attach(Config::PIN_SERVO_FRIA);

    Serial.println("Teste de motores: gire o potenciometro no GPIO 34");
}

void loop(){
    const int leitura = lerPotenciometro();
    const int angulo = map(leitura, 0, LEITURA_MAXIMA_ADC, 0, ANGULO_MAXIMO);

    if (ultimo_angulo < 0 || abs(angulo - ultimo_angulo) > ZONA_MORTA_GRAUS){
        escreverTodos(angulo);
        ultimo_angulo = angulo;
    }

    if (millis() - ultimo_print >= INTERVALO_SERIAL_MS){
        ultimo_print = millis();
        Serial.printf("ADC: %4d  ->  angulo: %3d graus\n", leitura, ultimo_angulo);
    }

    delay(INTERVALO_LOOP_MS);
}
