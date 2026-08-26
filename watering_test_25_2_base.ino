
// ============================================================================
// watering_test_25_2.ino
//
// AUTOMATIC PLANT WATERING STATION
//
// TEST 25.2
//
// ============================================================================
// ЗАЩИТА ДАТЧИКА ВЛАЖНОСТИ
// ============================================================================
//
// В этой версии используется INPUT_PULLUP.
//
// Идея:
//
//     НОРМАЛЬНО:
//
//         A0 = INPUT
//         ↓
//         обычное измерение влажности
//
//
//     ПРОВЕРКА:
//
//         A0 = INPUT_PULLUP
//         ↓
//         небольшая задержка
//         ↓
//         analogRead(A0)
//         ↓
//
//         RAW > 1000
//              ↓
//         датчик считается отключённым
//
//         RAW <= 1000
//              ↓
//         датчик считается подключённым
//
//         ↓
//
//         A0 снова INPUT
//
// ============================================================================
//
// ВАЖНО:
//
// INPUT_PULLUP используется ТОЛЬКО во время проверки.
//
// Во время обычного измерения:
//
//     pinMode(MOISTURE_PIN, INPUT);
//
// Поэтому внутренняя подтяжка не влияет на измерение влажности.
//
// ============================================================================
//
// ЛОГИКА ПОДТВЕРЖДЕНИЯ
//
// Проверка выполняется каждые:
//
//     2000 ms
//
// Для SENSOR ERROR необходимо:
//
//     3 проверки подряд > 1000
//
// То есть примерно 6 секунд.
//
// Для восстановления необходимо:
//
//     3 нормальные проверки подряд
//
// ============================================================================
//
// ПРИ SENSOR ERROR:
//
//     SENSOR ERROR
//     PUMP BLOCKED
//
// Помпа немедленно выключается.
//
// После восстановления датчика работа продолжается автоматически.
//
// ============================================================================


#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <SimpleRotary.h>
#include <EEPROM.h>
#include <avr/wdt.h>


// ============================================================================
// ПИНЫ
// ============================================================================

const int MOISTURE_PIN = A0;
const int PUMP_PIN     = 3;

const int ENC_CLK_PIN  = 7;
const int ENC_DT_PIN   = 8;
const int ENC_SW_PIN   = 9;


// ============================================================================
// LCD
// ============================================================================

LiquidCrystal_I2C lcd(0x3F, 16, 2);


// ============================================================================
// ENCODER
// ============================================================================

SimpleRotary rotary(
    ENC_CLK_PIN,
    ENC_DT_PIN,
    ENC_SW_PIN
);


// ============================================================================
// I2C
// ============================================================================

const uint32_t I2C_SPEED = 100000;


// ============================================================================
// КАЛИБРОВКА ДАТЧИКА
//
// DRY = 465
// WET = 175
// ============================================================================

const int calibDry = 465;
const int calibWet = 175;


// ============================================================================
// EEPROM
// ============================================================================

const int EEPROM_TARGET_ADDRESS    = 0;
const int EEPROM_PUMP_TIME_ADDRESS = 1;
const int EEPROM_COOLDOWN_ADDRESS  = 2;


// ============================================================================
// DEFAULT VALUES
// ============================================================================

const uint8_t DEFAULT_TARGET_MOISTURE = 50;
const uint8_t DEFAULT_PUMP_TIME       = 5;
const uint8_t DEFAULT_COOLDOWN_TIME   = 10;


// ============================================================================
// LIMITS
// ============================================================================

const uint8_t MIN_TARGET_MOISTURE = 0;
const uint8_t MAX_TARGET_MOISTURE = 100;

const uint8_t MIN_PUMP_TIME = 1;
const uint8_t MAX_PUMP_TIME = 30;

const uint8_t MIN_COOLDOWN_TIME = 1;
const uint8_t MAX_COOLDOWN_TIME = 60;


// ============================================================================
// LCD REFRESH
// ============================================================================

const unsigned long LCD_REFRESH_INTERVAL = 500;

unsigned long lastLCDRefresh = 0;


// ============================================================================
// АКТИВНЫЕ ПАРАМЕТРЫ
// ============================================================================

uint8_t targetMoisture = DEFAULT_TARGET_MOISTURE;

uint8_t pumpTime = DEFAULT_PUMP_TIME;

uint8_t cooldownTime = DEFAULT_COOLDOWN_TIME;


