# Guia de uso

Este guia mostra como montar o cenário com um PC de rastreamento (host A) e um ou mais PCs de VR (hosts B, C...). Vale para a versão 0.1.0.

## 1. Como funciona

| PC | O que roda | Papel |
| --- | --- | --- |
| Host A | PSMoveServiceEx + **psmsex-gateway** | Câmeras PS Eye, controles PS Move, processamento de visão e IMU |
| Host B, C... | **psmsex-client** + VDM + SteamVR (ou iVRy, etc.) | Emulação dos dispositivos de VR |

O psmsex-client ocupa, em cada host de VR, o endereço em que o PSMoveServiceEx normalmente fica (`127.0.0.1:9512`). O VDM e os outros aplicativos se conectam nele como se o serviço fosse local, e o cliente leva tudo até o gateway no host A.

Cada aplicativo aberto em cada host vira uma sessão separada no PSMoveServiceEx, exatamente como se estivesse rodando no host A.

## 2. Antes de começar

- Todos os PCs na mesma rede local (cabo é melhor; Wi-Fi 5 GHz funciona).
- Descubra o IP do host A: no host A, abra o Prompt de Comando e rode `ipconfig`. Use o "Endereço IPv4" da placa conectada à rede (ex.: `192.168.0.10`). Vale fixar esse IP no roteador (reserva DHCP) para ele não mudar.
- Escolha uma senha (token) para o gateway. Qualquer texto sem espaços serve, ex.: `sala-vr-2026`.
- O PSMoveServiceEx deve estar instalado e funcionando **no host A**. Nos hosts B/C ele **não** deve ser aberto.

## 3. Obter o programa

Use o pacote pronto `PSMoveServiceExGateway-<versão>-win64.zip` (aba *Actions* do repositório no GitHub, artefato da última build verde) ou compile seguindo [BUILD.md](BUILD.md).

Descompacte a pasta inteira em cada PC (ex.: `C:\PSMSExGateway`). O conteúdo é:

```
bin\psmsex-gateway.exe   bin\psmsex-client.exe   bin\psmsex-probe.exe
config\gateway.ini       config\client.ini
start-gateway.bat        start-client.bat        probe.bat        firewall-gateway.ps1
docs\                    README.md               CHANGELOG.md
```

## 4. Configurar o host A (gateway)

1. Abra `config\gateway.ini` no Bloco de Notas e troque `token = troque-esta-senha` pela sua senha.
2. Libere a porta no firewall (uma vez só). Clique com o botão direito no menu Iniciar, abra **Terminal (Administrador)** ou **PowerShell (Administrador)**, vá até a pasta e rode:
   ```
   cd C:\PSMSExGateway
   powershell -ExecutionPolicy Bypass -File firewall-gateway.ps1
   ```
   Confira em *Configurações > Rede e Internet* que a rede está como **Privada**; a regra não vale para redes públicas.
3. Abra o PSMoveServiceEx normalmente (pelo VDM ou direto) e confirme que as câmeras e controles aparecem.
4. Dê dois cliques em `start-gateway.bat`. A janela deve mostrar algo como:
   ```
   INFO  [gateway] listening on 0.0.0.0:9513 (TCP+UDP), PSMoveServiceEx at 127.0.0.1:9512, auth on
   ```
5. Opcional: no host A, rode `probe.bat` para confirmar que o PSMoveServiceEx local responde.

Deixe a janela do gateway aberta enquanto usar o sistema. Para parar, feche a janela ou aperte `Ctrl+C`.

## 5. Configurar cada host de VR (cliente)

1. **Feche o PSMoveServiceEx** neste PC, se estiver aberto. Se o VDM estiver configurado para abrir o serviço sozinho, desative essa opção neste PC.
2. Abra `config\client.ini` e ajuste:
   - `gateway = 192.168.0.10:9513` com o IP do host A;
   - `token =` a mesma senha do host A;
   - `group =` um nome para este PC (ex.: `host-b`). Por enquanto serve só para identificar o PC no log do gateway.
3. Dê dois cliques em `start-client.bat`. Deve aparecer:
   ```
   INFO  [client] impersonating PSMoveServiceEx on 127.0.0.1:9512 (TCP+UDP), gateway 192.168.0.10:9513, group 'host-b'
   ```
4. Dê dois cliques em `probe.bat`. O resultado esperado é:
   ```
   [ OK ] TCP connect
   [ OK ] TCP handshake    connection id 3
   [ OK ] UDP handshake    server accepted connection id 3
   [ OK ] service version  0.27.8.0
   [ OK ] controller list  2 controller(s)
   ...
   RESULT: OK
   ```
   A lista deve ser a mesma do host A.
