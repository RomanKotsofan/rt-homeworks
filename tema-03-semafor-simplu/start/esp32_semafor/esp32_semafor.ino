// Semafor pentru pietoni, cu buton, pe ESP32-C3 Super Mini.
//
// Placa este controlerul semaforului; lămpile sunt desenate de dashboard, care
// le aprinde după mesajele "lights" publicate de placă. Patru activități:
//
//   ISR buton BOOT ----+
//                      +--(coada butonului)--> task sporadic
//   command_received --+   (BUTTON)                 |
//                                                   v
//                                         [ starea semaforului ] <-- mutex
//                                            ^          |
//                                            |          v
//                         task periodic de control   task periodic de ieșire
//                         (fazele, T = 100 ms)       (lămpile, T = 500 ms) --> lights
//
// Gata implementate (nu trebuie modificate):
//   config.h         setările: Wi-Fi, broker, STUDENT, pinii, perioadele, duratele fazelor
//   connection.h/cpp Wi-Fi, ora exactă (SNTP), clientul MQTT, mqtt_publish(), epoch_ms()
//
// Așa cum este, schița se conectează la Wi-Fi și la broker și afișează pe
// Serial comenzile primite. Restul îl scrieți voi: TODO 0 ... TODO 3.
//
// Placa: ESP32C3 Dev Module, USB CDC On Boot: Enabled. Serial Monitor: 115200 baud.


#include "config.h"
#include "connection.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

// Fazele semaforului
enum Phase {
    CAR_GREEN,
    CAR_YELLOW,
    ALL_RED,
    PED_GREEN
};

const char* const PHASE_NAMES[] = {
    "CAR_GREEN",
    "CAR_YELLOW",
    "ALL_RED",
    "PED_GREEN"
};

// Culorile semaforului
enum Light {
    RED,
    YELLOW,
    GREEN
};

const char* const LIGHT_NAMES[] = {
    "RED",
    "YELLOW",
    "GREEN"
};


// TODO 0 - Starea partajata a semaforului

struct SemaforState {
    Phase phase;
    uint32_t phaseStart;
    bool pedestrianRequest;
};

// Structura unui eveniment de apasare
struct ButtonEvent {
    TickType_t arrivalTime;
    bool fromBoard;
};

// Starea initiala a semaforului
SemaforState state = {
    CAR_GREEN,
    0,
    false
};

// Mutexul pentru protejarea starii
SemaphoreHandle_t stateMutex = NULL;

// Coada comuna pentru BOOT si MQTT
QueueHandle_t buttonQueue = NULL;


// TODO 1 - Task periodic de control

void controlTask(void* parameter) {

    TickType_t lastWakeTime = xTaskGetTickCount();

    Serial.println("[Control] Task pornit");

    for (;;) {

        bool changed = false;
        Phase newPhase;

        // Blocam accesul la starea partajata
        xSemaphoreTake(stateMutex, portMAX_DELAY);

        uint32_t now = millis();
        uint32_t elapsed = now - state.phaseStart;

        newPhase = state.phase;

        // Stabilim faza urmatoare
        switch (state.phase) {

            case CAR_GREEN:

                if (elapsed >= CAR_GREEN_MIN_MS &&
                    state.pedestrianRequest) {

                    newPhase = CAR_YELLOW;
                }

                break;

            case CAR_YELLOW:

                if (elapsed >= CAR_YELLOW_MS) {
                    newPhase = ALL_RED;
                }

                break;

            case ALL_RED:

                if (elapsed >= ALL_RED_MS) {

                    newPhase = PED_GREEN;

                    // Cererea pietonului a fost satisfacuta
                    state.pedestrianRequest = false;
                }

                break;

            case PED_GREEN:

                if (elapsed >= PED_GREEN_MS) {
                    newPhase = CAR_GREEN;
                }

                break;
        }

        // Actualizam faza si momentul intrarii
        if (newPhase != state.phase) {

            state.phase = newPhase;
            state.phaseStart = now;
            changed = true;
        }

        // Eliberam mutexul
        xSemaphoreGive(stateMutex);

        // Afisam faza noua dupa eliberarea mutexului
        if (changed) {

            Serial.printf(
                "[Control] Faza noua: %s\n",
                PHASE_NAMES[newPhase]
            );
        }

        // Asteptare absoluta cu perioada de 100 ms
        xTaskDelayUntil(
            &lastWakeTime,
            pdMS_TO_TICKS(CONTROL_PERIOD_MS)
        );
    }
}


