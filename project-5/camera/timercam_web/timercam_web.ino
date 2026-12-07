// Timer Camera X: password-protected MJPEG stream over home Wi-Fi.
// Based on M5Stack's official TimerCam-arduino examples/web_cam/sta.
// Wi-Fi details and the stream's login live in secrets.h, which is never
// committed. Every request needs that login (HTTP Basic auth).
//
//   http://timercam.local/          the video stream (also /stream)
//   http://timercam.local/led       LED brightness, 0-100
//   http://timercam.local/led?on    full brightness
//   http://timercam.local/led?off   off (the default at power-on)
//   http://timercam.local/led?40    40 %
//   http://timercam.local/config    current settings and the measured frame rate
//   http://timercam.local/config?size=qvga&quality=15&fps=5
//       size: qqvga 160x120, qvga 320x240, vga 640x480 (default), svga 800x600,
//             xga 1024x768, hd 1280x720, uxga 1600x1200, qxga 2048x1536
//       quality: 4 (best, biggest) to 63 (worst, smallest); default 12
//       fps: frame-rate cap, 0 = as fast as Wi-Fi allows (default)
//   Settings last until the camera restarts.
#include "M5TimerCAM.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <base64.h>
#include <esp_task_wdt.h>
#include "secrets.h"

static const char* HOSTNAME = "timercam";
static const uint32_t WIFI_TIMEOUT_MS = 20000;
static const int WATCHDOG_S = 15;      // restart if the main loop stalls this long
static const int CLIENT_TIMEOUT_S = 5;  // drop a viewer that stops reading
static const int MAX_GET_FAILS = 50;    // ~0.5 s of failed captures ends a stream

WiFiServer server(80);
static int ledPercent = 0;  // off by default; doesn't flicker while streaming
static int fpsCap = 0;      // 0 = no cap
static float measuredFps = 0;  // from the last stream

struct SizeName {
    const char* name;
    framesize_t size;
};
static const SizeName SIZES[] = {
    {"qqvga", FRAMESIZE_QQVGA}, {"qvga", FRAMESIZE_QVGA}, {"vga", FRAMESIZE_VGA},
    {"svga", FRAMESIZE_SVGA},   {"xga", FRAMESIZE_XGA},   {"hd", FRAMESIZE_HD},
    {"uxga", FRAMESIZE_UXGA},   {"qxga", FRAMESIZE_QXGA},
};

// The LED's PWM is 10-bit (0-1023). The library's setLed() takes a uint8_t,
// so it tops out at 25 %; write the duty directly instead.
static void setLedPercent(int pct) {
    ledPercent = constrain(pct, 0, 100);
    ledc_set_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_6, ledPercent * 1023 / 100);
    ledc_update_duty(LEDC_HIGH_SPEED_MODE, LEDC_CHANNEL_6);
}

static bool connectWifi() {
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(HOSTNAME);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.printf("Connecting to %s", WIFI_SSID);
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start > WIFI_TIMEOUT_MS) {
            Serial.println("\nWi-Fi connect timed out");
            return false;
        }
        esp_task_wdt_reset();
        delay(500);
        Serial.print(".");
    }
    Serial.printf("\nConnected. IP address: %s\n", WiFi.localIP().toString().c_str());
    return true;
}

void setup() {
    setCpuFrequencyMhz(160);  // cooler than 240 MHz; plenty for VGA streaming
    TimerCAM.begin();         // also starts Serial at 115200
    setLedPercent(0);

    esp_task_wdt_init(WATCHDOG_S, true);  // panic, and so restart, on a stall
    esp_task_wdt_add(NULL);

    if (!TimerCAM.Camera.begin()) {
        Serial.println("Camera Init Fail; restarting");
        delay(1000);
        ESP.restart();
    }
    Serial.println("Camera Init Success");

    sensor_t* s = TimerCAM.Camera.sensor;
    s->set_pixformat(s, PIXFORMAT_JPEG);
    s->set_framesize(s, FRAMESIZE_VGA);  // 640x480: smooth enough to steer a robot by
    s->set_quality(s, 12);
    s->set_vflip(s, 1);
    s->set_hmirror(s, 0);

    // A wrong password or a router that is down should not leave it stuck:
    // retry, and restart if Wi-Fi never comes up.
    for (int attempt = 1; !connectWifi(); attempt++) {
        if (attempt >= 3) {
            Serial.println("Giving up on Wi-Fi; restarting");
            delay(1000);
            ESP.restart();
        }
    }
    WiFi.setSleep(true);  // modem sleep: much cooler, slightly choppier video

    if (MDNS.begin(HOSTNAME)) {
        MDNS.addService("http", "tcp", 80);
        Serial.printf("Stream: http://%s.local/\n", HOSTNAME);
    }
    server.begin();
}

// Reads the request; returns its path (e.g. "/led?on") if the login matches,
// or an empty string if it doesn't.
static String readAuthorizedPath(WiFiClient* client, bool* authOk) {
    static String expected = "Basic " + base64::encode(String(STREAM_USER) + ":" + STREAM_PASS);
    *authOk = false;
    String path;
    bool first = true;
    while (client->connected()) {
        String line = client->readStringUntil('\n');  // gives up after CLIENT_TIMEOUT_S
        line.trim();
        if (first) {
            if (line.length() == 0) {
                return "";  // timed out before a request line
            }
            int a = line.indexOf(' ');
            int b = line.indexOf(' ', a + 1);
            path = (a > 0 && b > a) ? line.substring(a + 1, b) : "/";
            first = false;
            continue;
        }
        if (line.length() == 0) {
            break;  // blank line: end of headers
        }
        String lower = line;
        lower.toLowerCase();
        if (lower.startsWith("authorization:")) {
            String value = line.substring(14);
            value.trim();
            *authOk = (value == expected);
        }
    }
    return path;
}

