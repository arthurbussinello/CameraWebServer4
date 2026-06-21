// CameraWebServer4 - Simplified ESP32 OV2640 AI-THINKER
// Only MJPEG streaming + flash LED toggle (pin 4)

#define CAMERA_MODEL_AI_THINKER

#include "esp_http_server.h"
#include "esp_timer.h"
#include "esp_camera.h"
#include "img_converters.h"
#include "Arduino.h"

#include "camera_pins.h"

#define PART_BOUNDARY "123456789000000000000987654321"
static const char* _STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* _STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char* _STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

httpd_handle_t camera_httpd = NULL;

static int flash_enabled = 0;

// ========== Flash LED Toggle ==========
static void set_flash(int on) {
    flash_enabled = on;
    if (on) {
        digitalWrite(GPIO_NUM_4, HIGH);
    } else {
        digitalWrite(GPIO_NUM_4, LOW);
    }
}

// ========== JPEG Stream Handler ==========
static esp_err_t stream_handler(httpd_req_t *req){
    Serial.println("=== STREAM HANDLER CALLED ===");
    
    camera_fb_t * fb = NULL;
    esp_err_t res = ESP_OK;
    size_t _jpg_buf_len = 0;
    uint8_t *_jpg_buf = NULL;
    char part_buf[64];

    res = httpd_resp_set_type(req, _STREAM_CONTENT_TYPE);
    if (res != ESP_OK) {
        Serial.println("httpd_resp_set_type failed");
        return res;
    }
    Serial.println("Stream type set OK");

    while(true){
        fb = esp_camera_fb_get();
        if (!fb) {
            Serial.println("Camera capture failed");
            res = ESP_FAIL;
            break;
        }

        if(fb->format != PIXFORMAT_JPEG){
            bool jpeg_converted = frame2jpg(fb, 80, &_jpg_buf, &_jpg_buf_len);
            esp_camera_fb_return(fb);
            fb = NULL;
            if(!jpeg_converted){
                Serial.println("JPEG compression failed");
                res = ESP_FAIL;
                break;
            }
        } else {
            _jpg_buf_len = fb->len;
            _jpg_buf = (uint8_t*)malloc(_jpg_buf_len);
            if(_jpg_buf){
                memcpy(_jpg_buf, fb->buf, _jpg_buf_len);
            }
            esp_camera_fb_return(fb);
            fb = NULL;
            if(!_jpg_buf){
                Serial.println("Malloc failed for JPEG copy");
                res = ESP_FAIL;
                break;
            }
        }

        res = httpd_resp_send_chunk(req, _STREAM_BOUNDARY, strlen(_STREAM_BOUNDARY));

        if(res == ESP_OK){
            size_t hlen = snprintf(part_buf, sizeof(part_buf), _STREAM_PART, _jpg_buf_len);
            res = httpd_resp_send_chunk(req, part_buf, hlen);
        }

        if(res == ESP_OK){
            res = httpd_resp_send_chunk(req, (const char *)_jpg_buf, _jpg_buf_len);
        }

        if(_jpg_buf){
            free(_jpg_buf);
            _jpg_buf = NULL;
        }

        if(res != ESP_OK){
            break;
        }

        Serial.printf("MJPG: %uB\n", (uint32_t)(_jpg_buf_len));
    }

    return res;
}

// ========== Capture Single Frame ==========
static esp_err_t capture_handler(httpd_req_t *req){
    camera_fb_t * fb = NULL;
    esp_err_t res = ESP_OK;

    fb = esp_camera_fb_get();
    if (!fb) {
        Serial.println("Camera capture failed");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");

    if(fb->format == PIXFORMAT_JPEG){
        res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
    } else {
        uint8_t *jpg_buf = NULL;
        size_t jpg_buf_len = 0;
        bool converted = frame2jpg(fb, 80, &jpg_buf, &jpg_buf_len);
        esp_camera_fb_return(fb);
        if(!converted){
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        res = httpd_resp_send(req, (const char *)jpg_buf, jpg_buf_len);
        free(jpg_buf);
    }
    esp_camera_fb_return(fb);
    return res;
}

// ========== Command Handler ==========
static esp_err_t cmd_handler(httpd_req_t *req){
    char* buf;
    size_t buf_len;
    char variable[32] = {0,};
    char value[32] = {0,};

    buf_len = httpd_req_get_url_query_len(req) + 1;
    if (buf_len > 1) {
        buf = (char*)malloc(buf_len);
        if(!buf){
            httpd_resp_send_500(req);
            return ESP_FAIL;
        }
        if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
            if (httpd_query_key_value(buf, "var", variable, sizeof(variable)) == ESP_OK &&
                httpd_query_key_value(buf, "val", value, sizeof(value)) == ESP_OK) {
            } else {
                free(buf);
                httpd_resp_send_404(req);
                return ESP_FAIL;
            }
        } else {
            free(buf);
            httpd_resp_send_404(req);
            return ESP_FAIL;
        }
        free(buf);
    } else {
        httpd_resp_send_404(req);
        return ESP_FAIL;
    }

    int val = atoi(value);
    sensor_t * s = esp_camera_sensor_get();
    int res = 0;

    if(!strcmp(variable, "framesize")) {
        if(s->pixformat == PIXFORMAT_JPEG) res = s->set_framesize(s, (framesize_t)val);
    }
    else if(!strcmp(variable, "quality")) res = s->set_quality(s, val);
    else if(!strcmp(variable, "flash_enabled")) {
        set_flash(val);
    }

    if(res){
        return httpd_resp_send_500(req);
    }

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, NULL, 0);
}

