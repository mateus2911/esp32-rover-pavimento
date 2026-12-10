# IA — Coleta de Dados e Treinamento do Modelo

## Fluxo Recomendado

1. **Coleta no Campus:** Dirija o carrinho pelo pavimento da faculdade usando a interface Web e clique em **Capturar Frame** (ou ative gravação automática) para salvar imagens reais em `ai/dataset/raw/`.
2. **Rotulagem:** Suba as imagens para ferramentas como [Roboflow](https://roboflow.com/) ou CVAT e anote as classes:
   - `rachadura`
   - `buraco`
   - `desnivel` (opcional)
3. **Treinamento (Google Colab com GPU gratuita):**
   Treine um modelo leve **YOLOv8n** ou **YOLO11n** com resolução `320` ou `416` (compatível com o stream da OV2640):
   ```python
   from ultralytics import YOLO

   model = YOLO("yolo11n.pt")
   model.train(data="data.yaml", epochs=80, imgsz=320, batch=16)
   model.export(format="onnx", imgsz=320, simplify=True)
   ```
4. **Deploy no Notebook:**
   Copie o arquivo `best.onnx` gerado para `ai/models/pavement_yolov8n.onnx` (ou ajuste `ROVER_MODEL_PATH` no `.env`).

---

## Fluxo TinyML Embarcado na ESP32-S3 (Branch `tinyml-esp32`, Sem Backend)

Para rodar a inferência **direto dentro da ESP32-S3-WROOM-1** (sem notebook/backend):

1. **Treinamento no Google Colab:** abra [Treino_TinyML_ESP32.ipynb](Treino_TinyML_ESP32.ipynb) (ou rode localmente `python ai/train_tinyml_esp32.py --dataset-dir ... --export-firmware`).
2. **Dataset:** aceita pastas `com_falha`/`sem_falha` (ou `com_buraco`/`sem_buraco` de `03_dataset_catalogado`), arquivos `.zip` novos e/ou combinação automática com `dataset_classificado_yolo_250.zip`, mantendo separação temporal sem vazamento entre treino e validação.
3. **Exportação:** o notebook quantiza em **INT8 (TFLite Micro)**, valida compatibilidade com a ESP32-S3 e gera `tinyml_model_v2.h` (`MobileNetV2 α=0.35`, PSRAM) e `tinyml_model_v1.h` (`MobileNetV1 α=0.25`, Lite/sem PSRAM).
4. **Deploy na placa:** copie os `.h` para `firmware/rover_esp32/` e grave com `pio run -d firmware -e esp32-s3-wroom-1 -t upload`.