5. Abra o VDM e o SteamVR normalmente. O VDM pode dizer que o PSMoveServiceEx "não está rodando" neste PC: isso é esperado, porque ele procura o processo `PSMoveService.exe` localmente. A conexão com os dispositivos passa pelo cliente mesmo assim.

## 6. Uso diário

Ordem recomendada:

1. Host A: PSMoveServiceEx, depois `start-gateway.bat`.
2. Hosts B/C: `start-client.bat`, depois VDM/SteamVR/iVRy.

Se o gateway ou o PSMoveServiceEx forem reiniciados, os aplicativos em B/C perdem a conexão e se comportam como fariam com um PSMoveServiceEx local reiniciado (o VDM costuma reconectar sozinho). O cliente não precisa ser reiniciado.

## 7. Opções de linha de comando

Todas as opções podem ir no `.ini` ou na linha de comando (a linha de comando ganha). Os `.bat` repassam argumentos extras, por exemplo `start-client.bat -v` para log detalhado.

**psmsex-gateway**

| Opção | Padrão | Descrição |
| --- | --- | --- |
| `--listen` | `0.0.0.0:9513` | Endereço/porta onde os clientes conectam (TCP e UDP) |
| `--psms` | `127.0.0.1:9512` | Onde está o PSMoveServiceEx |
| `--token` | vazio | Senha exigida dos clientes (vazio = sem senha) |
| `--max-sessions` | `64` | Máximo de conexões simultâneas |
| `--log-level` | `info` | `error`, `warn`, `info`, `debug`, `trace` |
| `-v` / `-q` | | Atalhos para `debug` / `warn` |

**psmsex-client**

| Opção | Padrão | Descrição |
| --- | --- | --- |
| `--gateway` | obrigatório | IP:porta do gateway no host A |
| `--listen` | `127.0.0.1:9512` | Endereço local que os aplicativos usam |
| `--token` | vazio | Mesma senha do gateway |
| `--group` | vazio | Nome do grupo deste host (só registrado nesta versão) |
| `--log-level`, `-v`, `-q` | `info` | Igual ao gateway |

**psmsex-probe**

| Opção | Padrão | Descrição |
| --- | --- | --- |
| `--server` | `127.0.0.1:9512` | Endereço a testar |
| `--timeout` | `5` | Segundos de espera |

## 8. Problemas comuns

| Sintoma | Causa provável | O que fazer |
| --- | --- | --- |
| Cliente: `cannot start: address already in use` | PSMoveService aberto neste PC, ou outro cliente já rodando | Feche o PSMoveService.exe (Gerenciador de Tarefas) e outras janelas do cliente |
| Cliente: `cannot reach gateway ... connection timed out` | IP errado, gateway fechado ou firewall do host A | Confira o IP, se o gateway está aberto e rode `firewall-gateway.ps1` no host A; teste com `Test-NetConnection 192.168.0.10 -Port 9513` no PowerShell do host B |
| Cliente: `refused the session: authentication failed` | Token diferente | Copie o mesmo `token` nos dois `.ini` |
| Cliente: `PSMoveServiceEx unavailable on gateway host` | PSMoveServiceEx fechado no host A | Abra o PSMoveServiceEx no host A |
| `probe.bat`: TCP OK, mas `UDP handshake no answer` | UDP bloqueado (firewall, antivírus, rede de convidados) | Libere UDP 9513 no host A; o script do firewall cria as duas regras |
| Gateway: `dropping datagram ... session belongs to` | O host B tem dois IPs (ex.: Wi-Fi e cabo) e o UDP sai por outro | Desative uma das placas ou use o IP da placa certa no `gateway =` |
| Movimento travando | Wi-Fi congestionado | Prefira cabo; rode `probe.bat` e veja os tempos em ms |

Para investigar, rode com `-v` (ex.: `start-gateway.bat -v`) e guarde a saída das duas janelas.

## 9. Segurança

- O token impede que outros PCs usem o gateway por acidente, mas trafega sem criptografia. Use só em rede local confiável e não exponha a porta 9513 na internet.
- O script do firewall libera a porta apenas para a sub-rede local e redes privadas.

## 10. Limitações da versão 0.1.0

- Todo host vê todos os dispositivos do host A. A separação por grupo chega na fase 2.
- Recursos do VDM que conversam com o PSMoveServiceEx por pipes nomeados ou memória compartilhada (câmeras virtuais via webcam, "Remote Devices", attachments, imagem das câmeras) só funcionam quando o VDM roda no host A.
- Calibrações e configurações de câmera devem ser feitas no host A (Config Tool ou VDM local).
