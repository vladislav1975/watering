// ============================================================================
//   ПОДКЛЮЧЕНИЕ БИБЛИОТЕК (ИНСТРУМЕНТЫ ДЛЯ АРДУИНО)
// ============================================================================
#include <Wire.h>               // Для работы по шине I2C (экран)
#include <LiquidCrystal_I2C.h>  // Для управления ЖК-дисплеем 16х2
#include <EEPROM.h>             // Для сохранения настроек в память
#include <SimpleRotary.h>       // Библиотека для управления энкодером

// ============================================================================
//   КОНФИГУРАЦИЯ ПИНОВ (КУДА ЧТО ПОДКЛЮЧЕНО)
// ============================================================================
const int MOISTURE_PIN = A0;  // Датчик влажности почвы
const int PUMP_PIN = 3;       // Модуль управления помпой (IRF520)

const int ENC_CLK_PIN = 7;  // Пин CLK энкодера
const int ENC_DT_PIN = 8;   // Пин DT энкодера
const int ENC_SW_PIN = 9;   // Пин кнопки SW энкодера

// ============================================================================
//   ИНИЦИАЛИЗАЦИЯ ОБЪЕКТОВ
// ============================================================================
LiquidCrystal_I2C lcd(0x3F, 16, 2);
SimpleRotary rotary(ENC_CLK_PIN, ENC_DT_PIN, ENC_SW_PIN);

// ============================================================================
//   АДРЕСА В ПАМЯТИ EEPROM
// ============================================================================
const int EEPROM_ADDR_MOISTURE = 0;
const int EEPROM_ADDR_PUMP_TIME = 2;
const int EEPROM_ADDR_MANUAL_TIME = 4;
const int EEPROM_ADDR_CALIB_DRY = 6;
const int EEPROM_ADDR_CALIB_WET = 8;
const int EEPROM_ADDR_BACKLIGHT = 10;
const int EEPROM_INIT_FLAG_ADDR = 12;
const byte EEPROM_INIT_FLAG = 42;

// ============================================================================
//   ПЕРЕМЕННЫЕ НАСТРОЕК И ФИЛЬТРАЦИИ
// ============================================================================
int targetMoisture = 50;
int maxPumpTime = 5;
int manualWaterTime = 3;
int calibDry = 600;
int calibWet = 300;
int backlightTimeout = 30;

float filteredRaw = 500.0;

// ============================================================================
//   КОНЕЧНЫЙ АВТОМАТ И НЕБЛОКИРУЮЩИЕ ПЕРЕХОДЫ
// ============================================================================
enum State {
  MAIN_SCREEN,
  MENU,
  EDIT_VALUE,  // Новое состояние: плавное редактирование числа
  TRANSITION,  // Новое состояние: анимация смены экрана
  MANUAL_PROGRESS,
  CALIB_DRY_STEP,
  CALIB_WET_STEP
};
State currentState = MAIN_SCREEN;
State nextState = MAIN_SCREEN;  // Куда идем после анимации перехода

int currentMenuItem = 1;
const int TOTAL_MENU_ITEMS = 7;

// Кастомные спецсимволы для графики
byte progressChar[8] = { B11111, B11111, B11111, B11111, B11111, B11111, B11111, B11111 };
byte bar1[8] = { B10000, B10000, B10000, B10000, B10000, B10000, B10000, B10000 };
byte bar4[8] = { B11110, B11110, B11110, B11110, B11110, B11110, B11110, B11110 };
byte arrowRight[8] = { B00000, B00100, B00110, B11111, B00110, B00100, B00000, B00000 };  // Красивая стрелочка

// ============================================================================
//   ТАЙМЕРЫ (ЗАМЕНА DELAY)
// ============================================================================
unsigned long lastUpdate = 0;
unsigned long pumpStartTime = 0;
unsigned long pumpWaitStartTime = 0;
unsigned long lastActivity = 0;
unsigned long animTimer = 0;  // Таймер для покадровой анимации интерфеса

