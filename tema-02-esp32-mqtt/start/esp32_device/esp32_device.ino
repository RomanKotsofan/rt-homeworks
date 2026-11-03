// Device-ul IoT din tema 01, de data aceasta pe un ESP32-C3 Super Mini.
//
// Aceeași logică și același protocol ca device-simulator din tema 01, cu trei
// taskuri FreeRTOS în loc de trei thread-uri Java:
//
//   task periodic --(coada de alarme)--> task sporadic
//        |                                     |
//        +---- telemetry ---> MQTT <--- alarm -+
//                              |
//                          commands --> command_received() --(coada de comenzi)--> task aperiodic ---> status
//
// Gata implementate (nu trebuie modificate):
//   config.h         setările: Wi-Fi, broker, STUDENT, valorile inițiale; DEVICE_ID
//                    se citește din adresa MAC a plăcii
//   connection.h/cpp Wi-Fi, ora exactă (SNTP), clientul MQTT, mqtt_publish(), epoch_ms()
//
// Așa cum este, schița se conectează la Wi-Fi și la broker și afișează pe
// Serial comenzile primite. Taskurile le scrieți voi: TODO 0 ... TODO 3.
// Exemplele de pornire sunt în laboratorul 0 din rt-labs-esp32c3; vezi
// exemple/README.md din folderul temei.
//
// Placa: ESP32C3 Dev Module, USB CDC On Boot: Enabled. Serial Monitor: 115200 baud.

#include "config.h"
#include "connection.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

// Cozile pentru comunicarea dintre taskuri
QueueHandle_t alarmQueue = NULL;
QueueHandle_t commandQueue = NULL;

// Structura pentru evenimentele de alarma
struct AlarmEvent {
    float temperature;
    float threshold;
};

// Structura pentru comenzile primite prin MQTT
struct CommandEvent {
    char text[COMMAND_MAX_LEN];
};

// Variabile globale pentru perioada si pragul de temperatura
volatile uint32_t currentPeriod = PERIOD_MS_INITIAL;
volatile float currentThreshold = THRESHOLD_INITIAL;

// Temperatura cipului, în °C, de la senzorul intern al ESP32-C3.
// Este temperatura siliciului, nu a camerei: imediat după pornirea Wi-Fi-ului
// poate fi în jur de 50 °C, apoi scade în câteva minute spre 35-40 °C.
// Rezoluția este de aproximativ 1 °C. Ca să provocați alarme, puneți pragul
// cu SET_THRESHOLD cu un grad sub valoarea citită.
float read_temperature(void) {
    return temperatureRead();
}

 // Task periodic pentru citirea temperaturii

void periodicTask(void *parameter) {
    // Memoram momentul initial pentru executia periodica
    TickType_t lastWakeTime = xTaskGetTickCount();

    Serial.println("[FreeRTOS] Task periodic pornit");

    for (;;) {
        // Citim temperatura interna a procesorului
        float temperature = read_temperature();

        // Citim perioada si pragul curent
        uint32_t period = currentPeriod;
        float threshold = currentThreshold;

        // Obtinem timpul curent in milisecunde
        int64_t timestamp = epoch_ms();

        // Construim mesajul pentru MQTT
        char message[128];

        snprintf(
            message,
            sizeof(message),
            "%s;%lld;%.2f",
            DEVICE_ID,
            (long long)timestamp,
            temperature
        );

        // Publicam temperatura pe topicul telemetry
        bool published = mqtt_publish("telemetry", message);

        // Afisam rezultatul in Serial Monitor
        Serial.printf(
            "[Periodic] Temperatura: %.2f C | Prag: %.2f C | MQTT: %s\n",
            temperature,
            threshold,
            published ? "OK" : "ERROR"
        );

        // Verificam daca temperatura depaseste pragul
        if (temperature > threshold) {

            // Cream evenimentul pentru taskul sporadic
            AlarmEvent alarm = {
                temperature,
                threshold
            };

            // Trimitem alarma in coada fara blocare
            if (xQueueSend(alarmQueue, &alarm, 0) == pdTRUE) {
                Serial.println("[Periodic] Alarma adaugata in coada");
            } else {
                Serial.println("[Periodic] Coada de alarme este plina");
            }
        }

        // Transformam perioada in tick-uri FreeRTOS
        TickType_t ticks = pdMS_TO_TICKS(period);

        if (ticks == 0) {
            ticks = 1;
        }

        // Asteptare absoluta pentru evitarea derivei
        xTaskDelayUntil(&lastWakeTime, ticks);
    }
}


