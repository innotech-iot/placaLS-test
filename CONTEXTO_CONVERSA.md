# Contexto da conversa — placaLS

Resumo das sessões em 13/12/2026 e 14/12/2026. Este documento registra os pedidos, decisões,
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

## SCT013 e estado físico das máquinas — 14/12/2026

O usuário esclareceu que a disponibilidade das máquinas deve ser determinada
por leitura analógica de corrente com SCT013. Os campos `operating` e `idle`
de `factory_file.conf.machines.{washing,dryer}.current_conf` são dados em **mA**.
Pediu código e documentação da implementação em inglês e uma análise sobre
calibração no firmware de fábrica.

Referência lida, sem alterações:
`~/Downloads/laundryctrl (2)/laundryctrl/lib/sct013`.

Mapeamento implementado:

- GPIO4 preservado para o botão de rede e abertura do portal após 12 s.
- GPIO1 usado provisoriamente para corrente da lavagem, pois está livre no código.
- GPIO7 usado para corrente da secagem.
- Os pinos ficam em `lib/sct013/sct013.h`. A mudança de mapeamento no firmware
  não muda a ligação física do sensor na placa atual. Validar na revisão futura.

Arquivos novos:

- `lib/sct013/sct013.h` e `sct013.cpp`: monitor analógico em tarefa dedicada.
- `lib/sct013/sct013_logic.h` e `sct013_logic.c`: cálculo RMS e classificação.
- `lib/sct013/README.md`: operação, pinos, limitações e análise de calibração.
- `test/sct013/run_host.py`, `run_integration.py` e `run_factory.py`.

Funcionamento:

- Usa `analogReadMilliVolts()`, sem dependência de EmonLib. Remove a média da
  janela para eliminar a componente DC e calcula corrente RMS em mA.
- Cada canal tem uma janela de aquisição de 200 ms. Entre amostras, há
  `delayMicroseconds(200)`, além do tempo de conversão ADC.
- Limites são copiados de `factory_file` após carregamento das configurações.
  Os dois canais recebem uma leitura inicial antes da recuperação do histórico
  em `machine_setup()`. Alterações pelo portal entram em vigor após reinício.
- Corrente >= `operating`: solicita ocupada; corrente <= `idle`: solicita livre.
  Entre os limites, mantém o estado e cancela uma transição pendente.
- Transições exigem pelo menos 1000 ms entre leituras que sustentem a mudança.
  A primeira leitura válida classifica imediatamente; início entre os limites
  é considerado ocupado.
- Janelas com saturação, polarização fora da faixa ou amostras insuficientes
  são inválidas. Leituras com mais de 2000 ms também são inválidas.
- Leitura inválida, tarefa indisponível ou configuração `operating <= idle`
  bloqueia a disponibilidade da máquina.
- Um SCT desconectado que mantenha polarização plausível não é necessariamente
  detectado por essas verificações; isso precisa de teste no circuito real.

Integração:

- `IN_read_state()` retorna validade e estado da mesma amostra protegida,
  evitando consultas inconsistentes durante atualizações concorrentes.
- `IN_is_activated()` consulta o monitor para entradas analógicas em modo físico.
  Na ausência de leitura válida, retorna ocupado para impedir liberação.
- A espera pela partida usa `IN_read_state()`: leitura inválida não confirma
  que a máquina iniciou.
- `machine_setup()` agora inicia com `software_mode = false`. Isso também faz
  as entradas digitais usarem hardware por padrão. Simulação explícita por
  MQTT continua disponível, inclusive para os estados analógicos.
- Ações MQTT e o worker verificam disponibilidade física antes de aceitar ou
  executar um novo pedido, além do histórico. Ocupação/leitura inválida usa
  a rejeição existente `-3`.
- Portal e configuração MQTT de fábrica exigem inteiros sem sinal e
  `operating > idle`. A configuração de fábrica valida os canais fornecidos
  antes de aplicar alterações, evitando atualização parcial em caso de erro.
- A interface do portal agora identifica os campos de corrente como mA.

### Intervalo da tarefa SCT013

