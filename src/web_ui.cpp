#include "web_ui.h"

#include <Arduino.h>
#include <esp_http_server.h>

#include "cam.h"
#include "mlx90614.h"
#include "selftest.h"

static const char INDEX_HTML[] PROGMEM = R"html(<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32-CAM Test</title>
<style>
  body { font-family: sans-serif; max-width: 820px; margin: auto; padding: 12px; }
  img { width: 100%; background: #222; min-height: 200px; }
  label, button, select { margin: 4px 10px 4px 0; }
  #temp { font-size: 1.6em; margin: 8px 0; }
</style>
</head>
<body>
<h2>ESP32-CAM Test</h2>
<div id="temp">Temperature: …</div>
<img id="view" alt="camera stream">
<div>
  <label>Resolution
    <select id="framesize"></select>
  </label>
  <label><input type="checkbox" id="flash"> Flash</label>
  <label><input type="checkbox" id="colorbar"> Color bars</label>
  <label><input type="checkbox" id="hmirror"> Mirror</label>
  <label><input type="checkbox" id="vflip"> Flip</label>
  <button onclick="window.open('/capture')">Snapshot</button>
</div>
<pre id="status"></pre>
<script>
const $ = id => document.getElementById(id);
const set = (name, value) => fetch(`/control?var=${name}&val=${value}`);

fetch('/status').then(r => r.json()).then(s => {
  for (const [value, label] of s.sizes) $('framesize').add(new Option(label, value));
  $('framesize').value = s.framesize;
  for (const id of ['flash', 'colorbar', 'hmirror', 'vflip']) $(id).checked = !!s[id];
  $('status').textContent =
    `Sensor: ${s.sensor}\nSelf-test: ${s.selftest}\n` +
    `Free heap: ${s.heap} KB\nFree PSRAM: ${s.psram} KB`;
  $('view').src = `http://${location.hostname}:81/stream`;
});

async function pollTemperature() {
  try {
    const t = await (await fetch('/temp')).json();
    $('temp').textContent = t.ok
      ? `Object ${t.object.toFixed(1)} °C · Ambient ${t.ambient.toFixed(1)} °C`
      : 'Temperature sensor not detected';
  } catch (e) {
    $('temp').textContent = 'Temperature: no connection';
  }
  setTimeout(pollTemperature, 1000);
}
pollTemperature();

$('framesize').onchange = e => set('framesize', e.target.value);
for (const id of ['flash', 'colorbar', 'hmirror', 'vflip'])
  $(id).onchange = e => set(id, e.target.checked ? 1 : 0);
</script>
</body>
</html>
)html";

static esp_err_t indexHandler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t statusHandler(httpd_req_t *req) {
  if (!camReady()) return httpd_resp_send_500(req);
  sensor_t *sensor = esp_camera_sensor_get();

  String sizes;
  for (int i = FRAMESIZE_QQVGA; i <= camMaxFrameSize(); i++) {
    if (sizes.length()) sizes += ',';
    sizes += "[" + String(i) + ",\"" + String(resolution[i].width) + "x" +
             String(resolution[i].height) + "\"]";
  }

  String json = "{\"sensor\":\"" + String(camSensorName()) + "\"" +
                ",\"selftest\":\"" + selfTestSummary() + "\"" +
                ",\"heap\":" + String(ESP.getFreeHeap() / 1024) +
                ",\"psram\":" + String(ESP.getFreePsram() / 1024) +
                ",\"framesize\":" + String((int)sensor->status.framesize) +
                ",\"flash\":" + String((int)camFlash()) +
                ",\"colorbar\":" + String((int)sensor->status.colorbar) +
                ",\"hmirror\":" + String((int)sensor->status.hmirror) +
                ",\"vflip\":" + String((int)sensor->status.vflip) +
                ",\"sizes\":[" + sizes + "]}";

  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, json.c_str(), json.length());
}

static esp_err_t tempHandler(httpd_req_t *req) {
  TempReading t;
  char json[64] = "{\"ok\":false}";
  if (mlxRead(t)) {
    snprintf(json, sizeof(json), "{\"ok\":true,\"object\":%.2f,\"ambient\":%.2f}",
             t.object, t.ambient);
  }
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t controlHandler(httpd_req_t *req) {
  char query[64], var[16], val[8];
  if (!camReady() ||
      httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
      httpd_query_key_value(query, "var", var, sizeof(var)) != ESP_OK ||
      httpd_query_key_value(query, "val", val, sizeof(val)) != ESP_OK) {
    return httpd_resp_send_500(req);
  }

  int value = atoi(val);
  int result = -1;
  {
    CamLock lock;
    sensor_t *sensor = esp_camera_sensor_get();
    if (!strcmp(var, "framesize")) {
      if (value >= 0 && value <= camMaxFrameSize())
        result = sensor->set_framesize(sensor, (framesize_t)value);
    } else if (!strcmp(var, "colorbar")) {
      result = sensor->set_colorbar(sensor, value != 0);
    } else if (!strcmp(var, "hmirror")) {
      result = sensor->set_hmirror(sensor, value != 0);
    } else if (!strcmp(var, "vflip")) {
      result = sensor->set_vflip(sensor, value != 0);
    } else if (!strcmp(var, "flash")) {
      camSetFlash(value != 0);
      result = 0;
    }
  }

  if (result != 0) return httpd_resp_send_500(req);
  return httpd_resp_send(req, "ok", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t captureHandler(httpd_req_t *req) {
  if (!camReady()) return httpd_resp_send_500(req);
  CamLock lock;
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) return httpd_resp_send_500(req);

  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");
  esp_err_t res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
  esp_camera_fb_return(fb);
  return res;
}

static esp_err_t streamHandler(httpd_req_t *req) {
  if (!camReady()) return httpd_resp_send_500(req);
  httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=frame");

  esp_err_t res = ESP_OK;
  while (res == ESP_OK) {
    {
      CamLock lock;
      camera_fb_t *fb = esp_camera_fb_get();
      if (!fb) return ESP_FAIL;

      char header[80];
      int n = snprintf(header, sizeof(header),
                       "\r\n--frame\r\nContent-Type: image/jpeg\r\n"
                       "Content-Length: %u\r\n\r\n",
                       (unsigned)fb->len);
      res = httpd_resp_send_chunk(req, header, n);
      if (res == ESP_OK)
        res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
      esp_camera_fb_return(fb);
    }
    vTaskDelay(1);  // let others take the camera lock
  }
  return res;
}

static void route(httpd_handle_t server, const char *uri,
                  esp_err_t (*handler)(httpd_req_t *)) {
  httpd_uri_t entry = {};
  entry.uri = uri;
  entry.method = HTTP_GET;
  entry.handler = handler;
  httpd_register_uri_handler(server, &entry);
}

bool webBegin() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_open_sockets = 4;
  config.lru_purge_enable = true;

  httpd_handle_t pages = nullptr;
  if (httpd_start(&pages, &config) != ESP_OK) return false;
  route(pages, "/", indexHandler);
  route(pages, "/status", statusHandler);
  route(pages, "/temp", tempHandler);
  route(pages, "/control", controlHandler);
  route(pages, "/capture", captureHandler);

  // A stream never returns, so it needs its own server.
  config.server_port = 81;
  config.ctrl_port += 1;
  config.max_open_sockets = 2;

  httpd_handle_t stream = nullptr;
  if (httpd_start(&stream, &config) != ESP_OK) return false;
  route(stream, "/stream", streamHandler);
  return true;
}
