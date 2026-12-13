# Portal local de configuração

No firmware de produção, mantenha o botão de rede pressionado por 12 segundos.
O evento chama `config_portal_open()`, que acorda a tarefa do portal. A placa
interrompe as tarefas de operação, desliga as sete saídas de bombas (HIGH no
MCP23017) e os relés de pulso, limpa as solicitações interrompidas e mantém as
operações paradas até reiniciar. Esperas longas de bombas e pulsos são
interrompíveis; as tarefas confirmam a parada antes de concluir o desligamento.

O fluxo bloqueia novas tentativas de conexão em `wifi.cpp`, para o cliente MQTT
e os reports ESP-NOW e desconecta a rede atual. O Wi-Fi passa exclusivamente
para `WIFI_AP`, sem STA. Conecte-se ao AP aberto com o ID da placa, por exemplo
`laundryctrl-14C19F4429B4`, e abra:

- `http://laundryctrl-14C19F4429B4.local` (mDNS com o ID real da placa);
- `http://192.168.4.1` se o cliente não resolver mDNS.

A página está embutida no firmware e funciona sem internet. Carrega os quatro
cadastros Wi-Fi (habilitação, SSID e senha), os limites de corrente de operação
e repouso de lavagem/secagem e os sete timers de bombas, em milissegundos.
Os limites de corrente mantêm a escala numérica do firmware de fábrica.
Broker, certificados, pareamento, pulsos e estágio de fábrica não são editados.

`Salvar e reiniciar` valida tudo antes de gravar uma cópia em arquivo temporário
e substituir `/lfs/sys/factory.bin`. As alterações passam a valer no reboot.
`Sair sem salvar` apenas reinicia. Fechar a página não retoma a operação: o AP
e o estado de manutenção permanecem até um reinício explícito. Se a abertura
do AP falhar, a operação permanece parada; outro evento do botão permite
tentar novamente.

API local: `GET /api/config`, `POST /api/config`, `POST /api/restart`. POSTs
exigem o `X-Config-Token` recebido no GET da sessão. Não há CORS nem dependências
externas. O servidor escuta no endereço do AP.

Validação sem hardware:

```sh
python3 test/config_portal/run_host.py
python3 test/config_portal/run_stop.py
node test/config_portal/run_ui.js
```

Na placa, confira o desligamento elétrico das saídas durante uma dosagem,
a ausência de reconexões STA, o acesso por mDNS/IP e a persistência dos valores
após salvar e reiniciar.
