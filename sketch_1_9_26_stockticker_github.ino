// ==========================================
// ESP32 STOCK TICKER - Two Page Display
// Hardware: ESP32 + Waveshare 4.2" e-Paper Rev 2.2
// Features: Smooth page transitions, stock + crypto tracking
// ==========================================

#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSans9pt7b.h>
#include <time.h>

// ==========================================
// CONFIGURATION - Update these values
// ==========================================

// WiFi credentials
const char* ssid = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";

// Alpha Vantage API key (get free at: https://www.alphavantage.co/support/#api-key)
const char* apiKey = "YOUR_API_KEY";

// Page 1 stocks (5 symbols)
String page1Stocks[] = {"VRT", "NVDA", "SPOT", "SOUN", "APP"};
int page1Count = 5;

// Page 2 stocks (4 symbols)
String page2Stocks[] = {"AAPL", "GEV", "GEHC", "GE"};
int page2StockCount = 4;

// Page 2 crypto (Bitcoin and Ethereum)
String page2Crypto[] = {"BTC", "ETH"};
int page2CryptoCount = 2;

// Update intervals
const long dataRefreshInterval = 900000;  // 15 minutes = fetch fresh data
const long pageSwapInterval = 60000;      // 60 seconds = swap between pages

// ==========================================
// DISPLAY CONFIGURATION
// ==========================================

// Pin connections for Waveshare 4.2" e-Paper
#define EPD_CS    5
#define EPD_DC    17
#define EPD_RST   16
#define EPD_BUSY  4   // Not used (-1 in constructor for stability)

// Display setup: Portrait mode, cables facing down
// IMPORTANT: Rev 2.2 requires GxEPD2_420_GDEY042T81 driver
GxEPD2_BW<GxEPD2_420_GDEY042T81, GxEPD2_420_GDEY042T81::HEIGHT> 
  display(GxEPD2_420_GDEY042T81(EPD_CS, EPD_DC, EPD_RST, -1));

// ==========================================
// DATA STRUCTURES
// ==========================================

struct StockData {
  String symbol;
  float price;
  float change;
  float changePercent;
  bool isValid;
  bool isCrypto;
};

// Storage for all stock/crypto data
StockData page1Data[5];
StockData page2StockData[4];
StockData page2CryptoData[2];

// Timing trackers
unsigned long lastDataRefresh = 0;
unsigned long lastPageSwap = 0;
int currentPage = 0;  // 0 = page 1, 1 = page 2

// ==========================================
// TIME ZONE CONFIGURATION
// ==========================================

const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = -28800;      // Pacific Time (UTC-8)
const int daylightOffset_sec = 3600;    // Daylight saving adjustment

// ==========================================
// SETUP - Runs once at startup
// ==========================================

void setup() {
  Serial.begin(115200);
  delay(1000);
  
  Serial.println("\n=== ESP32 Stock Ticker Starting ===");
  
  // Initialize e-ink display
  Serial.println("Initializing display...");
  display.init(115200);
  display.setRotation(3);  // Rotation 3 = cables face down
  display.setTextColor(GxEPD_BLACK);
  
  showMessage("Connecting...", "Please wait");
  
  // Connect to WiFi
  Serial.print("Connecting to WiFi: ");
  Serial.println(ssid);
  WiFi.begin(ssid, password);
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 40) {
    delay(500);
    Serial.print(".");
    attempts++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n✓ WiFi Connected!");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
    
    // Configure NTP for time sync
    configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
    
    showMessage("Connected!", "Fetching data...");
    delay(2000);
    
    // Fetch initial stock/crypto data
    updateAllData();
    displayCurrentPage(false);  // false = full refresh on first display
    
    Serial.println("=== Setup Complete ===\n");
  } else {
    Serial.println("\n✗ WiFi Connection Failed!");
    showError("WiFi Failed", "Check credentials");
  }
}

// ==========================================
// MAIN LOOP - Runs continuously
// ==========================================

void loop() {
  unsigned long currentTime = millis();
  
  // Check if time to refresh data (every 15 minutes)
  if (currentTime - lastDataRefresh >= dataRefreshInterval) {
    Serial.println("\n--- Refreshing Stock Data ---");
    updateAllData();
    displayCurrentPage(false);  // false = full refresh to clear ghosting
  }
  
  // Check if time to swap pages (every 60 seconds)
  if (currentTime - lastPageSwap >= pageSwapInterval) {
    Serial.println("\n--- Swapping Display Page ---");
    currentPage = (currentPage == 0) ? 1 : 0;  // Toggle between pages
    lastPageSwap = currentTime;
    displayCurrentPage(true);  // true = partial refresh for smooth transition
  }
  
  delay(1000);
}