// TODO 2 - Task periodic de iesire

void outputTask(void* parameter) {

    TickType_t lastWakeTime = xTaskGetTickCount();

    Serial.println("[Output] Task pornit");

    for (;;) {

        SemaforState localState;

        // Copiem starea protejata de mutex
        xSemaphoreTake(stateMutex, portMAX_DELAY);

        localState = state;

        xSemaphoreGive(stateMutex);

        Light cars = RED;
        Light pedestrians = RED;

        uint32_t seconds = 0;

        // Stabilim culorile lampilor
        switch (localState.phase) {

            case CAR_GREEN:

                cars = GREEN;
                pedestrians = RED;

                break;

            case CAR_YELLOW:

                cars = YELLOW;
                pedestrians = RED;

                break;

            case ALL_RED:

                cars = RED;
                pedestrians = RED;

                break;

            case PED_GREEN:

                cars = RED;
                pedestrians = GREEN;

                break;
        }

        // Calculam secundele ramase pentru pietoni
        if (localState.phase == PED_GREEN) {

            uint32_t elapsed =
                millis() - localState.phaseStart;

            if (elapsed < PED_GREEN_MS) {

                uint32_t remaining =
                    PED_GREEN_MS - elapsed;

                // Rotunjim secundele in sus
                seconds = (remaining + 999) / 1000;
            }
        }

        // Aprindem LED-ul daca exista o cerere
        digitalWrite(
            LED_PIN,
            localState.pedestrianRequest ? LOW : HIGH
        );

        // Construim mesajul pentru dashboard
        char message[128];

        snprintf(
            message,
            sizeof(message),
            "%s;%lld;%s;%s;%s;%d;%lu",
            DEVICE_ID,
            (long long)epoch_ms(),
            PHASE_NAMES[localState.phase],
            LIGHT_NAMES[cars],
            LIGHT_NAMES[pedestrians],
            localState.pedestrianRequest ? 1 : 0,
            (unsigned long)seconds
        );

        // Publicam starea semaforului prin MQTT
        bool published = mqtt_publish("lights", message);

        if (!published) {
            Serial.println("[Output] Eroare MQTT");
        }

        // Asteptare absoluta cu perioada de 500 ms
        xTaskDelayUntil(
            &lastWakeTime,
            pdMS_TO_TICKS(OUTPUT_PERIOD_MS)
        );
    }
}


// TODO 3 - Task sporadic pentru buton

void sporadicTask(void* parameter) {

    Serial.println("[Sporadic] Task pornit");

    ButtonEvent event;

    TickType_t lastAccepted = 0;

    bool hasAccepted = false;

    for (;;) {

        // Asteptam o apasare din coada
        if (xQueueReceive(
                buttonQueue,
                &event,
                portMAX_DELAY
            ) != pdTRUE) {

            continue;
        }

        const char* source =
            event.fromBoard ? "BOOT" : "MQTT";

        // Calculam intervalul dintre apasari
        TickType_t elapsed =
            event.arrivalTime - lastAccepted;

        // Respingem apasarile prea apropiate
        if (hasAccepted &&
            elapsed < pdMS_TO_TICKS(MIN_INTERARRIVAL_MS)) {

            Serial.printf(
                "[Sporadic] Apasare respinsa: %s\n",
                source
            );

            continue;
        }

        lastAccepted = event.arrivalTime;
        hasAccepted = true;

        // Inregistram cererea pietonului
        xSemaphoreTake(stateMutex, portMAX_DELAY);

        state.pedestrianRequest = true;

        xSemaphoreGive(stateMutex);

        Serial.printf(
            "[Sporadic] Apasare acceptata: %s\n",
            source
        );
    }
}


