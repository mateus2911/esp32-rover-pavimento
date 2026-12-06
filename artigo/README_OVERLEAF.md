# Artigo CBA 2026 - Guia para Overleaf e Checklist de Pendências

Este diretório contém o manuscrito em LaTeX no **template oficial do XXVI Congresso Brasileiro de Automática (CBA 2026 / SBA)** (`ifacconf.cls` + `ifacconf.bst`), estruturado conforme o PDF `Trabalho_Final_Robótica.pdf` e as orientações do quadro do Prof. Dr. André Luiz Carvalho Ottoni (limite máximo de **6 páginas**).

---

## Como abrir no Overleaf (1 clique)

1. Acesse [overleaf.com](https://www.overleaf.com/) -> **New Project** -> **Upload Project**.
2. Envie o arquivo **`CBA2026_Rover_Overleaf.zip`** (já empacotado nesta pasta).
3. No menu do Overleaf, confirme que o **Main document** é `artigo_rover_pavimento.tex` e o compilador é **pdfLaTeX**.
4. Clique em **Recompile**.

---

## Checklist do que falta preencher (`\pendente{...}`)

Todos os pontos que ainda dependem da finalização do robô, do treinamento final do modelo YOLO ou dos dados do grupo estão marcados com o macro `\pendente{...}` (aparecem destacados em vermelho no PDF). Basta buscar por `\pendente` no arquivo `artigo_rover_pavimento.tex`:

1. **Identificação dos Autores:**
   - Nomes completos dos demais integrantes do grupo (Mateus de Oliveira Silveira já preenchido) e e-mails institucionais de todos.
2. **Abstract e Resumo:**
   - 1 frase (em inglês e em português) com os números finais dos experimentos (`mAP@50`, Precisão, Revocação, FPS e latência).
3. **Seção 3.1 - Tabela 1 (`tab:materiais`):**
   - Confirmar modelo exato da Ponte H (`L298N`, `TB6612FNG` ou `DRV8833`), motores DC, tipo de chassi (2WD/4WD) e bateria dos motores.
4. **Seção 3.4 - Montagem:**
   - Dimensões físicas reais do robô (cm), massa total (g), material do suporte da câmera e ajustes finais.
5. **Seção 3.5 - Cenário do Câmpus e Dataset:**
   - Descrição do trecho do pavimento da faculdade (ou maquete) usado, total final de imagens rotuladas (com e sem buraco), divisão treino/validação/teste e ferramenta de rotulagem (ex.: Roboflow/CVAT).
6. **Seção 4 - Resultados:**
   - Preencher os valores reais na **Tabela 3** (`tab:resultados`).
   - Substituir a caixa placeholder da **Fig. 4** (`fig:prototipo_deteccao`) por uma imagem lado a lado com: (a) foto do robô montado no pavimento da faculdade e (b) print da interface Web detectando um buraco em tempo real.
   - Inserir o **link do vídeo no YouTube** (até 3 minutos, requisito obrigatório do professor).
7. **Seção 5 - Conclusão (Parágrafo 2):**
   - Completar a síntese crítica com os resultados experimentais finais.

---

## Antes de gerar o PDF final para o Moodle (até 08/12/2026 às 20:00)

- Confirme que não sobrou nenhuma ocorrência de `\pendente` no texto.
- Verifique no PDF compilado que o artigo tem **no máximo 6 páginas**.
- Nomeie o PDF final com os nomes dos integrantes, conforme solicitado nas observações do trabalho.