// ==========================================
// CHECK IF STOCK MARKET IS OPEN
// ==========================================

bool isMarketOpen() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) {
    return false;  // Can't determine, assume closed
  }
  
  // Convert Pacific Time to Eastern Time for market hours
  int hourET = timeinfo.tm_hour + 3;
  if (hourET >= 24) hourET -= 24;
  
  int minute = timeinfo.tm_min;
  int dayOfWeek = timeinfo.tm_wday;  // 0=Sunday, 6=Saturday
  
  // Weekend check
  if (dayOfWeek == 0 || dayOfWeek == 6) {
    return false;
  }
  
  // Market hours: 9:30 AM - 4:00 PM Eastern Time
  int currentMinutesET = hourET * 60 + minute;
  int marketOpen = 9 * 60 + 30;   // 9:30 AM
  int marketClose = 16 * 60;       // 4:00 PM
  
  return (currentMinutesET >= marketOpen && currentMinutesET < marketClose);
}

// ==========================================
// FETCH DATA FOR ALL STOCKS AND CRYPTO
// ==========================================

void updateAllData() {
  Serial.println("Fetching all stock/crypto data...");
  
  // Fetch Page 1 stocks
  for (int i = 0; i < page1Count; i++) {
    Serial.print("Getting ");
    Serial.print(page1Stocks[i]);
    Serial.print("... ");
    page1Data[i] = getStockQuote(page1Stocks[i]);
    if (page1Data[i].isValid) Serial.println("✓");
    else Serial.println("✗ Failed");
    delay(13000);  // Alpha Vantage rate limit: 5 calls/min
  }
  
  // Fetch Page 2 stocks
  for (int i = 0; i < page2StockCount; i++) {
    Serial.print("Getting ");
    Serial.print(page2Stocks[i]);
    Serial.print("... ");
    page2StockData[i] = getStockQuote(page2Stocks[i]);
    if (page2StockData[i].isValid) Serial.println("✓");
    else Serial.println("✗ Failed");
    delay(13000);
  }
  
  // Fetch Page 2 crypto
  for (int i = 0; i < page2CryptoCount; i++) {
    Serial.print("Getting ");
    Serial.print(page2Crypto[i]);
    Serial.print("... ");
    page2CryptoData[i] = getCryptoQuote(page2Crypto[i]);
    if (page2CryptoData[i].isValid) Serial.println("✓");
    else Serial.println("✗ Failed");
    delay(13000);
  }
  
  lastDataRefresh = millis();
  Serial.println("All data updated!\n");
}

// ==========================================
// GET STOCK QUOTE FROM ALPHA VANTAGE
// ==========================================

StockData getStockQuote(String symbol) {
  StockData data;
  data.symbol = symbol;
  data.isValid = false;
  data.isCrypto = false;
  
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("ERROR: WiFi not connected");
    return data;
  }
  
  HTTPClient http;
  String url = "https://www.alphavantage.co/query?function=GLOBAL_QUOTE&symbol=" 
               + symbol + "&apikey=" + apiKey;
  
  http.begin(url);
  int httpCode = http.GET();
  
  if (httpCode == 200) {
    String payload = http.getString();
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, payload);
    
    if (!error) {
      JsonObject quote = doc["Global Quote"];
      
      if (!quote.isNull()) {
        data.price = quote["05. price"].as<float>();
        data.change = quote["09. change"].as<float>();
        
        String changePercentStr = quote["10. change percent"].as<String>();
        changePercentStr.replace("%", "");
        data.changePercent = changePercentStr.toFloat();
        
        data.isValid = true;
        
        Serial.print("$");
        Serial.print(data.price, 2);
        Serial.print(" ");
        Serial.print(data.change > 0 ? "+" : "");
        Serial.print(data.changePercent, 2);
        Serial.print("%");
      }
    }
  } else {
    Serial.print("HTTP error: ");
    Serial.print(httpCode);
  }
  
  http.end();
  return data;
}

// ==========================================
// GET CRYPTO QUOTE FROM ALPHA VANTAGE
// ==========================================

