# Artigo CBA 2026 - Guia para Overleaf e Checklist de Pendências

Este diretório contém o manuscrito em LaTeX no **template oficial do XXVI Congresso Brasileiro de Automática (CBA 2026 / SBA)** (`ifacconf.cls` + `ifacconf.bst`), estruturado conforme o PDF `Trabalho_Final_Robótica.pdf` e as orientações do quadro do Prof. Dr. André Luiz Carvalho Ottoni (limite máximo de **6 páginas**).

## O que já está pronto agora
* **Resumo e Abstract (inglês):** completos com a arquitetura TinyML embarcada (`MobileNetV1 α=0,25 INT8`), dados reais (`709` imagens do conjunto `split`), uso de memória e resultados.
* **1. Introdução e 2. Fundamentação Teórica:** revisão bibliográfica completa com 17 referências verificadas (incluindo TensorFlow Lite Micro e MobileNets), tração diferencial 4WD, Ponte H L298N, ESP32-S3, OV7670, sonar, OLED e TinyML INT8 com métricas de avaliação.
* **3. Metodologia:**
  * **Fig. 1:** diagrama atualizado das 6 etapas metodológicas com TinyML e dataset `split`.
  * **Fig. 2:** diagrama de blocos do hardware e software embarcado na ESP32-S3 (21 GPIOs e tarefa TinyML no Core 0).
  * **3.1 e 3.2 (Tabelas 1 e 2):** lista completa de hardware/software (PlatformIO, `Chirale_TensorFlowLite`, painel web, Colab) e pinagem real dos 21 GPIOs.
  * **3.4, 3.5 e 3.6:** firmware dual-core FreeRTOS sem servidor externo, pipeline assíncrono RGB565 para `int8`, descrição do conjunto `split` (`485` treino / `112` validação / `112` teste) e protocolo de testes.
* **4. Resultados e 5. Conclusão:**
  * **Fig. 3:** gráfico comparativo (`MobileNetV1 INT8`, `MobileNetV2 INT8` e `YOLO11n-cls`) e matriz de confusão do modelo embarcado no teste cego (`n = 112`).
  * **Tabela 3:** métricas consolidadas de vídeo (`4,13 FPS`, `0 FB-OVF`), ocupação de RAM/Flash (`21,9%` / `48,8%`), precisão, revocação, F1 e AUC-ROC (`0,950`).
  * **Conclusão:** síntese dos resultados, limitações observadas em campo e trabalhos futuros.

## Como abrir no Overleaf
1. Acesse [overleaf.com](https://www.overleaf.com/) -> **New Project** -> **Upload Project**.
2. Envie o arquivo **`CBA2026_Rover_Overleaf.zip`**.
3. Confirme que o **Main document** é `artigo_rover_pavimento.tex` e o compilador é **pdfLaTeX**.

## O que ainda está marcado com `\pendente{...}`
1. **Autores (cabeçalho):** preencher `Integrante 2`, `Integrante 3`, `Integrante 4` e respectivos e-mails (`@aluno.ufop.edu.br`).
2. **Montagem Mecânica (Seção 3.3):** inserir dimensões externas reais (cm), massa total (g) e ângulo final de inclinação da câmera OV7670.
3. **Cenário do Câmpus (Seção 3.5):** confirmar o local exato da coleta no câmpus ICEA/UFOP e as condições de iluminação.
4. **Medições em Bancada (Tabela 3):** preencher autonomia/tensão da bateria Li-Ion 12 V, erro médio do sonar (ou `N/A` se mantido desligado) e latência média da inferência na ESP32-S3 (`ms` medidos no Monitor Serial).
5. **Vídeo Demonstrativo (Seção 4):** substituir `[PENDENTE: https://youtu.be/INSERIR_LINK]` pelo link real do vídeo no YouTube (até 3 min).
