# Contexto da conversa — placaLS

Resumo da sessão em 13/12/2026. Este documento registra os pedidos, decisões,
implementações e limites de validação para permitir continuar o trabalho.
Não é uma transcrição literal da conversa.

## Projeto e preferências

- Workspace: `/home/ton618/Documents/PlatformIO/Projects/placaLS`.
- PlatformIO, ESP32-S3 DevKitC-1, framework Arduino, plataforma `espressif32@8.0.0`.
- Comunicação em português.
- O usuário pediu para analisar `lib/MQTT/mqtt.c` antes de escrever código e
  seguir seu estilo: `snake_case`, constantes em maiúsculas, indentação de
  quatro espaços, chaves como `if(err){`, retornos antecipados, buffers fixos
  inicializados e macros para funções privadas `static inline`.
- Preferência por executar o trabalho autorizado sem confirmações rotineiras.
- A configuração original de `lib/fw_run/fw_run.h` é `FIRMWARE_RUN PROD_FW`.

## AES-128, eFuse e certificados MQTT

Pedido: criar uma biblioteca AES-128, gerar uma chave aleatória e gravá-la na
eFuse apenas se os 16 bytes lidos forem todos zero. Depois, carregar os
certificados da LittleFS e descriptografá-los com essa chave em `mqtt.c`.

Implementação:

- `lib/aes128/aes128.h`, `aes128.c` e `README.md`.
- AES-128-GCM com nonce aleatório e autenticação.
- API: `aes128_key_init()`, `aes128_save_file()`, `aes128_load_file()`.
- Reserva `USER_DATA / EFUSE_BLK3` da ESP32-S3; chave nos primeiros 128 bits.
- Uma chave existente diferente de zero é reutilizada. Antes de uma primeira
  gravação, o bloco inteiro de 256 bits deve estar vazio, porque a codificação
  Reed-Solomon não permite programar o mesmo bloco incrementalmente.
- A gravação na eFuse é permanente. O bloco não pode ser compartilhado com
  MAC customizado ou outros dados. A chave permanece legível pelo software.
- O callback de provisionamento em `lib/MQTT/callback.cpp` salva CA,
  certificado e chave privada criptografados em `/lfs/broker/`.
- O firmware de fábrica usa os certificados bootstrap embutidos; o de produção
  lê e descriptografa os documentos da LittleFS.
- `FACTORY_MODE` passou a depender de `FIRMWARE_RUN`, em vez de ser definido
  incondicionalmente em `mqtt.c`.
- Corrigido o prefixo `/lfs/` duplicado na leitura dos arquivos.
- Removidos logs que imprimiam credenciais e o payload recebido pelo callback.
- Arquivos PEM antigos em texto puro precisam passar novamente pelo
  provisionamento. Não há fallback para texto puro.
- O README da biblioteca descreve o formato do arquivo e limites dos buffers.

Compilações de fábrica e produção passaram na etapa de AES. A configuração
de produção foi restaurada. Nenhuma eFuse foi gravada e nenhum firmware foi
enviado à placa nesta sessão.

## Controller ESP-NOW da dosadora

Referência fornecida pelo usuário:
`/home/ton618/ldry_dosing/ldry_dosing`.

Foram examinados os componentes `pairing`, `pairing/test`, `ETP`, `sys`,
`sys_report.h`, `controller_sim` e o PDF `Controladora das bombas.pdf`.
O projeto de referência foi lido, sem alterações.

Requisitos:

- Esta placa é o controller.
- Persistir o MAC da dosadora em `/lfs/dosing/dosing.bin`.
- Criar esse arquivo com seis bytes `0xFF` quando ausente.
- Aceitar um dispositivo novo somente quando todos os bytes forem `0xFF`.
- Pedir report a cada 10 segundos para monitorar o estado.
- Os acionamentos físicos existentes do MCP23017 alimentam as entradas OP da
  dosadora. O pareamento/report não deve acionar bombas por conta própria.

Implementação:

- `lib/ETP/etp.h` e `etp.c`: transporte compatível com o formato da dosadora,
  usando o canal atual da STA durante operação normal.
- Rotas: pareamento `0x1984`, report `0x2084`.
- Chave de aplicação: seis bytes `0x77`, como no projeto de referência.
- Broadcast sem criptografia de enlace, preservando o protocolo original.
- Frame de 200 bytes, marcador com os seis primeiros bytes de `SMARTLY`
  (`SMARTL`), CRC-16 e validação da chave/versão/tamanho.
- O MAC físico recebido pelo ESP-NOW é encaminhado e validado, além do MAC
  informado dentro do payload.
- `lib/dosing/dosing.h`, `dosing.c` e `README.md`.
- API principal: `dosing_init()`, `dosing_get_state()` e `dosing_pause()`.
- Inicialização em `wifi_init()`, com LittleFS montada e Wi-Fi STA iniciado.
- MAC gravado antes de confirmar pareamento, usando temporário e rename.
- Após cadastrado, somente o mesmo MAC recebe confirmação de reconexão.
  Outra dosadora é rejeitada. Um arquivo inválido não reabre o cadastro.
