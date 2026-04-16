#include <Arduino.h>
#include <U8g2lib.h>
#include <Bounce2.h>
#include "driver/i2s.h"
#include "SPIFFS.h"
#include <Wire.h>
#include <WiFi.h>
#include <time.h>           // 添加时间库
#include "esp_sntp.h"       // 添加SNTP库

Bounce btnLeft = Bounce();
Bounce btnRight = Bounce();

#define MAX98357_I2S_NUM  I2S_NUM_0 
#define SAMPLE_RATE       16000  
#define MAX98357_DOUT     2  
#define MAX98357_LRC      4
#define MAX98357_BCLK     3

//存放在data文件夹下的音频文件
const char* Vol_File[] = {
    "/start_vo_01.pcm",
    "/start_vo_02.pcm",
    "/start_vo_03.pcm",
    "/lead_vo_01.pcm",
    "/kill_vo_01.pcm",
    "/hurt_vo_01.pcm",
    "/die_vo_01.pcm",
    "/ulti_vo_01.pcm",
};

byte audioLen = sizeof(Vol_File) / sizeof(Vol_File[0]);

constexpr size_t CHUNK_SIZE = 512;
uint8_t buffer[CHUNK_SIZE];

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, /*SCL=*/8, /*SDA=*/9, U8X8_PIN_NONE);

// 全局变量定义
short currentSelection = 0;
bool shouldPlay = false;
unsigned long lastSwitchTime = 0;
const unsigned long switchInterval = 60000;
bool autoSwitchEnabled = true;

// WIFI 变量声明
const char* ssid = "TESTWIFI";
const char* password = "qwertyuiop";

// 时间相关变量
char timeStr[20];           // 存储时间字符串
char dateStr[20];           // 存储日期字符串
bool timeSynced = false;    // 时间是否已同步
unsigned long lastTimeUpdate = 0;
const unsigned long timeUpdateInterval = 1000; // 每秒更新一次时间

// NTP服务器配置
const char* ntpServer = "pool.ntp.org";
const long  gmtOffset_sec = 8 * 3600;   // 东八区 (UTC+8)
const int   daylightOffset_sec = 0;

// 函数声明
void displayUI();
void nextLabel();
void updateTimeDisplay();
void initTime();
void printLocalTime();

// 配置I2S驱动
void MAX98357_Init() {
    i2s_config_t max98357_i2s_config = {
        .mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_TX),
        .sample_rate = SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 6,
        .dma_buf_len = 1024,
        .use_apll = false,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0
    };

    i2s_pin_config_t max98357_gpio_config = {
        .bck_io_num = MAX98357_BCLK,
        .ws_io_num = MAX98357_LRC,
        .data_out_num = MAX98357_DOUT,
        .data_in_num = -1
    };

    i2s_driver_install(MAX98357_I2S_NUM, &max98357_i2s_config, 0, nullptr);
    i2s_set_pin(MAX98357_I2S_NUM, &max98357_gpio_config);
}

// 播放音频函数
void playAudio(int index) {
    if (index < 0 || index >= audioLen) {
        Serial.printf("❌ 无效的音频索引: %d\n", index);
        return;
    }
    
    File audioFile = SPIFFS.open(Vol_File[index], "r");
    if(!audioFile || audioFile.isDirectory()) {
        Serial.printf("❌ 无法打开文件: %s\n", Vol_File[index]);
        return;
    }
    
    Serial.printf("🎵 正在播放: %s\n", Vol_File[index]);
    
    size_t bytesRead, bytesWritten;
    
    while(audioFile.available()) {
        bytesRead = audioFile.read(buffer, CHUNK_SIZE);
        if(bytesRead > 0) {
            i2s_write(MAX98357_I2S_NUM, buffer, bytesRead, &bytesWritten, portMAX_DELAY);
        }
        
        btnLeft.update();
        btnRight.update();
        if(btnLeft.fell() || btnRight.fell()) {
            Serial.println("\n⏹️ 播放中断");
            break;
        }
    }
    
    audioFile.close();
    i2s_zero_dma_buffer(MAX98357_I2S_NUM);
    Serial.println("\n✅ 播放完成");
}

