#pragma once

#include <Arduino.h>
#include "wifi_local.h"

const char* const BROKER_URI =
    "mqtt://control.aut.utcluj.ro:11188";

const char* const NTP_SERVER = "pool.ntp.org";

const char* const STUDENT = "roman-kotsofan";

extern const char* const DEVICE_ID;

const int LED_PIN = 8;
const int BUTTON_PIN = 9;

const uint32_t LED_PERIOD_MS = 50;
const uint32_t MIN_INTERARRIVAL_MS = 1000;
const uint32_t DATA_TIMEOUT_MS = 10000;

inline void make_topic(
    char* buf, size_t size, const char* kind) {

    snprintf(
        buf, size,
        "ssatr/%s/tracker/%s",
        STUDENT, kind
    );
}
