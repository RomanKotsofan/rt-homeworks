#include <Arduino.h>
#include <limits.h>
#include "config.h"
#include "connection.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

// Starea trackerului
struct TrackerState {
    int distance = -1;
    TickType_t lastUpdate = 0;
};

TrackerState state;

SemaphoreHandle_t stateMutex;

QueueHandle_t updateQueue;
QueueHandle_t buttonQueue;

// ================= TASK PERIODIC =================

// Controlul LED-ului la fiecare 50 ms
void ledTask(void* parameter) {

    TickType_t lastWakeTime = xTaskGetTickCount();

    while (true) {

int distance;
        TickType_t lastUpdate;

        xSemaphoreTake(stateMutex, portMAX_DELAY);

distance = state.distance;
        lastUpdate = state.lastUpdate;

        xSemaphoreGive(stateMutex);

        TickType_t now = xTaskGetTickCount();

        bool ledOn = false;

// Verificam daca datele sunt recente
        bool fresh =
            (now - lastUpdate) <
            pdMS_TO_TICKS(DATA_TIMEOUT_MS);

        if (distance >= 0 && fresh) {

            if (distance <= 100) {

                ledOn = true;

            } else {

                uint32_t interval;

if (distance <= 300) {
                    interval = 125;

} else if (distance <= 1000) {
                    interval = 500;

} else {
                    interval = 1000;
                }

ledOn =
                    (now / pdMS_TO_TICKS(interval)) % 2 == 0;
            }
        }

// LED activ pe LOW
        digitalWrite(
            LED_PIN,
            ledOn ? LOW : HIGH
        );

xTaskDelayUntil(
            &lastWakeTime,
            pdMS_TO_TICKS(LED_PERIOD_MS)
        );
    }
}

// ================= TASK APERIODIC =================

// Actualizarea distantei primite prin MQTT
void updateTask(void* parameter) {

    int distance;

    while (true) {

if (xQueueReceive(
                updateQueue,
                &distance,
                portMAX_DELAY) == pdTRUE) {

xSemaphoreTake(
                stateMutex,
                portMAX_DELAY
            );

            state.distance = distance;

state.lastUpdate =
                xTaskGetTickCount();

            xSemaphoreGive(stateMutex);

            if (distance < 0) {

Serial.println(
                    "[Tracker] NO_DATA"
                );

            } else {

Serial.printf(
                    "[Tracker] Distanta: %d m\n",
                    distance
                );
            }
        }
    }
}

// ================= INTERRUPT BOOT =================

void IRAM_ATTR button_isr() {

TickType_t event =
        xTaskGetTickCountFromISR();

    BaseType_t woken = pdFALSE;

xQueueSendFromISR(
        buttonQueue,
        &event,
        &woken
    );

portYIELD_FROM_ISR(woken);
}

// ================= TASK SPORADIC =================

void buttonTask(void* parameter) {

    TickType_t event;

    TickType_t lastAccepted = 0;

    bool firstEvent = true;

    while (true) {

if (xQueueReceive(
                buttonQueue,
                &event,
                portMAX_DELAY) == pdTRUE) {

// Interval minim intre apasari
            if (!firstEvent &&
                event - lastAccepted <
                pdMS_TO_TICKS(MIN_INTERARRIVAL_MS)) {

continue;
            }

firstEvent = false;
            lastAccepted = event;

// Oprim urmarirea locala
            xSemaphoreTake(
                stateMutex,
                portMAX_DELAY
            );

            state.distance = -1;

            xSemaphoreGive(stateMutex);

// Confirmarea catre aplicatia Java
            if (mqtt_publish("events", "BOARDED")) {

Serial.println(
                    "[BOOT] Confirmare BOARDED"
                );

            } else {

Serial.println(
                    "[BOOT] Eroare MQTT"
                );
            }
        }
    }
}

// ================= MQTT CALLBACK =================

void command_received(const char* text) {

    int distance = -1;

    if (strcmp(text, "NO_DATA") == 0) {

        distance = -1;

    } else if (strncmp(text, "DISTANCE;", 9) == 0) {

        char* end;

long value = strtol(
            text + 9,
            &end,
            10
        );

if (end == text + 9 ||
            *end != '\0' ||
            value < 0 ||
            value > INT_MAX) {

return;
        }

        distance = (int)value;

    } else {

return;
    }

// Pastram cea mai recenta distanta
    xQueueOverwrite(
        updateQueue,
        &distance
    );
}

// ================= INITIALIZARE =================

void setup() {

    Serial.begin(115200);

    delay(1000);

Serial.println(
        "\n=== SSATR Tema 04 - Tracker Autobuz ==="
    );

    pinMode(LED_PIN, OUTPUT);

    digitalWrite(LED_PIN, HIGH);

    pinMode(BUTTON_PIN, INPUT_PULLUP);

    stateMutex = xSemaphoreCreateMutex();

updateQueue = xQueueCreate(
        1,
        sizeof(int)
    );

buttonQueue = xQueueCreate(
        10,
        sizeof(TickType_t)
    );

if (!stateMutex ||
        !updateQueue ||
        !buttonQueue) {

Serial.println(
            "[ERROR] Initializare esuata"
        );

return;
    }

    wifi_connect();

BaseType_t ledResult = xTaskCreate(
        ledTask,
        "LED",
        4096,
        NULL,
        4,
        NULL
    );

BaseType_t updateResult = xTaskCreate(
        updateTask,
        "Update",
        4096,
        NULL,
        3,
        NULL
    );

BaseType_t buttonResult = xTaskCreate(
        buttonTask,
        "BOOT",
        4096,
        NULL,
        5,
        NULL
    );

if (ledResult != pdPASS ||
        updateResult != pdPASS ||
        buttonResult != pdPASS) {

Serial.println(
            "[ERROR] Crearea taskurilor a esuat"
        );

return;
    }

    mqtt_start();

attachInterrupt(
        digitalPinToInterrupt(BUTTON_PIN),
        button_isr,
        FALLING
    );

Serial.println(
        "[FreeRTOS] Taskuri create cu succes!"
    );
}

void loop() {

delay(1000);
}