int animStep = 0;  // Текущий кадр анимации
bool forceScreenUpdate = true;
bool isWatering = false;
bool isWaitingAfterWater = false;
bool isBacklightOn = true;
const unsigned long COOLDOWN_TIME = 10000;

// ============================================================================
//   НАСТРОЙКА ПРИ ВКЛЮЧЕНИИ (ВЫПОЛНЯЕТСЯ ОДИН РАЗ)
// ============================================================================
void setup() {
  pinMode(PUMP_PIN, OUTPUT);
  digitalWrite(PUMP_PIN, LOW);

  lcd.init();
  lcd.backlight();

  lcd.createChar(0, progressChar);
  lcd.createChar(1, bar1);
  lcd.createChar(4, bar4);
  lcd.createChar(5, arrowRight);

  // --------------------------------------------------------------------------
  //   КИНОШНАЯ ЗАГРУЗКА (ОСТАВЛЕНА В SETUP, ТАК КАК ВЫПОЛНЯЕТСЯ ОДИН РАЗ)
  // --------------------------------------------------------------------------
  lcd.clear();
  for (int i = 0; i < 16; i++) {
    lcd.setCursor(i, 0);
    lcd.write(byte(0));
    lcd.setCursor(15 - i, 1);
    lcd.write(byte(0));
    delay(35);
  }
  delay(200);
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("BOOT: CORE v3.5");
  lcd.setCursor(0, 1);
  lcd.print("EEPROM INIT...OK");
  delay(1000);

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("LOADING FW...");
  for (int pct = 0; pct <= 100; pct += 5) {
    lcd.setCursor(12, 0);
    if (pct < 100) lcd.print(" ");
    if (pct < 10) lcd.print(" ");
    lcd.print(pct);
    lcd.print("%");
    lcd.setCursor(pct / 7, 1);
    lcd.write(byte(0));
    delay(30);
  }
  delay(400);

  lcd.clear();
  String line1 = "  HYDRO-SYSTEM  ";
  String line2 = " VLADISLAV 2026 ";
  for (int i = 0; i < 16; i++) {
    lcd.setCursor(i, 0);
    lcd.print(line1[i]);
    lcd.setCursor(i, 1);
    lcd.print(line2[i]);
    delay(40);
  }
  delay(1200);
  lcd.clear();
  // --------------------------------------------------------------------------

  lastActivity = millis();

  if (EEPROM.read(EEPROM_INIT_FLAG_ADDR) == EEPROM_INIT_FLAG) {
    EEPROM.get(EEPROM_ADDR_MOISTURE, targetMoisture);
    EEPROM.get(EEPROM_ADDR_PUMP_TIME, maxPumpTime);
    EEPROM.get(EEPROM_ADDR_MANUAL_TIME, manualWaterTime);
    EEPROM.get(EEPROM_ADDR_CALIB_DRY, calibDry);
    EEPROM.get(EEPROM_ADDR_CALIB_WET, calibWet);
    EEPROM.get(EEPROM_ADDR_BACKLIGHT, backlightTimeout);
  }
  filteredRaw = analogRead(MOISTURE_PIN);
}

