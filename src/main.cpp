// ============================================================================
//                    AUTOMATIC WATERING STATION
//                         TEST 26 - UI UPGRADE
// ============================================================================
//
// База: TEST 25.2
// Платформа: Arduino Nano / ATmega328P
// LCD: 16x2 I2C
// Энкодер: SimpleRotary
// Память настроек: EEPROM
// Защита: AVR Watchdog 8 s
//
// ГЛАВНАЯ ИДЕЯ TEST 26:
// ----------------------
// Логика автоматического полива остаётся простой и надёжной.
// Основное изменение этой версии — пользовательский интерфейс:
//   * красивое анимированное приветствие;
//   * собственные символы LCD;
//   * информативный главный экран;
//   * последовательное меню настроек;
//   * анимация автоматического полива;
//   * анимация cooldown / soaking;
//   * отдельная анимация ручного полива;
//   * настройка времени подсветки;
//   * ручной полив;
//   * отдельное время ручного полива.
//
// ВАЖНО:
// Все длительные UI-операции после запуска работают без delay() и
// обслуживаются через millis(). Это позволяет не блокировать loop().
// Единственное исключение — короткая стартовая заставка в setup().
// Она выполняется только один раз до запуска watchdog.
// ============================================================================

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <EEPROM.h>
#include <SimpleRotary.h>
#include <avr/wdt.h>

// ============================================================================
//                         КОНФИГУРАЦИЯ ПИНОВ
// ============================================================================

const int MOISTURE_PIN = A0;     // Аналоговый выход датчика влажности
const int PUMP_PIN     = 3;      // Управление IRF520 / помпой

const int ENC_CLK_PIN = 7;       // CLK энкодера
const int ENC_DT_PIN  = 8;       // DT энкодера
const int ENC_SW_PIN  = 9;       // Кнопка энкодера

// ============================================================================
//                              ОБЪЕКТЫ
// ============================================================================

LiquidCrystal_I2C lcd(0x3F, 16, 2);
SimpleRotary rotary(ENC_CLK_PIN, ENC_DT_PIN, ENC_SW_PIN);

// ============================================================================
//                         ВЕРСИЯ ПРОГРАММЫ
// ============================================================================

const char FW_VERSION[] = "TEST 26.0";

// ============================================================================
//                         АДРЕСА EEPROM
// ============================================================================

const int EEPROM_ADDR_MOISTURE   = 0;
const int EEPROM_ADDR_PUMP_TIME  = 2;
const int EEPROM_ADDR_MANUAL_TIME = 4;
const int EEPROM_ADDR_CALIB_DRY  = 6;
const int EEPROM_ADDR_CALIB_WET  = 8;
const int EEPROM_ADDR_BACKLIGHT  = 10;
const int EEPROM_INIT_FLAG_ADDR  = 12;
const int EEPROM_ADDR_COOLDOWN   = 13;

const byte EEPROM_INIT_FLAG = 42;

// ============================================================================
//                         НАСТРОЙКИ СИСТЕМЫ
// ============================================================================

int targetMoisture  = 50;     // Желаемая влажность, %
int maxPumpTime     = 5;      // Время автоматического полива, секунд
int manualWaterTime = 3;      // Время ручного полива, секунд
int calibDry        = 600;    // Значение датчика в сухом состоянии
int calibWet        = 300;    // Значение датчика во влажном состоянии
int backlightTimeout = 30;    // Таймаут подсветки, 0 = всегда включена
int minMoistureForWatering = 10; // Минимальная влажность для полива, %
int currentMoisture = 0;   // Текущее значение влажности, %

// Время впитывания воды после полива.
unsigned long COOLDOWN_TIME = 10000UL;

// ============================================================================
//                         ФИЛЬТРАЦИЯ ДАТЧИКА
// ============================================================================

float filteredRaw = 500.0;
const float SENSOR_FILTER_K = 0.01; // Коэффициент фильтрации EMA (0.0..1.0)

// ============================================================================
//                         СОСТОЯНИЯ ИНТЕРФЕЙСА
// ============================================================================

enum State {
  MAIN_SCREEN,
  MENU,
  EDIT_VALUE,
  TRANSITION,
  MANUAL_PROGRESS,
  CALIB_DRY_STEP,
  CALIB_WET_STEP
};

