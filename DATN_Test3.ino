// --- THÔNG TIN TEMPLATE BẮT BUỘC (CẦN SỬA) ---
// BẠN PHẢI THAY THẾ CHÍNH XÁC CÁC GIÁ TRỊ NÀY TỪ TEMPLATE BLYNK CỦA BẠN
#define BLYNK_TEMPLATE_ID "TMPL6Mtd66fHa"
#define BLYNK_TEMPLATE_NAME "Tuoi Cay Tu Dong"
// ---------------------------------------------
// ----------------------------------------------------
// THƯ VIỆN BẮT BUỘC
// ----------------------------------------------------
#include <WiFi.h>
#include <WiFiClient.h>
#include <BlynkSimpleEsp32.h>
#include <NTPClient.h>
#include <WiFiUdp.h>


// ----------------------------------------------------
// THÔNG TIN BLYNK VÀ WIFI (CẦN SỬA)
// ----------------------------------------------------
char auth[] = "0l0hwPiy-_8VJ8dUTVcjVGrD9hYxYEXa"; // Đã dán Auth Token của bạn
char ssid[] = "Xiaomi";     // SSID của bạn
char pass[] = "44448888";         // Mật khẩu của bạn

// ----------------------------------------------------
// KHAI BÁO CHÂN VÀ HẰNG SỐ
// ----------------------------------------------------
const int SOIL_MOISTURE_PIN = 32;       // Cảm biến độ ẩm đất (Analog - GPIO32)
const int RAIN_SENSOR_PIN = 4;          // Cảm biến mưa (Digital - GPIO4) 
const int RELAY_PIN = 23;               // Chân điều khiển Relay (GPIO23 - Active HIGH)
const long BAUD_RATE = 115200;

// --- GIÁ TRỊ HIỆU CHỈNH & NGƯỠNG ---
const int AIR_VALUE = 4095;             // Giá trị Analog Khô (0% độ ẩm)
const int WATER_VALUE = 3000;           // Giá trị Analog Ướt (100% độ ẩm) 
const int MOISTURE_THRESHOLD_DRY = 50;  // BẬT bơm nếu độ ẩm dưới 50%
const int MOISTURE_THRESHOLD_WET = 65;  // TẮT bơm nếu độ ẩm trên 65%
const int SCHEDULE_DURATION_MINUTES = 2; // Thời gian tưới theo lịch cố định (2 phút)

// --- CẤU HÌNH NTP ---
WiFiUDP ntpUDP;
const long utcOffsetInSeconds = 7 * 3600; // GMT+7 cho Việt Nam
NTPClient timeClient(ntpUDP, "pool.ntp.org", utcOffsetInSeconds);

// --- BIẾN ĐIỀU KHIỂN BLYNK VÀ CHẾ ĐỘ ---
const int MODE_HUMIDITY_VP = V1;        // Nút Độ ẩm
const int MODE_SCHEDULE_VP = V2;        // Nút Khung giờ
const int MOISTURE_DISPLAY_VP = V3;     // Chân hiển thị độ ẩm (%)
const int MANUAL_OVERRIDE_VP = V4;      // Công tắc Ghi đè Thủ công (Dùng để báo status bơm)
const int SCHEDULE_HOUR_VP = V10;       // Giờ tưới cố định
const int SCHEDULE_MINUTE_VP = V11;     // Phút tưới cố định

unsigned long previousCheckMillis = 0;
const long checkInterval = 3000;        // Kiểm tra logic mỗi 3 giây
static bool pumpOn = false;             // Trạng thái hiện tại của bơm (true/false)
static int currentMode = 0;             // 1=Độ ẩm, 2=Khung giờ, 0=Tắt
static bool manualOverride = false;     // Trạng thái ghi đè thủ công
static bool isSyncing = false;          // Cờ đồng bộ Blynk (ngăn vòng lặp)
static int targetHour = 7;              
static int targetMinute = 0;            
static unsigned long scheduleStartMillis = 0; 


// ----------------------------------------------------
// HÀM ĐỌC VÀ LỌC GIÁ TRỊ CẢM BIẾN
// ----------------------------------------------------

// Lọc trung bình giá trị Analog
int readRawAnalogValue() {
    long totalValue = 0;
    const int numReadings = 15; 
    for (int i = 0; i < numReadings; i++) {
        totalValue += analogRead(SOIL_MOISTURE_PIN);
        delay(1); 
    }
    return totalValue / numReadings; 
}

// Chuyển đổi giá trị Analog sang phần trăm độ ẩm
int getMoisturePercent() {
    int soilAnalogValue = readRawAnalogValue();
    // Ánh xạ dải Analog (Ướt -> Khô) sang dải phần trăm (100 -> 0)
    int soilMoisturePercent = map(soilAnalogValue, WATER_VALUE, AIR_VALUE, 100, 0);

    if (soilMoisturePercent < 0) { soilMoisturePercent = 0; }
    if (soilMoisturePercent > 100) { soilMoisturePercent = 100; }
    
    return soilMoisturePercent;
}

