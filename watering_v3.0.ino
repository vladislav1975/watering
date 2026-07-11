// ============================================================================
//   ПОДКЛЮЧЕНИЕ БИБЛИОТЕК (ИНСТРУМЕНТЫ ДЛЯ АРДУИНО)
// ============================================================================
#include <Wire.h>               // Для работы по шине I2C (экран)
#include <LiquidCrystal_I2C.h>  // Для управления ЖК-дисплеем 16х2
#include <EEPROM.h>             // Для сохранения настроек в вечную память платы
#include <SimpleRotary.h>       // Библиотека для умного управления энкодером

// ============================================================================
//   КОНФИГУРАЦИЯ ПИНОВ (КУДА ЧТО ПОДКЛЮЧЕНО)
// ============================================================================
const int MOISTURE_PIN = A0;    // Датчик влажности почвы (в аналоговом порту А0)
const int PUMP_PIN = 3;         // Модуль управления помпой (Транзистор IRF520)

// Назначаем старые кнопочные пины для нашего энкодера:
const int ENC_CLK_PIN = 7;      // Пин CLK энкодера (бывшая кнопка UP)
const int ENC_DT_PIN  = 8;      // Пин DT энкодера (бывшая кнопка DOWN)
const int ENC_SW_PIN  = 9;      // Пин кнопки SW энкодера (бывшая кнопка OK)

// ============================================================================
//   ИНИЦИАЛИЗАЦИЯ ОБЪЕКТОВ (СОЗДАЕМ ЭКРАН И ЭНКОДЕР)
// ============================================================================
LiquidCrystal_I2C lcd(0x3F, 16, 2); // 0x3F my real address

// Создаем объект энкодера и называем его "rotary".
SimpleRotary rotary(ENC_CLK_PIN, ENC_DT_PIN, ENC_SW_PIN);

// ============================================================================
//   АДРЕСА В ПАМЯТИ EEPROM (ДЛЯ СОХРАНЕНИЯ НАСТРОЕК)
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
//   ПЕРЕМЕННЫЕ НАСТРОЕК (ЗНАЧЕНИЯ ПО УМОЛЧАНИЮ)
// ============================================================================
int targetMoisture = 50;       // Целевая влажность почвы (50%)
int maxPumpTime = 5;           // Максимальное время автополива (5 сек)
int manualWaterTime = 3;       // Время ручного полива (3 сек)
int calibDry = 600;            // Сырое значение для сухого датчика
int calibWet = 300;            // Сырое значение для мокрого датчика
int backlightTimeout = 30;     // Экран гаснет через 30 секунд бездействия
float filteredRaw = 500.0;     // Хранит сглаженное сырое значение датчика

// ============================================================================
//   КОНЕЧНЫЙ АВТОМАТ (ДИСПЕТЧЕР РЕЖИМОВ ЭКРАНА)
// ============================================================================
enum State { 
  MAIN_SCREEN,      // Главный рабочий экран
  MENU,             // Главное меню настроек
  MANUAL_PROGRESS,  // Прогресс ручного полива
  CALIB_DRY_STEP,   // Шаг 1 калибровки (Сухой)
  CALIB_WET_STEP    // Шаг 2 калибровки (Мокрый)
};
State currentState = MAIN_SCREEN; 

int currentMenuItem = 1;          // Стрелка меню (пункт от 1 до 7)
const int TOTAL_MENU_ITEMS = 7;   // Всего пунктов меню

// ============================================================================
//   ЭЛЕКТРОННЫЕ ЧАСЫ И ТАЙМЕРЫ
// ============================================================================
unsigned long lastUpdate = 0;          // Часы обновления экрана
unsigned long pumpStartTime = 0;       // Часы старта помпы
unsigned long pumpWaitStartTime = 0;   // Часы начала отдыха помпы
unsigned long lastActivity = 0;        // Часы последнего действия (для подсветки)

bool isWatering = false;               // Флаг: качает ли насос сейчас?
bool isWaitingAfterWater = false;      // Флаг: ждем ли впитывания?
bool isBacklightOn = true;             // Флаг: горит ли сейчас экран?
const unsigned long COOLDOWN_TIME = 10000; // 10 секунд отдыха после полива

// ============================================================================
//   ОПТИМИЗАЦИЯ ЭКРАНА И ЗНАЧОК ГРАФИКА
// ============================================================================
bool forceScreenUpdate = true; 
byte progressChar[8] = {
  B11111, B11111, B11111, B11111, B11111, B11111, B11111, B11111
}; 