- Report solicitado a cada 10 s, inclusive após reboot e durante períodos
  offline. Online somente após report válido; offline após 30 s sem report.
- O último report permanece em RAM quando offline; não é persistido.
- `dosing_get_state()` retorna uma cópia protegida por mutex: MAC, pareado,
  online, validade/instante do report e o report completo.
- Report de 36 bytes: corrente, OP1–OP4, alerta, bombas, corte, reset,
  válvula, status, modo e MAC da dosadora.
- A busca da dosadora original cobre canais 1 a 11; usar rede nesses canais.
- O PDF mostra OP1–OP4 como entradas optoacopladas da dosadora, nos GPIOs
  11, 12, 13 e 14. O acionamento do controller continua no MCP existente.

Testes: `test/dosing/run_host.py` e `run_transport.py` passaram.
Compilação ESP32-S3 passou. Comunicação real entre duas placas ainda pendente.

## Validação de ações e report ao servidor

Pedido adicional: só aceitar `/action/req` quando houver dosadora configurada
e respondendo. Trocar `aux-board` por `dosing` no status e reportar todos os
campos recebidos.

Implementação:

- Em `lib/MQTT/callback.cpp`, para lavagem e secagem:
  - `result: -9` se não houver dosadora configurada/acessível pelo estado local;
  - `result: -10` antes do primeiro report ou quando estiver offline por timeout.
- Rejeições acontecem antes de alterar estágios ou gravar uma solicitação.
- Preservadas as demais validações de JSON, máquina ocupada e pedido pendente.
- O arquivo correto de serviço é `lib/MQTT/mqtt_services.c`.
- `peripherals.aux-board` foi substituído por `peripherals.dosing`, objeto com
  `mac`, `paired`, `online`, `report-valid`, `last-report-ms` e `report`.
- `last-report-ms` é tempo desde o boot do controller, não timestamp Unix.
- `report` é `null` antes da primeira resposta. Depois contém `s_mac`,
  `status`, `mode`, `io.input` (`i`, `opx`, `alert_n`) e `io.output`
  (`pumps`, `pumps_cut`, `fail_rst`, `valve`).
- Quando offline, preserva o report anterior com `online: false`.
- Corrente não finita é serializada como `null`.
- Corrigida uma aspa ausente em `firmware-version` que invalidava o JSON.
- Construção dos buffers passou a verificar truncamento com `snprintf`.

Teste `test/dosing/run_mqtt.py` passou, usando ArduinoJson e as funções reais
de ação/report com hardware simulado. Compilação ESP32-S3 passou.

## Portal gráfico pelo botão de 12 segundos

Pedido: aproveitar o evento de pressão de 12 s em `lib/button/button.c` para
abrir um servidor com interface gráfica e os valores atuais das configurações
de fábrica. Editar apenas Wi-Fi, correntes e timers de bombas; não o broker.

Correção explícita do usuário, que prevalece sobre a proposta inicial:

- Ao entrar no portal, parar a operação e desativar as bombas.
- Desconectar o Wi-Fi atual.
- Não permitir que `wifi.cpp` volte a conectar.
- Usar exclusivamente modo AP, sem AP+STA.
- Usar mDNS com o ID real da placa.

Durante a implementação o usuário apontou que a chamada a
`config_portal_open()` já existia, mas sua implementação ainda faltava.
A função e o servidor foram concluídos depois disso.

Arquivos principais:

- `lib/config_portal/config_portal.h` e `config_portal.cpp`.
- `lib/config_portal/config_settings.hpp` e `config_settings.cpp`.
- `lib/config_portal/README.md`.
- `html/config.html`, embutido pelo `platformio.ini`.

Fluxo final:

1. No firmware de produção, `config_portal_init()` é chamado após
   `prod_setup()` em `src/main.cpp` e cria uma tarefa dedicada.
2. O evento do botão chama `config_portal_open()`, que notifica essa tarefa.
3. A manutenção é marcada ativa e novos callbacks MQTT são ignorados.
4. A reconexão de `wifi.cpp` é bloqueada; o MQTT é parado.
5. `machines_finish()` solicita parada cooperativa, aguarda as duas tarefas
   confirmarem, desliga as sete saídas de bombas e os relés, limpa solicitações
   e históricos de operação e mantém as tarefas suspensas.
6. Esperas longas de bombas e pulsos foram divididas em trechos interrompíveis
   de até 20 ms. Não se apaga mais uma tarefa arbitrariamente enquanto ela
   pode estar segurando mutex ou manipulando arquivos.
7. Os reports/pareamentos da dosadora são pausados.
8. O portal adquire o mutex de Wi-Fi, desconecta a STA e seleciona `WIFI_AP`.
9. Abre AP sem senha, com o ID da placa como SSID, IP `192.168.4.1`, e publica
   HTTP por mDNS no hostname correspondente ao mesmo ID.
10. A operação só retorna após reboot explícito. Fechar a página não retoma
    as máquinas nem a conexão STA.

