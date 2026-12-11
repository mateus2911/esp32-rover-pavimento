# Artigo CBA 2026 - Guia para Overleaf

Este diretório contém o manuscrito final em LaTeX no **template oficial do XXVI Congresso Brasileiro de Automática (CBA 2026 / SBA)** (`ifacconf.cls` + `ifacconf.bst`), estruturado conforme o PDF `Trabalho_Final_Robótica.pdf` e as orientações do Prof. Dr. André Luiz Carvalho Ottoni (limite máximo de **6 páginas**, fechado em **5 páginas**).

## Status: Completo (sem pendências)
* **Autores e Instituição:** todos os 6 integrantes (`Mateus de Oliveira Silveira`, `Lucas dos Anjos Camelo`, `Gabriel da Cunha Torres`, `Luis Filipe Mendes Nogueira`, `Pedro Alves De Paula` e `Franklin Liesner Tomich`) com e-mails `@aluno.ufop.edu.br`.
* **Resumo e Abstract (inglês):** completos com a arquitetura TinyML embarcada (`MobileNetV1 α=0,25 INT8`), cenário no segundo andar do Bloco D do ICEA/UFOP, `480 ms` de inferência, memória (`21,9%` RAM / `48,8%` Flash), `4,13 FPS` e métricas no conjunto `split`.
* **1. Introdução e 2. Fundamentação Teórica:** revisão com 17 referências verificadas, tração diferencial 4WD, Ponte H L298N, ESP32-S3, OV7670, OLED e métricas TinyML INT8.
* **3. Metodologia:**
  * **Fig. 1:** diagrama das 6 etapas metodológicas.
  * **Fig. 2:** arquitetura de hardware e software embarcado na ESP32-S3 (20 GPIOs e Core 0).
  * **Fig. 3:** diagrama esquemático do circuito completo (bateria Li-Ion 3S-2P 18650, carregador, chave ON/OFF, voltímetro/amperímetro, regulador 12 V para 5 V, ponte H L298N, motores DC, ESP32-S3, OLED e OV7670).
  * **Tabelas 1 e 2 + Seção 3.3:** componentes, pinagem de 20 GPIOs, firmware dual-core FreeRTOS (arena adaptativa SRAM/PSRAM), cenário do Bloco D (2º andar, ICEA/UFOP) e hiperparâmetros completos de treino e quantização INT8.
* **4. Resultados, 4.1 Limitações e 5. Conclusão:**
  * **Fig. 4 e Tabela 3:** desempenho no teste cego (`n = 112`), matriz de confusão, `480 ms` de inferência no Monitor Serial, autonomia registrada como não medida em ensaio contínuo, limitações práticas (corrente alta dos motores, cenário restrito e falhas muito grandes) e link real do vídeo no YouTube.

## Como abrir no Overleaf
1. Acesse [overleaf.com](https://www.overleaf.com/) -> **New Project** -> **Upload Project**.
2. Envie o arquivo **`CBA2026_Rover_Overleaf.zip`**.
3. Confirme que o **Main document** é `artigo_rover_pavimento.tex` e o compilador é **pdfLaTeX**.