State currentState = MAIN_SCREEN;
State nextState    = MAIN_SCREEN;

// В меню 9 пунктов:
// 1. Target Moisture
// 2. Auto Pump Time
// 3. Soaking Time  
// 4. Manual Water
// 5. Calibration
// 6. Backlight
// 7. Manual Time
// 8. System Info
// 9. Save & Exit
const int TOTAL_MENU_ITEMS = 9;
int currentMenuItem = 1;

// ============================================================================
//                         СОСТОЯНИЕ ПОЛИВА
// ============================================================================

bool isWatering = false;
bool isWaitingAfterWater = false;

unsigned long pumpStartTime     = 0;
unsigned long pumpWaitStartTime = 0;

// ============================================================================
//                         ПОДСВЕТКА LCD
// ============================================================================

bool isBacklightOn = true;
unsigned long lastActivity = 0;

// ============================================================================
//                         ТАЙМЕРЫ UI
// ============================================================================

unsigned long lastUpdate = 0;
unsigned long animTimer = 0;
unsigned long mainPageTimer = 0;
unsigned long introTimer = 0;
unsigned long lastMoistureRead = 0;

const unsigned long moistureReadInterval = 100UL; // Интервал чтения влажности в миллисекундах

int animStep = 0;
byte animationFrame = 0;
byte mainPage = 0;

bool forceScreenUpdate = true;

// ============================================================================
//                   ПОЛУЧЕНИЕ ПОЛЬЗОВАТЕЛЬСКИХ СИМВОЛОВ
// ============================================================================
// LCD HD44780 позволяет хранить одновременно только 8 пользовательских
// символов (0..7). Поэтому мы выбираем небольшой универсальный набор.
//
// 0 = заполненный блок       -> графики / progress bar
// 1 = маленькая капля        -> анимация воды
// 2 = большая капля          -> анимация воды
// 3 = шестерёнка кадр 1      -> cooldown
// 4 = шестерёнка кадр 2      -> cooldown
// 5 = растение               -> intro / status
// 6 = стрелка                -> меню
// 7 = smile                  -> READY :)
// ============================================================================

byte charBlock[8] = {
  B11111,
  B11111,
  B11111,
  B11111,
  B11111,
  B11111,
  B11111,
  B11111
};

byte charDropSmall[8] = {
  B00100,
  B01110,
  B11111,
  B11111,
  B01110,
  B00100,
  B00000,
  B00000
};

byte charDropBig[8] = {
  B00100,
  B01110,
  B11111,
  B11111,
  B11111,
  B01110,
  B00100,
  B00000
};

byte charGear1[8] = {
  B00100,
  B10101,
  B01110,
  B11111,
  B01110,
  B10101,
  B00100,
  B00000
};

byte charGear2[8] = {
  B00100,
  B01110,
  B10101,
  B11111,
  B10101,
  B01110,
  B00100,
  B00000
};

byte charPlant[8] = {
  B00100,
  B01110,
  B00100,
  B01110,
  B10101,
  B00100,
  B00100,
  B01110
};

byte charArrow[8] = {
  B00000,
  B00100,
  B00110,
  B11111,
  B00110,
  B00100,
  B00000,
  B00000
};

byte charSmile[8] = {
  B00000,
  B01010,
  B00000,
  B00000,
  B10001,
  B01110,
  B00000,
  B00000
};

// ============================================================================
//                            ПРОТОТИПЫ ФУНКЦИЙ
// ============================================================================

void createCustomCharacters();
void showIntro();
void handleScreenTransition();
void startTransitionTo(State target);

void handleMainScreen(byte click);
void handleMenu(byte rotation, byte click);
void handleValueEditing(byte rotation, byte click);
void handleManualProgress();
void handleCalibDry(byte click);
void handleCalibWet(byte click);

void checkBacklightTimeout();
void wakeDisplay();
void saveSettings();
void drawProgressBar(int progress);
void printPadded(const __FlashStringHelper *text);
void clearLine(byte row);

int getMoisturePercent();
void autoWateringLogic(int currentMoisture);
void stopPump();
void startManualWatering();

// ============================================================================
//                              SETUP
// ============================================================================