// ============================================================================
// ВРЕМЕННЫЕ EDIT VALUES
// ============================================================================

uint8_t editingTarget = DEFAULT_TARGET_MOISTURE;

uint8_t editingPumpTime = DEFAULT_PUMP_TIME;

uint8_t editingCooldownTime = DEFAULT_COOLDOWN_TIME;


// ============================================================================
// СОСТОЯНИЕ ПОЛИВА
// ============================================================================

enum WaterState
{
    IDLE,
    WATERING,
    COOLDOWN
};

WaterState waterState = IDLE;


// ============================================================================
// ТАЙМЕРЫ
// ============================================================================

unsigned long pumpStartTime = 0;

unsigned long cooldownStartTime = 0;


// ============================================================================
// ДАТЧИК
// ============================================================================

int moistureRaw = 0;

float filteredRaw = 0.0;

int moisturePercent = 0;


// ============================================================================
// LCD MOISTURE VALUE
// ============================================================================

int lastDisplayedMoisture = -1;


// ============================================================================
// ФИЛЬТР
// ============================================================================

const float FILTER_K = 0.05;


// ============================================================================
// SENSOR CONNECTION CHECK
// ============================================================================
//
// Проверяем датчик раз в 2 секунды.
//
// ============================================================================

const unsigned long SENSOR_CHECK_INTERVAL = 2000;

unsigned long lastSensorCheck = 0;


// ============================================================================
// SENSOR PULLUP SETTLING TIME
// ============================================================================
//
// После включения INPUT_PULLUP даём входу немного времени установиться.
//
// ============================================================================

const unsigned long SENSOR_PULLUP_SETTLE_US = 200;


// ============================================================================
// ПРЕДЕЛ ОТКЛЮЧЁННОГО ДАТЧИКА
//
// Если RAW > 1000 при INPUT_PULLUP:
//
//     считаем датчик отключённым.
//
// ============================================================================

const int SENSOR_DISCONNECTED_RAW = 1000;


// ============================================================================
// ПОДТВЕРЖДЕНИЕ ОШИБКИ
// ============================================================================
//
// Нужно 3 последовательных плохих проверки.
//
//     3 × 2 секунды ≈ 6 секунд
//
// ============================================================================

const uint8_t SENSOR_FAULT_CONFIRMATIONS = 3;


// ============================================================================
// ПОДТВЕРЖДЕНИЕ ВОССТАНОВЛЕНИЯ
// ============================================================================
//
// Нужно 3 нормальных проверки подряд.
//
// ============================================================================

const uint8_t SENSOR_RECOVERY_CONFIRMATIONS = 3;


// ============================================================================
// SENSOR STATE
// ============================================================================

bool sensorFault = false;


// ============================================================================
// СЧЁТЧИКИ
// ============================================================================

uint8_t sensorFaultCounter = 0;

uint8_t sensorRecoveryCounter = 0;


// ============================================================================
// ПОСЛЕДНИЙ РЕЗУЛЬТАТ ПРОВЕРКИ
//
// Только для диагностики / контроля.
// ============================================================================

int sensorCheckRaw = 0;


// ============================================================================
// UI
// ============================================================================

enum UIState
{
    MAIN_SCREEN,
    MENU,
    EDIT_TARGET,
    EDIT_PUMP_TIME,
    EDIT_COOLDOWN
};

UIState uiState = MAIN_SCREEN;


// ============================================================================
// MENU
// ============================================================================

enum MenuItem
{
    MENU_TARGET,
    MENU_PUMP_TIME,
    MENU_COOLDOWN
};

MenuItem selectedMenuItem = MENU_TARGET;


// ============================================================================
// ENCODER
// ============================================================================

byte rotation = 0;

byte click = 0;


// ============================================================================
// LCD FRAMEBUFFER
// ============================================================================

char currentScreen[2][17];

char nextScreen[2][17];

bool framebufferInitialized = false;

bool lcdNeedsUpdate = true;


// ============================================================================
// BACKLIGHT
// ============================================================================

const unsigned long BACKLIGHT_TIMEOUT = 10000;

bool backlightOn = true;

unsigned long lastActivityTime = 0;


// ============================================================================
// CLEAR BUFFER LINE
// ============================================================================

void clearBufferLine(char *line)
{
    for (int i = 0; i < 16; i++)
    {
        line[i] = ' ';
    }

    line[16] = '\0';
}


