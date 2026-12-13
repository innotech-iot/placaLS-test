# Controller da dosadora

`dosing_init()` é chamado por `wifi_init()`, depois de iniciar o Wi-Fi STA e
com a LittleFS já montada. O MAC do controller aparece no console; informe
esse MAC no portal de pareamento da dosadora.

O arquivo `/lfs/dosing/dosing.bin` contém exatamente os seis bytes do MAC
da dosadora. Se não existir, é criado com `FF FF FF FF FF FF`. Somente esse
valor permite cadastrar um dispositivo novo. Depois, requisições do mesmo
MAC recebem confirmação para permitir reconexão, e outros MACs são ignorados.
A gravação usa um arquivo temporário e rename antes de confirmar. Arquivos
com tamanho incorreto ou MAC inválido causam erro de inicialização; não são
substituídos por FF. Para trocar a dosadora, restaure deliberadamente os seis
bytes FF ou remova o arquivo com o firmware parado.

O protocolo é compatível com `ldry_dosing/components/ETP` e `sys_report_t`:
rotas `0x1984` e `0x2084`, chave de aplicação com seis bytes `0x77`, broadcast,
frame de 200 bytes e report de 36 bytes. Além dos campos do protocolo, o MAC
real recebido pelo ESP-NOW deve coincidir com o MAC cadastrado. O controller
transmite e anuncia o canal STA atual, sem mudar o canal do Wi-Fi/MQTT.
A busca de pareamento da dosadora original percorre canais 1 a 11, portanto
use uma rede Wi-Fi nesses canais. Broadcast não usa criptografia de enlace,
como no projeto de origem.

Depois de cadastrado, pede report a cada 10 segundos, inclusive após reiniciar
e durante períodos offline. Somente um report válido marca a dosadora online.
Após 30 segundos sem report, marca offline; um report posterior recupera o
estado online. O cadastro e o último report são preservados em memória durante
a perda de comunicação. O último report não é persistido na flash.

`dosing_get_state()` copia uma fotografia protegida por mutex: MAC, pareado,
online, validade/instante do último report e os dados de corrente, OP1–OP4,
bombas, alerta, corte, reset, válvula, status e modo. `report_valid` indica que
já houve um report nesta inicialização; consulte também `online` para saber
se ainda está recente. O console registra reports e transições online/offline.

O PDF `Controladora das bombas.pdf` mostra OP1–OP4 como entradas optoacopladas
da dosadora nos GPIOs 11, 12, 13 e 14. Os acionamentos físicos continuam pelo
MCP23017 do controller, usando o fluxo existente em `machine_run.c`; o
pareamento e os reports não escrevem nas saídas nem acionam bombas.

O MQTT `/action/req` exige dosadora pareada para lavagem e secagem: retorna
`result: -9` sem cadastro e `result: -10` antes do primeiro report ou quando
o report perdeu a validade por timeout. A solicitação só é gravada depois
dessa verificação e das demais validações existentes.

O status MQTT contém `peripherals.dosing`, substituindo `aux-board`: `mac`,
`paired`, `online`, `report-valid`, `last-report-ms` (milissegundos desde o
boot do controller) e `report`. Este último é `null` antes da primeira resposta;
depois contém `s_mac`, `status`, `mode` e `io.input` / `io.output` com todos os
campos recebidos. Quando offline, o último report permanece disponível com
`online: false`. Corrente não finita é serializada como `null`.

Validação no host (sem rádio ou hardware):

```sh
python3 test/dosing/run_host.py
python3 test/dosing/run_transport.py
python3 test/dosing/run_mqtt.py
```

Em duas placas: informe na dosadora o MAC impresso pelo controller, pareie,
confira o MAC salvo, reinicie o controller e confirme os reports a cada 10 s.
Desligue a dosadora por 30 s para conferir offline e religue para conferir a
recuperação. Tente parear outra dosadora para verificar a rejeição.