// Cập nhật trạng thái bơm và đồng bộ hóa V4 (Công tắc Ghi đè)
void updatePumpStatus(bool newState) {
    if (pumpOn != newState) {
        pumpOn = newState;
        // --- LOGIC ACTIVE-HIGH: BẬT=HIGH, TẮT=LOW ---
        digitalWrite(RELAY_PIN, pumpOn ? HIGH : LOW); 
        
        // --- ĐỒNG BỘ CÔNG TẮC V4 ---
        isSyncing = true; 
        Blynk.virtualWrite(MANUAL_OVERRIDE_VP, pumpOn ? 1 : 0);
        isSyncing = false; 
        // ---------------------------
        
        Serial.printf("[BOM] Trang thai moi: %s\n", pumpOn ? "BAT" : "TAT");
    }
}

// ----------------------------------------------------
// LOGIC ĐIỀU KHIỂN BLYNK
// ----------------------------------------------------

// V4: Bật/Tắt Thủ công (Ưu tiên cao nhất)
BLYNK_WRITE(MANUAL_OVERRIDE_VP) {
    int pinValue = param.asInt();

    if (isSyncing) {
        return; // Bỏ qua lệnh nếu code tự động đồng bộ
    }

    if (pinValue == 1) {
        manualOverride = true;
        Serial.println(">>> CHE DO GHI DE (MANUAL) KICH HOAT: BAT BOM");
        updatePumpStatus(true); 
    } else {
        manualOverride = false;
        Serial.println(">>> CHE DO GHI DE (MANUAL) TAT: TAT BOM");
        updatePumpStatus(false); 
    }
    // Đảm bảo các chế độ tự động khác bị tắt
    Blynk.virtualWrite(MODE_HUMIDITY_VP, 0);
    Blynk.virtualWrite(MODE_SCHEDULE_VP, 0);
    currentMode = 0;
}

// V1: Chế độ Độ ẩm
BLYNK_WRITE(MODE_HUMIDITY_VP) {
    int pinValue = param.asInt();
    if (pinValue == 1) {
        currentMode = 1;
        Blynk.virtualWrite(MODE_SCHEDULE_VP, 0); 
        
        // Tắt chế độ ghi đè khi chọn chế độ tự động
        Blynk.virtualWrite(MANUAL_OVERRIDE_VP, 0); 
        manualOverride = false;
        Serial.println(">>> CHON CHE DO: DO AM");
    } else if (currentMode == 1) {
        currentMode = 0;
        updatePumpStatus(false); 
        Serial.println(">>> CHE DO TU DONG TAT");
    }
}

// V2: Chế độ Khung giờ
BLYNK_WRITE(MODE_SCHEDULE_VP) {
    int pinValue = param.asInt();
    if (pinValue == 1) {
        currentMode = 2;
        Blynk.virtualWrite(MODE_HUMIDITY_VP, 0);
        
        // Tắt chế độ ghi đè khi chọn chế độ tự động
        Blynk.virtualWrite(MANUAL_OVERRIDE_VP, 0);
        manualOverride = false;
        Serial.println(">>> CHON CHE DO: KHUNG GIO");
    } else if (currentMode == 2) {
        currentMode = 0;
        updatePumpStatus(false); 
        Serial.println(">>> CHE DO TU DONG TAT");
    }
}

// V10: Cài đặt Giờ tưới
BLYNK_WRITE(SCHEDULE_HOUR_VP) {
    targetHour = param.asInt();
    Serial.printf("[LICH] Gio muc tieu cap nhat: %02d:%02d\n", targetHour, targetMinute);
}

// V11: Cài đặt Phút tưới
BLYNK_WRITE(SCHEDULE_MINUTE_VP) {
    targetMinute = param.asInt();
    Serial.printf("[LICH] Gio muc tieu cap nhat: %02d:%02d\n", targetHour, targetMinute);
}

// ----------------------------------------------------
// LOGIC CHÍNH: KIỂM TRA MỌI THỨ
// ----------------------------------------------------