Foi explicado que o `vTaskDelay(1)` original liberava a CPU por **um tick** após
cada canal; não significava medir as máquinas a cada 1 ms. Com duas janelas
de 200 ms, cada canal era atualizado aproximadamente a cada 400 ms.

O usuário perguntou sobre trocar por `vTaskDelay(pdMS_TO_TICKS(100))`. A resposta
foi que essa pausa, aplicada após cada canal, aumenta o ciclo para aproximadamente
600 ms, sem alterar o cálculo RMS dentro das janelas. A confirmação de mudança
pode ficar um pouco mais lenta, mas o intervalo continua abaixo do timeout de
leitura de 2000 ms. Esses tempos dependem também do escalonamento.

**Estado conferido no código ao atualizar este contexto:**
`sct013_read_task_()` já contém `vTaskDelay(pdMS_TO_TICKS(100))` após cada canal.
Preservar essa alteração. A documentação `lib/sct013/README.md` ainda menciona
aproximadamente 400 ms e precisa ser ajustada se for usada como referência do
intervalo atual.

Durante a janela de aquisição, `delayMicroseconds()` mantém a tarefa ocupada.
Foi mencionada a possibilidade futura de ADC contínuo com DMA para reduzir
esse uso de CPU e manter amostragem regular; isso não foi implementado.

### Calibração: análise e limites

- Os limites de operação/repouso em mA não calibram a conversão tensão/corrente.
- Há ganhos independentes por canal, definidos por
  `SCT013_WASHING_AMPS_PER_VOLT` e `SCT013_DRYER_AMPS_PER_VOLT`.
- Ambos usam **21.05 como valor provisório**, copiado do exemplo fornecido.
  Não é uma calibração validada para esta placa, modelo de SCT ou implementação.
- Antes do uso em produção, comparar cada canal com um instrumento de referência
  sob carga estável, em vários níveis, e ajustar:
  `new_gain = old_gain * reference_ma / measured_ma`.
- A calibração de tensão do ADC não determina relação do SCT, resistor de carga
  ou ganho do circuito analógico. A remoção da polarização DC é automática.
- Não foi aplicado o corte fixo de ruído de 100 mA do exemplo, pois poderia
  eliminar corrente real em repouso.
- Foi recomendado um fluxo de calibração de fábrica por canal, com ganhos
  persistentes por dispositivo quando a variação do conjunto exigir isso.
  **Esse fluxo não foi implementado**: depende de confirmar sensor, circuito
  e ligação dos pinos em bancada.
- `factory_file_t` e sua versão binária foram preservados. Se forem adicionados
  ganhos persistentes, usar arquivo de calibração versionado separado ou migração
  explícita. O loader atual reformata configurações incompatíveis; simplesmente
  acrescentar campos à struct pode causar perda das configurações existentes.

### Validação realizada nesta implementação

Os nove scripts passaram durante o trabalho:

```sh
python3 test/sct013/run_host.py
python3 test/sct013/run_integration.py
python3 test/sct013/run_factory.py
python3 test/config_portal/run_host.py
python3 test/config_portal/run_stop.py
node test/config_portal/run_ui.js
python3 test/dosing/run_host.py
python3 test/dosing/run_transport.py
python3 test/dosing/run_mqtt.py
```

- Cobertura nova: RMS, remoção de DC, escala em mA, histerese, confirmação de
  transições, roteamento físico/simulado, polarização inválida, leituras antigas,
  falha de criação de tarefa e validação das configurações de corrente.
- O teste de parada também verifica que um sinal ativo inválido não confirma
  partida e que a espera respeita o timeout de 15 segundos.
- As compilações de fábrica e produção passaram durante a implementação.
  Após o último ajuste de consulta consistente de estado/validade, produção
  foi recompilada com sucesso: RAM 85.004 bytes (25,9%), flash 1.425.577 bytes
  (45,3%). Permanecem warnings anteriores do projeto.
- `FIRMWARE_RUN` foi restaurado para `PROD_FW`.
- Os testes e builds acima antecedem a constatação da pausa atual de 100 ms.
  Esta atualização do contexto não executou novamente testes ou compilações.