// Дополнительные кастомные символы для плавной анимации загрузки
byte bar1[8] = { B10000, B10000, B10000, B10000, B10000, B10000, B10000, B10000 };
byte bar2[8] = { B11000, B11000, B11000, B11000, B11000, B11000, B11000, B11000 };
byte bar3[8] = { B11100, B11100, B11100, B11100, B11100, B11100, B11100, B11100 };
byte bar4[8] = { B11110, B11110, B11110, B11110, B11110, B11110, B11110, B11110 };

// ============================================================================
//   НАСТРОЙКА ПРИ ВКЛЮЧЕНИИ (ВЫПОЛНЯЕТСЯ ОДИН РАЗ)
// ============================================================================
void setup() {
  pinMode(PUMP_PIN, OUTPUT);
  digitalWrite(PUMP_PIN, LOW); // Выключаем помпу на старте

  lcd.init();
  lcd.backlight();
  
  // Загружаем пак кастомных символов для анимаций
  lcd.createChar(0, progressChar); 
  lcd.createChar(1, bar1);
  lcd.createChar(2, bar2);
  lcd.createChar(3, bar3);
  lcd.createChar(4, bar4);
  
  // --------------------------------------------------------------------------
  //   CINEMATIC ВЕЛКАМ-АНИМАЦИЯ v3.1 С ЭМУЛЯЦИЕЙ FW
  // --------------------------------------------------------------------------
  lcd.clear();

  // ЭФФЕКТ 1: Кинетический встречный затвор (Верх идет вправо, низ влево)
  for (int i = 0; i < 16; i++) {
    lcd.setCursor(i, 0);
    lcd.write(byte(0)); 
    
    lcd.setCursor(15 - i, 1);
    lcd.write(byte(0)); 
    delay(35); // Слегка замедлили для веса
  }
  delay(300);

  // ЭФФЕКТ 2: Плавное растворение затвора субпикселями
  for (int i = 15; i >= 0; i--) {
    for (int step = 4; step >= 1; step--) {
      lcd.setCursor(i, 0);  lcd.write(byte(step));
      lcd.setCursor(15 - i, 1); lcd.write(byte(step));
      delay(5);
    }
    lcd.setCursor(i, 0);  lcd.print(" ");
    lcd.setCursor(15 - i, 1); lcd.print(" ");
  }
  delay(200);

  // ЭФФЕКТ 3: Текстовая консоль — Инициализация системы
  lcd.setCursor(0, 0); lcd.print("BOOT: CORE v4.0");
  lcd.setCursor(0, 1); lcd.print("EEPROM INIT...OK");
  delay(1200);
  
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("ADC DETECT... OK");
  lcd.setCursor(0, 1); lcd.print("I2C LCD 0x3F..OK");
  delay(1200);

  // ЭФФЕКТ 4: Эмуляция загрузки прошивки (Фирменный лоадер)
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print("LOADING FW...");
  
  // Строим шкалу прогресса от 0% до 100%
  for (int pct = 0; pct <= 100; pct += 4) {
    // Выводим проценты в конце первой строки
    lcd.setCursor(12, 0);
    if(pct < 100) lcd.print(" ");
    if(pct < 10)  lcd.print(" ");
    lcd.print(pct); lcd.print("%");

    // Вычисляем, сколько полных знакомест (кубиков) нужно нарисовать на 2-й строке
    // 16 символов дисплея * 5 субпикселей в каждом = 80 шагов максимум
    int totalSubPixels = map(pct, 0, 100, 0, 80);
    int fullBlocks = totalSubPixels / 5;
    int remainder = totalSubPixels % 5;

    lcd.setCursor(0, 1);
    // Рисуем полные блоки
    for (int i = 0; i < fullBlocks; i++) {
      lcd.write(byte(0));
    }
    // Рисуем частичный блок, если он есть
    if (fullBlocks < 16) {
      if (remainder > 0) lcd.write(byte(remainder));
      else lcd.print(" ");
    }
    // Забиваем остаток строки пробелами
    for (int i = fullBlocks + 1; i < 16; i++) {
      lcd.print(" ");
    }

    // Имитируем неравномерную скорость загрузки (как на реальных ПК)
    if (pct == 20 || pct == 68) delay(400); // "Затыки" на тяжелых блоках памяти
    else delay(45);
  }
  delay(600);

  // ЭФФЕКТ 5: Дешифровка и финальное проявление карточки автора
  lcd.clear();
  String line1 = "  HYDRO-SYSTEM  ";
  String line2 = " VLADISLAV 2026 ";

  for (int i = 0; i < 16; i++) {
    lcd.setCursor(i, 0); lcd.write(byte(0));
    lcd.setCursor(i, 1); lcd.write(byte(0));
    delay(40); // Медленный, уверенный шаг маркера
    
    lcd.setCursor(i, 0); lcd.print(line1[i]);
    lcd.setCursor(i, 1); lcd.print(line2[i]);
    delay(50);
  }

  // ЭФФЕКТ 6: Стабилизация неонового розжига (Дыхание экрана)
  delay(1500); // Даем полноценно прочитать и оценить масштаб работы
  for (int b = 0; b < 2; b++) {
    lcd.noBacklight();
    delay(90);
    lcd.backlight();
    delay(150);
  }
  delay(1200); 

  lcd.clear();
  // Возвращаем на место стандартный кубик для графика влажности на позицию 0
  lcd.createChar(0, progressChar); 
  // --------------------------------------------------------------------------

  lastActivity = millis(); // Сбрасываем таймер активности
  
  // Читаем сохраненные настройки из EEPROM
  if (EEPROM.read(EEPROM_INIT_FLAG_ADDR) == EEPROM_INIT_FLAG) {
    EEPROM.get(EEPROM_ADDR_MOISTURE, targetMoisture);
    EEPROM.get(EEPROM_ADDR_PUMP_TIME, maxPumpTime);
    EEPROM.get(EEPROM_ADDR_MANUAL_TIME, manualWaterTime);
    EEPROM.get(EEPROM_ADDR_CALIB_DRY, calibDry);
    EEPROM.get(EEPROM_ADDR_CALIB_WET, calibWet);
    EEPROM.get(EEPROM_ADDR_BACKLIGHT, backlightTimeout);
  }

  // Делаем первый замер при старте, чтобы у фильтра не было разгона от нуля
  filteredRaw = analogRead(MOISTURE_PIN);
}
// ============================================================================
//   ГЛАВНЫЙ БЕСКОНЕЧНЫЙ ЦИКЛ ПРОГРАММЫ
// ============================================================================
void loop() {
  // --- ЧТЕНИЕ ЭНКОДЕРА ИЗ БИБЛИОТЕКИ ---
  // .rotate() возвращает: 0 - покой, 1 - вправо, 2 - влево.
  byte rotation = rotary.rotate(); 
  
  // ИСПРАВЛЕНО: Используем .pushType(1000) для одновременного разделения кликов!
  // Он вернет: 0 - покой, 1 - короткий клик при отпускании, 2 - долгий зажим (1000 мс).
  byte click = rotary.pushType(1000); 

  // Проверяем, было ли действие для управления подсветкой экрана
  if (rotation != 0 || click != 0) {
    // --- ПРОБУЖДЕНИЕ ПОДСВЕТКИ ПРИ НАЖАТИИ ---
    if (!isBacklightOn) {
      lcd.backlight();       // Включаем лампочку экрана
      isBacklightOn = true;  
      lastActivity = millis(); 
      
      // Сбрасываем команды для этого цикла, чтобы первый клик из темноты только будил экран
      rotation = 0; 
      click = 0;
      forceScreenUpdate = true; 
    } else {
      lastActivity = millis(); // Если экран горел, продлеваем ему жизнь
    }
  }

  checkBacklightTimeout(); // Проверяем таймер автовыключения подсветки
  
  int currentMoisture = getMoisturePercent(); // Измеряем текущую влажность

  // Логика автоматического полива
  if (currentState == MAIN_SCREEN) {
    autoWateringLogic(currentMoisture);
  } else {
    if (isWatering && currentState != MANUAL_PROGRESS) {
      stopPump(); // Безопасность при копании в меню
    }
  }

  // Распределитель экранов
  switch (currentState) {
    case MAIN_SCREEN:
      handleMainScreen(click);
      break;
    case MENU:
      handleMenu(rotation, click);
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
//   ТАЙМЕР АВТОМАТИЧЕСКОГО ВЫКЛЮЧЕНИЯ ПОДСВЕТКИ ЭКРАНА
// ============================================================================
void checkBacklightTimeout() {
  if (backlightTimeout == 0) return; 

  if (isBacklightOn && (millis() - lastActivity >= ((unsigned long)backlightTimeout * 1000))) {
    lcd.noBacklight();     
    isBacklightOn = false; 
  }
}

// ============================================================================
//   РАСЧЕТ ВЛАЖНОСТИ ПОЧВЫ С БЫСТРЫМ И ПЛАВНЫМ ФИЛЬТРОМ (БЕЗ DELAY)
// ============================================================================
int getMoisturePercent() {
  int currentRaw = analogRead(MOISTURE_PIN); // Мгновенный замер (очень быстрый)
  
  // Коэффициент фильтрации (0.05 = сильное сглаживание, 1.0 = без фильтра)
  float k = 0.05; 
  
  // Формула экспоненциального сглаживания
  filteredRaw = (currentRaw * k) + (filteredRaw * (1.0 - k));

  // Переводим отфильтрованное сырое значение в проценты
  int percent = map((int)filteredRaw, calibDry, calibWet, 0, 100);
  return constrain(percent, 0, 100);
}

// ============================================================================
//   АВТОМАТИЧЕСКАЯ ЛОГИКА ПОЛИВА РАСТЕНИЯ
// ============================================================================
void autoWateringLogic(int currentMoisture) {
  unsigned long now = millis(); 

  if (!isWatering && !isWaitingAfterWater) {
    if (currentMoisture < targetMoisture) {
      isWatering = true;               
      pumpStartTime = now;             
      digitalWrite(PUMP_PIN, HIGH);    
      forceScreenUpdate = true;        
    }
  } 
  else if (isWatering) {
    if (now - pumpStartTime >= ((unsigned long)maxPumpTime * 1000)) {
      stopPump();                      
      isWaitingAfterWater = true;      
      pumpWaitStartTime = now;         
    }
  } 
  else if (isWaitingAfterWater) {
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

// ============================================================================
//   УПРАВЛЕНИЕ И ОТРИСОВКА ЭКРАНОВ (ИНТЕРФЕЙС)
// ============================================================================

// --- ЭКРАН 1: Главный рабочий экран ---
void handleMainScreen(byte click) {
  // ИСПРАВЛЕНО: Ждем сигнал долгого зажатия (click == 2), чтобы зайти в меню
  if (click == 2) {
    currentState = MENU;       
    currentMenuItem = 1;       
    forceScreenUpdate = true;  
    lcd.clear();               
    return;
  }

  if (millis() - lastUpdate > 500 || forceScreenUpdate) {
    lastUpdate = millis();
    forceScreenUpdate = false;

    int moisture = getMoisturePercent();

    lcd.setCursor(0, 0);
    lcd.print("M:");
    if(moisture < 100) lcd.print(" ");
    if(moisture < 10) lcd.print(" ");
    lcd.print(moisture);
    lcd.print("% "); 

    int bars = map(moisture, 0, 100, 0, 8); 
    for (int i = 0; i < 8; i++) {
      if (i < bars) lcd.write(byte(0));    
      else lcd.print(" ");                 
    }

    lcd.setCursor(0, 1);
    lcd.print("Pump: ");
    if (isWatering) lcd.print("ON   "); 
    else if (isWaitingAfterWater) lcd.print("WAIT ");
    else lcd.print("OFF  ");
  }
}

// --- ЭКРАН 2: Главное Меню Настроек ---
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
    lcd.setCursor(0, 0);
    lcd.print(">Menu:          "); 
    lcd.setCursor(0, 1);
    
    switch (currentMenuItem) {
      case 1: lcd.print("1.Set Moist: "); lcd.print(targetMoisture); lcd.print("%   "); break;
      case 2: lcd.print("2.Max Time: ");  lcd.print(maxPumpTime);     lcd.print("s   "); break;
      case 3: lcd.print("3.Man Time: ");  lcd.print(manualWaterTime);  lcd.print("s   "); break;
      case 4: lcd.print("4.Force Water   "); break;
      case 5: lcd.print("5.Calibrate Sen "); break;
      case 6: 
        lcd.print("6.B-Light: "); 
        if (backlightTimeout == 0) lcd.print("ON   ");
        else { lcd.print(backlightTimeout); lcd.print("s   "); }
        break;
      case 7: lcd.print("7.Save & Exit   "); break;
    }
  }

  // ИСПРАВЛЕНО: Короткий клик (click == 1) открывает выбранную настройку
  if (click == 1) {
    forceScreenUpdate = true;
    
    if (currentMenuItem == 4) { 
      currentState = MANUAL_PROGRESS;
      pumpStartTime = millis();        
      digitalWrite(PUMP_PIN, HIGH);    
      lcd.clear();                     
    } 
    else if (currentMenuItem == 5) { 
      currentState = CALIB_DRY_STEP;
      lcd.clear();                     
    } 
    else if (currentMenuItem == 7) { 
      EEPROM.write(EEPROM_INIT_FLAG_ADDR, EEPROM_INIT_FLAG); 
      EEPROM.put(EEPROM_ADDR_MOISTURE, targetMoisture);
      EEPROM.put(EEPROM_ADDR_PUMP_TIME, maxPumpTime);
      EEPROM.put(EEPROM_ADDR_MANUAL_TIME, manualWaterTime);
      EEPROM.put(EEPROM_ADDR_CALIB_DRY, calibDry);
      EEPROM.put(EEPROM_ADDR_CALIB_WET, calibWet);
      EEPROM.put(EEPROM_ADDR_BACKLIGHT, backlightTimeout);
      
      
      currentState = MAIN_SCREEN;      
      lcd.clear();                     
    } 
    else {
      // --- ВНУТРЕННИЙ ЦИКЛ НАСТРОЙКИ ЧИСЕЛ КРУТИЛКОЙ ---
      while (true) { 
        byte subRotation = rotary.rotate();
        
        // ИСПРАВЛЕНО: Внутри точной настройки числа тоже опрашиваем через pushType
        byte subClick = rotary.pushType(1000);
        
        if (subRotation != 0) {
          int change = (subRotation == 1) ? 1 : -1;
          
          if (currentMenuItem == 1) {
            targetMoisture += (change * 5); 
            targetMoisture = constrain(targetMoisture, 0, 100);
          }
          if (currentMenuItem == 2) {
            maxPumpTime += change; 
            maxPumpTime = constrain(maxPumpTime, 1, 60);
          }
          if (currentMenuItem == 3) {
            manualWaterTime += change; 
            manualWaterTime = constrain(manualWaterTime, 1, 60);
          }
          if (currentMenuItem == 6) {
            backlightTimeout += (change * 5); 
            backlightTimeout = constrain(backlightTimeout, 0, 120);
          }
          
          forceScreenUpdate = true;
        }
        
        if (forceScreenUpdate) {
          forceScreenUpdate = false;
          lcd.setCursor(11, 1); 
          
          if (currentMenuItem == 1) { lcd.print(" "); lcd.print(targetMoisture); lcd.print("%_ "); }
          if (currentMenuItem == 2) { lcd.print(" "); lcd.print(maxPumpTime);     lcd.print("s_ "); }
          if (currentMenuItem == 3) { lcd.print(" "); lcd.print(manualWaterTime);  lcd.print("s_ "); }
          if (currentMenuItem == 6) { 
            lcd.print(" ");
            if (backlightTimeout == 0) lcd.print("ON   ");
            else { lcd.print(backlightTimeout); lcd.print("s_  "); }
          }
        }
        
        // ИСПРАВЛЕНО: Повторный короткий клик (subClick == 1) завершает редактирование
        if (subClick == 1) {
          forceScreenUpdate = true;
          break; 
        }
      }
    }
  }
}

// --- ЭКРАН 3: Прогресс-бар ручного полива ---
void handleManualProgress() {
  unsigned long passTime = millis() - pumpStartTime;       
  unsigned long totalTime = (unsigned long)manualWaterTime * 1000; 

  if (passTime >= totalTime) {
    digitalWrite(PUMP_PIN, LOW); 
    currentState = MAIN_SCREEN;  
    forceScreenUpdate = true;    
    lcd.clear();                 
    return;
  }

  if (millis() - lastUpdate > 200 || forceScreenUpdate) {
    lastUpdate = millis();
    forceScreenUpdate = false;

    lcd.setCursor(0, 0);
    lcd.print("Manual Watering "); 
    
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
    lcd.print("1. Place to DRY "); 
    lcd.setCursor(0, 1);
    lcd.print("Click to Save.. ");
  }

  // ИСПРАВЛЕНО: Реагируем только на чистый короткий клик
  if (click == 1) {
    calibDry = analogRead(MOISTURE_PIN); 
    currentState = CALIB_WET_STEP;       
    forceScreenUpdate = true;
    lcd.clear();                         
  }
}

// --- ЭКРАН 5: Калибровка влажного состояния датчика ---
void handleCalibWet(byte click) {
  if (forceScreenUpdate) {
    forceScreenUpdate = false;
    lcd.setCursor(0, 0);
    lcd.print("2. Place to WET "); 
    lcd.setCursor(0, 1);
    lcd.print("Click to Save.. ");
  }

  // ИСПРАВЛЕНО: Реагируем только на чистый короткий клик
  if (click == 1) {
    calibWet = analogRead(MOISTURE_PIN); 
    currentState = MENU;                 
    currentMenuItem = 5;                 
    forceScreenUpdate = true;
    lcd.clear();                         
  }
}