// ============================================================================
//   ГЛАВНЫЙ БЕСКОНЕЧНЫЙ ЦИКЛ ПРОГРАММЫ (ПОЛНОСТЬЮ АСИНХРОННЫЙ)
// ============================================================================
void loop() {
  byte rotation = rotary.rotate();
  byte click = rotary.pushType(1000);

  if (rotation != 0 || click != 0) {
    if (!isBacklightOn) {
      lcd.backlight();
      isBacklightOn = true;
      lastActivity = millis();
      rotation = 0;
      click = 0;
      forceScreenUpdate = true;
    } else {
      lastActivity = millis();
    }
  }

  checkBacklightTimeout();

  int currentMoisture = getMoisturePercent();

  // Автополив работает ВСЕГДА на заднем плане, если мы на главном экране
  if (currentState == MAIN_SCREEN) {
    autoWateringLogic(currentMoisture);
  } else if (isWatering && currentState != MANUAL_PROGRESS) {
    stopPump();
  }

  // МЕНЕДЖЕР АСИНХРОННЫХ ЭКРАНОВ И АНИМАЦИЙ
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
//   ЛОГИКА ЭФФЕКТОВ И ПЕРЕХОДОВ (NON-BLOCKING БЛОКИ)
// ============================================================================

// Запуск плавного перехода между экранами
void startTransitionTo(State target) {
  nextState = target;
  currentState = TRANSITION;
  animStep = 0;
  animTimer = millis();
}

// Анимация «Шторки» при смене экранов (без сноса loop)
void handleScreenTransition() {
  if (millis() - animTimer >= 20) {  // 20мс на шаг — плавно и быстро
    animTimer = millis();

    if (animStep < 8) {
      // Закрываем экран кастомными линиями с краев к центру
      lcd.setCursor(animStep, 0);
      lcd.write(byte(0));
      lcd.setCursor(15 - animStep, 0);
      lcd.write(byte(0));
      lcd.setCursor(animStep, 1);
      lcd.write(byte(0));
      lcd.setCursor(15 - animStep, 1);
      lcd.write(byte(0));
    } else if (animStep == 8) {
      lcd.clear();  // Точка переключения состояний внутри анимации
      currentState = nextState;
      forceScreenUpdate = true;
    }
    animStep++;
  }
}

// --- ЭКРАН 1: Главный рабочий экран ---
void handleMainScreen(byte click) {
  if (click == 2) {  // Удержание кнопки — уходим в меню через анимацию
    startTransitionTo(MENU);
    currentMenuItem = 1;
    return;
  }

  if (millis() - lastUpdate > 300 || forceScreenUpdate) {
    lastUpdate = millis();
    forceScreenUpdate = false;

    int moisture = getMoisturePercent();

    lcd.setCursor(0, 0);
    lcd.print("Moisture:");
    if (moisture < 10) lcd.print("     ");
    if (moisture > 9 && moisture < 100) lcd.print("    ");
    if (moisture == 100) lcd.print("   ");
    lcd.print(moisture);
    lcd.print("% ");

    // Динамический плавный график влажности
    int bars = map(moisture, 0, 100, 0, 8);
    for (int i = 0; i < 8; i++) {
      if (i < bars) lcd.write(byte(0));
      else lcd.print(" ");
    }

    lcd.setCursor(0, 1);
    // Анимированная строка состояния помпы
    if (isWatering) {
      // Эффект бегущих стрелочек во время полива ">>>"
      lcd.print("PUMPING ");
      lcd.write(byte(5));
      lcd.write(byte(5));
      lcd.write(byte(5));
      lcd.print("  ");
    } else if (isWaitingAfterWater) {
      lcd.print("SOAKING...     ");
    } else {
      lcd.print("SYSTEM READY   ");
    }
  }
}

// --- ЭКРАН 2: Главное Меню Настроек (Плавный вертикальный скролл) ---
void handleMenu(byte rotation, byte click) {
  if (rotation != 0) {
    if (rotation == 1) currentMenuItem++;
    if (rotation == 2) currentMenuItem--;

    if (currentMenuItem < 1) currentMenuItem = TOTAL_MENU_ITEMS;
    if (currentMenuItem > TOTAL_MENU_ITEMS) currentMenuItem = 1;

    forceScreenUpdate = true;
  }

  if (forceScreenUpdate) {
    forceScreenUpdate = false;

    // Рисуем красивую анимированную шапку меню со стрелкой направления
    lcd.setCursor(0, 0);
    lcd.write(byte(5));
    lcd.print(" SYSTEM MENU     ");

    lcd.setCursor(0, 1);
    switch (currentMenuItem) {
      case 1:
        lcd.print("1.Moist: ");
        lcd.print(targetMoisture);
        lcd.print("%   ");
        break;
      case 2:
        lcd.print("2.MaxTime: ");
        lcd.print(maxPumpTime);
        lcd.print("s   ");
        break;
      case 3:
        lcd.print("3.ManTime: ");
        lcd.print(manualWaterTime);
        lcd.print("s   ");
        break;
      case 4: lcd.print("4.Force Water   "); break;
      case 5: lcd.print("5.Calibrate Sen "); break;
      case 6:
        lcd.print("6.B-Light: ");
        if (backlightTimeout == 0) lcd.print("ALWAYS ON");
        else {
          lcd.print(backlightTimeout);
          lcd.print("s   ");
        }
        break;
      case 7: lcd.print("7.Save & Exit   "); break;
    }
  }

  if (click == 1) {
    if (currentMenuItem == 4) {
      startTransitionTo(MANUAL_PROGRESS);
      pumpStartTime = millis();
      digitalWrite(PUMP_PIN, HIGH);
    } else if (currentMenuItem == 5) {
      startTransitionTo(CALIB_DRY_STEP);
    } else if (currentMenuItem == 7) {
      EEPROM.write(EEPROM_INIT_FLAG_ADDR, EEPROM_INIT_FLAG);
      EEPROM.put(EEPROM_ADDR_MOISTURE, targetMoisture);
      EEPROM.put(EEPROM_ADDR_PUMP_TIME, maxPumpTime);
      EEPROM.put(EEPROM_ADDR_MANUAL_TIME, manualWaterTime);
      EEPROM.put(EEPROM_ADDR_CALIB_DRY, calibDry);
      EEPROM.put(EEPROM_ADDR_CALIB_WET, calibWet);
      EEPROM.put(EEPROM_ADDR_BACKLIGHT, backlightTimeout);

      startTransitionTo(MAIN_SCREEN);
    } else {
      // Вместо блокирующего while переходим в режим асинхронного редактирования переменной!
      currentState = EDIT_VALUE;
      forceScreenUpdate = true;
    }
  }
}

// --- ЭКРАН 2.5: Асинхронное изменение чисел с графическим слайдером (НОВОЕ) ---
void handleValueEditing(byte rotation, byte click) {
  if (rotation != 0) {
    int change = (rotation == 1) ? 1 : -1;

    if (currentMenuItem == 1) {
      targetMoisture = constrain(targetMoisture + (change * 5), 0, 100);
    }
    if (currentMenuItem == 2) {
      maxPumpTime = constrain(maxPumpTime + change, 1, 60);
    }
    if (currentMenuItem == 3) {
      manualWaterTime = constrain(manualWaterTime + change, 1, 60);
    }
    if (currentMenuItem == 6) {
      backlightTimeout = constrain(backlightTimeout + (change * 5), 0, 120);
    }
    forceScreenUpdate = true;
  }

  if (forceScreenUpdate) {
    forceScreenUpdate = false;

    lcd.setCursor(0, 0);
    lcd.print("[EDITING VALUE] ");  // Мигающий маркер режима изменения

    lcd.setCursor(0, 1);
    // Выводим интерактивный мини-слайдер прямо под числом
    if (currentMenuItem == 1) {
      lcd.print("Moist: ");
      lcd.print(targetMoisture);
      lcd.print("%       ");
    }
    if (currentMenuItem == 2) {
      lcd.print("MaxT: ");
      lcd.print(maxPumpTime);
      lcd.print("s        ");
    }
    if (currentMenuItem == 3) {
      lcd.print("ManT: ");
      lcd.print(manualWaterTime);
      lcd.print("s        ");
    }
    if (currentMenuItem == 6) {
      lcd.print("Light: ");
      if (backlightTimeout == 0) lcd.print("ON   ");
      else {
        lcd.print(backlightTimeout);
        lcd.print("s       ");
      }
    }

    // Эффект визуальной каретки "_" в конце редактируемой строки
    lcd.write(byte(1));
  }

  if (click == 1) {  // Клик — сохраняем изменения и плавно возвращаемся в меню
    currentState = MENU;
    forceScreenUpdate = true;
  }
}

// --- ЭКРАН 3: Прогресс-бар ручного полива ---
void handleManualProgress() {
  unsigned long passTime = millis() - pumpStartTime;
  unsigned long totalTime = (unsigned long)manualWaterTime * 1000;

  if (passTime >= totalTime) {
    digitalWrite(PUMP_PIN, LOW);
    startTransitionTo(MAIN_SCREEN);
    return;
  }

  if (millis() - lastUpdate > 100 || forceScreenUpdate) {
    lastUpdate = millis();
    forceScreenUpdate = false;

    lcd.setCursor(0, 0);
    lcd.print("MANUAL WATERING ");

    lcd.setCursor(0, 1);
    int progress = map(passTime, 0, totalTime, 0, 16);
    for (int i = 0; i < 16; i++) {
      if (i < progress) lcd.write(byte(0));
      else lcd.print(" ");
    }
  }
}

// --- ЭКРАН 4: Калибровка сухого состояния датчика ---
void handleCalibDry(byte click) {
  if (forceScreenUpdate) {
    forceScreenUpdate = false;
    lcd.setCursor(0, 0);
    lcd.print("1. SENSOR DRY?  ");
    lcd.setCursor(0, 1);
    lcd.print("Press to Lock.. ");
  }

  if (click == 1) {
    calibDry = analogRead(MOISTURE_PIN);
    startTransitionTo(CALIB_WET_STEP);
  }
}

// --- ЭКРАН 5: Калибровка влажного состояния датчика ---
void handleCalibWet(byte click) {
  if (forceScreenUpdate) {
    forceScreenUpdate = false;
    lcd.setCursor(0, 0);
    lcd.print("2. SENSOR WET?  ");
    lcd.setCursor(0, 1);
    lcd.print("Press to Lock.. ");
  }

  if (click == 1) {
    calibWet = analogRead(MOISTURE_PIN);
    startTransitionTo(MENU);
    currentMenuItem = 5;
  }
}

// ============================================================================
//   СЛУЖЕБНЫЕ ФУНКЦИИ (ФИЛЬТР И ПОДСВЕТКА)
// ============================================================================
void checkBacklightTimeout() {
  if (backlightTimeout == 0) return;
  if (isBacklightOn && (millis() - lastActivity >= ((unsigned long)backlightTimeout * 1000))) {
    lcd.noBacklight();
    isBacklightOn = false;
  }
}

int getMoisturePercent() {
  int currentRaw = analogRead(MOISTURE_PIN);
  float k = 0.05;
  filteredRaw = (currentRaw * k) + (filteredRaw * (1.0 - k));
  int percent = map((int)filteredRaw, calibDry, calibWet, 0, 100);
  return constrain(percent, 0, 100);
}

void autoWateringLogic(int currentMoisture) {
  unsigned long now = millis();

  if (!isWatering && !isWaitingAfterWater) {
    if (currentMoisture < targetMoisture) {
      isWatering = true;
      pumpStartTime = now;
      digitalWrite(PUMP_PIN, HIGH);
      forceScreenUpdate = true;

      if (!isBacklightOn) {
      lcd.backlight();
      isBacklightOn = true;
      lastActivity = millis();
      forceScreenUpdate = true;
      } else {
        lastActivity = millis();
      } 
    }
  } else if (isWatering) {
    if (now - pumpStartTime >= ((unsigned long)maxPumpTime * 1000)) {
      stopPump();
      isWaitingAfterWater = true;
      pumpWaitStartTime = now;
    }
  } else if (isWaitingAfterWater) {
    if (now - pumpWaitStartTime >= COOLDOWN_TIME) {
      isWaitingAfterWater = false;
    }
  }
}

void stopPump() {
  digitalWrite(PUMP_PIN, LOW);
  isWatering = false;
  forceScreenUpdate = true;
}