// 初始化时间
void initTime() {
    Serial.println("🕐 初始化时间服务...");
    
    // 配置NTP
    configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
    
    // 等待时间同步
    int retry = 0;
    while (!timeSynced && retry < 30) {
        delay(500);
        Serial.print(".");
        struct tm timeinfo;
        if (getLocalTime(&timeinfo)) {
            timeSynced = true;
            Serial.println("\n✅ 时间同步成功!");
            printLocalTime();
        }
        retry++;
    }
    
    if (!timeSynced) {
        Serial.println("\n⚠️ 时间同步失败，使用本地时间");
    }
}

// 打印当前时间
void printLocalTime() {
    struct tm timeinfo;
    if (!getLocalTime(&timeinfo)) {
        Serial.println("❌ 获取时间失败");
        return;
    }
    
    Serial.println(&timeinfo, "📅 日期: %Y-%m-%d");
    Serial.println(&timeinfo, "🕐 时间: %H:%M:%S");
}

// 更新时间显示
void updateTimeDisplay() {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo)) {
        // 格式化时间 HH:MM:SS
        strftime(timeStr, sizeof(timeStr), "%H:%M:%S", &timeinfo);
        // 格式化日期 YYYY-MM-DD
        strftime(dateStr, sizeof(dateStr), "%Y-%m-%d", &timeinfo);
    } else {
        // 如果获取时间失败，显示本地计时
        unsigned long currentMillis = millis();
        unsigned long seconds = currentMillis / 1000;
        unsigned long minutes = seconds / 60;
        unsigned long hours = minutes / 60;
        
        snprintf(timeStr, sizeof(timeStr), "%02lu:%02lu:%02lu", 
                 hours % 24, minutes % 60, seconds % 60);
        snprintf(dateStr, sizeof(dateStr), "Local Time");
    }
}

// 显示界面函数 - 简化版，只显示时间
void displayUI() {
    u8g2.clearBuffer();
    
    // 更新时间显示
    updateTimeDisplay();
    
    // 使用大字体显示时间在屏幕中间
    u8g2.setFont(u8g2_font_logisoso30_tn);  // 使用大数字字体
    
    // 计算时间字符串的宽度，以便居中显示
    int timeWidth = u8g2.getStrWidth(timeStr);
    int timeX = (128 - timeWidth) / 2;
    
    // 显示时间（居中）
    u8g2.setCursor(timeX, 38);  // Y坐标调整到垂直居中
    u8g2.print(timeStr);
    
    // 使用小字体显示日期在时间下方
    u8g2.setFont(u8g2_font_6x10_tf);
    
    // 计算日期字符串的宽度，以便居中显示
    int dateWidth = u8g2.getStrWidth(dateStr);
    int dateX = (128 - dateWidth) / 2;
    
    // 显示日期（居中，在时间下方）
    u8g2.setCursor(dateX, 55);
    u8g2.print(dateStr);
    
    // 显示选择指示器（底部）
    u8g2.setCursor(0, 63);
    for(int i = 0; i < audioLen; i++) {
        if(i == currentSelection) {
            u8g2.print("★");
        } else {
            u8g2.print("○");
        }
    }
    
    // 显示自动切换状态和选择编号（右上角）
    // u8g2.setCursor(100, 10);
    // if(autoSwitchEnabled) {
    //     u8g2.print("A");
    // }
    
    // u8g2.setCursor(110, 10);
    // u8g2.print(currentSelection);
    
    u8g2.sendBuffer();
}

// 切换到下一个标签
void nextLabel() {
    currentSelection++;
    if(currentSelection >= audioLen) currentSelection = 0;
    shouldPlay = true;
    Serial.printf("⏰ 自动切换到: %d - %s\n", currentSelection, Vol_File[currentSelection]);
    displayUI();
}

