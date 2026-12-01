/**
 * @file teste_pid.cpp
 * @brief Bancada de sintonia do PID de mistura, com ganhos ajustáveis em tempo real pelo serial.
 *
 * Usa as mesmas classes do firmware (LeitorTemperatura, ControleValvula) e a br3ttb/PID,
 * mas sem o Controller: comandos pelo serial definem modo, setpoint, ganhos e aberturas.
 *
 * SEGURANÇA: a resistência NUNCA é acionada. O ControleSsr nem é compilado e o PIN_SSR
 * é forçado em LOW no setup. A água de saída nunca passa da temperatura da fonte quente.
 *
 * Comandos (um por linha, 115200 baud):
 *   k <kp> <ki> <kd>   ganhos do PID (aplicados na hora, sem tranco)
 *   s <temp>           setpoint em °C
 *   m <0-100>          modo MANUAL com a válvula quente em X % (fria em 100 - X %) — teste de degrau
 *   a                  modo AUTOMATIC (parte da abertura atual, sem tranco)
 *   v <0-100>          abertura da válvula de vazão em %
 *   t <ms>             sample time do PID em ms
 *   l <ms>             intervalo do log CSV em ms
 *   ?                  ajuda e estado atual
 *
 * Saída: linhas CSV (cabeçalho começa com "t_ms"); mensagens começam com '#'.
 *   t_ms,modo,setpoint,temp_mista,temp_quente,temp_fria,output,vazao,kp,ki,kd,valida
 *
 * Se algum DS18B20 falhar em modo AUTOMATIC, o PID vai para MANUAL mantendo a abertura atual
 * (leituras -127 °C nunca alimentam o PID).
 *
 *   pio run -e teste_pid -t upload
 *   pio device monitor -b 115200
 */

#include <Arduino.h>
#include <PID_v1.h>
#include <LiquidCrystal_I2C.h>

#include "config.h"
#include "temperature_read.h"
#include "valve_control.h"

namespace {
    // Variáveis de processo (mesmos papéis do Controller)
    double setpoint = 30;
    double temp_mista = 0, temp_quente = 0, temp_fria = 0;
    double output_mix = 0;   // % de abertura da válvula quente (fria = 100 - output_mix)
    double vazao = 0;        // % de abertura da válvula de vazão: começa fechada

    double kp = Config::KP_MIX, ki = Config::KI_MIX, kd = Config::KD_MIX;
    unsigned long sample_time_ms = Config::SAMPLE_TIME_MIX_MS;
    unsigned long intervalo_log_ms = 500;

    LeitorTemperatura leitor_temp(Config::PIN_TEMP_SENSOR, temp_fria, temp_quente, temp_mista);
    ControleValvula valvulas(output_mix, vazao, Config::PIN_SERVO_QUENTE, Config::PIN_SERVO_FRIA, Config::PIN_SERVO_VAZAO);
    PID pid(&temp_mista, &output_mix, &setpoint, kp, ki, kd, DIRECT);
    LiquidCrystal_I2C display(Config::LCD_ADDR, Config::COLUNAS_DISPLAY, Config::LINHAS_DISPLAY);

    char buffer_serial[64];
    size_t tamanho_buffer = 0;

    unsigned long ultimo_log = 0;
    unsigned long ultimo_display = 0;
    bool avisou_sensor = false;

    bool automatico(){ return pid.GetMode() == AUTOMATIC; }

    void imprimirCabecalho(){
        Serial.println("t_ms,modo,setpoint,temp_mista,temp_quente,temp_fria,output,vazao,kp,ki,kd,valida");
    }

    void imprimirEstado(){
        Serial.printf("# modo=%s setpoint=%.2f output=%.1f vazao=%.0f kp=%.4f ki=%.4f kd=%.4f sample=%lums log=%lums\n",
                      automatico() ? "AUTO" : "MANUAL", setpoint, output_mix, vazao,
                      kp, ki, kd, sample_time_ms, intervalo_log_ms);
    }

    void imprimirAjuda(){
        Serial.println("# Comandos: k <kp> <ki> <kd> | s <temp> | m <0-100> | a | v <0-100> | t <ms> | l <ms> | ?");
        imprimirEstado();
    }