StockData getCryptoQuote(String symbol) {
  StockData data;
  data.symbol = symbol;
  data.isValid = false;
  data.isCrypto = true;
  
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("ERROR: WiFi not connected");
    return data;
  }
  
  HTTPClient http;
  String url = "https://www.alphavantage.co/query?function=CURRENCY_EXCHANGE_RATE&from_currency=" 
               + symbol + "&to_currency=USD&apikey=" + apiKey;
  
  http.begin(url);
  int httpCode = http.GET();
  
  if (httpCode == 200) {
    String payload = http.getString();
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, payload);
    
    if (!error) {
      JsonObject rate = doc["Realtime Currency Exchange Rate"];
      
      if (!rate.isNull()) {
        data.price = rate["5. Exchange Rate"].as<float>();
        data.change = 0;
        data.changePercent = 0;
        data.isValid = true;
        
        Serial.print("$");
        Serial.print(data.price, 2);
      }
    }
  } else {
    Serial.print("HTTP error: ");
    Serial.print(httpCode);
  }
  
  http.end();
  return data;
}

// ==========================================
// DISPLAY CURRENT PAGE
// usePartial: true = smooth partial refresh (no flash)
//             false = full refresh (clears ghosting)
// ==========================================

void displayCurrentPage(bool usePartial) {
  if (currentPage == 0) {
    displayPage1(usePartial);
  } else {
    displayPage2(usePartial);
  }
}

// ==========================================
// DISPLAY PAGE 1 - Five Stocks
// ==========================================

void displayPage1(bool usePartial) {
  Serial.println("Displaying Page 1...");
  
  // Choose refresh mode
  if (usePartial) {
    display.setPartialWindow(0, 0, 300, 400);  // Smooth update, no flash
  } else {
    display.setFullWindow();  // Full flash to clear ghosting
  }
  
  display.firstPage();
  
  do {
    display.fillScreen(GxEPD_WHITE);
    
    // Header
    display.setFont(&FreeSansBold12pt7b);
    display.setCursor(5, 20);
    display.print("STOCK TICKER");
    
    // Market status
    display.setFont(&FreeSans9pt7b);
    display.setCursor(5, 38);
    if (isMarketOpen()) {
      display.print("Market: OPEN");
    } else {
      display.print("Market: CLOSED");
    }
    
    display.drawLine(0, 45, 300, 45, GxEPD_BLACK);
    
    // Display stocks
    int yPos = 75;
    for (int i = 0; i < page1Count; i++) {
      if (page1Data[i].isValid) {
        drawStock(page1Data[i], yPos);
        yPos += 60;  // Spacing between stocks
      }
    }
    
    // Footer
    drawFooter(1);
    
  } while (display.nextPage());
  
  Serial.println("✓ Page 1 displayed\n");
}

// ==========================================
// DISPLAY PAGE 2 - Four Stocks + Crypto
// ==========================================

void displayPage2(bool usePartial) {
  Serial.println("Displaying Page 2...");
  
  // Choose refresh mode
  if (usePartial) {
    display.setPartialWindow(0, 0, 300, 400);  // Smooth update, no flash
  } else {
    display.setFullWindow();  // Full flash to clear ghosting
  }
  
  display.firstPage();
  
  do {
    display.fillScreen(GxEPD_WHITE);
    
    // Header
    display.setFont(&FreeSansBold12pt7b);
    display.setCursor(5, 20);
    display.print("STOCK TICKER");
    
    // Market status
    display.setFont(&FreeSans9pt7b);
    display.setCursor(5, 38);
    if (isMarketOpen()) {
      display.print("Market: OPEN");
    } else {
      display.print("Market: CLOSED");
    }
    
    display.drawLine(0, 45, 300, 45, GxEPD_BLACK);
    
    // Display stocks
    int yPos = 75;
    for (int i = 0; i < page2StockCount; i++) {
      if (page2StockData[i].isValid) {
        drawStock(page2StockData[i], yPos);
        yPos += 50;  // Tighter spacing on page 2
      }
    }
    
    // Crypto Watch section
    yPos += 10;
    display.setFont(&FreeSansBold9pt7b);
    display.setCursor(5, yPos);
    display.print("CRYPTO WATCH");
    display.drawLine(0, yPos + 5, 300, yPos + 5, GxEPD_BLACK);
    yPos += 30;
    
    for (int i = 0; i < page2CryptoCount; i++) {
      if (page2CryptoData[i].isValid) {
        drawCrypto(page2CryptoData[i], yPos);
        yPos += 40;
      }
    }
    
    // Footer
    drawFooter(2);
    
  } while (display.nextPage());
  
  Serial.println("✓ Page 2 displayed\n");
}

// ==========================================
// DRAW SINGLE STOCK (helper function)
// ==========================================

