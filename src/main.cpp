#include "fw_run.h"

#if FIRMWARE_RUN == PROD_FW
#include "prod_setup.hpp"
#else
#include "fac_setup.hpp"
#endif

#include "IOs.h"
#include "LittleFS.h"

#include "led.h"
#include "clock.h"

#include "sct013.h"

void invalid_state_mode();

// void setup(){
//     /** 1. Initialize GPIOs/MCP23017 */
//     IOs_start();

//     if(!clock_init()){
//         printf("fail to init clock\n\n");
//     }

//     /** 2. Initialize littlefs. If fail: blink led (Toggle state in 3s) */
//     if(!LittleFS.begin(true, "/lfs", 10, "littlefs")){
//         invalid_state_mode();
//     }

//     led_init();

// #if FIRMWARE_RUN == PROD_FW
//     prod_setup();
// #else
//     fac_setup();
// #endif
// }

// void loop(){
// #if FIRMWARE_RUN == FAC_FW
//     fac_loop();
// #else
//     vTaskDelete(NULL);
// #endif
// }

// void invalid_state_mode(){
//     __loop__ {
//         OUT_activate(LED_FEEDBACK);
//         __delay__(3000);
//         OUT_deactivate(LED_FEEDBACK);
//         __delay__(3000);
//     }
// }

#include "EmonLib.h"

extern EnergyMonitor emon1;
extern double calibracao;

void setup() {
  Serial.begin(115200);
  delay(500);

#if defined(ESP32)
  analogReadResolution(12);
  analogSetPinAttenuation(PINO_SENSOR, ADC_11db); // faixa ~0 a 3.3V
#endif

  emon1.current(PINO_SENSOR, calibracao);

  Serial.println();
#if MODO_CALIBRACAO
  Serial.println("=== SCT-013 | MODO CALIBRACAO ===");
  verificaPolarizacao();
  Serial.print("Constante inicial: ");
  Serial.println(calibracao, 3);
  Serial.println("Digite a corrente REAL (A) medida com o alicate e tecle Enter.");
#else
  Serial.println("=== SCT-013 | MODO OPERACAO ===");
  verificaPolarizacao();
  Serial.print("Calibracao: ");
  Serial.println(calibracao, 3);
  Serial.print("Tensao da rede: ");
  Serial.print(TENSAO_REDE, 0);
  Serial.println(" V");
  ultimoTempo = millis();
#endif
  Serial.println();
}

void loop() {
#if MODO_CALIBRACAO
  modoCalibracao();
#else
  modoOperacao();
#endif
}

/*

/home/ton618/.platformio/packages/tool-esptool/esptool \
    --chip esp32s3 \
    --baud 460800 \
    write-flash \
    0x0000 .pio/build/esp32-s3-devkitc-1/bootloader.bin \
    0x8000 .pio/build/esp32-s3-devkitc-1/partitions.bin \
    0x80000 .pio/build/esp32-s3-devkitc-1/firmware.bin


curl -X POST http://192.168.4.1/conf/wifi/networks \
  -H "Content-Type: application/json" \
  -d '{"net":1,"ssid":"EtaDaSa_2.4","pswd":"etasamdani"}'

curl -X POST http://192.168.4.1/conf/broker \
  -H "Content-Type: application/json" \
  -d '{"host":"192.168.0.9","port":1883,"tls":0}'


curl -X POST http://192.168.4.1/conf/wifi/confirm

laundryctrl-14C19F4429B4/config/pumps/timers
subscribe in topic: laundryctrl-14C19F4429B4/config/current
subscribe in topic: laundryctrl-14C19F4429B4/config/confirm
subscribe in topic: laundryctrl-14C19F4429B4/broker/res/ca
subscribe in topic: laundryctrl-14C19F4429B4/broker/res/certificate
subscribe in topic: laundryctrl-14C19F4429B4/broker/res/key

*/