void setup() {
  pinMode(PUMP_PIN, OUTPUT);
  digitalWrite(PUMP_PIN, LOW);

  lcd.init();
  lcd.backlight();
  isBacklightOn = true;

  createCustomCharacters();

  // --------------------------------------------------------------------------
  // Красивое однократное приветствие.
  // Watchdog ещё НЕ включён, поэтому стартовая заставка может использовать
  // короткие delay(). После заставки вся рабочая часть — через millis().
  // --------------------------------------------------------------------------
  showIntro();

  Serial.begin(9600);

  // --------------------------------------------------------------------------
  // Загрузка сохранённых настроек из EEPROM.
  // --------------------------------------------------------------------------
  if (EEPROM.read(EEPROM_INIT_FLAG_ADDR) == EEPROM_INIT_FLAG) {
    EEPROM.get(EEPROM_ADDR_MOISTURE, targetMoisture);
    EEPROM.get(EEPROM_ADDR_PUMP_TIME, maxPumpTime);
    EEPROM.get(EEPROM_ADDR_MANUAL_TIME, manualWaterTime);
    EEPROM.get(EEPROM_ADDR_CALIB_DRY, calibDry);
    EEPROM.get(EEPROM_ADDR_CALIB_WET, calibWet);
    EEPROM.get(EEPROM_ADDR_BACKLIGHT, backlightTimeout);

    byte savedCooldown = EEPROM.read(EEPROM_ADDR_COOLDOWN);
    if (savedCooldown != 255) {
      int cooldownSeconds = constrain(savedCooldown, 5, 60);
      COOLDOWN_TIME = (unsigned long)cooldownSeconds * 1000UL;
    }

    // Дополнительная защита от случайно повреждённых значений EEPROM.
    targetMoisture   = constrain(targetMoisture, 0, 100);
    maxPumpTime      = constrain(maxPumpTime, 1, 60);
    manualWaterTime  = constrain(manualWaterTime, 1, 60);
    backlightTimeout = constrain(backlightTimeout, 0, 120);
  }

  filteredRaw = analogRead(MOISTURE_PIN);
  currentMoisture = getMoisturePercent();

  lastActivity = millis();
  mainPageTimer = millis();
  forceScreenUpdate = true;

  // Watchdog 8 секунд.
  wdt_enable(WDTO_8S);

  Serial.println();

  Serial.println("Current Raw,Filtered Raw,Moisture %,EMA Coefficient");

}

// ============================================================================
//                              LOOP
// ============================================================================

void loop() {
  // Сбрасываем watchdog в каждом проходе loop.
  wdt_reset();

  unsigned long now = millis();


  // --------------------------------------------------------------------------
  // Читаем энкодер.
  // rotate(): 1 = вправо, 2 = влево.
  // pushType(1000): 1 = короткое нажатие, 2 = удержание.
  // --------------------------------------------------------------------------
  byte rotation = rotary.rotate();
  byte click = rotary.pushType(1000);

  // Любое действие пользователя будит LCD.
  // Если LCD был выключен, первое действие только включает его.
  if (rotation != 0 || click != 0) {
    if (!isBacklightOn) {
      wakeDisplay();
      rotation = 0;
      click = 0;
    } else {
      lastActivity = millis();
    }
  }

  checkBacklightTimeout();

  if (now - lastMoistureRead >= moistureReadInterval) {
    lastMoistureRead = now;
    currentMoisture = getMoisturePercent();
  }

  // --------------------------------------------------------------------------
  // Автоматический полив работает только на MAIN_SCREEN.
  // Во время меню пользователь имеет полный контроль над интерфейсом.
  // --------------------------------------------------------------------------
  if (currentState == MAIN_SCREEN) {
    autoWateringLogic(currentMoisture);
  }

  // --------------------------------------------------------------------------
  // Менеджер состояний интерфейса.
  // Все рабочие экраны обслуживаются без delay().
  // --------------------------------------------------------------------------
  switch (currentState) {
    case TRANSITION:
      handleScreenTransition();
      break;

    case MAIN_SCREEN:
      handleMainScreen(click);
      break;

    case MENU:
      handleMenu(rotation, click);
      break;

    case EDIT_VALUE:
      handleValueEditing(rotation, click);
      break;

    case MANUAL_PROGRESS:
      handleManualProgress();
      break;

    case CALIB_DRY_STEP:
      handleCalibDry(click);
      break;

    case CALIB_WET_STEP:
      handleCalibWet(click);
      break;
  }
}