// Task sporadic pentru procesarea alarmelor

void sporadicTask(void *parameter) {
    Serial.println("[FreeRTOS] Task sporadic pornit");

    // Structura pentru primirea evenimentelor din coada
    AlarmEvent alarm;

    // Momentul ultimei alarme publicate
    uint32_t lastAlarmTime = 0;

    // Verificam daca a fost publicata o alarma anterior
    bool hasLastAlarm = false;

    for (;;) {
        // Asteptam un eveniment din coada de alarme
        if (xQueueReceive(alarmQueue, &alarm, portMAX_DELAY) == pdTRUE) {

            // Obtinem timpul curent folosind ceasul monoton
            uint32_t currentTime = millis();

            // Verificam intervalul minim dintre alarme
            if (hasLastAlarm &&
                (uint32_t)(currentTime - lastAlarmTime) < MIN_INTERARRIVAL_MS) {

                // Respingem evenimentele care sosesc prea repede
                Serial.println("[Sporadic] Alarma respinsa: interval prea scurt");
                continue;
            }

            // Obtinem timestamp-ul pentru mesajul MQTT
            int64_t timestamp = epoch_ms();

            // Construim mesajul de alarma
            char message[128];

            snprintf(
                message,
                sizeof(message),
                "%s;%lld;%.2f;%.2f",
                DEVICE_ID,
                (long long)timestamp,
                alarm.temperature,
                alarm.threshold
            );

            // Publicam alarma prin MQTT
            bool published = mqtt_publish("alarm", message);

            if (published) {
                // Actualizam timpul ultimei alarme publicate
                lastAlarmTime = currentTime;
                hasLastAlarm = true;

                Serial.printf(
                    "[Sporadic] ALARMA! Temperatura: %.2f C | Prag: %.2f C\n",
                    alarm.temperature,
                    alarm.threshold
                );
            } else {
                // Afisam eroarea daca publicarea nu a reusit
                Serial.println("[Sporadic] Eroare la publicarea alarmei");
            }
        }
    }
}


// Task aperiodic pentru executarea comenzilor

