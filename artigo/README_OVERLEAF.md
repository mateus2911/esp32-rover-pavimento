# Artigo CBA 2026 - Guia para Overleaf e Checklist de Pendências

Este diretório contém o manuscrito em LaTeX no **template oficial do XXVI Congresso Brasileiro de Automática (CBA 2026 / SBA)** (`ifacconf.cls` + `ifacconf.bst`), estruturado conforme o PDF `Trabalho_Final_Robótica.pdf` e as orientações do quadro do Prof. Dr. André Luiz Carvalho Ottoni (limite máximo de **6 páginas**).

## O que já está pronto agora
* **1. Introdução** (4 parágrafos, revisão bibliográfica com 15 referências verificadas, foco em buracos no pavimento de faculdade)
* **2. Fundamentação Teórica** (tração diferencial 4WD, Ponte H L298N, microcontrolador ESP32-S3, câmera VGA OV7670, sensor ultrassônico, display OLED/multímetro e métricas gerais de avaliação)
* **3. Metodologia (parte de hardware):**
  * **Fig. 1:** diagrama das 6 etapas metodológicas
  * **Fig. 2:** diagrama de blocos do hardware real com a ESP32-S3
  * **3.1 Seleção de Materiais (Tabela 1):** todos os 16 itens reais da montagem
  * **3.2 Projeto Eletrônico (Tabela 2):** mapeamento completo dos 21 GPIOs da ESP32-S3 + alimentação Li-Ion 12 V
  * **3.3 Montagem Mecânica:** chassi de acrílico 4WD, 4 motores DC, suporte da ESP32-S3 e disposição dos sensores

## Como abrir no Overleaf
1. Acesse [overleaf.com](https://www.overleaf.com/) -> **New Project** -> **Upload Project**.
2. Envie o arquivo **`CBA2026_Rover_Overleaf.zip`**.
3. Confirme que o **Main document** é `artigo_rover_pavimento.tex` e o compilador é **pdfLaTeX**.

## O que ficou como `\pendente{...}`
1. **Autores:** nomes completos e e-mails do restante do grupo (Mateus de Oliveira Silveira já preenchido).
2. **IA e Software (Resumo, Intro §3, Fund. Teórica 2.3, Tabela 1 e Seção 3.4):** como a IA e o firmware/controle foram implementados na ESP32-S3 (ou servidor externo), dataset usado e bibliotecas.
3. **Montagem (Seção 3.3):** dimensões reais (cm), massa (g) e ângulo final da câmera OV7670.
4. **Cenário do Câmpus (Seção 3.5):** descrição do pavimento/maquete onde o robô foi testado.
5. **Resultados (Seção 4) e Conclusão (Seção 5):** métricas reais na Tabela 3, foto do robô + detecção/gráfico na Fig. 3, **link do vídeo no YouTube** (até 3 min) e os 2 primeiros parágrafos da Conclusão.