// ============================================================================
//                         СОЗДАНИЕ CUSTOM CHARACTERS
// ============================================================================

void createCustomCharacters() {
  lcd.createChar(0, charBlock);
  lcd.createChar(1, charDropSmall);
  lcd.createChar(2, charDropBig);
  lcd.createChar(3, charGear1);
  lcd.createChar(4, charGear2);
  lcd.createChar(5, charPlant);
  lcd.createChar(6, charArrow);
  lcd.createChar(7, charSmile);
}

// ============================================================================
//                              INTRO
// ============================================================================
// Однократная стартовая заставка.
// Здесь специально допускаются короткие delay(), потому что setup() ещё не
// перешёл в нормальный рабочий режим и watchdog ещё не включён.
// ============================================================================

void showIntro() {
  lcd.clear();

  // --- Кадр 1: капли появляются с краёв ---
  for (byte i = 0; i < 8; i++) {
    lcd.setCursor(i, 0);
    lcd.write(byte((i & 1) ? 1 : 2));
    lcd.setCursor(15 - i, 1);
    lcd.write(byte((i & 1) ? 2 : 1));
    delay(100);
  }

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(F("  HYDRO-SYSTEM  "));
  lcd.setCursor(0, 1);
  lcd.write(byte(5));
  lcd.print(F(" DRIP-LAB 48 "));
  lcd.write(byte(5));
  delay(2000);

  // --- Эмуляция загрузки firmware ---
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(F("LOADING FW  "));
  lcd.setCursor(12, 0);
  lcd.print(F("0%"));

  for (byte pct = 0; pct <= 100; pct += 5) {
    lcd.setCursor(0, 1);

    byte bars = map(pct, 0, 100, 0, 16);
    for (byte i = 0; i < 16; i++) {
      if (i < bars) lcd.write(byte(0));
      else lcd.print(' ');
    }

    lcd.setCursor(12, 0);
    if (pct < 10) lcd.print(' ');
    lcd.print(pct);
    lcd.print('%');

    delay(120);
  }

  delay(700);

  // --- Кадр с версией ---
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(F("  DRIP-LAB 48  "));
  lcd.setCursor(0, 1);
  lcd.print(F("VER. 26.0 READY"));
  delay(1200);

  // --- Автор / год ---
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(F("Designed by Vlad"));
  lcd.setCursor(0, 1);
  lcd.print(F("Automatic Plant"));
  delay(3000);

  // --- Финальный кадр ---
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(F(" SYSTEM READY "));
  lcd.write(byte(7));
  lcd.setCursor(0, 1);
  lcd.write(byte(5));
  lcd.print(F("  LET'S GROW!"));
  delay(3000);

  lcd.clear();
}

// ============================================================================
//                         ПЕРЕХОД МЕЖДУ ЭКРАНАМИ
// ============================================================================

void startTransitionTo(State target) {
  nextState = target;
  currentState = TRANSITION;
  animStep = 0;
  animTimer = millis();
}

void handleScreenTransition() {
  if (millis() - animTimer < 35) return;

  animTimer = millis();

  if (animStep < 8) {
    // Простая "шторка": блоки закрывают экран от краёв к центру.
    lcd.setCursor(animStep, 0);
    lcd.write(byte(0));
    lcd.setCursor(15 - animStep, 0);
    lcd.write(byte(0));

    lcd.setCursor(animStep, 1);
    lcd.write(byte(0));
    lcd.setCursor(15 - animStep, 1);
    lcd.write(byte(0));
  } else {
    lcd.clear();
    currentState = nextState;
    forceScreenUpdate = true;
    animationFrame = 0;
    lastUpdate = millis();
  }

  animStep++;
}

// ============================================================================
//                            MAIN SCREEN
// ============================================================================