Acesso, substituindo pelo ID real:

- Rede AP: `laundryctrl-14C19F4429B4` (exemplo).
- `http://laundryctrl-14C19F4429B4.local`.
- Alternativa: `http://192.168.4.1`.

Interface:

- Página em português, responsiva, sem recursos externos.
- Quatro redes, com habilitação, SSID e senha atual preenchidos; senha
  inicialmente mascarada e botão para mostrar/ocultar.
- Correntes de operação/repouso de lavagem e secagem, na mesma escala numérica
  do firmware de fábrica. Não se presumiu unidade em amperes.
- Sete timers, em milissegundos.
- `Salvar e reiniciar` valida e grava; `Sair sem salvar` apenas reinicia.
- Broker, certificados, pareamento, pulsos e estágio de fábrica preservados.
- Pelo menos uma rede habilitada; comprimentos de SSID/senha validados em
  bytes; correntes e timers inteiros sem sinal de 32 bits.
- API: `GET /api/config`, `POST /api/config`, `POST /api/restart`.
- POSTs exigem `X-Config-Token` obtido no GET da sessão. Respostas sem cache.
- Servidor vinculado ao IP do AP.
- Falhas ao abrir o portal mantêm as operações paradas; outro evento de 12 s
  permite tentar novamente.

Persistência e ajustes relacionados:

- `factory_file_save_copy()` adicionado a `lib/factory_data/factory_conf.*`.
- Salvamento usa `/lfs/sys/factory.tmp` e rename para substituir
  `/lfs/sys/factory.bin`, sem aplicar parcialmente os campos em RAM.
- `factory_file_save()` também passou a usar essa persistência.
- O timer de uma bomba passou a ser buscado pelo número da bomba, não pela
  posição dela na lista de acionamento da etapa.
- `wifi_config_stop_reconnect()` trava a reconexão; `wifi_config_lock()`
  aguarda o trabalho anterior de Wi-Fi e mantém o mutex durante o portal.
- `mqtt_stop()` adicionado; `dosing_pause()` impede reports e novos eventos
  enquanto a placa estiver em manutenção.

## Validações executadas

Comandos de testes que passaram na versão mais recente:

```sh
python3 test/config_portal/run_host.py
python3 test/config_portal/run_stop.py
node test/config_portal/run_ui.js
python3 test/dosing/run_host.py
python3 test/dosing/run_transport.py
python3 test/dosing/run_mqtt.py
```

- Portal: função de abertura/notificação, ordem de manutenção, AP exclusivo,
  identidade mDNS, leitura dos valores, validação, token da sessão, salvamento
  atômico, preservação de campos e saída sem salvar.
- Operação: interrupção durante pulso longo, saídas desativadas após confirmação
  dos workers, pedidos limpos e evento do botão após 12 s.
- Interface: JavaScript real executado em harness Node com DOM/fetch simulados,
  preenchimento, submissão, erros, senhas e saída sem salvar.
- ESP-NOW/MQTT: persistência, exclusividade do MAC, reconexão, reports, formato
  binário, guardas de ações e JSON completo.
- Última compilação de produção: sucesso, RAM 84.660 bytes (25,8%), flash
  1.411.117 bytes (44,9%). Restam warnings já presentes no projeto.

O comando `pio` em `/home/ton618/.local/bin/pio` falhou por ausência do módulo
Python. O executável funcional é:

```sh
/home/ton618/.platformio/penv/bin/pio run
```

Ele precisou de execução autorizada fora do sandbox para gravar os arquivos de
controle em `~/.platformio`. Não foi executado upload.

Tentativas de screenshot no Firefox headless falharam com
`Could not find profile folder`. Portanto, não foi feita inspeção visual real
em navegador; a interface teve validação de sintaxe e de comportamento por
DOM simulado. Os arquivos de preview temporários ficam em `/tmp`, se existirem.

## Pendências e cuidados para continuar

- Validar na placa o desligamento elétrico das saídas durante operação real.
- Testar pareamento/report ESP-NOW com as duas placas, incluindo timeout e reboot.
- Confirmar ausência de reconexão STA durante o AP de manutenção.
- Testar mDNS/IP em celular e computador, além da persistência após reboot.
- Confirmar geração/leitura física da chave eFuse e provisionamento criptografado
  antes de uso em produção. BLK3 deve estar realmente reservado.
- O portal foi integrado ao firmware de produção. O fluxo original do firmware
  de fábrica continua separado; o portal não é inicializado nele.
- Não foram criados commits, feitos deploys, uploads ou gravações de eFuse.
- Já havia alterações de arquivos ZIP no workspace: `laundryaaa.zip` e
  `ldryctrl.zip` removidos, e `laundryctrl.zip` não rastreado. Não desfazer nem
  incluir essas alterações sem pedido do usuário.
- As alterações desta sessão também permanecem no workspace, sem commit.

## Último pedido

O usuário pediu para salvar o contexto da conversa em um arquivo `.md`.
Este arquivo, `CONTEXTO_CONVERSA.md`, atende a esse pedido.