static void sendText(WiFiClient* client, const char* status, const String& body) {
    client->printf("HTTP/1.1 %s\r\nContent-Type: text/plain\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",
                   status, body.length());
    client->print(body);
}

static void handleLed(WiFiClient* client, const String& path) {
    int q = path.indexOf('?');
    if (q >= 0) {
        String arg = path.substring(q + 1);
        if (arg == "on") {
            setLedPercent(100);
        } else if (arg == "off") {
            setLedPercent(0);
        } else if (arg.length() > 0 && isDigit(arg[0])) {
            setLedPercent(arg.toInt());
        } else {
            sendText(client, "400 Bad Request", "use /led?on, /led?off or /led?0-100\n");
            return;
        }
    }
    sendText(client, "200 OK", String(ledPercent) + "\n");
}

static String argValue(const String& query, const char* key) {
    String k = String(key) + "=";
    int start = query.startsWith(k) ? 0 : query.indexOf("&" + k);
    if (start < 0) {
        return "";
    }
    if (start > 0) {
        start += 1;
    }
    start += k.length();
    int end = query.indexOf('&', start);
    return query.substring(start, end < 0 ? query.length() : end);
}

static void handleConfig(WiFiClient* client, const String& path) {
    sensor_t* s = TimerCAM.Camera.sensor;
    int q       = path.indexOf('?');
    if (q >= 0) {
        String query = path.substring(q + 1);
        String size  = argValue(query, "size");
        String qual  = argValue(query, "quality");
        String fps   = argValue(query, "fps");
        if (size.length()) {
            bool found = false;
            for (const auto& sz : SIZES) {
                if (size == sz.name) {
                    s->set_framesize(s, sz.size);
                    found = true;
                }
            }
            if (!found) {
                sendText(client, "400 Bad Request", "size: qqvga qvga vga svga xga hd uxga qxga\n");
                return;
            }
        }
        if (qual.length()) {
            s->set_quality(s, constrain(qual.toInt(), 4, 63));
        }
        if (fps.length()) {
            fpsCap = constrain(fps.toInt(), 0, 60);
        }
    }
    String name = "?";
    for (const auto& sz : SIZES) {
        if (s->status.framesize == sz.size) {
            name = sz.name;
        }
    }
    String body = "size=" + name + "\nquality=" + String(s->status.quality) + "\nfps_cap=" + String(fpsCap) +
                  "\nlast_stream_fps=" + String(measuredFps, 1) + "\nled=" + String(ledPercent) + "\n";
    sendText(client, "200 OK", body);
}

#define PART_BOUNDARY "123456789000000000000987654321"
static const char* _STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* _STREAM_BOUNDARY     = "--" PART_BOUNDARY "\r\n";
static const char* _STREAM_PART         = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

// Streams until the viewer leaves, a write fails or times out, or the camera
// stops producing frames. Never loops without an exit.
static void jpegStream(WiFiClient* client) {
    Serial.println("Image stream start");
    client->print("HTTP/1.1 200 OK\r\n");
    client->printf("Content-Type: %s\r\n\r\n", _STREAM_CONTENT_TYPE);

    int fails          = 0;
    uint32_t frames    = 0;
    uint32_t started   = millis();
    uint32_t lastFrame = 0;
    while (client->connected()) {
        esp_task_wdt_reset();
        if (fpsCap > 0 && millis() - lastFrame < 1000u / fpsCap) {
            delay(5);
            continue;
        }
        lastFrame = millis();
        if (!TimerCAM.Camera.get()) {
            if (++fails >= MAX_GET_FAILS) {
                Serial.println("Camera stopped producing frames");
                break;
            }
            delay(10);
            continue;
        }
        fails = 0;
        size_t len   = TimerCAM.Camera.fb->len;
        uint8_t* buf = TimerCAM.Camera.fb->buf;
        bool ok = client->print(_STREAM_BOUNDARY) > 0 && client->printf(_STREAM_PART, len) > 0;
        while (ok && len > 0) {
            size_t n = len > 8 * 1024 ? 8 * 1024 : len;
            ok = client->write(buf, n) == n;
            buf += n;
            len -= n;
        }
        ok = ok && client->print("\r\n") > 0;
        TimerCAM.Camera.free();
        if (!ok) {
            break;
        }
        frames++;
    }
    uint32_t ms = millis() - started;
    if (ms > 0 && frames > 0) {
        measuredFps = frames * 1000.0f / ms;
    }
    Serial.printf("Image stream end: %u frames, %.1f fps\n", frames, measuredFps);
}

void loop() {
    esp_task_wdt_reset();
    WiFiClient client = server.available();
    if (!client) {
        delay(5);
        return;
    }
    client.setTimeout(CLIENT_TIMEOUT_S);

    bool authOk;
    String path = readAuthorizedPath(&client, &authOk);
    if (path.length() == 0) {
        // nothing useful arrived
    } else if (!authOk) {
        Serial.println("Rejected a request without the right password");
        client.print("HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"timercam\"\r\n"
                     "Content-Length: 0\r\nConnection: close\r\n\r\n");
    } else if (path == "/" || path == "/stream") {
        jpegStream(&client);
    } else if (path == "/led" || path.startsWith("/led?")) {
        handleLed(&client, path);
    } else if (path == "/config" || path.startsWith("/config?")) {
        handleConfig(&client, path);
    } else {
        sendText(&client, "404 Not Found", "try /, /led or /config\n");
    }
    client.stop();
}