void handleMainScreen(byte click) {
  // Долгое нажатие открывает меню.
  if (click == 2) {
    currentMenuItem = 1;
    startTransitionTo(MENU);
    return;
  }

  // Во время автоматического полива главный экран полностью заменяется
  // специальной анимацией.
  if (isWatering) {
    if (millis() - lastUpdate >= 250 || forceScreenUpdate) {
      lastUpdate = millis();
      forceScreenUpdate = false;

      unsigned long elapsed = millis() - pumpStartTime;
      unsigned long total = (unsigned long)maxPumpTime * 1000UL;
      int remaining = (elapsed < total) ? (int)((total - elapsed + 999UL) / 1000UL) : 0;

      lcd.setCursor(0, 0);
      lcd.print(F("WATERING "));
      lcd.write(byte(animationFrame ? 2 : 1));
      lcd.print(F("      "));

      lcd.setCursor(0, 1);
      lcd.print(F("Time: "));
      if (remaining < 10) lcd.print(' ');
      lcd.print(remaining);
      lcd.print(F("s "));

      drawProgressBar((int)map((long)elapsed, 0L, (long)total, 0L, 16L));

      animationFrame ^= 1;
    }
    return;
  }

  // После полива показываем отдельную cooldown-анимацию.
  if (isWaitingAfterWater) {
    if (millis() - lastUpdate >= 350 || forceScreenUpdate) {
      lastUpdate = millis();
      forceScreenUpdate = false;

      unsigned long elapsed = millis() - pumpWaitStartTime;
      unsigned long left = (elapsed < COOLDOWN_TIME) ? (COOLDOWN_TIME - elapsed) : 0;
      int seconds = (int)((left + 999UL) / 1000UL);

      lcd.setCursor(0, 0);
      lcd.print(F("SOAKING "));
      lcd.write(byte(animationFrame ? 4 : 3));
      lcd.print(F("       "));

      lcd.setCursor(0, 1);
      lcd.print(F("READY IN "));
      if (seconds < 10) lcd.print(' ');
      lcd.print(seconds);
      lcd.print(F("s     "));

      animationFrame ^= 1;
    }
    return;
  }

  // --------------------------------------------------------------------------
  // Обычный информативный экран.
  // Две страницы автоматически меняются каждые 3 секунды.
  // --------------------------------------------------------------------------
  if (millis() - mainPageTimer >= 3000UL) {
    mainPageTimer = millis();
    mainPage ^= 1;
    forceScreenUpdate = true;
  }

  if (millis() - lastUpdate >= 500 || forceScreenUpdate) {
    lastUpdate = millis();
    forceScreenUpdate = false;

    //int moisture = getMoisturePercent();

    if (mainPage == 0) {
      // Первая строка намеренно укладывается ровно в 16 символов.
      // Пример: "M:63% T:55%     "
      lcd.setCursor(0, 0);
      lcd.print(F("M:"));
      if (currentMoisture < 100) lcd.print(' ');
      if (currentMoisture < 10) lcd.print(' ');
      lcd.print(currentMoisture);
      lcd.print(F("% T:"));
      if (targetMoisture < 100) lcd.print(' ');
      if (targetMoisture < 10) lcd.print(' ');
      lcd.print(targetMoisture);
      lcd.print('%');
      lcd.print(F("    "));

      lcd.setCursor(0, 1);
      lcd.print(F("SOIL "));
      int bars = map(currentMoisture, 0, 100, 0, 10);
      for (byte i = 0; i < 10; i++) {
        if (i < bars) lcd.write(byte(0));
        else lcd.print(' ');
      }
      lcd.write(byte(5));
    } else {
      lcd.setCursor(0, 0);
      lcd.print(F("AUTO:ON PUMP:OFF"));

      lcd.setCursor(0, 1);
      lcd.print(F("HOLD = SETTINGS "));
    }
  }
}

// ============================================================================
//                              MENU
// ============================================================================

