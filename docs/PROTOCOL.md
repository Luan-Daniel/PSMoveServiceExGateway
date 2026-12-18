# Protocolo do link (cliente ↔ gateway), versão 1

O link reaproveita o protocolo do PSMoveServiceEx sem alterá-lo. O gateway e o cliente só acrescentam um handshake no começo da conexão TCP.

## Protocolo do PSMoveServiceEx (referência)

- TCP 9512: quadros `[tamanho: 4 bytes big-endian][protobuf]`. Cliente → serviço: `Request`; serviço → cliente: `Response`.
- Logo após aceitar a conexão, o serviço envia `Response{type=CONNECTION_INFO, result_connection_info{tcp_connection_id}}`.
- UDP 9512: o cliente manda um `DeviceInputDataFrame` com o `connection_id` recebido. O serviço associa aquele endereço UDP à sessão, responde com **1 byte** (`1` aceito, `0` recusado) e passa a enviar `DeviceOutputDataFrame` (pose dos dispositivos) para lá, em datagramas de 504 bytes.
- O `connection_id` começa em 0; como é proto3, o valor 0 não aparece no protobuf.

Campos usados pelo gateway/cliente (de `PSMoveProtocol.proto`): `Response.type = 1`, `Response.result_connection_info = 20`, `ResultConnectionInfo.tcp_connection_id = 1`, `DeviceInputDataFrame.connection_id = 1`.

## TCP do link (porta 9513)

Para cada conexão de aplicativo recebida em `127.0.0.1:9512`, o cliente abre uma conexão TCP com o gateway e envia `HELLO`:

| Bytes | Campo | Valor |
| --- | --- | --- |
| 4 | magic | `PSGW` |
| 1 | versão | `1` |
| 1 | mensagem | `1` (HELLO) |
| 2 | tamanho do token (BE) | 0 a 256 |
| 2 | tamanho do grupo (BE) | 0 a 64 |
| n | token | UTF-8, sem NUL |
| m | grupo | UTF-8, sem NUL |

O gateway valida o token, abre a própria conexão com o PSMoveServiceEx e só então responde `HELLO_ACK`:

| Bytes | Campo | Valor |
| --- | --- | --- |
| 4 | magic | `PSGW` |
| 1 | versão | `1` |
| 1 | mensagem | `2` (HELLO_ACK) |
| 1 | status | `0` ok, `1` versão não suportada, `2` token errado, `3` PSMS indisponível, `4` HELLO malformado |
| 1 | reservado | `0` |

Com status diferente de 0 o gateway fecha a conexão. Com status 0, os bytes seguintes nas duas direções são o protocolo TCP do PSMoveServiceEx, quadro a quadro, sem alteração. O gateway espera o HELLO por até 5 s.

## UDP do link (porta 9513)

- Cada sessão do cliente tem um socket UDP próprio (porta efêmera) apontado para `gateway:9513`.
- O cliente encaminha para o gateway, sem alteração, os datagramas que o aplicativo manda para `127.0.0.1:9512`, escolhendo a sessão pelo `connection_id`.
- O gateway escolhe a sessão pelo `connection_id`, confere que o datagrama vem **do mesmo IP** da conexão TCP da sessão e o repassa ao PSMoveServiceEx por um socket UDP próprio da sessão.
- As respostas do PSMoveServiceEx (o byte de aceite e os `DeviceOutputDataFrame`) voltam pelo mesmo caminho até o endereço UDP do aplicativo.

Como gateway e cliente leem o `connection_id` na `CONNECTION_INFO` antes de repassá-la, o primeiro datagrama do aplicativo sempre encontra a sessão.

## Mudanças previstas

A fase 2 (grupos) vai acrescentar filtragem das listas de dispositivos e dos pedidos de stream no gateway. O formato do HELLO já carrega o grupo; se for preciso mudar o formato, a versão do link sobe para 2 e o gateway responde `status 1` a clientes antigos.
