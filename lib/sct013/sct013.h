#ifndef __libsct013_sct013_h__
#define __libsct013_sct013_h__

/*
  ===========================================================
   ESCOLHA O MODO AQUI EMBAIXO (#define MODO_CALIBRACAO):
     1 = modo CALIBRAÇÃO  (descobre a constante do seu sensor)
     0 = modo OPERAÇÃO    (mede corrente, potência e energia)
  ===========================================================

  FLUXO:
  1. Deixe MODO_CALIBRACAO em 1 e grave o código.
  2. Ligue uma carga resistiva conhecida (chuveiro, ferro, secador...)
     e meça a corrente real com um alicate amperímetro.
  3. No Serial Monitor (115200 baud, "Nova linha") digite a corrente real
     (ex: 4.35) e tecle Enter. O programa calcula a NOVA CONSTANTE.
  4. Copie a constante para CALIBRACAO_INICIAL.
  5. Mude MODO_CALIBRACAO para 0 e grave de novo. Pronto!

  Comandos no modo calibração:
    4.35     -> corrente REAL medida (calibra automaticamente)
    k 60.6   -> define a constante manualmente

  ATENÇÃO: só UM condutor (fase ou neutro) dentro do sensor!
*/

// ===================== CONFIGURAÇÃO =====================
#define MODO_CALIBRACAO 1   // 1 = calibração | 0 = operação

// Pino do sensor
#define PINO_SENSOR 4


// Constante de calibração (valor inicial / valor final após calibrar)
//  - SCT-013-000 (100A/50mA) com burden de 33R -> 2000 / 33 = 60.6
//  - SCT-013-030 (30A/1V, burden interno)      -> 30.0
//  - SCT-013-020 (20A/1V, burden interno)      -> 20.0
#define CALIBRACAO_INICIAL 21.05

// Parâmetros de medição
#define AMOSTRAS 1480  // amostras por leitura do calcIrms

// Parâmetros do modo operação
#define TENSAO_REDE  220.f   // 127 ou 220 V
#define LIMIAR_RUIDO 0.10f    // abaixo disso considera 0 A
#define INTERVALO_MS 1000
// ========================================================

#ifdef __cplusplus
extern "C" {
#endif

void verificaPolarizacao();
double mediaIrms();
void limpaBuffer();
void processaComando(const char *_cmd);
void modoCalibracao();
void modoOperacao();

#ifdef __cplusplus
}
#endif

#endif // __libsct013_sct013_h__
