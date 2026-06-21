# CameraWebServer4: Streaming Otimizado para ESP32-CAM

Este projeto é uma versão altamente **otimizada** do clássico esboço `CameraWebServer` da Espressif. Diferente das versões padrão (como o `CameraWebServer3`) que incluem reconhecimento facial e pesada interface web, a **versão 4** foca exclusivamente em **capturar e enviar imagens via Wi-Fi com a maior velocidade possível**.

## 1. Estrutura do Projeto

O projeto é composto por arquivos principais que trabalham juntos:
*   `CameraWebServer4.ino`: O "cérebro", responsável pela configuração inicial da câmera (`esp32_camera.h`) e conexão ao Wi-Fi.
*   `app_httpd.cpp`: O servidor web leve que lida com a transmissão real dos dados via HTTP/MJPEG.
*   `camera_index.h`: Uma página HTML extremamente leve (67 bytes) codificada em hexadecimal para servir como página de inicio quando o usuário acessa o IP diretamente.

## 2. Como funciona a Otimização?

A principal diferença entre este código e uma versão padrão é que removemos todo o **processamento de imagem**, focando apenas na transferência:
*   **Sem Reconhecimento Facial:** Não gastamos ciclos da CPU processando algoritmos complexos (IA) para buscar rostos.
*   **Zero Conversão de RGB para JPEG:** Em versões "pesadas", a câmera captura uma imagem, o ESP32 converte ela para RGB para fazer análise e depois compõe um novo JPEG. Aqui, pegamos o JPEG já formatado pelo sensor e enviamos diretamente para as placas de Wi-Fi (DMA).
*   **Interface Sem Botões:** Removemos arquivos `.css` ou scripts pesados. A página inicial serve apenas para renderizar o vídeo em tela cheia, liberando mais RAM na memória do chip.

## 3. Visão Geral e Fluxos de Dados 📊

Aqui estão os fluxogramas visuais do projeto dentro do VS Code:

### Mapeamento dos Arquivos
```mermaid
graph TD
    subgraph Hardware [Hardware ESP32-CAM]
        HW_WiFi[Wi-Fi 802.11]
        HW_Cam[Sensor OV2640]
        MCU[(Microcontrolador R32)]
    end

    subgraph Codebase [Linguagem C++]
        Main([CameraWebServer4.ino])
        Server[app_httpd.cpp]
        HTML[<br>camera_index.h<br>(HTML Hexadecimal)]
    end

    HW_Cam -->|Dados em Pixels| MCU
    HW_WiFi <-->|Pacotes /80| MCU
    
    Main --> Setup[Configuração de Pins]
    Main --> WiFi_Conn[Conexão Wi-Fi]
    Main --> StartHTTP[__startServer__]

    Server --> Handler[Rotas: /stream & /capture]
    
    StartHTTP --> Handler
    HTML --> ServeHTML[Lida com Rota raiz /\]
```

### Fluxo de Acesso do Usuário
O que acontece quando você digita o IP no navegador?
```mermaid
sequenceDiagram
    participant Browser as Navegador (Chrome/Firefox)
    participant Server as Servidor Web (app_httpd.cpp)
    participant Cam as Câmera Sensor
        
    
    note over Browser: Acessar IP
    Browser->>+Server: GET / (Raiz do site)
    activate Server
    
    alt Modo Otimizado (Novo)
        Server-->>Browser: Serve 67bytes HTML (camera_index.h)
        Browser->>Browser: Renderiza <img src="/stream" width="100%">
        
    else Modo Padrão (WebServer3)
        Server-->>Browser: Servir .css, JS e Imagens pesadas (+5kb)
    end
    
    note over Browser: Requisição de Vídieo contínuo
    Browser->>+Server: GET /stream
    activate Server; loop 60 vezes/seg
        
        Server->>+Cam: Sinal de Hardware para capturar frame
        Cam-->>-Server: Dados Binários JPEG (ex: 45kb)
        
        Server-->>Browser: Packet Chunk 1 [Header MJPEG]
        note over Browser: Tenta renderizar a imagem no navegador
        
        Browser->>Server: Continua recebendo pacotes...
    end
```

