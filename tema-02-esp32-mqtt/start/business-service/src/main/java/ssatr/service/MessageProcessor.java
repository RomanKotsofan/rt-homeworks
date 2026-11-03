package ssatr.service;

import java.util.concurrent.BlockingQueue;

/**
 * Preia mesaje MQTT, verifica formatul, salveaza CSV si actualizeaza dashboard-ul.
 */
public class MessageProcessor implements Runnable {
    private final String kind;
    private final BlockingQueue<String> inbox;
    private final CsvStorage storage;
    private final Dashboard dashboard;

    public MessageProcessor(String kind, BlockingQueue<String> inbox, CsvStorage storage, Dashboard dashboard) {
        this.kind = kind;
        this.inbox = inbox;
        this.storage = storage;
        this.dashboard = dashboard;
    }

    @Override
    public void run() {
        while (!Thread.currentThread().isInterrupted()) {
            try {
                String message = inbox.take();
                try {
                    // Validam mesajul inainte de salvare
                    process(message);
                    storage.append(kind, message);
                } catch (RuntimeException ex) {
                    // Un mesaj gresit nu trebuie sa opreasca thread-ul
                    System.out.println("[" + kind + "] Mesaj invalid: " + message + " (" + ex.getMessage() + ")");
                }
            } catch (InterruptedException ex) {
                Thread.currentThread().interrupt();
                return;
            }
        }
    }

    private void process(String message) {
        int expectedFields = switch (kind) {
            case "telemetry", "status" -> 3;
            case "alarm" -> 4;
            default -> throw new IllegalArgumentException("Tip necunoscut: " + kind);
        };
        String[] fields = message.split(";", expectedFields);
        if (fields.length != expectedFields) {
            throw new IllegalArgumentException("Numar incorect de campuri");
        }

        String deviceId = fields[0].trim();
        if (deviceId.isEmpty() || fields[1].isBlank()) {
            throw new IllegalArgumentException("Device ID sau timestamp lipsa");
        }
        long timestamp = Long.parseLong(fields[1].trim());
        if (timestamp <= 0) {
            throw new IllegalArgumentException("Timestamp invalid");
        }

        switch (kind) {
            case "telemetry" -> {
                double temperature = parseFinite(fields[2]);
                dashboard.updateTelemetry(deviceId, timestamp, temperature);
            }
            case "alarm" -> {
                double temperature = parseFinite(fields[2]);
                double threshold = parseFinite(fields[3]);
                dashboard.updateAlarm(deviceId, timestamp, temperature);
                System.out.printf("[ALARM] %s: %.2f C (prag %.2f C)%n", deviceId, temperature, threshold);
            }
            case "status" -> {
                String text = fields[2].trim();
                if (text.isEmpty()) throw new IllegalArgumentException("Status gol");
                dashboard.updateStatus(deviceId, timestamp, text);
                System.out.println("[STATUS] " + deviceId + ": " + text);
            }
            default -> throw new IllegalArgumentException("Tip necunoscut");
        }
    }

    private static double parseFinite(String value) {
        double parsed = Double.parseDouble(value.trim());
        if (!Double.isFinite(parsed)) throw new IllegalArgumentException("Valoare numerica invalida");
        return parsed;
    }
}
