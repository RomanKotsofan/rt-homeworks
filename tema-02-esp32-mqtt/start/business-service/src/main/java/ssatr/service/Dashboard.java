package ssatr.service;

import java.time.Instant;
import java.time.ZoneId;
import java.time.format.DateTimeFormatter;
import java.util.LinkedHashMap;
import java.util.Map;

/**
 * Pastreaza ultima stare a fiecarui dispozitiv si afiseaza dashboard-ul.
 * Metodele sunt sincronizate deoarece sunt folosite de mai multe thread-uri.
 */
public class Dashboard {
    private static final class DeviceState {
        double temperature = Double.NaN;
        long lastTimestamp = 0;
        int alarms = 0;
        String lastStatus = "-";
    }

    private final Map<String, DeviceState> devices = new LinkedHashMap<>();
    private static final DateTimeFormatter TIME_FORMAT = DateTimeFormatter
            .ofPattern("yyyy-MM-dd HH:mm:ss")
            .withZone(ZoneId.systemDefault());

    private DeviceState stateFor(String deviceId) {
        return devices.computeIfAbsent(deviceId, ignored -> new DeviceState());
    }

    public synchronized void updateTelemetry(String deviceId, long timestamp, double temperature) {
        DeviceState device = stateFor(deviceId);
        device.temperature = temperature;
        device.lastTimestamp = timestamp;
    }

    public synchronized void updateAlarm(String deviceId, long timestamp, double temperature) {
        DeviceState device = stateFor(deviceId);
        device.temperature = temperature;
        device.lastTimestamp = timestamp;
        device.alarms++;
    }

    public synchronized void updateStatus(String deviceId, long timestamp, String text) {
        DeviceState device = stateFor(deviceId);
        device.lastTimestamp = timestamp;
        device.lastStatus = text;
    }

    public synchronized void print() {
        if (devices.isEmpty()) {
            System.out.println("Nu exista dispozitive conectate inca.");
            return;
        }
        System.out.printf("%-20s %-10s %-20s %-8s %s%n",
                "DEVICE", "TEMP C", "ULTIMUL MESAJ", "ALARME", "STATUS");
        for (Map.Entry<String, DeviceState> entry : devices.entrySet()) {
            DeviceState d = entry.getValue();
            String temperature = Double.isNaN(d.temperature) ? "-" : String.format(java.util.Locale.US, "%.2f", d.temperature);
            String lastSeen = d.lastTimestamp > 0 ? TIME_FORMAT.format(Instant.ofEpochMilli(d.lastTimestamp)) : "-";
            System.out.printf("%-20s %-10s %-20s %-8d %s%n",
                    entry.getKey(), temperature, lastSeen, d.alarms, d.lastStatus);
        }
    }
}
