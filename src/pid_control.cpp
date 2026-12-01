#include "pid_control.h"
#include "config.h"


ControlePID::ControlePID(
    const double& kp_mix,
    const double& ki_mix,
    const double& kd_mix,
    const double& kp_heat,
    const double& ki_heat,
    const double& kd_heat,
    double& input,
    double& output_mix,
    double& output_heat,
    double& setpoint
    
):  pidControleDeValvulas(&input, &output_mix, &setpoint, kp_mix, ki_mix, kd_mix, DIRECT),
    pidControleDeResistencia(&input, &output_heat, &setpoint, kp_heat, ki_heat, kd_heat, DIRECT)
    {}


void ControlePID::begin(){
    pidControleDeResistencia.SetOutputLimits(0, 100); //100 significa potencia máxima
    pidControleDeResistencia.SetSampleTime(Config::SAMPLE_TIME_HEAT_MS); //limitado pela taxa de leitura dos DS18B20 (ver config.h)

    pidControleDeValvulas.SetOutputLimits(0, 100); //100 significa valvula quente 100% aberta, frio 100%fechada
    pidControleDeValvulas.SetSampleTime(Config::SAMPLE_TIME_MIX_MS); //limitado pela taxa de leitura dos DS18B20 (ver config.h)
}

void ControlePID::desligar(){
    pidControleDeValvulas.SetMode(MANUAL);
    pidControleDeResistencia.SetMode(MANUAL);
}    

void ControlePID::setModeHeat(){
    pidControleDeValvulas.SetMode(MANUAL);

    pidControleDeResistencia.SetMode(MANUAL);
    pidControleDeResistencia.SetMode(AUTOMATIC);
}

void ControlePID::setModeMix(){
    pidControleDeResistencia.SetMode(MANUAL);

    pidControleDeValvulas.SetMode(MANUAL);
    pidControleDeValvulas.SetMode(AUTOMATIC);
}

void ControlePID::computar(ModoOperacao modo){
    if(modo == MIX_ONLY){
        pidControleDeValvulas.Compute();
    }
    if(modo == HEAT_ASSIST){
        pidControleDeResistencia.Compute();
    }
}