- Não houve upload, gravação de eFuse ou teste físico do SCT013 nesta sessão.
  Ainda faltam validar precisão, ruído, desconexão do sensor e ciclos completos
  de lavagem/secagem no hardware adequado.

## Último pedido

O usuário pediu para atualizar o arquivo indicado no primeiro prompt,
`CONTEXTO_CONVERSA.md`, incluindo a implementação SCT013 e a discussão posterior
sobre o intervalo da tarefa. Este documento foi atualizado para esse fim.

## Revisão das regras de negócio e correções — 14/12/2026

O usuário esclareceu os comportamentos que devem ser preservados:

- Não se configura manualmente o MAC da dosing na instalação. O pareamento
  permanece disponível; o primeiro cadastro válido é salvo. Após reboot, o
  mesmo MAC pode receber nova confirmação de pareamento. Uma dosing sem report
  válido e online não autoriza operação.
- Não é necessário repetir a inicialização MQTT após falha de certificado.
- Se mDNS falhar no AP de manutenção, o técnico usa `192.168.4.1`.

Foram corrigidos os demais pontos da análise:

- `machine_verify_boot()` mantém o histórico busy pausado enquanto a leitura
  física de corrente for inválida. Corrente ativa válida permite retomada;
  repouso válido limpa o ciclo. As bombas também aguardam report online da dosing.
- Solicitações pendentes são descartadas após reboot. Um histórico free não
  executa um pedido da inicialização anterior.
- Aceite MQTT exige free, ausência de erro, desbloqueio, corrente disponível e
  dosing respondendo. O worker verifica novamente as condições antes de iniciar.
- Novo `machine_submit_request()` valida e salva etapas e solicitação sob o
  mesmo mutex. O pedido permanece pendente durante a partida e é limpo junto
  com a transição para busy. O resultado de sucesso só é enviado após salvar.
- Respostas novas: `-6` para bloqueio e `-7` para falha ao armazenar o pedido.
  Uma condição alterada durante o parsing, detectada na validação final, usa `-3`.
- Qualquer erro de máquina impede novas operações e manda desligar as sete
  saídas de bombas e ambos os relés. Pulsos verificam falhas entre esperas de
  até 20 ms; esse intervalo não garante o tempo elétrico de desligamento.
- Perda da dosing ou da corrente válida durante dosagem desliga as saídas antes
  de persistir o erro. Falhas de escrita no MCP também entram em erro.
- Falhas de persistência e de aquisição do mutex entram em erro. O histórico
  passa a ser salvo em temporário e substituído por rename, preservando o arquivo
  anterior quando a substituição falha. O formato binário foi preservado.
- O callback compara o tópico completo. Comandos de simulação de corrente e
  entradas ficam desativados em produção; o caminho de fábrica foi preservado.
- O mock de integração SCT013 passou a definir `pdMS_TO_TICKS`, mantendo a pausa
  real de 100 ms do monitor.

Correção da análise inicial: não havia erro no índice das bombas concluídas.
`MACHINE_STAGE_1` vale zero; o teste com persistência real confirmou a marcação
e a ausência de repetição das bombas já registradas como concluídas.

Testes novos: `test/machine/run_business.py` e `run_topics.py`, documentados em
`test/machine/README.md`. Incluem retomada, rejeições, parada em erro, falhas
durante acionamento, concorrência na submissão, mutex e preservação do histórico.

Limites: o histórico não armazena os milissegundos já executados de uma bomba
interrompida por queda de energia. Uma bomba ainda não registrada como concluída
pode executar novamente seu tempo configurado na retomada busy válida. Os testes
usam hardware simulado; continuam pendentes as validações físicas já descritas.

Validação final desta revisão: os nove scripts anteriores e os dois novos
passaram, incluindo 19 cenários no teste de negócio. A compilação de produção
passou com RAM de 85.004 bytes (25,9%) e flash de 1.424.585 bytes (45,3%).
Permanecem warnings anteriores de enums e funções não utilizadas.
`git diff --check` não apontou problemas. `FIRMWARE_RUN` continua `PROD_FW`.
Não houve upload, teste físico, gravação de eFuse ou commit.

