# Artigo CBA 2026 - Guia para Overleaf e Checklist de Pendências

Este diretório contém o manuscrito em LaTeX no **template oficial do XXVI Congresso Brasileiro de Automática (CBA 2026 / SBA)** (`ifacconf.cls` + `ifacconf.bst`), estruturado conforme o PDF `Trabalho_Final_Robótica.pdf` e as orientações do quadro do Prof. Dr. André Luiz Carvalho Ottoni (limite máximo de **6 páginas**).

## O que já está pronto agora
* **Autores e Instituição:** todos os 6 integrantes do grupo (`Mateus de Oliveira Silveira`, `Lucas dos Anjos Camelo`, `Gabriel da Cunha Torres`, `Luis Filipe Mendes Nogueira`, `Pedro Alves De Paula` e `Franklin Liesner Tomich`) com e-mails `@aluno.ufop.edu.br`.
* **Resumo e Abstract (inglês):** completos com a arquitetura TinyML embarcada (`MobileNetV1 α=0,25 INT8`), cenário no segundo andar do Bloco D do ICEA/UFOP (`709` imagens do conjunto `split`), memória e resultados.
* **1. Introdução e 2. Fundamentação Teórica:** revisão bibliográfica completa com 17 referências verificadas (incluindo TensorFlow Lite Micro e MobileNets), tração diferencial 4WD, Ponte H L298N, ESP32-S3, câmera OV7670, display OLED e métricas de avaliação.
* **3. Metodologia:**
  * **Fig. 1:** diagrama atualizado das 6 etapas metodológicas com TinyML e dataset `split` (Bloco D, ICEA/UFOP).
  * **Fig. 2:** diagrama de blocos do hardware e software embarcado na ESP32-S3 (20 GPIOs alocados e tarefa TinyML no Core 0).
  * **3.1 e 3.2 (Tabelas 1 e 2):** lista completa de hardware/software e pinagem real dos 20 GPIOs.
  * **3.4, 3.5 e 3.6:** firmware dual-core FreeRTOS com alocação adaptativa da *Tensor Arena* em SRAM/PSRAM, descrição do pavimento do segundo andar do Bloco D do ICEA/UFOP e todos os parâmetros de treinamento (2 estágios, *batch*, taxa de aprendizado, *augmentation*, balanceamento e quantização INT8).
* **4. Resultados, 4.1 Limitações e 5. Conclusão:**
  * **Fig. 3:** gráfico comparativo (`MobileNetV1 INT8`, `MobileNetV2 INT8` e `YOLO11n-cls`) e matriz de confusão do modelo embarcado no teste cego (`n = 112`).
  * **Tabela 3:** métricas consolidadas de vídeo (`4,13 FPS`, `0 FB-OVF`), ocupação de RAM/Flash (`21,9%` / `48,8%`), precisão, revocação, F1 e AUC-ROC (`0,950`), registrando autonomia como não medida em ensaio contínuo.
  * **Limitações Observadas:** queda de tensão / desligamento da ESP32-S3 sob corrente alta dos motores, cenário restrito ao Bloco D (2º andar), dificuldade em falhas muito grandes no piso e restrições operacionais.

## Como abrir no Overleaf
1. Acesse [overleaf.com](https://www.overleaf.com/) -> **New Project** -> **Upload Project**.
2. Envie o arquivo **`CBA2026_Rover_Overleaf.zip`**.
3. Confirme que o **Main document** é `artigo_rover_pavimento.tex` e o compilador é **pdfLaTeX**.

## O que ainda está marcado com `\pendente{...}`
1. **Medição no Serial (Tabela 3):** tempo médio de inferência por quadro na ESP32-S3 (`[PENDENTE: XX ms (medir no Serial)]`).
2. **Vídeo Demonstrativo (Seção 4):** substituir `[PENDENTE: https://youtu.be/INSERIR_LINK]` pelo link real do vídeo no YouTube (até 3 min).