// ============================================================================
// CLEAR NEXT BUFFER
// ============================================================================

void clearNextBuffer()
{
    clearBufferLine(nextScreen[0]);

    clearBufferLine(nextScreen[1]);
}


// ============================================================================
// WRITE TEXT
// ============================================================================

void writeText(
    char *line,
    uint8_t position,
    const char *text
)
{
    while (*text && position < 16)
    {
        line[position] = *text;

        position++;

        text++;
    }
}


// ============================================================================
// WRITE NUMBER
// ============================================================================

void writeNumber(
    char *line,
    uint8_t position,
    int value
)
{
    char buffer[8];

    itoa(
        value,
        buffer,
        10
    );

    writeText(
        line,
        position,
        buffer
    );
}


// ============================================================================
// SENSOR CONNECTION CHECK
// ============================================================================
//
// ВАЖНО:
//
// Перед проверкой:
//
//     A0 -> INPUT_PULLUP
//
// После проверки:
//
//     A0 -> INPUT
//
// Таким образом обычное измерение датчика не изменяется.
//
// ============================================================================

void checkSensorConnection()
{
    unsigned long now = millis();


    // ------------------------------------------------------------------------
    // Ещё не пришло время проверки.
    // ------------------------------------------------------------------------

    if (now - lastSensorCheck <
        SENSOR_CHECK_INTERVAL)
    {
        return;
    }


    lastSensorCheck =
        now;


    // ------------------------------------------------------------------------
    // Включаем внутреннюю подтяжку к +5V.
    // ------------------------------------------------------------------------

    pinMode(
        MOISTURE_PIN,
        INPUT_PULLUP
    );


    // ------------------------------------------------------------------------
    // Даём входу установиться.
    //
    // Очень короткая задержка — только внутри проверки датчика.
    // ------------------------------------------------------------------------

    delayMicroseconds(
        SENSOR_PULLUP_SETTLE_US
    );


    // ------------------------------------------------------------------------
    // Читаем RAW.
    // ------------------------------------------------------------------------

    sensorCheckRaw =
        analogRead(
            MOISTURE_PIN
        );


    // ------------------------------------------------------------------------
    // ОБЯЗАТЕЛЬНО возвращаем обычный INPUT.
    // ------------------------------------------------------------------------

    pinMode(
        MOISTURE_PIN,
        INPUT
    );


    // ========================================================================
    // ДАТЧИК ОТКЛЮЧЁН
    // ========================================================================

    if (sensorCheckRaw >
        SENSOR_DISCONNECTED_RAW)
    {
        sensorRecoveryCounter =
            0;


        if (sensorFaultCounter <
            SENSOR_FAULT_CONFIRMATIONS)
        {
            sensorFaultCounter++;
        }


        // --------------------------------------------------------------------
        // Подтверждён sensor fault.
        // --------------------------------------------------------------------

        if (sensorFaultCounter >=
            SENSOR_FAULT_CONFIRMATIONS)
        {
            if (!sensorFault)
            {
                sensorFault =
                    true;


                // ------------------------------------------------------------
                // НЕМЕДЛЕННО ОТКЛЮЧАЕМ ПОМПУ.
                // ------------------------------------------------------------

                digitalWrite(
                    PUMP_PIN,
                    LOW
                );


                // ------------------------------------------------------------
                // Сбрасываем state machine.
                // ------------------------------------------------------------

                waterState =
                    IDLE;


                // ------------------------------------------------------------
                // LCD обновится.
                // ------------------------------------------------------------

                lastDisplayedMoisture =
                    -1;

                lcdNeedsUpdate =
                    true;
            }
        }
    }


    // ========================================================================
    // ДАТЧИК ПОДКЛЮЧЁН
    // ========================================================================

    else
    {
        sensorFaultCounter =
            0;


        if (sensorRecoveryCounter <
            SENSOR_RECOVERY_CONFIRMATIONS)
        {
            sensorRecoveryCounter++;
        }


        // --------------------------------------------------------------------
        // Если ошибка была активна и получили несколько нормальных проверок,
        // восстанавливаем работу.
        // --------------------------------------------------------------------

        if (sensorFault &&
            sensorRecoveryCounter >=
            SENSOR_RECOVERY_CONFIRMATIONS)
        {
            sensorFault =
                false;


            sensorRecoveryCounter =
                0;


            // ---------------------------------------------------------------
            // Возвращаем нормальную state machine.
            // ---------------------------------------------------------------

            waterState =
                IDLE;


            lastDisplayedMoisture =
                -1;

            lcdNeedsUpdate =
                true;
        }
    }
}