// TODO 3 - Rutina de intrerupere pentru BOOT

void IRAM_ATTR button_isr(void) {

    ButtonEvent event;

    event.arrivalTime = xTaskGetTickCountFromISR();
    event.fromBoard = true;

    BaseType_t woken = pdFALSE;

    // Trimitem evenimentul din ISR in coada
    xQueueSendFromISR(
        buttonQueue,
        &event,
        &woken
    );

    portYIELD_FROM_ISR(woken);
}


// TODO 3 - Primirea comenzilor MQTT

void command_received(const char* text) {

    // Acceptam doar comanda BUTTON
    char command[COMMAND_MAX_LEN];

    snprintf(command, sizeof(command), "%s", text);

    // Eliminam caracterele suplimentare de la final
    size_t len = strlen(command);

    while (len > 0 &&
          (command[len - 1] == '\n' ||
           command[len - 1] == '\r' ||
           command[len - 1] == ' ' ||
           command[len - 1] == '\t')) {

        command[--len] = '\0';
    }

    if (strcmp(command, "BUTTON") != 0) {
        return;
    }

    ButtonEvent event;

    event.arrivalTime = xTaskGetTickCount();
    event.fromBoard = false;

    // Adaugam comanda in aceeasi coada
    if (xQueueSend(buttonQueue, &event, 0) != pdTRUE) {

        Serial.println("[MQTT] Coada butonului este plina");
    }
}


// TODO 0 - Initializarea aplicatiei

void setup() {

    Serial.begin(115200);

    Serial.setTxTimeoutMs(0);

    uint32_t t = millis();

    while (!Serial && millis() - t < 3000) {
        delay(10);
    }

    delay(200);

    Serial.println();

    Serial.printf(
        "=== tema 03: STUDENT %s, DEVICE_ID %s ===\n",
        STUDENT,
        DEVICE_ID
    );

    // Configuram LED-ul si butonul BOOT
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH);

    pinMode(BUTTON_PIN, INPUT_PULLUP);

    // Conectam placa la retea si sincronizam timpul
    wifi_connect();
    time_sync();

    // Cream mutexul si coada inainte de MQTT
    stateMutex = xSemaphoreCreateMutex();

    buttonQueue = xQueueCreate(
        20,
        sizeof(ButtonEvent)
    );

    if (stateMutex == NULL || buttonQueue == NULL) {

        Serial.println("[ERROR] Initializare esuata");

        return;
    }

    // Initializam momentul primei faze
    state.phase = CAR_GREEN;
    state.phaseStart = millis();
    state.pedestrianRequest = false;

    mqtt_start();

    // Prioritati conform regulii Rate Monotonic
    BaseType_t controlResult = xTaskCreate(
        controlTask,
        "Control",
        4096,
        NULL,
        5,
        NULL
    );

    BaseType_t outputResult = xTaskCreate(
        outputTask,
        "Output",
        4096,
        NULL,
        4,
        NULL
    );

    BaseType_t sporadicResult = xTaskCreate(
        sporadicTask,
        "Sporadic",
        4096,
        NULL,
        6,
        NULL
    );

    // Verificam crearea taskurilor
    if (controlResult != pdPASS ||
        outputResult != pdPASS ||
        sporadicResult != pdPASS) {

        Serial.println("[ERROR] Crearea taskurilor a esuat");

        return;
    }

    // Inregistram intreruperea butonului
    attachInterrupt(
        digitalPinToInterrupt(BUTTON_PIN),
        button_isr,
        FALLING
    );

    Serial.println("[FreeRTOS] Toate taskurile au fost create");

    Serial.println("[Control] Faza initiala: CAR_GREEN");
}


void loop() {

    // Toata logica este executata in taskurile FreeRTOS
    delay(1000);
}