    void processarComando(char* linha){
        char cmd = linha[0];
        char* args = linha + 1;

        switch (cmd){
            case 'k': {
                double p, i, d;
                if (sscanf(args, "%lf %lf %lf", &p, &i, &d) == 3 && p >= 0 && i >= 0 && d >= 0){
                    kp = p; ki = i; kd = d;
                    pid.SetTunings(kp, ki, kd);
                } else {
                    Serial.println("# erro: use k <kp> <ki> <kd> (valores >= 0)");
                    return;
                }
                break;
            }
            case 's': {
                double sp;
                if (sscanf(args, "%lf", &sp) == 1 && sp >= 10 && sp <= 50){
                    setpoint = sp;
                    if (leitor_temp.leituraValida() && setpoint < temp_fria){
                        Serial.println("# aviso: setpoint abaixo da agua fria, inatingivel por mistura");
                    }
                    if (leitor_temp.leituraValida() && setpoint > temp_quente){
                        Serial.println("# aviso: setpoint acima da agua quente, inatingivel sem resistencia");
                    }
                } else {
                    Serial.println("# erro: use s <temp> (10 a 50 C)");
                    return;
                }
                break;
            }
            case 'm': {
                double out;
                if (sscanf(args, "%lf", &out) == 1){
                    pid.SetMode(MANUAL);
                    output_mix = constrain(out, 0.0, 100.0);
                } else {
                    Serial.println("# erro: use m <0-100>");
                    return;
                }
                break;
            }
            case 'a':
                if (!leitor_temp.leituraValida()){
                    Serial.println("# erro: sensores de temperatura sem leitura valida, AUTO bloqueado");
                    return;
                }
                pid.SetMode(AUTOMATIC); // Initialize() parte do output atual: sem tranco
                break;
            case 'v': {
                double v;
                if (sscanf(args, "%lf", &v) == 1){
                    vazao = constrain(v, 0.0, 100.0);
                } else {
                    Serial.println("# erro: use v <0-100>");
                    return;
                }
                break;
            }
            case 't': {
                unsigned long t;
                if (sscanf(args, "%lu", &t) == 1 && t >= 100){
                    sample_time_ms = t;
                    pid.SetSampleTime(t); // a biblioteca reescala ki/kd internamente
                } else {
                    Serial.println("# erro: use t <ms> (>= 100)");
                    return;
                }
                break;
            }
            case 'l': {
                unsigned long l;
                if (sscanf(args, "%lu", &l) == 1 && l >= 100){
                    intervalo_log_ms = l;
                } else {
                    Serial.println("# erro: use l <ms> (>= 100)");
                    return;
                }
                break;
            }
            case '?':
                imprimirAjuda();
                imprimirCabecalho();
                return;
            default:
                Serial.printf("# comando desconhecido: %s\n", linha);
                return;
        }
        Serial.printf("# ok: %s\n", linha);
        imprimirEstado();
    }

    void lerSerial(){
        while (Serial.available()){
            char c = Serial.read();
            if (c == '\r') continue;
            if (c == '\n'){
                buffer_serial[tamanho_buffer] = '\0';
                if (tamanho_buffer > 0) processarComando(buffer_serial);
                tamanho_buffer = 0;
            } else if (tamanho_buffer < sizeof(buffer_serial) - 1){
                buffer_serial[tamanho_buffer++] = c;
            }
        }
    }

    void verificarSensores(){
        if (leitor_temp.leituraValida()){
            avisou_sensor = false;
            return;
        }
        if (automatico()){
            pid.SetMode(MANUAL); // mantém output_mix na abertura atual
            Serial.println("# FALHA DE SENSOR: PID em MANUAL, abertura mantida");
        } else if (!avisou_sensor){
            Serial.println("# aviso: sensores de temperatura sem leitura valida");
        }
        avisou_sensor = true;
    }

    void registrarLog(){
        Serial.printf("%lu,%c,%.2f,%.3f,%.3f,%.3f,%.2f,%.0f,%.4f,%.4f,%.4f,%d\n",
                      millis(), automatico() ? 'A' : 'M', setpoint,
                      temp_mista, temp_quente, temp_fria, output_mix, vazao,
                      kp, ki, kd, leitor_temp.leituraValida() ? 1 : 0);
    }

    void atualizarDisplay(){
        // sobrescreve as 16 colunas em vez de display.clear(), que causa flicker
        char linha[Config::COLUNAS_DISPLAY + 1];
        snprintf(linha, sizeof(linha), "S%4.1f T%4.1f %c%3.0f ",
                 setpoint, temp_mista, automatico() ? 'A' : 'M', output_mix);
        display.setCursor(0, 0);
        display.print(linha);

        char tmp[24];
        snprintf(tmp, sizeof(tmp), "P%.3g I%.3g D%.3g                ", kp, ki, kd);
        snprintf(linha, sizeof(linha), "%s", tmp);
        display.setCursor(0, 1);
        display.print(linha);
    }
}

void setup(){
    // resistência sempre desligada neste teste
    pinMode(Config::PIN_SSR, OUTPUT);
    digitalWrite(Config::PIN_SSR, LOW);

    Serial.begin(115200);

    display.init();
    display.backlight();
    display.setCursor(0, 0);
    display.print("Teste PID mix");

    leitor_temp.begin();
    valvulas.begin();
    valvulas.atualizarValvulas(); // posição inicial definida: quente 0 %, fria 100 %, vazão fechada

    pid.SetOutputLimits(0, 100);
    pid.SetSampleTime(sample_time_ms);
    pid.SetMode(MANUAL);

    Serial.println("# Teste PID de mistura. Resistencia DESLIGADA.");
    imprimirAjuda();
    imprimirCabecalho();
}

void loop(){
    lerSerial();
    leitor_temp.atualizarTemperatura();
    verificarSensores();

    pid.Compute(); // só age em AUTOMATIC e respeita o sample time
    valvulas.atualizarValvulas();

    const unsigned long agora = millis();
    if (agora - ultimo_log >= intervalo_log_ms){
        ultimo_log = agora;
        registrarLog();
    }
    if (agora - ultimo_display >= Config::INTERVALO_DISPLAY_MS){
        ultimo_display = agora;
        atualizarDisplay();
    }
}