void handleMenu(byte rotation, byte click) {
  if (rotation != 0) {
    if (rotation == 1) currentMenuItem++;
    if (rotation == 2) currentMenuItem--;

    if (currentMenuItem < 1) currentMenuItem = TOTAL_MENU_ITEMS;
    if (currentMenuItem > TOTAL_MENU_ITEMS) currentMenuItem = 1;

    forceScreenUpdate = true;
    lastActivity = millis();
  }

  if (forceScreenUpdate) {
    forceScreenUpdate = false;

    lcd.setCursor(0, 0);
    lcd.write(byte(6));
    lcd.print(F(" SYSTEM MENU"));
    lcd.print(currentMenuItem);
    lcd.print('/');
    lcd.print(TOTAL_MENU_ITEMS);
    lcd.print(' ');

    lcd.setCursor(0, 1);

    switch (currentMenuItem) {
      case 1:
        lcd.print(F("Target: "));
        lcd.print(targetMoisture);
        lcd.print(F("%        "));
        break;

      case 2:
        lcd.print(F("Auto Pump: "));
        lcd.print(maxPumpTime);
        lcd.print(F("s     "));
        break;

      case 3:
        lcd.print(F("Soaking:  "));
        lcd.print(COOLDOWN_TIME / 1000);
        lcd.print(F("s     "));
        break;

      case 4:
        lcd.print(F("Manual Water"));
        lcd.print(F("     "));
        break;

      case 5:
        lcd.print(F("Calibrate Sensor"));
        break;

      case 6:
        lcd.print(F("Backlight: "));
        if (backlightTimeout == 0) {
          lcd.print(F("ON"));
        } else {
          lcd.print(backlightTimeout);
          lcd.print('s');
        }
        lcd.print(F("    "));
        break;

      case 7:
        lcd.print(F("Manual Time: "));
        lcd.print(manualWaterTime);
        lcd.print('s');
        lcd.print(F("   "));
        break;

      case 8:
        lcd.print(F("System Info"));
        lcd.print(F("       "));
        break;

      case 9:
        lcd.print(F("SAVE & EXIT     "));
        break;
    }
  }

  // Долгое нажатие в меню = сразу сохранить и выйти.
  if (click == 2) {
    saveSettings();
    startTransitionTo(MAIN_SCREEN);
    return;
  }

  if (click != 1) return;

  switch (currentMenuItem) {
    case 1:
      currentState = EDIT_VALUE;
      forceScreenUpdate = true;
      break;

    case 2:
      currentState = EDIT_VALUE;
      forceScreenUpdate = true;
      break;

    case 3:
      currentState = EDIT_VALUE;
      forceScreenUpdate = true;
      break;

    case 4:
      // Ручной полив стартует сразу после нажатия.
      startManualWatering();
      break;

    case 5:
      startTransitionTo(CALIB_DRY_STEP);
      break;

    case 6:
      currentState = EDIT_VALUE;
      forceScreenUpdate = true;
      break;

    case 7:
      currentState = EDIT_VALUE;
      forceScreenUpdate = true;
      break;

    case 8:
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print(F("WATERING STATION"));
      lcd.setCursor(0, 1);
      lcd.print(F("VER.>26.0 / VLAD"));
      lastUpdate = millis();
      forceScreenUpdate = false;
      // Информационный экран остаётся на месте до следующего действия.
      break;

    case 9:
      saveSettings();
      startTransitionTo(MAIN_SCREEN);
      break;
  }
}

// ============================================================================
//                         РЕДАКТИРОВАНИЕ ЗНАЧЕНИЙ
// ============================================================================

void handleValueEditing(byte rotation, byte click) {
  if (rotation != 0) {
    int change = (rotation == 1) ? 1 : -1;

    switch (currentMenuItem) {
      case 1:
        // Влажность меняется шагом 5%.
        targetMoisture = constrain(targetMoisture + change * 5, 0, 100);
        break;

      case 2:
        // Автоматический pump time: 1..60 s.
        maxPumpTime = constrain(maxPumpTime + change, 1, 60);
        break;

      case 3:
        // Soaking time: 5..60 s.
        COOLDOWN_TIME = (unsigned long)constrain((COOLDOWN_TIME / 1000) + change * 5, 5, 60) * 1000UL;
        break;

      case 6:
        // Подсветка: 0 = всегда включена, далее шаг 5 s.
        backlightTimeout = constrain(backlightTimeout + change * 5, 0, 120);
        break;

      case 7:
        // Ручной полив: 1..60 s.
        manualWaterTime = constrain(manualWaterTime + change, 1, 60);
        break;
    }

    forceScreenUpdate = true;
    lastActivity = millis();
  }

  if (forceScreenUpdate) {
    forceScreenUpdate = false;

    lcd.setCursor(0, 0);
    lcd.print(F("< EDIT VALUE >  "));

    lcd.setCursor(0, 1);

    switch (currentMenuItem) {
      case 1:
        lcd.print(F("Target: "));
        lcd.print(targetMoisture);
        lcd.print(F("%       "));
        break;

      case 2:
        lcd.print(F("Auto Pump: "));
        lcd.print(maxPumpTime);
        lcd.print(F("s      "));
        break;

      case 3:
        lcd.print(F("Soaking: "));
        lcd.print(COOLDOWN_TIME / 1000);
        lcd.print(F("s     "));
        break;

      case 6:
        lcd.print(F("Light: "));
        if (backlightTimeout == 0) {
          lcd.print(F("ALWAYS ON"));
        } else {
          lcd.print(backlightTimeout);
          lcd.print(F(" sec"));
        }
        lcd.print(F("    "));
        break;

      case 7:
        lcd.print(F("Manual: "));
        lcd.print(manualWaterTime);
        lcd.print(F(" sec     "));
        break;
    }
  }

  // Нажатие = принять значение и вернуться в меню.
  if (click == 1 || click == 2) {
    currentState = MENU;
    forceScreenUpdate = true;
  }
}