// ============================================================================
// LCD UPDATE
// ============================================================================

void updateLCD()
{
    if (!framebufferInitialized)
    {
        for (int row = 0; row < 2; row++)
        {
            for (int col = 0; col < 16; col++)
            {
                currentScreen[row][col] = '\0';
            }

            currentScreen[row][16] = '\0';
        }

        framebufferInitialized = true;
    }


    for (int row = 0; row < 2; row++)
    {
        int col = 0;

        while (col < 16)
        {
            if (currentScreen[row][col] ==
                nextScreen[row][col])
            {
                col++;

                continue;
            }


            int start = col;


            while (col < 16 &&
                   currentScreen[row][col] !=
                   nextScreen[row][col])
            {
                col++;
            }


            int end = col;


            lcd.setCursor(
                start,
                row
            );


            for (int i = start; i < end; i++)
            {
                lcd.write(
                    nextScreen[row][i]
                );
            }


            for (int i = start; i < end; i++)
            {
                currentScreen[row][i] =
                    nextScreen[row][i];
            }
        }
    }
}


// ============================================================================
// WAKE LCD
// ============================================================================

void wakeLCD()
{
    if (!backlightOn)
    {
        lcd.backlight();

        backlightOn = true;
    }
}


// ============================================================================
// SETUP
// ============================================================================

void setup()
{
    // ========================================================================
    // PUMP
    // ========================================================================

    pinMode(
        PUMP_PIN,
        OUTPUT
    );

    digitalWrite(
        PUMP_PIN,
        LOW
    );


    // ========================================================================
    // SENSOR
    // ========================================================================

    pinMode(
        MOISTURE_PIN,
        INPUT
    );


    // ========================================================================
    // I2C
    // ========================================================================

    Wire.begin();

    Wire.setClock(
        I2C_SPEED
    );


    // ========================================================================
    // LCD
    // ========================================================================

    lcd.init();

    lcd.backlight();

    lcd.clear();


    // ========================================================================
    // LOAD TARGET
    // ========================================================================

    uint8_t savedTarget =
        EEPROM.read(
            EEPROM_TARGET_ADDRESS
        );


    if (savedTarget <=
        MAX_TARGET_MOISTURE)
    {
        targetMoisture =
            savedTarget;
    }
    else
    {
        targetMoisture =
            DEFAULT_TARGET_MOISTURE;

        EEPROM.update(
            EEPROM_TARGET_ADDRESS,
            targetMoisture
        );
    }


    // ========================================================================
    // LOAD PUMP TIME
    // ========================================================================

    uint8_t savedPumpTime =
        EEPROM.read(
            EEPROM_PUMP_TIME_ADDRESS
        );


    if (savedPumpTime >= MIN_PUMP_TIME &&
        savedPumpTime <= MAX_PUMP_TIME)
    {
        pumpTime =
            savedPumpTime;
    }
    else
    {
        pumpTime =
            DEFAULT_PUMP_TIME;

        EEPROM.update(
            EEPROM_PUMP_TIME_ADDRESS,
            pumpTime
        );
    }


    // ========================================================================
    // LOAD COOLDOWN
    // ========================================================================

    uint8_t savedCooldown =
        EEPROM.read(
            EEPROM_COOLDOWN_ADDRESS
        );


    if (savedCooldown >= MIN_COOLDOWN_TIME &&
        savedCooldown <= MAX_COOLDOWN_TIME)
    {
        cooldownTime =
            savedCooldown;
    }
    else
    {
        cooldownTime =
            DEFAULT_COOLDOWN_TIME;

        EEPROM.update(
            EEPROM_COOLDOWN_ADDRESS,
            cooldownTime
        );
    }


    // ========================================================================
    // EDIT VALUES
    // ========================================================================

    editingTarget =
        targetMoisture;

    editingPumpTime =
        pumpTime;

    editingCooldownTime =
        cooldownTime;


    // ========================================================================
    // INITIAL FILTER
    // ========================================================================

    filteredRaw =
        analogRead(
            MOISTURE_PIN
        );


    // ========================================================================
    // SENSOR CHECK INITIALIZATION
    // ========================================================================

    lastSensorCheck =
        millis();


    sensorFault =
        false;

    sensorFaultCounter =
        0;

    sensorRecoveryCounter =
        0;


    // ========================================================================
    // BACKLIGHT
    // ========================================================================

    lastActivityTime =
        millis();


    // ========================================================================
    // LCD
    // ========================================================================

    lcdNeedsUpdate =
        true;

    lastLCDRefresh =
        0;


    // ========================================================================
    // WATCHDOG
    // ========================================================================

    wdt_enable(
        WDTO_8S
    );
}


