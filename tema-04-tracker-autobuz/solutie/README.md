# Tema 04 – Tracker personal de autobuz

## 1. Descrierea proiectului

Proiectul reprezinta un sistem personal de monitorizare
a transportului public din Cluj-Napoca, utilizand date GPS
reale si o placa ESP32-C3.

Utilizatorul selecteaza linia de transport, sensul de
deplasare si statia dorita in aplicatia Java.

Aplicatia calculeaza distanta dintre vehicul si statie
si transmite informatia catre ESP32 prin MQTT.

LED-ul indica apropierea vehiculului, iar butonul BOOT
permite confirmarea urcarii in autobuz.

## 2. Tehnologii utilizate

- Java 21
- Maven
- Java Swing
- Jackson
- RabbitMQ
- Eclipse Paho MQTT
- ESP32-C3 Super Mini
- Arduino IDE
- FreeRTOS

## 3. Arhitectura sistemului

```mermaid
flowchart TD
    CTP["CTP Cluj Live"]
    REST["REST API"]
    R["RabbitMQ - cluj.vehicles"]
    J["Aplicatie Java"]
    M["Broker MQTT"]
    E["ESP32-C3"]
    L["LED - GPIO 8"]
    B["BOOT - GPIO 9"]

    CTP --> REST
    CTP --> R
    REST -->|Linii si statii| J
    R -->|Coordonate GPS| J
    J <-->|MQTT| M
    M <-->|MQTT| E
    E --> L
    B -->|Interrupt ISR| E
```

Aplicatia Java utilizeaza REST API pentru obtinerea
liniilor, traseelor si statiilor.

Pozitiile vehiculelor sunt receptionate printr-o coada
RabbitMQ temporara, proprie, conectata la exchange-ul
cluj.vehicles de tip fanout.

Comunicarea dintre aplicatia Java si ESP32 se realizeaza
bidirectional prin brokerul MQTT al cursului.

## 4. Aplicatia Java

Functionalitati:

- Selectarea liniei de transport.
- Selectarea sensului de deplasare.
- Selectarea statiei.
- Receptionarea coordonatelor GPS reale.
- Filtrarea vehiculelor dupa route_id si trip_id.
- Identificarea celui mai apropiat vehicul.
- Calcularea distantei prin formula Haversine.
- Afisarea distantei, vehiculului si vitezei raportate.
- Ignorarea pozitiilor mai vechi de 120 de secunde.
- Transmiterea distantei prin MQTT.
- Receptionarea confirmarii de urcare.
- Repornirea urmaririi.

Interfata este actualizata la fiecare secunda.
Cererile REST pentru trasee utilizeaza virtual threads
pentru a evita blocarea interfetei grafice.

## 5. Comunicarea MQTT

Broker:

tcp://control.aut.utcluj.ro:11188

### Topic-uri

| Topic | Directie |
|---|---|
| ssatr/roman-kotsofan/tracker/commands | Java -> ESP32 |
| ssatr/roman-kotsofan/tracker/events | ESP32 -> Java |

### Mesaje

| Mesaj | Semnificatie |
|---|---|
| DISTANCE;850 | Vehiculul se afla la 850 metri |
| DISTANCE;150 | Vehiculul se afla la 150 metri |
| NO_DATA | Nu exista date recente sau urmarirea este oprita |
| BOARDED | Utilizatorul confirma urcarea |

Protocolul textual a fost ales pentru simplitate
si pentru procesarea usoara a mesajelor pe ESP32.

## 6. Taskuri FreeRTOS

| Task | Tip | Prioritate |
|---|---|---|
| ledTask | Periodic | 4 |
| updateTask | Aperiodic | 3 |
| buttonTask | Sporadic | 5 |

### ledTask

Este executat periodic, la fiecare 50 ms, utilizand
xTaskDelayUntil. Controleaza LED-ul in functie
de distanta receptionata.

### updateTask

Este activat la receptionarea unui mesaj MQTT.
Preia distanta din coada updateQueue si actualizeaza
starea trackerului.

### buttonTask

Este activat prin evenimente generate de butonul BOOT.
Intervalul minim dintre doua apasari acceptate este
de 1000 ms.

Taskul opreste indicarea locala si transmite
mesajul BOARDED catre aplicatia Java.

Prioritatea mai mare a acestui task permite
procesarea rapida a confirmarii utilizatorului.

## 7. Sincronizare si intreruperi