// ============================================================================
//                         РУЧНОЙ ПОЛИВ
// ============================================================================

void startManualWatering() {
  // Вручную включаем насос независимо от текущей влажности.
  // Значение manualWaterTime берётся из настроек.
  digitalWrite(PUMP_PIN, HIGH);
  isWatering = false;
  isWaitingAfterWater = false;

  pumpStartTime = millis();
  animationFrame = 0;
  forceScreenUpdate = true;

  startTransitionTo(MANUAL_PROGRESS);
}

void handleManualProgress() {
  unsigned long elapsed = millis() - pumpStartTime;
  unsigned long total = (unsigned long)manualWaterTime * 1000UL;

  if (elapsed >= total) {
    digitalWrite(PUMP_PIN, LOW);
    startTransitionTo(MAIN_SCREEN);
    return;
  }

  if (millis() - lastUpdate >= 180 || forceScreenUpdate) {
    lastUpdate = millis();
    forceScreenUpdate = false;

    int remaining = (int)((total - elapsed + 999UL) / 1000UL);

    lcd.setCursor(0, 0);
    lcd.print(F("MANUAL WATER "));
    lcd.write(byte(animationFrame ? 2 : 1));
    lcd.print(' ');

    lcd.setCursor(0, 1);
    lcd.print(F("LEFT "));
    if (remaining < 10) lcd.print(' ');
    lcd.print(remaining);
    lcd.print(F("s "));

    int progress = (int)map((long)elapsed, 0L, (long)total, 0L, 9L);
    for (byte i = 0; i < 9; i++) {
      if (i < progress) lcd.write(byte(0));
      else lcd.print(' ');
    }

    animationFrame ^= 1;
  }
}

// ============================================================================
//                            КАЛИБРОВКА
// ============================================================================

void handleCalibDry(byte click) {
  if (forceScreenUpdate) {
    forceScreenUpdate = false;
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("SENSOR DRY? "));
    lcd.write(byte(5));
    lcd.setCursor(0, 1);
    lcd.print(F("PRESS TO LOCK"));
  }

  if (click == 1) {
    calibDry = analogRead(MOISTURE_PIN);
    startTransitionTo(CALIB_WET_STEP);
  }
}

void handleCalibWet(byte click) {
  if (forceScreenUpdate) {
    forceScreenUpdate = false;
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print(F("SENSOR WET? "));
    lcd.write(byte(1));
    lcd.setCursor(0, 1);
    lcd.print(F("PRESS TO LOCK"));
  }

  if (click == 1) {
    calibWet = analogRead(MOISTURE_PIN);
    currentMenuItem = 4;
    startTransitionTo(MENU);
  }
}

// ============================================================================
//                         BACKLIGHT
// ============================================================================

void wakeDisplay() {
  lcd.backlight();
  isBacklightOn = true;
  lastActivity = millis();
  forceScreenUpdate = true;
}

void checkBacklightTimeout() {
  if (backlightTimeout == 0) return;

  if (isBacklightOn &&
      millis() - lastActivity >= (unsigned long)backlightTimeout * 1000UL) {
    lcd.noBacklight();
    isBacklightOn = false;
  }
}