// ============================================================================
// LOOP
// ============================================================================

void loop()
{
    // ========================================================================
    // WATCHDOG
    // ========================================================================

    wdt_reset();


    unsigned long now =
        millis();


    // ========================================================================
    // ENCODER
    // ========================================================================

    rotation =
        rotary.rotate();

    click =
        rotary.pushType(1000);


    // ========================================================================
    // USER ACTIVITY
    // ========================================================================

    if (rotation != 0 ||
        click != 0)
    {
        lastActivityTime =
            now;

        wakeLCD();
    }


    // ========================================================================
    // BACKLIGHT TIMEOUT
    // ========================================================================

    if (backlightOn &&
        now - lastActivityTime >=
        BACKLIGHT_TIMEOUT)
    {
        lcd.noBacklight();

        backlightOn = false;
    }


    // ========================================================================
    // USER INTERFACE
    // ========================================================================

    switch (uiState)
    {
        // ====================================================================
        // MAIN SCREEN
        // ====================================================================

        case MAIN_SCREEN:

            if (click == 2)
            {
                uiState =
                    MENU;

                selectedMenuItem =
                    MENU_TARGET;

                lcdNeedsUpdate =
                    true;
            }

            break;


        // ====================================================================
        // MENU
        // ====================================================================

        case MENU:

            if (rotation == 1)
            {
                if (selectedMenuItem ==
                    MENU_TARGET)
                {
                    selectedMenuItem =
                        MENU_PUMP_TIME;
                }
                else if (selectedMenuItem ==
                         MENU_PUMP_TIME)
                {
                    selectedMenuItem =
                        MENU_COOLDOWN;
                }
                else
                {
                    selectedMenuItem =
                        MENU_TARGET;
                }

                lcdNeedsUpdate =
                    true;
            }


            else if (rotation == 2)
            {
                if (selectedMenuItem ==
                    MENU_TARGET)
                {
                    selectedMenuItem =
                        MENU_COOLDOWN;
                }
                else if (selectedMenuItem ==
                         MENU_PUMP_TIME)
                {
                    selectedMenuItem =
                        MENU_TARGET;
                }
                else
                {
                    selectedMenuItem =
                        MENU_PUMP_TIME;
                }

                lcdNeedsUpdate =
                    true;
            }


            if (click == 1)
            {
                if (selectedMenuItem ==
                    MENU_TARGET)
                {
                    editingTarget =
                        targetMoisture;

                    uiState =
                        EDIT_TARGET;
                }
                else if (selectedMenuItem ==
                         MENU_PUMP_TIME)
                {
                    editingPumpTime =
                        pumpTime;

                    uiState =
                        EDIT_PUMP_TIME;
                }
                else
                {
                    editingCooldownTime =
                        cooldownTime;

                    uiState =
                        EDIT_COOLDOWN;
                }

                lcdNeedsUpdate =
                    true;
            }


            if (click == 2)
            {
                uiState =
                    MAIN_SCREEN;

                lastDisplayedMoisture =
                    -1;

                lcdNeedsUpdate =
                    true;
            }

            break;


        // ====================================================================
        // EDIT TARGET
        // ====================================================================

        case EDIT_TARGET:

            if (rotation == 1)
            {
                if (editingTarget <
                    MAX_TARGET_MOISTURE)
                {
                    editingTarget++;
                }

                lcdNeedsUpdate =
                    true;
            }


            else if (rotation == 2)
            {
                if (editingTarget >
                    MIN_TARGET_MOISTURE)
                {
                    editingTarget--;
                }

                lcdNeedsUpdate =
                    true;
            }


            if (click == 1)
            {
                targetMoisture =
                    editingTarget;

                EEPROM.update(
                    EEPROM_TARGET_ADDRESS,
                    targetMoisture
                );

                uiState =
                    MENU;

                lcdNeedsUpdate =
                    true;
            }


            if (click == 2)
            {
                editingTarget =
                    targetMoisture;

                uiState =
                    MENU;

                lcdNeedsUpdate =
                    true;
            }

            break;


        // ====================================================================
        // EDIT PUMP TIME
        // ====================================================================

        case EDIT_PUMP_TIME:

            if (rotation == 1)
            {
                if (editingPumpTime <
                    MAX_PUMP_TIME)
                {
                    editingPumpTime++;
                }

                lcdNeedsUpdate =
                    true;
            }


            else if (rotation == 2)
            {
                if (editingPumpTime >
                    MIN_PUMP_TIME)
                {
                    editingPumpTime--;
                }

                lcdNeedsUpdate =
                    true;
            }


            if (click == 1)
            {
                pumpTime =
                    editingPumpTime;

                EEPROM.update(
                    EEPROM_PUMP_TIME_ADDRESS,
                    pumpTime
                );

                uiState =
                    MENU;

                lcdNeedsUpdate =
                    true;
            }


            if (click == 2)
            {
                editingPumpTime =
                    pumpTime;

                uiState =
                    MENU;

                lcdNeedsUpdate =
                    true;
            }

            break;


        // ====================================================================
        // EDIT COOLDOWN
        // ====================================================================

        case EDIT_COOLDOWN:

            if (rotation == 1)
            {
                if (editingCooldownTime <
                    MAX_COOLDOWN_TIME)
                {
                    editingCooldownTime++;
                }

                lcdNeedsUpdate =
                    true;
            }


            else if (rotation == 2)
            {
                if (editingCooldownTime >
                    MIN_COOLDOWN_TIME)
                {
                    editingCooldownTime--;
                }

                lcdNeedsUpdate =
                    true;
            }


            if (click == 1)
            {
                cooldownTime =
                    editingCooldownTime;

                EEPROM.update(
                    EEPROM_COOLDOWN_ADDRESS,
                    cooldownTime
                );

                uiState =
                    MENU;

                lcdNeedsUpdate =
                    true;
            }


            if (click == 2)
            {
                editingCooldownTime =
                    cooldownTime;

                uiState =
                    MENU;

                lcdNeedsUpdate =
                    true;
            }

            break;
    }


    // ========================================================================
    // ОЧЕРЕДНОЕ ОБЫЧНОЕ ИЗМЕРЕНИЕ
    // ========================================================================

    moistureRaw =
        analogRead(
            MOISTURE_PIN
        );


    // ========================================================================
    // ПРОВЕРКА ПОДКЛЮЧЕНИЯ ДАТЧИКА
    // ========================================================================

    checkSensorConnection();


    // ========================================================================
    // FILTER
    // ========================================================================

    filteredRaw =
        moistureRaw * FILTER_K +
        filteredRaw * (1.0 - FILTER_K);


    // ========================================================================
    // RAW -> PERCENT
    // ========================================================================

    moisturePercent =
        map(
            (int)filteredRaw,
            calibDry,
            calibWet,
            0,
            100
        );


    // ========================================================================
    // LIMIT
    // ========================================================================

    moisturePercent =
        constrain(
            moisturePercent,
            0,
            100
        );


    // ========================================================================
    // WATERING STATE MACHINE
    // ========================================================================

    if (sensorFault)
    {
        // --------------------------------------------------------------------
        // При любой ошибке датчика помпа всегда выключена.
        // --------------------------------------------------------------------

        digitalWrite(
            PUMP_PIN,
            LOW
        );

        waterState =
            IDLE;
    }
    else
    {
        switch (waterState)
        {
            // =================================================================
            // IDLE
            // =================================================================

            case IDLE:

                if (moisturePercent <
                    targetMoisture)
                {
                    digitalWrite(
                        PUMP_PIN,
                        HIGH
                    );

                    pumpStartTime =
                        now;

                    waterState =
                        WATERING;
                }

                break;


            // =================================================================
            // WATERING
            // =================================================================

            case WATERING:

                if (now - pumpStartTime >=
                    (unsigned long)pumpTime * 1000UL)
                {
                    digitalWrite(
                        PUMP_PIN,
                        LOW
                    );

                    cooldownStartTime =
                        now;

                    waterState =
                        COOLDOWN;
                }

                break;


            // =================================================================
            // COOLDOWN
            // =================================================================

            case COOLDOWN:

                if (now - cooldownStartTime >=
                    (unsigned long)cooldownTime * 1000UL)
                {
                    waterState =
                        IDLE;
                }

                break;
        }
    }


    // ========================================================================
    // LCD REQUEST
    // ========================================================================

    if (uiState == MAIN_SCREEN &&
        moisturePercent != lastDisplayedMoisture)
    {
        lcdNeedsUpdate =
            true;
    }


    // ========================================================================
    // LCD REFRESH
    // ========================================================================

    bool refreshAllowed =
        (now - lastLCDRefresh >=
         LCD_REFRESH_INTERVAL);


    if (lcdNeedsUpdate &&
        refreshAllowed)
    {
        lastLCDRefresh =
            now;

        lcdNeedsUpdate =
            false;

        buildNextScreen();

        updateLCD();


        if (uiState == MAIN_SCREEN &&
            !sensorFault)
        {
            lastDisplayedMoisture =
                moisturePercent;
        }
    }
}