void setup() {
    Serial.begin(115200);
    delay(2000);
    Serial.println("\n🔧 系统启动中...");

    // WiFi连接
    WiFi.mode(WIFI_MODE_APSTA);
    WiFi.disconnect();
    delay(100);
    
    Serial.println("正在连接WiFi...");
    WiFi.begin(ssid, password);
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    
    unsigned long startAttemptTime = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < 20000) {
        delay(500);
        Serial.print(".");
    }
    
    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("\n✅ WiFi Connected!");
        Serial.print("IP Address: ");
        Serial.println(WiFi.localIP());
        
        // WiFi连接成功后初始化时间
        initTime();
    } else {
        Serial.println("\n❌ WiFi Connection Failed!");
    }
    
    // 启动热点
    Serial.println("\n正在启动热点...");
    bool apStarted = WiFi.softAP("ESP32-C3_Project", "123456789");
    
    if(apStarted) {
        Serial.print("✅ 热点启动成功！名称：ESP32-C3_Project，IP：");
        Serial.println(WiFi.softAPIP());
    } else {
        Serial.println("❌ 热点启动失败！");
    }

    // OLED初始化
    u8g2.begin();
    Serial.println("✅ OLED 初始化完成");
    
    u8g2.enableUTF8Print();
    u8g2.setContrast(255);
    
    // 显示启动画面
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x10_tf);
    u8g2.setCursor(10, 20);
    u8g2.print("System Start");
    u8g2.setCursor(10, 35);
    u8g2.print("Time Sync...");
    u8g2.sendBuffer();
    
    delay(500);
    
    MAX98357_Init();
    Serial.println("✅ I2S 音频初始化完成");
    
    if (!SPIFFS.begin(true)) {
        Serial.println("❌ SPIFFS 挂载失败");
        ESP.restart();
    }
    
    // 列出 SPIFFS 中的文件
    Serial.println("📁 SPIFFS 文件列表:");
    File root = SPIFFS.open("/");
    File file = root.openNextFile();
    while(file) {
        Serial.printf("  %s - %.2f KB\n", 
                     file.name(), 
                     file.size() / 1024.0);
        file = root.openNextFile();
    }
    root.close();
    
    btnLeft.attach(10, INPUT_PULLUP);
    btnLeft.interval(25);
    btnRight.attach(1, INPUT_PULLUP);
    btnRight.interval(25);
    
    Serial.println("✅ 按钮初始化完成");
    Serial.println("🎮 使用左/右按钮选择音频文件");
    Serial.println("⏰ 自动切换已启用 (每1分钟)");
    Serial.println("=================================");
    
    // 初始化时间记录
    lastSwitchTime = millis();
    lastTimeUpdate = millis();
    
    // 初始显示界面
    displayUI();
}

void loop() {
    // 按钮检测
    btnLeft.update();
    btnRight.update();
    
    // 按钮控制
    if(btnLeft.fell()) {
        Serial.println("⬅️ 左按钮按下");
        currentSelection--;
        if(currentSelection < 0) currentSelection = audioLen - 1;
        shouldPlay = true;
        lastSwitchTime = millis();
        Serial.printf("选择: %d - %s\n", currentSelection, Vol_File[currentSelection]);
        displayUI();
    }
    
    if(btnRight.fell()) {
        Serial.println("➡️ 右按钮按下");
        currentSelection++;
        if(currentSelection >= audioLen) currentSelection = 0;
        shouldPlay = true;
        lastSwitchTime = millis();
        Serial.printf("选择: %d - %s\n", currentSelection, Vol_File[currentSelection]);
        displayUI();
    }
    
    // 每秒更新时间显示
    if (millis() - lastTimeUpdate >= timeUpdateInterval) {
        lastTimeUpdate = millis();
        displayUI();  // 重绘整个界面更新时间
    }
    
    // 检查是否到达自动切换时间
    if(autoSwitchEnabled && (millis() - lastSwitchTime >= switchInterval)) {
        Serial.println("⏰ 自动切换时间到");
        nextLabel();
        lastSwitchTime = millis();
    }
    
    // 播放选中的音频
    if(shouldPlay) {
        Serial.println("🎵 开始播放音频");
        shouldPlay = false;
        playAudio(currentSelection);
    }
}