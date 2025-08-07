#include <ESP8266WiFi.h>
#include <NTPClient.h>
#include <WiFiUdp.h>
#include <SoftwareSerial.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <ctime>
#include <ESP8266WebServer.h>
#include <EEPROM.h>
#include <Wire.h>
#include "SSD1306Wire.h"
#include "pic.h"

// 调试宏定义：取消注释启用调试输出
#define DEBUG

// EEPROM配置
#define EEPROM_SIZE 512  // EEPROM大小
#define SSID_ADDR 0      // SSID存储起始地址
#define PWD_ADDR 128     // 密码存储起始地址（预留128字节给SSID）
#define CITY_ADDR 256    // 城市存储起始地址（预留128字节给密码）
#define DATA_FLAG 384    // 数据有效性标志存储地址
#define VALID_FLAG 0xAA  // 有效数据标志

// 配置参数
String ssid = "";                                  // 要连接的WiFi网络名称
String password = "";                              // WiFi网络密码
String city = "hefei";                             // 查询天气的城市
const unsigned long WIFI_CONNECT_TIMEOUT = 30000;  // WiFi连接超时时间（毫秒）
const unsigned long HTTP_POST_TIMEOUT = 60000;     // 获取数据超时

// API配置
const char* host = "tools.hudi.site";
const int httpsPort = 443;
const String path = "/api/Feihua_gbk.php";

// Web服务器配置
ESP8266WebServer server(80);           // 创建Web服务器，端口80
const char* apSsid = "WeatherDevice";  // AP模式下的热点名称
const char* apPassword = "";           // AP模式下的热点密码

// NTP时间同步配置
WiFiUDP ntpUDP;                                                // 用于NTP通信的UDP实例
NTPClient timeClient(ntpUDP, "pool.ntp.org", 28800, 1800000);  // Update every 30 minutes instead of 60 seconds

// 淘晶驰串口屏初始化
#define RX_PIN D0
#define TX_PIN D1
SoftwareSerial SerialScreen(RX_PIN, TX_PIN);
// Usart-GPU 串口液晶屏
#define RX_PIN2 D6
#define TX_PIN2 D7
SoftwareSerial SerialScreen2(RX_PIN2, TX_PIN2);

// 引脚定义（根据实际接线）
#define SDA_PIN D3
#define SCL_PIN D5

// 初始化屏幕
SSD1306Wire display(0x3C, SDA_PIN, SCL_PIN, GEOMETRY_128_64);
// 记录上一帧切换的时间（毫秒）
unsigned long previousMillis = 0;


// 帧序列数组，包含所有帧的指针
const unsigned char* frames[] = {
  frame_0000,
  frame_0001,
  frame_0002,
  frame_0003,
  frame_0004,
  frame_0005,
  frame_0006,
  frame_0007,
  frame_0008,
  frame_0009,
  frame_0010,
  frame_0011,
  frame_0012,
};

// 总帧数
const int totalFrames = sizeof(frames) / sizeof(frames[0]);

// 当前帧索引
int currentFrame = 0;

// 心知天气API配置
const char* weatherApiKey = "S3jPJScrIiKv5XLdb";
const unsigned long WEATHER_UPDATE_INTERVAL = 900000;  // 15分钟更新一次天气
unsigned long lastWeatherUpdate = 0;

// 飞花数据更新配置
const unsigned long FEIHUA_UPDATE_INTERVAL = 120000;  // 2分钟(120000毫秒)
unsigned long lastFeihuaUpdate = 0;                   // 上次更新时间

// 安全WiFi客户端
WiFiClientSecure client;

// 模式状态标记
bool isAPMode = false;  // 标记当前是否为AP模式

// 中文星期几映射表
const char* daysOfWeek[] = { "周日", "周一", "周二", "周三", "周四", "周五", "周六" };

// 天气数据结构
struct WeatherData {
  String weatherCode;
  String currentText;
  int currentTemp;
  int todayHigh;
  int todayLow;
};