// ============================================================================
//                         ГРАФИКА PROGRESS BAR
// ============================================================================

void drawProgressBar(int progress) {
  progress = constrain(progress, 0, 16);

  for (byte i = 0; i < 16; i++) {
    if (i < progress) lcd.write(byte(0));
    else lcd.print(' ');
  }
}

// ============================================================================
//                         СОХРАНЕНИЕ EEPROM
// ============================================================================

void saveSettings() {
  EEPROM.put(EEPROM_ADDR_MOISTURE, targetMoisture);
  EEPROM.put(EEPROM_ADDR_PUMP_TIME, maxPumpTime);
  EEPROM.put(EEPROM_ADDR_MANUAL_TIME, manualWaterTime);
  EEPROM.put(EEPROM_ADDR_CALIB_DRY, calibDry);
  EEPROM.put(EEPROM_ADDR_CALIB_WET, calibWet);
  EEPROM.put(EEPROM_ADDR_BACKLIGHT, backlightTimeout);
  EEPROM.update(EEPROM_ADDR_COOLDOWN, (byte)(COOLDOWN_TIME / 1000UL));
  EEPROM.update(EEPROM_INIT_FLAG_ADDR, EEPROM_INIT_FLAG);
}

// ============================================================================
//                         ЧТЕНИЕ ВЛАЖНОСТИ
// ============================================================================

int getMoisturePercent() {
  
  int currentRaw = analogRead(MOISTURE_PIN);

  // Экспоненциальный фильтр. Он сглаживает шум датчика и уменьшает
  // вероятность ложного запуска помпы из-за одиночного выброса ADC.
  filteredRaw = (currentRaw * SENSOR_FILTER_K) +
                (filteredRaw * (1.0 - SENSOR_FILTER_K));

  int percent = map((int)filteredRaw, calibDry, calibWet, 0, 100);

  Serial.print(currentRaw);
  Serial.print(",");

  Serial.print((int)filteredRaw);
  Serial.print(",");
  Serial.print(percent);  
  Serial.print(",");
  Serial.println(SENSOR_FILTER_K, 3);  

  return constrain(percent, 0, 100);
}

// ============================================================================
//                       АВТОМАТИЧЕСКИЙ ПОЛИВ
// ============================================================================

void autoWateringLogic(int currentMoisture) {
  unsigned long now = millis();

  // --------------------------------------------------------------------------
  // Обычное состояние: насос выключен, cooldown отсутствует.
  // --------------------------------------------------------------------------
  if (!isWatering && !isWaitingAfterWater) {
    if (currentMoisture < targetMoisture && currentMoisture > minMoistureForWatering) {
     //Serial.println(("Current moisture: " + String(currentMoisture) + "% < target: " + String(targetMoisture) + "%. Starting pump."));
      isWatering = true;
      pumpStartTime = now;
      animationFrame = 0;
      digitalWrite(PUMP_PIN, HIGH);
      forceScreenUpdate = true;

      // Если дисплей был выключен, автоматически показываем пользователю,
      // что система начала полив.
      if (!isBacklightOn) {
        lcd.backlight();
        isBacklightOn = true;
      }
      lastActivity = now;
    }
  }

  // --------------------------------------------------------------------------
  // Насос работает.
  // --------------------------------------------------------------------------
  else if (isWatering) {
    if (now - pumpStartTime >= (unsigned long)maxPumpTime * 1000UL) {
      stopPump();
      isWaitingAfterWater = true;
      pumpWaitStartTime = now;
      animationFrame = 0;
      forceScreenUpdate = true;
    }
  }

  // --------------------------------------------------------------------------
  // После полива ждём, пока вода впитается.
  // --------------------------------------------------------------------------
  else if (isWaitingAfterWater) {
    if (now - pumpWaitStartTime >= COOLDOWN_TIME) {
      isWaitingAfterWater = false;
      forceScreenUpdate = true;
    }
  }
}

// ============================================================================
//                             ОСТАНОВКА ПОМПЫ
// ============================================================================

void stopPump() {
  digitalWrite(PUMP_PIN, LOW);
  isWatering = false;
  forceScreenUpdate = true;
}

// ============================================================================
//                                  END
// ============================================================================
// TEST 26.0 UI UPGRADE
// ============================================================================