## Validação de certificados e chaves MQTT — 14/12/2026

O usuário pediu para verificar e integrar `check_broker_file` tanto na conexão
quanto no recebimento das credenciais do firmware de fábrica. As funções não
tinham chamadas. A função antiga de chave privada apenas conferia marcadores e
caracteres e aceitava conteúdo inválido; também rejeitava PKCS#8, formato usado
pela chave bootstrap do projeto.

Implementado:

- `is_valid_certificate()` exige PEM completo e parse de todos os certificados
  do bundle, rejeitando blocos inválidos ou texto externo inesperado.
- `is_valid_private_key()` usa o parser Mbed TLS e verifica a correspondência
  entre partes pública e privada. Suporta PKCS#8, PKCS#1 RSA e SEC1 EC sem senha.
  Um teste mostrou que apenas fazer parse não rejeitava uma chave EC com partes
  inconsistentes; a checagem adicional passou a rejeitá-la.
- `is_valid_certificate_key_pair()` verifica certificado cliente versus chave.
  O header ganhou proteção de linkage C/C++.
- `mqtt_connection()` valida CA, certificado, chave e par antes de inicializar
  o cliente, tanto em produção (LittleFS descriptografada) quanto na fábrica
  (bootstrap embutido). PEMs embutidos são copiados usando os símbolos start/end
  para buffers terminados; `embed_files` não garantia o NUL necessário.
- `broker_recv_doc()` valida índice, JSON, tipo/tamanho e NUL embutido antes da
  gravação. Quando o outro documento já chegou, descriptografa-o e verifica o
  par. Aceita chegada de certificado antes da chave ou na ordem inversa.
- Recebimento grava criptografado em temporário e substitui por rename. Flags
  só mudam após sucesso. Rejeições e falhas preservam os arquivos anteriores.
- O handler MQTT monta fragmentos em ordem e só entrega mensagens completas.
  Rejeita offsets incoerentes, payload acima de 4096 bytes, tópico acima do
  buffer e NUL bruto no payload. O envelope JSON completo também deve caber
  nos 4096 bytes, além do limite individual de documento menor que 4096 bytes.

Documentação em inglês: `lib/MQTT/README.md`. As funções validam estrutura e
consistência das chaves; não verificam confiança, hostname, revogação ou datas.
A autenticação do servidor continua no cliente TLS e a do cliente no broker.

Teste novo: `python3 test/broker/run_host.py`. Compila Mbed TLS real a partir dos
fontes locais do ESP-IDF, gera credenciais temporárias via OpenSSL e executa os
validadores, conexão/handler MQTT e callback reais. AES, MQTT e filesystem são
simulados nas fronteiras; não há acesso a placa, eFuse ou broker real. O teste
também confirmou a consistência dos PEMs bootstrap do repositório sem imprimi-los.
Cobertura inclui formatos RSA/EC, pares incorretos, chave EC inconsistente,
documentos malformados, duas ordens de chegada, fragmentação, limites, NUL e
falhas de gravação/rename.

Os 12 scripts passaram. AddressSanitizer, UndefinedBehaviorSanitizer e
LeakSanitizer passaram no teste novo; a execução precisou ser autorizada fora do
sandbox porque LeakSanitizer falhou inicialmente sob ptrace. O Mbed TLS nativo
local é 3.6.3; os headers do target são 3.6.6 e ambas as compilações passaram.

Builds:

- Produção: RAM 85.012 bytes (25,9%), flash 1.442.869 bytes (45,9%).
- Fábrica: RAM 89.732 bytes (27,4%), flash 1.414.453 bytes (45,0%).
- Fábrica foi compilada usando configuração/header e diretório de build em
  `/tmp/placals-broker-factory-*`, sem mudar `lib/fw_run/fw_run.h` nem substituir
  o binário principal de produção.

Continuam warnings anteriores. Sem upload, teste TLS real, gravação de eFuse ou
commit. `FIRMWARE_RUN` permanece `PROD_FW`.