WeatherData weatherData;

/**
 * @brief HTML配置页面 - 包含WiFi和城市设置
 */
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE HTML>
<html>
<head>
    <meta name="viewport" content="width=device-width, initial-scale=1", charset="UTF-8">
    <title>设备配置</title>
    <style>
        body { font-family: Arial; text-align: center; margin: 0; padding: 20px; }
        .container { max-width: 300px; margin: 0 auto; text-align: left; }
        .status { color: #666; margin-bottom: 20px; padding: 10px; background-color: #f5f5f5; border-radius: 5px; }
        input { width: 100%; padding: 8px; margin: 8px 0; box-sizing: border-box; }
        button { width: 100%; padding: 10px; background-color: #4CAF50; color: white; border: none; cursor: pointer; border-radius: 4px; }
        button:hover { background-color: #45a049; }
        h1 { color: #333; }
    </style>
</head>
<body>
    <h1>设备配置</h1>
    <div class="container">
        <div class="status">
            <p>当前状态: %STATUS%</p>
            <p>IP地址: %IP_ADDRESS%</p>
        </div>
        <form action="/save" method="POST">
            <label for="ssid">WiFi名称:</label>
            <input type="text" id="ssid" name="ssid" value="%SSID%" required>
            
            <label for="password">WiFi密码:</label>
            <input type="password" id="password" name="password" value="%PASSWORD%">
            
            <label for="city">城市拼音(如hefei):</label>
            <input type="text" id="city" name="city" value="%CITY%" required>
            
            <button type="submit">保存配置</button>
        </form>
    </div>
</body>
</html>
)rawliteral";

/**
 * @brief 获取当前IP地址
 */
String getCurrentIP() {
  return WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : WiFi.softAPIP().toString();
}

/**
 * @brief 调试信息打印 - 同时打印时间和IP地址
 */
void debugPrintTimeAndIP() {
#ifdef DEBUG
  time_t rawtime = static_cast<time_t>(timeClient.getEpochTime());
  struct tm* timeinfo = localtime(&rawtime);
  String currentTime = formatTime(timeinfo);
  String ipAddress = getCurrentIP();

  Serial.print("[");
  Serial.print(currentTime);
  Serial.print("] IP: ");
  Serial.println(ipAddress);
#endif
}

/**
 * @brief 从EEPROM读取配置信息
 */
void readConfigFromEEPROM() {
  EEPROM.begin(EEPROM_SIZE);
  delay(10);

  // 检查数据是否有效
  if (EEPROM.read(DATA_FLAG) != VALID_FLAG) {
    debugPrintTimeAndIP();
    Serial.println("EEPROM中无有效配置信息");
    EEPROM.end();
    return;
  }

  // 读取SSID
  ssid = "";
  for (int i = 0; i < 128; i++) {
    char c = EEPROM.read(SSID_ADDR + i);
    if (c == 0) break;
    ssid += c;
  }

  // 读取密码
  password = "";
  for (int i = 0; i < 128; i++) {
    char c = EEPROM.read(PWD_ADDR + i);
    if (c == 0) break;
    password += c;
  }

  // 读取城市
  city = "";
  for (int i = 0; i < 128; i++) {
    char c = EEPROM.read(CITY_ADDR + i);
    if (c == 0) break;
    city += c;
  }

  debugPrintTimeAndIP();
  Serial.println("从EEPROM读取配置信息成功");
  Serial.print("SSID: ");
  Serial.println(ssid);
  Serial.print("Password: ");
  Serial.println(password);
  Serial.print("City: ");
  Serial.println(city);

  EEPROM.end();
}

/**
 * @brief 将配置信息保存到EEPROM
 */
void saveConfigToEEPROM() {
  EEPROM.begin(EEPROM_SIZE);
  delay(10);

  // 清除原有数据
  for (int i = 0; i < 128; i++) {
    EEPROM.write(SSID_ADDR + i, 0);
    EEPROM.write(PWD_ADDR + i, 0);
    EEPROM.write(CITY_ADDR + i, 0);
  }

  // 写入SSID
  for (int i = 0; i < ssid.length() && i < 127; i++) {
    EEPROM.write(SSID_ADDR + i, ssid[i]);
  }

  // 写入密码
  for (int i = 0; i < password.length() && i < 127; i++) {
    EEPROM.write(PWD_ADDR + i, password[i]);
  }

  // 写入城市
  for (int i = 0; i < city.length() && i < 127; i++) {
    EEPROM.write(CITY_ADDR + i, city[i]);
  }

  // 写入有效标志
  EEPROM.write(DATA_FLAG, VALID_FLAG);

  // 提交写入
  if (EEPROM.commit()) {
    debugPrintTimeAndIP();
    Serial.println("配置信息已成功保存到EEPROM");
  } else {
    debugPrintTimeAndIP();
    Serial.println("EEPROM写入失败");
  }

  EEPROM.end();
}

/**
 * @brief 处理根路径请求，显示配置页面
 */
void handleRoot() {
  // 准备页面内容，替换占位符
  String html = index_html;

  // 设置当前状态文本
  String statusText = WiFi.status() == WL_CONNECTED ? "已连接到WiFi" : "运行在AP模式";
  html.replace("%STATUS%", statusText);

  // 设置IP地址
  String ipAddress = getCurrentIP();
  html.replace("%IP_ADDRESS%", ipAddress);

  // 填充当前配置值
  html.replace("%SSID%", ssid);
  html.replace("%PASSWORD%", password);
  html.replace("%CITY%", city);

  server.send(200, "text/html", html);
}

/**
 * @brief 处理保存配置请求
 */
void handleSave() {
  if (server.hasArg("ssid") && server.hasArg("city")) {
    ssid = server.arg("ssid");
    password = server.arg("password");
    city = server.arg("city");

    saveConfigToEEPROM();

    server.send(200, "text/html", "<html><head> <meta charset='UTF-8'></meta></head><body><h1>配置已保存</h1><p>设备将重启并应用新配置</p><p>3秒后自动返回配置页面...</p><script>setTimeout(function(){window.location.href='/';},3000);</script></body></html>");

    debugPrintTimeAndIP();
    Serial.println("配置已更新，重启中...");

    // 延迟一段时间确保响应发送完成
    delay(3000);
    // 重启设备
    ESP.restart();
  } else {
    server.send(400, "text/plain", "参数错误");
  }
}

/**
 * @brief 启动Web服务器（无论在什么模式下都启动）
 */
void startWebServer() {
  // 配置Web服务器路由
  server.on("/", handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.begin();

  debugPrintTimeAndIP();
  Serial.println("Web服务器已启动");
  Serial.print("请访问: http://");
  Serial.println(getCurrentIP());
}

/**
 * @brief 硬件初始化
 */
void initHardware() {
#ifdef DEBUG
  Serial.begin(115200);
#endif
  //两个串口屏初始化
  SerialScreen.begin(9600);
  SerialScreen2.begin(115200);
  //12864初始化
  display.init();
  display.clear();
  display.drawXbm(0, 0, 64, 64, frames[currentFrame]);
  display.display();

  debugPrintTimeAndIP();
  Serial.println("硬件初始化中...");
}

/**
 * @brief 连接到WiFi
 */
bool connectToWiFi() {
  // 如果没有WiFi信息，直接返回失败
  if (ssid.isEmpty()) {
    return false;
  }

  debugPrintTimeAndIP();
  Serial.print("连接到 ");
  Serial.println(ssid);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), password.c_str());
  unsigned long startAttemptTime = millis();

  while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < WIFI_CONNECT_TIMEOUT) {
    delay(500);
#ifdef DEBUG
    Serial.print(".");
#endif
  }

  if (WiFi.status() == WL_CONNECTED) {
    debugPrintTimeAndIP();
    Serial.println("WiFi已连接");
    Serial.print("IP地址: ");
    Serial.println(getCurrentIP());
    return true;
  } else {
    debugPrintTimeAndIP();
    Serial.println("无法连接到WiFi");
    return false;
  }
}

/**
 * @brief 初始化NTP时间同步
 */
void initNTP() {
  debugPrintTimeAndIP();
  Serial.println("初始化NTP客户端...");

  timeClient.begin();

  if (timeClient.update()) {
    debugPrintTimeAndIP();
    Serial.println("NTP首次同步成功");
  } else {
    debugPrintTimeAndIP();
    Serial.println("NTP首次同步失败，将在后续尝试");
  }
}

/**
 * @brief 更新时间
 */
void updateTime() {
  static unsigned long lastNTPUpdate = 0;
  const unsigned long NTP_UPDATE_INTERVAL = 1800000;  // 30 minutes in milliseconds

  // Only update from NTP server every 30 minutes
  if (millis() - lastNTPUpdate >= NTP_UPDATE_INTERVAL || lastNTPUpdate == 0) {
    timeClient.update();
    lastNTPUpdate = millis();
  }
  // Else, timeClient will use its internal calculation based on last sync
}

/**
 * @brief 获取天气数据
 */
void fetchWeatherData() {
  if (WiFi.status() != WL_CONNECTED) {
    debugPrintTimeAndIP();
    Serial.println("WiFi未连接，无法获取天气数据");
    return;
  }

  debugPrintTimeAndIP();
  Serial.println("======= 开始获取天气数据 =======");

  String url = "https://api.seniverse.com/v3/weather/now.json?key=";
  url += weatherApiKey;
  url += "&location=";
  url += city;
  url += "&language=zh-Hans&unit=c";

  HTTPClient http;
  if (http.begin(client, url)) {
    int httpCode = http.GET();
    debugPrintTimeAndIP();
    Serial.print("实时天气响应码: ");
    Serial.println(httpCode);

    if (httpCode == HTTP_CODE_OK) {
      parseCurrentWeather(http.getString());
    } else {
      debugPrintTimeAndIP();
      Serial.print("实时天气请求失败，错误码: ");
      Serial.println(httpCode);
    }
    http.end();
  } else {
    debugPrintTimeAndIP();
    Serial.println("实时天气HTTP初始化失败");
  }

  url = "https://api.seniverse.com/v3/weather/daily.json?key=";
  url += weatherApiKey;
  url += "&location=";
  url += city;
  url += "&language=zh-Hans&unit=c&start=0&days=1";

  if (http.begin(client, url)) {
    int httpCode = http.GET();
    debugPrintTimeAndIP();
    Serial.print("当日预报响应码: ");
    Serial.println(httpCode);

    if (httpCode == HTTP_CODE_OK) {
      parseDailyForecast(http.getString());
      debugPrintTimeAndIP();
      Serial.println("天气数据解析完成");
    } else {
      debugPrintTimeAndIP();
      Serial.print("当日预报请求失败，错误码: ");
      Serial.println(httpCode);
    }
    http.end();
  } else {
    debugPrintTimeAndIP();
    Serial.println("当日预报HTTP初始化失败");
  }
}

/**
 * @brief 解析实时天气数据
 */
void parseCurrentWeather(String payload) {
  debugPrintTimeAndIP();
  Serial.println("解析实时天气数据: " + payload);

  const size_t capacity = 512;
  DynamicJsonDocument doc(capacity);

  deserializeJson(doc, payload);

  JsonObject results_0 = doc["results"][0];
  JsonObject now = results_0["now"];

  weatherData.weatherCode = now["code"].as<String>();
  weatherData.currentText = now["text"].as<String>();
  weatherData.currentTemp = round(now["temperature"].as<float>());
}

/**
 * @brief 解析每日预报数据
 */
void parseDailyForecast(String payload) {
  debugPrintTimeAndIP();
  Serial.println("解析当日预报数据: " + payload);

  const size_t capacity = 512;
  DynamicJsonDocument doc(capacity);

  deserializeJson(doc, payload);

  JsonObject results_0 = doc["results"][0];
  JsonArray daily = results_0["daily"];

  JsonObject today = daily[0];
  weatherData.todayHigh = round(today["high"].as<float>());
  weatherData.todayLow = round(today["low"].as<float>());
}

/**
 * @brief 格式化时间
 */
String formatTime(struct tm* timeinfo) {
  return String(timeinfo->tm_hour) + ":" + (timeinfo->tm_min < 10 ? "0" : "") + String(timeinfo->tm_min) + ":" + (timeinfo->tm_sec < 10 ? "0" : "") + String(timeinfo->tm_sec);
}

/**
 * @brief 格式化日期
 */
String formatDate(struct tm* timeinfo) {
  return String(timeinfo->tm_mon + 1) + "月" + String(timeinfo->tm_mday) + "日，" + daysOfWeek[timeinfo->tm_wday];
}

/**
 * @brief 向屏幕写入时间
 */
void writeTime(String time) {
  SerialScreen.print("t0.txt=\"");
  SerialScreen.print(time);
  SerialScreen.print("\"");
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
}

/**
 * @brief 向屏幕写入日期
 */
void writeDate(String date) {
  SerialScreen.print("t1.txt=\"");
  SerialScreen.print(date);
  SerialScreen.print("\"");
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
}

/**
 * @brief 向屏幕写入天气代码
 */
void writeWeaterCode(String weatherCode) {
  if (weatherCode == "99") {
    weatherCode = "39";
  }

  SerialScreen.print("p0.pic=");
  SerialScreen.print(weatherCode);
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
}

/**
 * @brief 向屏幕写入天气文本
 */
void writeWeatercurrentText(String currentText) {
  SerialScreen.print("t3.txt=\"");
  SerialScreen.print(currentText);
  SerialScreen.print("\"");
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
}

/**
 * @brief 向屏幕写入当前温度
 */
void writeWeatercurrentTemp(int currentTemp) {
  SerialScreen.print("t2.txt=\"");
  SerialScreen.print(currentTemp);
  SerialScreen.print("°C\"");
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
}

/**
 * @brief 向屏幕写入最高温度
 */
void writeWeaterHighTemp(int highTemp) {
  SerialScreen.print("t5.txt=\"最高");
  SerialScreen.print(highTemp);
  SerialScreen.print("°C\"");
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
}

/**
 * @brief 向屏幕写入最低温度
 */
void writeWeaterLowTemp(int lowTemp) {
  SerialScreen.print("t4.txt=\"最低");
  SerialScreen.print(lowTemp);
  SerialScreen.print("°C\"");
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
}

/**
 * @brief 向屏幕写入IP地址
 */
void writeIP(String IP) {
  SerialScreen.print("t6.txt=\"IP地址:");
  SerialScreen.print(IP);
  SerialScreen.print("\"");
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
  SerialScreen.write(0xff);
}

/**
 * @brief 处理并显示所有信息
 */
void processAndDisplayAllInfo() {
  time_t rawtime = static_cast<time_t>(timeClient.getEpochTime());
  struct tm* timeinfo = localtime(&rawtime);

  String currentTime = formatTime(timeinfo);
  String currentDate = formatDate(timeinfo);
  String IP = getCurrentIP();

  // 打印时间的同时打印IP地址
  debugPrintTimeAndIP();

#ifdef DEBUG
  Serial.println("\n======= 时间信息 =======");
  Serial.println("当前时间: " + currentTime);
  Serial.println("当前日期: " + currentDate);

  Serial.println("\n======= 天气信息 =======");
  Serial.print("天气现象代码: ");
  Serial.println(weatherData.weatherCode);
  Serial.print("天气现象名称: ");
  Serial.println(weatherData.currentText);
  Serial.print("当前温度: ");
  Serial.print(weatherData.currentTemp);
  Serial.println("°C");
  Serial.print("当日气温范围: ");
  Serial.print(weatherData.todayLow);
  Serial.print("°C ~ ");
  Serial.print(weatherData.todayHigh);
  Serial.println("°C");
  Serial.println("===========================");
#endif

  // 写入时间日期
  writeTime(currentTime);
  writeDate(currentDate);
  // 写入天气
  writeWeaterCode("40");  // 先用黑色的刷新下
  writeWeaterCode(weatherData.weatherCode);
  writeWeatercurrentText(weatherData.currentText);
  writeWeatercurrentTemp(weatherData.currentTemp);
  writeWeaterHighTemp(weatherData.todayHigh);
  writeWeaterLowTemp(weatherData.todayLow);
  // 写入IP地址
  writeIP(getCurrentIP());
}

/**
 * @brief 获取飞花数据
 */
void fetchFeihuaData() {
  debugPrintTimeAndIP();
  Serial.println("===== 开始请求API =====");

  // 设置不验证SSL证书（适用于无证书域名）
  client.setInsecure();

  // 连接HTTPS服务器
  if (!client.connect(host, httpsPort)) {
    debugPrintTimeAndIP();
    Serial.println("❌ 连接服务器失败！");
    return;
  }

  // 发送HTTP GET请求
  String request = "GET " + path + " HTTP/1.1\r\n";
  request += "Host: " + String(host) + "\r\n";
  request += "User-Agent: ESP8266/1.0\r\n";
  request += "Connection: close\r\n\r\n";
  client.print(request);

  // 等待响应头（最多20秒）
  unsigned long timeout = millis();
  while (!client.available()) {
    if (millis() - timeout > HTTP_POST_TIMEOUT) {
      debugPrintTimeAndIP();
      Serial.println("❌ 请求超时！");
      client.stop();
      return;
    }
    delay(10);
  }

  // 读取响应，跳过HTTP头
  String line;
  String body = "";

  while (client.connected() || client.available()) {
    if (client.available()) {
      line = client.readStringUntil('\n');
      if (line == "\r" || line == "\n") break;  // 空行表示头结束
    } else {
      delay(10);
    }
  }

  // 读取正文
  while (client.available()) {
    body += (char)client.read();
    delay(1);  // 防止读取过快
  }
  client.stop();  // 立即关闭连接释放内存

  debugPrintTimeAndIP();
  Serial.println("📬 响应正文（原始）:");
  Serial.println(body);

  // 提取 JSON：找第一个 { 和最后一个 }
  int start = body.indexOf('{');
  int end = body.lastIndexOf('}');
  if (start == -1 || end == -1 || start >= end) {
    debugPrintTimeAndIP();
    Serial.println("❌ 未找到有效JSON结构");
    return;
  }

  String jsonStr = body.substring(start, end + 1);
#ifdef DEBUG
  debugPrintTimeAndIP();
  Serial.println("🔍 提取JSON:");
  Serial.println(jsonStr);
#endif

  // 解析 JSON
  DynamicJsonDocument doc(8172);
  DeserializationError error = deserializeJson(doc, jsonStr);

  if (error) {
    debugPrintTimeAndIP();
    Serial.println("❌ JSON解析失败: " + String(error.c_str()));
    return;
  }

  // 获取字段
  bool success = doc["success"];
  const char* quote = doc["quote"] | "无内容";
#ifdef DEBUG
  debugPrintTimeAndIP();
  Serial.println("✅ 解析成功:");
  Serial.print("success: ");
  Serial.println(success);
  Serial.print("quote: ");
  Serial.println(quote);
#endif
  Writequote(quote);
}

/**
 * @brief 向屏幕写入废话
 */
void Writequote(String quote) {
  // 发送到串口屏（防字符串太长崩溃）
  SerialScreen2.println("CLS();");  // 清屏
  SerialScreen2.print("BS24(0,0,219,4,'");
  SerialScreen2.print(quote);
  SerialScreen2.println("',2);");
}

/**
 * @brief 初始化函数
 */
void setup() {
  initHardware();

  // 从EEPROM读取配置信息
  readConfigFromEEPROM();

  // 尝试连接WiFi，如果失败则启动AP模式
  if (ssid.isEmpty() || !connectToWiFi()) {
    debugPrintTimeAndIP();
    Serial.println("WiFi连接失败，启动AP模式");

    // 确保断开STA连接
    WiFi.disconnect();
    delay(500);
    WiFi.mode(WIFI_AP);
    WiFi.softAP(apSsid, apPassword);
    isAPMode = true;  // 标记为AP模式
  } else {
    // 成功连接到WiFi，使用STA模式
    WiFi.mode(WIFI_STA);
    isAPMode = false;  // 标记为STA模式
  }

  // 无论连接状态如何，都启动Web服务器
  startWebServer();

  client.setInsecure();

  // 只有STA模式下才初始化NTP和获取天气
  if (!isAPMode) {
    initNTP();
    fetchWeatherData();
    fetchFeihuaData();  // 初始化时立即获取一次飞花数据
  }

  debugPrintTimeAndIP();
  Serial.println("系统初始化完成");
}

/**
 * @brief 主循环函数
 */
unsigned long GlobalpreviousMillis = 0;  // 用于存储上一次执行操作的时间
const long interval = 1000;              // 设置间隔时间为1000毫秒（即1秒）

void loop() {


  showGif();

  // 使用非阻塞延迟替代delay(1000);
  unsigned long currentMillis = millis();
  if (currentMillis - GlobalpreviousMillis >= interval) {
    // 始终处理Web请求，确保服务器一直运行`
    server.handleClient();

    // 只有非AP模式下才检查WiFi连接状态
    if (!isAPMode && WiFi.status() != WL_CONNECTED) {
      debugPrintTimeAndIP();
      Serial.println("WiFi连接丢失，尝试重新连接...");

      if (!connectToWiFi()) {
        // 连接失败，切换到AP模式
        WiFi.disconnect();
        delay(500);
        WiFi.mode(WIFI_AP);
        WiFi.softAP(apSsid, apPassword);
        isAPMode = true;  // 切换为AP模式
      }
    }

    // 只有STA模式下才更新时间和数据
    if (!isAPMode) {
      updateTime();

      // 检查是否需要更新天气数据
      if (millis() - lastWeatherUpdate >= WEATHER_UPDATE_INTERVAL || lastWeatherUpdate == 0) {
        fetchWeatherData();
        lastWeatherUpdate = millis();
      }

      // 检查是否需要更新飞花数据（每2分钟一次）
      if (millis() - lastFeihuaUpdate >= FEIHUA_UPDATE_INTERVAL || lastFeihuaUpdate == 0) {
        fetchFeihuaData();
        lastFeihuaUpdate = millis();
      }

      processAndDisplayAllInfo();
    }

    GlobalpreviousMillis = currentMillis;  // 记录本次执行的时间以便下次比较
  }
}

void showGif() {
  //每帧间隔时间
  const long interval = 80;

  // 获取当前时间（毫秒）
  unsigned long currentMillis = millis();

  // 检查是否到达帧切换时间
  if (currentMillis - previousMillis >= interval) {
    // 更新上一帧时间为当前时间
    previousMillis = currentMillis;

    // 切换到下一帧（循环播放）
    currentFrame = (currentFrame + 1) % totalFrames;

    // 显示当前帧
    display.clear();
    display.drawXbm(0, 0, 64, 64, frames[currentFrame]);
    display.display();
#ifdef DEBUG
    Serial.println("打印下一帧");
#endif
  }
}