void drawStock(StockData stock, int yPos) {
  // Symbol
  display.setFont(&FreeSansBold18pt7b);
  display.setCursor(5, yPos);
  display.print(stock.symbol);
  
  // Price (right-aligned)
  String priceStr = "$" + String(stock.price, 2);
  display.setFont(&FreeSansBold12pt7b);
  int16_t x1, y1;
  uint16_t w, h;
  display.getTextBounds(priceStr, 0, 0, &x1, &y1, &w, &h);
  display.setCursor(295 - w, yPos);
  display.print(priceStr);
  
  // Change amount and percent (right-aligned)
  yPos += 22;
  String changeStr = "";
  if (stock.change > 0) {
    changeStr = "+$";
  } else {
    changeStr = "-$";
  }
  changeStr += String(abs(stock.change), 2);
  changeStr += " (";
  if (stock.change > 0) {
    changeStr += "+";
  }
  changeStr += String(stock.changePercent, 2) + "%)";
  
  display.setFont(&FreeSans9pt7b);
  display.getTextBounds(changeStr, 0, 0, &x1, &y1, &w, &h);
  display.setCursor(295 - w, yPos);
  display.print(changeStr);
  
  // Up/down arrow indicator
  int arrowX = 295 - w - 18;
  if (stock.changePercent > 0) {
    // Up arrow
    display.fillTriangle(arrowX, yPos-3, arrowX-5, yPos+3, arrowX+5, yPos+3, GxEPD_BLACK);
  } else if (stock.changePercent < 0) {
    // Down arrow
    display.fillTriangle(arrowX-5, yPos-3, arrowX+5, yPos-3, arrowX, yPos+3, GxEPD_BLACK);
  }
}

// ==========================================
// DRAW CRYPTO (simpler, no % change shown)
// ==========================================

void drawCrypto(StockData crypto, int yPos) {
  // Symbol
  display.setFont(&FreeSansBold12pt7b);
  display.setCursor(5, yPos);
  display.print(crypto.symbol);
  
  // Price (right-aligned)
  String priceStr = "$" + String(crypto.price, 2);
  display.setFont(&FreeSans9pt7b);
  int16_t x1, y1;
  uint16_t w, h;
  display.getTextBounds(priceStr, 0, 0, &x1, &y1, &w, &h);
  display.setCursor(295 - w, yPos);
  display.print(priceStr);
}

// ==========================================
// DRAW FOOTER (timestamp + page number)
// ==========================================

void drawFooter(int pageNum) {
  display.drawLine(0, 378, 300, 378, GxEPD_BLACK);
  display.setFont();  // Use default small font
  
  struct tm timeinfo;
  if (getLocalTime(&timeinfo)) {
    // Format Pacific Time
    char timePT[10];
    strftime(timePT, sizeof(timePT), "%I:%M %p", &timeinfo);
    
    // Calculate Eastern Time (add 3 hours)
    int hourET = timeinfo.tm_hour + 3;
    int isPM = 0;
    if (hourET >= 24) hourET -= 24;
    if (hourET >= 12) {
      isPM = 1;
      if (hourET > 12) hourET -= 12;
    }
    if (hourET == 0) hourET = 12;
    
    char timeET[10];
    sprintf(timeET, "%d:%02d %s", hourET, timeinfo.tm_min, isPM ? "PM" : "AM");
    
    // Display both time zones
    display.setCursor(5, 393);
    display.print(timePT);
    display.print(" PT (");
    display.print(timeET);
    display.print(" ET)");
  }
  
  // Page number (right-aligned)
  String pageStr = "Pg. " + String(pageNum) + "/2";
  int16_t x1, y1;
  uint16_t w, h;
  display.getTextBounds(pageStr, 0, 0, &x1, &y1, &w, &h);
  display.setCursor(295 - w, 393);
  display.print(pageStr);
}

// ==========================================
// HELPER FUNCTIONS
// ==========================================

void showMessage(String title, String message) {
  display.setFullWindow();
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    display.setFont(&FreeSansBold12pt7b);
    display.setCursor(20, 180);
    display.print(title);
    display.setFont(&FreeSans9pt7b);
    display.setCursor(20, 210);
    display.print(message);
  } while (display.nextPage());
}

void showError(String title, String message) {
  display.setFullWindow();
  display.firstPage();
  do {
    display.fillScreen(GxEPD_WHITE);
    display.setFont(&FreeSansBold12pt7b);
    display.setCursor(20, 180);
    display.print("ERROR:");
    display.setCursor(20, 210);
    display.print(title);
    display.setFont(&FreeSans9pt7b);
    display.setCursor(20, 240);
    display.print(message);
  } while (display.nextPage());
}