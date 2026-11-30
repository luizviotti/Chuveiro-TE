#include "valve_control.h"
#include "config.h"

ControleValvula::ControleValvula(double& abertura_quente, double& vazao, uint8_t pinservo_quente, uint8_t pinservo_fria, uint8_t pinservo_vazao):
abertura_quente(abertura_quente), vazao(vazao),
_pinservo_quente(pinservo_quente), _pinservo_fria(pinservo_fria), _pinservo_vazao(pinservo_vazao)
{}

void ControleValvula::begin(){
    ESP32PWM::allocateTimer(0);
    ESP32PWM::allocateTimer(1);
    valvula_quente.attach(_pinservo_quente); //os valores empiricos máximos de abertura e fechamento ainda precisam ser testados.
    valvula_fria.attach(_pinservo_fria);
    valvula_vazao.attach(_pinservo_vazao);
}

void ControleValvula::escreverMistura(){
    //inversamente proporcional: quente em X % -> fria em (100 - X) %
    double quente = constrain(abertura_quente, 0.0, 100.0);
    valvula_quente.write(converterPIDparaAngulo(quente));
    valvula_fria.write(converterPIDparaAngulo(100.0 - quente));
}

void ControleValvula::atualizarValvulas(){
    escreverMistura();
    valvula_vazao.write(converterPIDparaAngulo(vazao)); //vazao está em %, precisa ser convertido para ângulo
}

void ControleValvula::abrirValvulaQuente(){
    abertura_quente = 100;
    escreverMistura(); //quente totalmente aberta, fria totalmente fechada
}

int ControleValvula::converterPIDparaAngulo(double PID_output){
    PID_output = constrain(PID_output, 0.0, 100.0);
    return round(PID_output * Config::ABERTURA_MAXIMA_VALVULA/100);
}
