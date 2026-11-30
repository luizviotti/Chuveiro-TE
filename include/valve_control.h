#ifndef VALVE_CONTROL_H
#define VALVE_CONTROL_H

#include <Arduino.h>
#include <ESP32Servo.h>

/**
 * @brief Classe que agrupa operações para controle das válvulas do chuveiro
 *
 * Cada válvula de mistura tem seu próprio servo. Ambos são comandados pelo mesmo
 * output do PID de mistura, de forma inversamente proporcional: quanto mais a
 * válvula quente abre, mais a fria fecha.
 */
class ControleValvula{

    private:

        Servo valvula_quente;   ///< Servo motor da válvula de água quente
        Servo valvula_fria;     ///< Servo motor da válvula de água fria
        Servo valvula_vazao;    ///< Servo motor que controla a abertura da válvula de vazão

        double& abertura_quente; ///< Abertura da válvula quente em % (a fria recebe 100 - abertura_quente)
        double& vazao;

        uint8_t _pinservo_quente;
        uint8_t _pinservo_fria;
        uint8_t _pinservo_vazao;

        /**
         * @brief Escreve a posição das válvulas quente e fria a partir de abertura_quente
         */
        void escreverMistura();

    public:
        /**
         * @brief Construtor da classe de controle de válvula
         */
        ControleValvula(double& abertura_quente, double& vazao, uint8_t pinservo_quente, uint8_t pinservo_fria, uint8_t pinservo_vazao);

        /**
         * @brief Setup dos servo motores e alocação de PWM no esp
         */
        void begin();
        
        /**
         * @brief atualiza a posição das valvulas a cada loop
         */
        void atualizarValvulas();

        /**
         * @brief Abre por completo a válvula quente (e fecha por completo a fria)
         */
        void abrirValvulaQuente();

        /**
         * @brief Converte output PID para angulo correspondente no registro motorizado. Apenas esqueleto do método, necessário testar empiricamente primeiro para definir conversões.
         */
        static int converterPIDparaAngulo(double PID_output);
};


#endif