- Mutex pentru accesul la starea comuna TrackerState.
- Coada updateQueue pentru distantele primite prin MQTT.
- Coada buttonQueue pentru evenimentele butonului BOOT.
- Intrerupere hardware FALLING pentru GPIO 9.
- xQueueSendFromISR pentru transmiterea evenimentelor.
- xQueueOverwrite pentru pastrarea ultimei distante.

Rutina ISR nu efectueaza operatii de retea.
Publicarea MQTT este realizata de buttonTask.

## 8. Comportamentul LED-ului

| Distanta | Comportament | Perioada completa |
|---|---|---|
| Peste 1000 m | Clipire lenta | 2000 ms |
| Peste 300 m, pana la 1000 m | Clipire medie | 1000 ms |
| Peste 100 m, pana la 300 m | Clipire rapida | 250 ms |
| 0-100 m | Aprins continuu | - |
| NO_DATA | Stins | - |

LED-ul este conectat la GPIO 8 si este activ pe LOW.

Daca placa nu primeste actualizari timp de 10 secunde,
LED-ul este stins automat.

Butonul BOOT, conectat la GPIO 9, confirma urcarea
utilizatorului in autobuz.

## 9. Structura proiectului

```text
solutie/
  README.md
  aplicatie-java/
    pom.xml
    src/main/java/org/example/
      Main.java
      MqttTracker.java
  esp32_tracker/
    esp32_tracker.ino
    config.h
    connection.h
    connection.cpp
    wifi_local.h (local, ignorat de Git)
```

Fisierele connection.h si connection.cpp sunt
reutilizate din Tema 03 pentru comunicatia Wi-Fi si MQTT.

## 10. Configurare si rulare

### Aplicatia Java

1. Se deschide folderul aplicatie-java in IntelliJ IDEA.
2. Se configureaza JDK 21 si se incarca dependintele Maven.
3. Se creeaza fisierul ssatr-config.properties in
   directorul personal al utilizatorului.

Continutul fisierului:

```properties
api.key=CHEIA_API_PRIMITA_LA_LABORATOR
rabbit.host=control.aut.utcluj.ro
rabbit.port=11156
rabbit.username=UTILIZATOR_RABBITMQ
rabbit.password=PAROLA_RABBITMQ
```

4. Se introduc datele de autentificare primite la laborator.
5. Se ruleaza clasa org.example.Main.
6. Se selecteaza linia, directia si statia.

### ESP32-C3

1. Se deschide esp32_tracker.ino in Arduino IDE.
2. Se creeaza local fisierul wifi_local.h.

```cpp
#pragma once
const char* const WIFI_SSID = "NUME_WIFI";
const char* const WIFI_PASSWORD = "PAROLA_WIFI";
```

3. Se introduc datele retelei Wi-Fi de 2.4 GHz.
4. Se selecteaza placa ESP32C3 Dev Module.
5. Se selecteaza portul COM corespunzator.
6. Se compileaza si se incarca programul.
7. Se deschide Serial Monitor la 115200 baud.

Cheia API, parola RabbitMQ si parola Wi-Fi nu sunt
incluse in repository.

## 11. Testare

Au fost verificate:

- Accesul la REST API.
- Conectarea la RabbitMQ.
- Receptionarea coordonatelor GPS reale.
- Selectarea liniei, directiei si statiei.
- Calcularea si afisarea distantei.
- Comunicarea MQTT la nivelul aplicatiei.
- Compilarea si incarcarea programului pe ESP32.
- Conectarea placii la reteaua Wi-Fi.

Verificarea finala a tuturor modurilor LED si a
confirmarii prin butonul BOOT cu placa fizica
urmeaza sa fie efectuata.

## 12. Limitari

Distanta este calculata in linie dreapta, nu de-a
lungul traseului rutier.

Aplicatia selecteaza vehiculul cel mai apropiat din
sensul ales, fara a determina daca acesta a trecut
deja de statie.

Disponibilitatea datelor depinde de vehiculele active
si de actualizarea pozitiilor GPS.

## 13. Concluzii

Proiectul integreaza doua sisteme de mesagerie,
RabbitMQ si MQTT, cu o aplicatie Java si un dispozitiv
ESP32-C3.

Utilizarea taskurilor FreeRTOS, a cozilor, mutexului
si intreruperilor permite organizarea concurenta
a functionalitatilor dispozitivului.
