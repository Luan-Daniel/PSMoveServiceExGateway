# Testes recomendados

Cada build traz aqui a lista de testes para validá-la. Os testes automáticos rodam com `ctest` (e no GitHub Actions); os manuais precisam do equipamento real.

## Build 0.1.0

### Automáticos (`ctest`)

| Teste | O que cobre |
| --- | --- |
| `test_pb` | Leitura de varint e campos protobuf, `CONNECTION_INFO` (inclusive id 0, que o proto3 omite), `connection_id` do UDP, entradas malformadas |
| `test_framer` | Montagem de quadros de 4 bytes + corpo: byte a byte, vários num pacote, quadro grande demais |
| `test_link` | HELLO/HELLO_ACK: ida e volta, dados parciais, magic, versão e tamanhos inválidos, comparação de token |
| `test_cli` | Opções curtas/longas, `--config` com `.ini`, prioridade da linha de comando |
| `test_e2e` | 3 aplicativos falsos → cliente → gateway → PSMS falso no mesmo processo: handshake TCP, handshake UDP, cada aplicativo recebe só os próprios quadros UDP, pedidos TCP ida e volta; token errado é recusado; PSMS desligado fecha a conexão do aplicativo; nenhum handle vazado |

Resultado esperado: `100% tests passed`.

### Manuais

Use um host A (com PSMoveServiceEx, câmeras e controles) e pelo menos um host B. Anote o resultado de cada um (ok/falhou e a saída das janelas em caso de falha).

| Id | Onde | Passos | Resultado esperado |
| --- | --- | --- | --- |
| T-01 | B | `bin\psmsex-client.exe --version` e `--help`; o mesmo com gateway e probe | Mostram `0.1.0` e a lista de opções |
| T-02 | A | Com o PSMoveServiceEx aberto, rodar `probe.bat` | `RESULT: OK`, com os controles, câmeras e HMDs que o Config Tool mostra |
| T-03 | A | `start-gateway.bat` com o token trocado | Linha `listening on 0.0.0.0:9513 ... auth on`, sem erros |
| T-04 | A | `firewall-gateway.ps1` como Administrador; em B, `Test-NetConnection <IP-de-A> -Port 9513` | Script diz "liberada"; `TcpTestSucceeded : True` |
| T-05 | B | Com o PSMoveService fechado, `start-client.bat` | Linha `impersonating PSMoveServiceEx on 127.0.0.1:9512` |
| T-06 | B | `probe.bat` | `RESULT: OK` e a mesma lista do T-02; gateway mostra `hello ok, group 'host-b'` e `UDP bound to` |
| T-07 | B | Token diferente no `client.ini`, reiniciar o cliente e rodar `probe.bat` | Probe falha; cliente mostra `refused the session: authentication failed`; gateway mostra `wrong token` |
| T-08 | B | Fechar o PSMoveServiceEx em A, rodar `probe.bat` em B; reabrir e repetir | Primeiro: cliente mostra `PSMoveServiceEx unavailable on gateway host`. Depois: `RESULT: OK` sem reiniciar gateway nem cliente |
| T-09 | B | Abrir o PSMoveService.exe em B e depois `start-client.bat` | O script avisa e não inicia (porta ocupada) |
| T-10 | B | **Teste principal.** Com o cliente rodando, abrir o VDM em B | O VDM lista os controles/HMD do host A e mostra a pose mudando ao mover os controles |
| T-11 | B | SteamVR em B com o driver do VDM | Controles rastreados no SteamVR; sem travadas perceptíveis em 5 min de uso |
| T-12 | B | Cronometrar com `probe.bat` em A e em B | Diferença de poucos ms entre os tempos de "controller list" |
| T-13 | B + C | Cliente e VDM em dois hosts ao mesmo tempo | Os dois funcionam; o gateway mostra duas sessões com grupos diferentes |
| T-14 | B | Outro cliente do PSMS (ex.: iVRy), se usar | Funciona como com o PSMoveServiceEx local |
| T-15 | A | Fechar o gateway com `Ctrl+C` com clientes conectados | Gateway encerra (`stopped`); em B os aplicativos perdem a conexão e o cliente continua aberto |

Se o T-10 falhar, guarde a saída de `start-gateway.bat -v` e `start-client.bat -v` e o log do VDM: é o resultado que decide se o plano sem fork funciona.