// ============================================================================
// BUILD NEXT SCREEN
// ============================================================================

void buildNextScreen()
{
    clearNextBuffer();


    // ========================================================================
    // SENSOR ERROR
    // ========================================================================

    if (sensorFault &&
        uiState == MAIN_SCREEN)
    {
        writeText(
            nextScreen[0],
            0,
            "SENSOR ERROR"
        );

        writeText(
            nextScreen[1],
            0,
            "PUMP BLOCKED"
        );

        return;
    }


    // ========================================================================
    // MAIN SCREEN
    // ========================================================================

    if (uiState == MAIN_SCREEN)
    {
        writeText(
            nextScreen[0],
            0,
            "Moist: "
        );

        writeNumber(
            nextScreen[0],
            7,
            moisturePercent
        );

        writeText(
            nextScreen[0],
            9,
            "%"
        );


        writeText(
            nextScreen[1],
            0,
            "Target: "
        );

        writeNumber(
            nextScreen[1],
            8,
            targetMoisture
        );

        writeText(
            nextScreen[1],
            10,
            "%"
        );
    }


    // ========================================================================
    // MENU
    // ========================================================================

    else if (uiState == MENU)
    {
        if (selectedMenuItem ==
            MENU_TARGET)
        {
            writeText(
                nextScreen[0],
                0,
                "> Target"
            );

            writeNumber(
                nextScreen[1],
                2,
                targetMoisture
            );

            writeText(
                nextScreen[1],
                4,
                "%"
            );
        }


        else if (selectedMenuItem ==
                 MENU_PUMP_TIME)
        {
            writeText(
                nextScreen[0],
                0,
                "> Pump time"
            );

            writeNumber(
                nextScreen[1],
                2,
                pumpTime
            );

            writeText(
                nextScreen[1],
                5,
                "sec"
            );
        }


        else
        {
            writeText(
                nextScreen[0],
                0,
                "> Cooldown"
            );

            writeNumber(
                nextScreen[1],
                2,
                cooldownTime
            );

            writeText(
                nextScreen[1],
                5,
                "sec"
            );
        }
    }


    // ========================================================================
    // EDIT TARGET
    // ========================================================================

    else if (uiState == EDIT_TARGET)
    {
        writeText(
            nextScreen[0],
            0,
            "EDIT TARGET"
        );

        writeNumber(
            nextScreen[1],
            0,
            editingTarget
        );

        writeText(
            nextScreen[1],
            3,
            "%"
        );
    }


    // ========================================================================
    // EDIT PUMP TIME
    // ========================================================================

    else if (uiState == EDIT_PUMP_TIME)
    {
        writeText(
            nextScreen[0],
            0,
            "EDIT PUMP TIME"
        );

        writeNumber(
            nextScreen[1],
            0,
            editingPumpTime
        );

        writeText(
            nextScreen[1],
            3,
            "sec"
        );
    }


    // ========================================================================
    // EDIT COOLDOWN
    // ========================================================================

    else if (uiState == EDIT_COOLDOWN)
    {
        writeText(
            nextScreen[0],
            0,
            "EDIT COOLDOWN"
        );

        writeNumber(
            nextScreen[1],
            0,
            editingCooldownTime
        );

        writeText(
            nextScreen[1],
            3,
            "sec"
        );
    }
}