void checkAllLogic() {
    
    // --- ƯU TIÊN 1: KIỂM TRA GHI ĐÈ THỦ CÔNG ---
    if (manualOverride) {
        return; // Bỏ qua tất cả logic tự động
    }

    // --- ƯU TIÊN 2: KIỂM TRA CẢM BIẾN MƯA ---
    int rainDigitalValue = digitalRead(RAIN_SENSOR_PIN); 
    bool isRaining = (rainDigitalValue == LOW); 
    
    if (isRaining) {
        if (pumpOn) {
            updatePumpStatus(false);
            Serial.println("[MUA] PHAT HIEN MUA: Ngung bom.");
        }
        return; // Dừng mọi logic tưới khác khi trời mưa
    }

    // --- LOGIC CHUNG (Chỉ chạy khi KHÔNG có Ghi đè và KHÔNG có Mưa) ---
    int soilMoisturePercent = getMoisturePercent(); 
    Blynk.virtualWrite(MOISTURE_DISPLAY_VP, soilMoisturePercent);

    // 2. KIỂM TRA CHẾ ĐỘ ĐỘ ẨM (MODE 1)
    if (currentMode == 1) {
        bool isTooDry = (soilMoisturePercent < MOISTURE_THRESHOLD_DRY); 
        bool isWetEnoughToStop = (soilMoisturePercent >= MOISTURE_THRESHOLD_WET); 

        if (pumpOn) {
            if (isWetEnoughToStop) { 
                updatePumpStatus(false);
                Serial.printf("[DO AM] DAT DU AM (%d%%): TAT BOM.\n", soilMoisturePercent);
            }
        } else {
            if (isTooDry) { 
                updatePumpStatus(true);
                Serial.printf("[DO AM] DAT QUA KHO (%d%%): BAT BOM.\n", soilMoisturePercent);
            }
        }
    }

    // 3. KIỂM TRA CHẾ ĐỘ KHUNG GIỜ (MODE 2)
    else if (currentMode == 2) {
        timeClient.update();
        int currentHour = timeClient.getHours();
        int currentMinute = timeClient.getMinutes();

        // Kiểm tra xem đã đến giờ BẮT ĐẦU tưới chưa
        if (currentHour == targetHour && currentMinute == targetMinute) {
            if (!pumpOn && scheduleStartMillis == 0) {
                updatePumpStatus(true);
                scheduleStartMillis = millis(); 
                Serial.println("[LICH] BAT DAU TUOI THEO LICH.");
            }
        }
        
        if (pumpOn && scheduleStartMillis != 0) {
            unsigned long elapsedMinutes = (millis() - scheduleStartMillis) / 60000;
            if (elapsedMinutes >= SCHEDULE_DURATION_MINUTES) {
                updatePumpStatus(false);
                scheduleStartMillis = 0; 
                Serial.println("[LICH] KET THUC TUOI (2 PHUT).");
            }
        }

        // Tự reset nếu qua thời gian bắt đầu
        if (currentHour != targetHour || currentMinute != targetMinute) {
            scheduleStartMillis = 0; 
        }
    }
    
    // Gửi dữ liệu Analog thô và các trạng thái khác lên Serial Monitor
    Serial.printf("Analog: %d | Do am: %d%% | Mode: %d\n", 
                    readRawAnalogValue(), soilMoisturePercent, currentMode);
}


// ----------------------------------------------------
// SETUP CHÍNH
// ----------------------------------------------------

void setup() {
    Serial.begin(BAUD_RATE);
    
    // Cấu hình chân
    pinMode(RELAY_PIN, OUTPUT);
    pinMode(RAIN_SENSOR_PIN, INPUT_PULLUP);
    digitalWrite(RELAY_PIN, LOW); // TẮT bơm ban đầu (Active HIGH)

    // THIẾT LẬP KẾT NỐI WIFI VÀ IN RA TRẠNG THÁI
    Serial.print("Dang ket noi Wi-Fi voi SSID: ");
    Serial.println(ssid);
    WiFi.begin(ssid, pass);
    
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 20) {
        delay(500);
        Serial.print(".");
        attempts++;
    }

    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("\nWiFi da ket noi thanh cong!");
        Serial.print("Dia chi IP: ");
        Serial.println(WiFi.localIP());
        
        // KẾT NỐI VÀ KHỞI TẠO BLYNK/NTP SAU KHI CÓ WIFI
        Blynk.begin(auth, ssid, pass);
        Serial.println("Blynk dang ket noi...");

        timeClient.begin();
        
        Blynk.syncAll(); // Đồng bộ các giá trị từ Blynk Server
        
        Serial.println("[BLYNK] Da san sang.");
        
    } else {
        Serial.println("\n!!! LOI KET NOI WIFI. Chuong trinh se chay OFFINE.");
    }
}

// ----------------------------------------------------
// LOOP CHÍNH
// ----------------------------------------------------

void loop() {
    // Chỉ chạy Blynk nếu đã kết nối WiFi
    if (WiFi.status() == WL_CONNECTED) {
        Blynk.run();
        timeClient.update(); 
    }
    
    unsigned long currentMillis = millis();

    // Kiểm tra logic theo chu kỳ 3 giây (non-blocking)
    if (currentMillis - previousCheckMillis >= checkInterval) {
        previousCheckMillis = currentMillis;
        
        checkAllLogic();
    }
}