### Fluxo Detalhado do Handler Streaming (`/stream`)
Abaixo você pode ver como o código trata cada frame dentro do loop principal do `app_httpd.cpp`:

```mermaid
flowchart LR
    A[Início /stream] --> B{Captura Frame Camera}
    
    B -- Falha --> C[Erro na conexão]
    C --> A
    
    B -- Sucesso --> D[Tamanho Lido (fw->len)]
    
    E[Hdr MJPEG Header] <-->|Usa tamanho acima| F[Envia Header Chunk]
    
    G ->> H[Loop Infinito (while true)]
    H --> I[Enviar Dados brutos do Buffer]
    
    J[Boundary Marker\r\n\r\n] --> L[Fim Frame / Pronto para próximo]
    
    subgraph Otimizado
        I -- Sem conversão de cores --> F
        K[Sem IA, sem faces, direto ao Wi-Fi DMA] -- Libera CPU --> I
    end
    
    L -.-> A
```


## 🔧 Configurações de Pinagem e Setup Crítico (Versão estável testada)

Este é o parâmetro que eliminou os erros clássicos `i2c.probe timeout` (`Requested format is not supported`). Mantenha estritamente estas definições na inicialização:
```cpp
// No alto do CameraWebServer4.ino
#define CAMERA_MODEL_AI_THINKER 
#include "esp_camera.h" 

  // Dentro de setup() :
  camera_config_t config;
  config.xclk_freq_hz = 20000000;     
  config.pixel_format = PIXFORMAT_JPEG; // Obrigatório pro driver não crashar!
  config.grab_mode = CAMERA_GRAB_LATEST;

  // 🔑 LINHAS CRÍTICAS QUE CORRIGEM ERROS DE I2C/SCCB:
  // Sem essas duas, o chip não consegue 'provar' que está vivo pelo barramento!
  config.pin_sscb_sda = SIOD_GPIO_NUM;   
  config.pin_sscb_scl = SIOC_GPIO_NUM;

  // ✅ LÓGICA DE DETECÇÃO AUTOMÁTICA (PSRAM real)
  if(psramFound()){
    config.fb_location = CAMERA_FB_IN_PSRAM; 
    config.frame_size = FRAMESIZE_SVGA; 
    config.jpeg_quality = 12;
    config.fb_count = 2; // Precisa de 2 buffers pro streaming fluir em SVGA
  } else {
    config.fb_location = CAMERA_FB_IN_DRAM; 
    config.frame_size = FRAMESIZE_CIF;      
    config.jpeg_quality = 12;
    config.fb_count = 1; 
  }
```
**Dica de profissional:** O erro `i2c.master probe device timeout` quase sempre acontece quando faltam as chaves `pin_sscb_sda` e `pin_scl. Nunca configure esses pinos manualmente na mão; apenas use os macros definidos no seu arquivo `camera_pins.h`.

## 5. Como acessar a câmera?

1.  Carregue os arquivos para dentro do seu **Arduino IDE** ou **VS Code**.
2.  Atualize as linhas de Wi-Fi no `CameraWebServer4.ino` (ssid e password).
3.  Abra o Monitor Serial assim que carregar para ver o IP que foi atribuído ao ESP32 (ex: `192.168.15.4`).

### URLs Práticas:
*   **Visão Rápida:** Acesse o IP direto no navegador (Ex: `http://192.168.15.4`). Ele já vai renderizar o vídeo em tela cheia automaticamente.
*   **API/Captura Única:** `/capture` retorna um arquivo `.jpg` completo.

## 6. Dicas de Alta Performance (FPS)

Se você estiver usando uma versão mais antiga do ESP32-CAM ou quiser muito mais fluidez, edite o `CameraWebServer4.ino`:
1.  Reduza a resolução: Descomente a linha que diz `s->set_framesize(s, FRAMESIZE_VGA);`. Isso diminui a resolução de imagem, mas aumenta drasticamente os FPS (Quadros por Segundo).
2.  Ajuste a Wi-Fi: Para streaming contínuo sem travar, tenha certeza de que seu roteador está próximo ou usando o padrão **802.11n** (na frequência de 2.4GHz).
