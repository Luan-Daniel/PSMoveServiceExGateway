# Roadmap

| Fase | Versão | Objetivo | Estado |
| --- | --- | --- | --- |
| 1 | 0.1.x | Túnel transparente TCP+UDP, token, diagnóstico (probe), guias e scripts | Feito, falta validar com VDM real |
| 2 | 0.2.x | Grupos: cada host vê e controla só os dispositivos do seu grupo | Planejado |
| 3 | 0.3.x | Operação: rodar como serviço do Windows, reconexão e status, bandeja | Ideia |
| 4 | — | Criptografia do link (TLS ou chave pré-compartilhada) | Ideia |

## Fase 2: grupos (rascunho)

- Arquivo de grupos no gateway: grupo → lista de controles, HMDs e câmeras (por id ou serial), e token por grupo.
- O gateway passa a decodificar as respostas `CONTROLLER_LIST`, `TRACKER_LIST`, `HMD_LIST` (e as notificações `*_LIST_UPDATED`) e remove os dispositivos de fora do grupo.
- Pedidos que citam um dispositivo de fora do grupo (iniciar stream, resetar pose, mudar cor do LED, calibrações) recebem `RESULT_ERROR` sem chegar ao PSMoveServiceEx.
- Para decodificar e recodificar as mensagens, gerar código C a partir de `PSMoveProtocol.proto` (provável escolha: protobuf-c ou nanopb, via vcpkg).
- Pergunta em aberto: como tratar os ids. Repassar os ids originais é o mais simples; renumerar por grupo esconde dispositivos mas exige traduzir todos os pedidos e quadros UDP.