// ========== Status Handler ==========
static esp_err_t status_handler(httpd_req_t *req){
    static char json_response[256];
    sensor_t * s = esp_camera_sensor_get();
    char * p = json_response;
    *p++ = '{';
    p += sprintf(p, "\"framesize\":%u,", s->status.framesize);
    p += sprintf(p, "\"quality\":%u,", s->status.quality);
    p += sprintf(p, "\"flash_enabled\":%d,", flash_enabled);
    *p++ = '}';
    *p++ = 0;

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, json_response, strlen(json_response));
}

// ========== HTML Page - MJPEG Stream + Flash Toggle ==========
static const char* index_html = 
"<html><head>"
"<meta charset=\"UTF-8\">"
"<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">"
"<title>ESP32 Camera</title>"
"<style>"
"body{margin:0;padding:0;background:#000}"
"img#stream{width:100vw;height:100vh;object-fit:cover}"
"button{position:fixed;bottom:20px;left:50%;transform:translateX(-50%);padding:15px 40px;font-size:20px;border:none;border-radius:8px;cursor:pointer;z-index:10;background:#333;color:#fff}"
"button.on{background:#ffcc00;color:#000}"
"</style>"
"</head><body>"
"<img id=\"stream\" src=\"/stream\">"
"<button id=\"flashBtn\" onclick=\"toggleFlash()\">Flash Off</button>"
"<script>"
"var btn=document.getElementById('flashBtn');"
"function toggleFlash(){var isOn=btn.classList.contains('on');fetch('/control?var=flash_enabled&val='+(isOn?'0':'1')).then(function(){if(isOn){btn.classList.remove('on');btn.textContent='Flash Off';}else{btn.classList.add('on');btn.textContent='Flash On';}});}"
"</script>"
"</body></html>";

// ========== Index Handler ==========
static esp_err_t index_handler(httpd_req_t *req){
    Serial.println("=== INDEX HANDLER CALLED ===");
    
    size_t html_len = strlen(index_html);
    httpd_resp_set_type(req, "text/html");
    char len_str[16];
    snprintf(len_str, sizeof(len_str), "%u", html_len);
    httpd_resp_set_hdr(req, "Content-Length", len_str);
    esp_err_t send_res = httpd_resp_send(req, index_html, html_len);
    Serial.printf("Index sent, res=%d\n", send_res);
    return send_res;
}

// ========== Start Server (single port 80 with ALL handlers) ==========
void startCameraServer(){
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    
    // Enable TCP keepalive for stable MJPEG stream (ESP-IDF 3.x API)
    config.keep_alive_enable = true;

    Serial.printf("Starting web server on port: %d\n", config.server_port);
    
    if (httpd_start(&camera_httpd, &config) == ESP_OK) {
        Serial.println("Camera HTTP started OK");
        
        // Register all URIs on the SAME server (port 80)
        httpd_uri_t uri_index = {.uri = "/", .method = HTTP_GET, .handler = index_handler, .user_ctx = NULL};
        httpd_register_uri_handler(camera_httpd, &uri_index);

        httpd_uri_t uri_stream = {.uri = "/stream", .method = HTTP_GET, .handler = stream_handler, .user_ctx = NULL};
        httpd_register_uri_handler(camera_httpd, &uri_stream);

        httpd_uri_t uri_cmd = {.uri = "/control", .method = HTTP_GET, .handler = cmd_handler, .user_ctx = NULL};
        httpd_register_uri_handler(camera_httpd, &uri_cmd);

        httpd_uri_t uri_status = {.uri = "/status", .method = HTTP_GET, .handler = status_handler, .user_ctx = NULL};
        httpd_register_uri_handler(camera_httpd, &uri_status);

        httpd_uri_t uri_capture = {.uri = "/capture", .method = HTTP_GET, .handler = capture_handler, .user_ctx = NULL};
        httpd_register_uri_handler(camera_httpd, &uri_capture);
        
        Serial.println("All URIs registered on port 80");
    }
}