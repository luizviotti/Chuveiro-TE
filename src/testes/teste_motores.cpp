/**
 * @file teste_motores.cpp
 * @brief Teste de bancada dos servo motores e dos sensores.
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
 * Também lê os sensores e mostra no display (e no serial):
 *  - 3× DS18B20 em PIN_TEMP_SENSOR (GPIO 33): fria, quente e mista
 *  - YF-B6 em PIN_FLUX_SENSOR (GPIO 32): vazão em L/min
 *
 * Display 16x2:
 *   F25.1Q40.2M30.5    <- temperaturas fria/quente/mista em °C ("--.-" = sensor desconectado)
 *   V 12.3L/m A 90     <- vazão em L/min e ângulo atual dos servos
 *
 * Compila num ambiente separado, sem o firmware do chuveiro (SSR nunca é acionado):
 *   pio run -e teste_motores -t upload
 *   pio device monitor -b 115200
 */

#include <Arduino.h>
#include <ESP32Servo.h>
#include <LiquidCrystal_I2C.h>

#include "config.h"
#include "temperature_read.h"
#include "flow_sensor.h"

namespace {
    constexpr uint8_t PIN_POT = Config::PIN_FLUX_POT; // GPIO 34

    constexpr int ANGULO_MAXIMO = 180;
    constexpr int LEITURA_MAXIMA_ADC = 4095;  // ADC de 12 bits
    constexpr int AMOSTRAS_MEDIA = 8;         // média de leituras para reduzir ruído do ADC
    constexpr int ZONA_MORTA_GRAUS = 1;       // evita tremedeira do servo por ruído
    constexpr unsigned long INTERVALO_LOOP_MS = 20; // ~ período do PWM do servo
    constexpr unsigned long INTERVALO_SERIAL_MS = 500;

    Servo servo_quente;
    Servo servo_vazao;
    Servo servo_fria;

    // O leitor só copia para estas variáveis quando os 3 sensores respondem;
    // o teste usa as leituras brutas para mostrar cada sensor individualmente.
    double temp_fria = 0, temp_quente = 0, temp_mista = 0;
    LeitorTemperatura leitor_temp(Config::PIN_TEMP_SENSOR, temp_fria, temp_quente, temp_mista);
    LeitorVazao leitor_vazao(Config::PIN_FLUX_SENSOR);

    LiquidCrystal_I2C display(Config::LCD_ADDR, Config::COLUNAS_DISPLAY, Config::LINHAS_DISPLAY);

    int ultimo_angulo = -1;
    unsigned long ultimo_display = 0;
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

    /**
     * @brief Formata uma temperatura em 4 caracteres ("25.1"), ou "--.-" se o sensor não respondeu
     */
    void formatarTemp(char* destino, size_t tamanho, float temp){
        if (temp == DEVICE_DISCONNECTED_C){
            snprintf(destino, tamanho, "--.-");
        } else {
            snprintf(destino, tamanho, "%4.1f", constrain(temp, -9.9f, 99.9f));
        }
    }

    void atualizarDisplay(){
        // sobrescreve as 16 colunas em vez de display.clear(), que causa flicker
        char f[8], q[8], m[8];
        formatarTemp(f, sizeof(f), leitor_temp.brutaFria());
        formatarTemp(q, sizeof(q), leitor_temp.brutaQuente());
        formatarTemp(m, sizeof(m), leitor_temp.brutaMista());

        char linha[Config::COLUNAS_DISPLAY + 1];
        snprintf(linha, sizeof(linha), "F%sQ%sM%s ", f, q, m);
        display.setCursor(0, 0);
        display.print(linha);

        snprintf(linha, sizeof(linha), "V%5.1fL/m A%3d  ", leitor_vazao.getVazao(), ultimo_angulo);
        display.setCursor(0, 1);
        display.print(linha);
    }

    void imprimirSerial(int leitura_adc){
        Serial.printf("ADC: %4d -> angulo: %3d | fria: %6.1f  quente: %6.1f  mista: %6.1f C %s | vazao: %5.1f L/min %s\n",
                      leitura_adc, ultimo_angulo,
                      leitor_temp.brutaFria(), leitor_temp.brutaQuente(), leitor_temp.brutaMista(),
                      leitor_temp.leituraValida() ? "(ok)" : "(SENSOR FALHOU)",
                      leitor_vazao.getVazao(),
                      leitor_vazao.vazaoSegura() ? "(segura)" : "(abaixo do minimo)");
    }
}

void setup(){
    Serial.begin(115200);

    display.init();
    display.backlight();
    display.setCursor(0, 0);
    display.print("Teste motores");
    display.setCursor(0, 1);
    display.print("e sensores");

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

    leitor_temp.begin();
    leitor_vazao.begin();

    Serial.println("Teste de motores e sensores: gire o potenciometro no GPIO 34");
    delay(1000); // deixa a mensagem inicial visível e a primeira conversão de temperatura terminar
}

void loop(){
    leitor_temp.atualizarTemperatura();
    leitor_vazao.atualizarLeitura();

    const int leitura = lerPotenciometro();
    const int angulo = map(leitura, 0, LEITURA_MAXIMA_ADC, 0, ANGULO_MAXIMO);

    if (ultimo_angulo < 0 || abs(angulo - ultimo_angulo) > ZONA_MORTA_GRAUS){
        escreverTodos(angulo);
        ultimo_angulo = angulo;
    }

    const unsigned long agora = millis();

    if (agora - ultimo_display >= Config::INTERVALO_DISPLAY_MS){
        ultimo_display = agora;
        atualizarDisplay();
    }

    if (agora - ultimo_print >= INTERVALO_SERIAL_MS){
        ultimo_print = agora;
        imprimirSerial(leitura);
    }

    delay(INTERVALO_LOOP_MS);
}