void aperiodicTask(void *parameter) {
    Serial.println("[FreeRTOS] Task aperiodic pornit");

    CommandEvent command;

    for (;;) {
        // Asteptam o comanda din coada
        if (xQueueReceive(commandQueue, &command, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        
        // Eliminam spatiile si caracterele de linie noua de la final
        size_t len = strlen(command.text);

        while (len > 0 &&
               (command.text[len - 1] == ' ' ||
                command.text[len - 1] == '\n' ||
                command.text[len - 1] == '\r' ||
                command.text[len - 1] == '\t')) {

            command.text[--len] = '\0';
        }

        // Afisam comanda dupa eliminarea caracterelor suplimentare
        Serial.printf("[Aperiodic] Comanda procesata: <%s>\n",
                      command.text);


        char result[128];
        char extra;
        long interval;
        float threshold;

        // Verificam comanda SET_INTERVAL
        if (strncmp(command.text, "SET_INTERVAL", 12) == 0) {

            int count = sscanf(
                command.text,
                "SET_INTERVAL %ld %c",
                &interval,
                &extra
            );

            if (count == 1 &&
                interval > 0 &&
                interval <= 3600000 &&
                pdMS_TO_TICKS(interval) > 0) {

                // Modificam perioada taskului periodic
                currentPeriod = (uint32_t)interval;

                snprintf(result, sizeof(result),
                         "OK SET_INTERVAL %ld", interval);
            } else {
                snprintf(result, sizeof(result),
                         "ERROR interval invalid");
            }
        }

        // Verificam comanda SET_THRESHOLD
        else if (strncmp(command.text, "SET_THRESHOLD", 13) == 0) {

            int count = sscanf(
                command.text,
                "SET_THRESHOLD %f %c",
                &threshold,
                &extra
            );

            if (count == 1 && isfinite(threshold)) {

                // Modificam pragul de temperatura
                currentThreshold = threshold;

                snprintf(result, sizeof(result),
                         "OK SET_THRESHOLD %.2f", threshold);
            } else {
                snprintf(result, sizeof(result),
                         "ERROR prag invalid");
            }
        }

        // Resetam valorile initiale
        else if (strcmp(command.text, "RESET") == 0) {

            currentPeriod = PERIOD_MS_INITIAL;
            currentThreshold = THRESHOLD_INITIAL;

            snprintf(result, sizeof(result), "OK RESET");
        }

        // Raportam configuratia curenta
        else if (strcmp(command.text, "STATUS") == 0) {

            snprintf(
                result,
                sizeof(result),
                "OK STATUS interval=%lu threshold=%.2f",
                (unsigned long)currentPeriod,
                currentThreshold
            );
        }

        // Tratam comenzile necunoscute
        else {
            snprintf(result, sizeof(result),
                     "ERROR comanda necunoscuta");
        }

        // Construim mesajul de confirmare
        char message[192];

        snprintf(
            message,
            sizeof(message),
            "%s;%lld;%s",
            DEVICE_ID,
            (long long)epoch_ms(),
            result
        );

        // Publicam confirmarea prin MQTT
        bool published = mqtt_publish("status", message);

        Serial.printf(
            "[Aperiodic] %s | MQTT: %s\n",
            result,
            published ? "OK" : "ERROR"
        );
    }
}


// TODO 1: TASK PERIODIC, cu perioada T (inițial PERIOD_MS_INITIAL).
//   Fiecare job:
//   - citește temperatura: read_temperature()
//   - publică telemetria: mqtt_publish("telemetry", "deviceId;timestamp;temperatura")
//     (timestamp = epoch_ms(), tipărit cu %lld; temperatura cu "%.2f")
//   - dacă temperatura depășește pragul (inițial THRESHOLD_INITIAL), pune
//     un eveniment în coada de alarme, fără să se blocheze (timeout 0).
//     Taskul periodic NU tratează alarma: o tratează taskul sporadic.
//   Eliberările respectă grila r_k = r_0 + kT: folosiți așteptare absolută
//   (xTaskDelayUntil), nu relativă (delay, vTaskDelay), ca să nu apară derivă.
//   Perioada și pragul se schimbă prin comenzi (taskul aperiodic), deci sunt
//   variabile globale volatile, citite la fiecare job.

// TODO 2: TASK SPORADIC, tratează alarmele de temperatură.
//   - așteaptă un eveniment din coada de alarme
//   - dacă de la ultima alarmă publicată au trecut mai puțin de
//     MIN_INTERARRIVAL_MS, respinge evenimentul (afișați un mesaj pe Serial)
//   - altfel publică: mqtt_publish("alarm", "deviceId;timestamp;temperatura;prag")
//   Pentru intervale folosiți un timp monoton, millis(), nu epoch_ms().

// TODO 3: TASK APERIODIC, execută comenzile primite de la business service.
//   Comenzile ajung în command_received() (mai jos), care le pune în coada de
//   comenzi; fiecare comandă eliberează un job al taskului:
//     SET_INTERVAL <ms>       schimbă perioada T a taskului periodic
//     SET_THRESHOLD <valoare> schimbă pragul de alarmă
//     RESET                   readuce perioada și pragul la valorile inițiale
//     STATUS                  raportează perioada și pragul curente
//   După fiecare comandă publică o confirmare:
//     mqtt_publish("status", "deviceId;timestamp;OK SET_INTERVAL 1000")
//   O comandă necunoscută sau un parametru invalid nu oprește taskul: se
//   publică "ERROR <motiv>".

// Apelată de clientul MQTT pentru fiecare comandă primită (vezi connection.h).

void command_received(const char* text) {
    // Afisam comanda primita prin MQTT
    Serial.printf("[MQTT] Comanda primita: %s\n", text);

    // Cream un eveniment care contine textul comenzii
    CommandEvent command = {};

    // Copiem textul intr-un buffer local
    snprintf(command.text, sizeof(command.text), "%s", text);

    // Trimitem comanda in coada fara blocare
    if (commandQueue != NULL &&
        xQueueSend(commandQueue, &command, 0) == pdTRUE) {
        Serial.println("[MQTT] Comanda adaugata in coada");
    } else {
        Serial.println("[MQTT] Eroare: coada de comenzi este plina");
    }
}


void setup() {
    Serial.begin(115200);
    // Fără așteptare la scriere: cu placa la USB, dar fără Serial Monitor deschis,
    // fiecare Serial.printf() ar aștepta până la 2 s să fie citit și ar întârzia
    // taskul care scrie. Așa, textul pe care nu-l citește nimeni se pierde.
    Serial.setTxTimeoutMs(0);
    uint32_t t = millis();
    while (!Serial && millis() - t < 3000) delay(10);  // așteptăm Serial Monitor, cel mult 3 s
    delay(200);
    Serial.println();
    Serial.printf("=== tema 02: STUDENT %s, DEVICE_ID %s ===\n", STUDENT, DEVICE_ID);

    wifi_connect();
    time_sync();

    // TODO 0 (a): creați cele două cozi (xQueueCreate): coada de alarme și
    //   coada de comenzi. Înainte de mqtt_start(): de acolo încolo pot sosi
    //   comenzi, iar command_received() le pune în coada de comenzi.

    mqtt_start();

// Cream coada pentru alarme
alarmQueue = xQueueCreate(10, sizeof(AlarmEvent));

// Cream coada pentru comenzi
commandQueue = xQueueCreate(10, sizeof(CommandEvent));

// Verificam daca cele doua cozi au fost create
if (alarmQueue == NULL || commandQueue == NULL) {
    Serial.println("[ERROR] Nu s-au putut crea cozile!");
    return;
}

Serial.println("[FreeRTOS] Cozile au fost create");

    // TODO 0 (b): porniți cele trei taskuri (xTaskCreate). După mqtt_start(),
    //   ca primele mesaje publicate să nu se piardă. Alegeți prioritățile
    //   între 2 și 19: peste loopTask (1), sub taskurile sistemului pentru
    //   evenimente și Wi-Fi (20, 23). Stiva, în octeți: cel puțin 4096.
    
// Pornim taskul periodic cu prioritatea 5
BaseType_t p = xTaskCreate(
    periodicTask,
    "Periodic",
    4096,
    NULL,
    5,
    NULL
);

// Pornim taskul sporadic cu prioritatea 4
BaseType_t s = xTaskCreate(
    sporadicTask,
    "Sporadic",
    4096,
    NULL,
    4,
    NULL
);

// Pornim taskul aperiodic cu prioritatea 3
BaseType_t a = xTaskCreate(
    aperiodicTask,
    "Aperiodic",
    4096,
    NULL,
    3,
    NULL
);

// Verificam daca toate taskurile au fost create
if (p != pdPASS || s != pdPASS || a != pdPASS) {
    Serial.println("[ERROR] Eroare la crearea taskurilor!");
} else {
    Serial.println("[FreeRTOS] Toate cele 3 taskuri au fost create!");
}

}

void loop() {
    // Totul se face în taskuri: loop() nu are nimic de făcut.
    delay(1000);
}
