package ssatr.service;

import java.util.Locale;
import java.util.Scanner;

/** Consola operatorului pentru comenzi trimise prin MQTT. */
public class CommandConsole implements Runnable {
    private final MqttConnection mqtt;
    private final Dashboard dashboard;

    public CommandConsole(MqttConnection mqtt, Dashboard dashboard) {
        this.mqtt = mqtt;
        this.dashboard = dashboard;
    }

    @Override
    public void run() {
        Scanner scanner = new Scanner(System.in);
        printHelp();
        while (scanner.hasNextLine()) {
            String line = scanner.nextLine().trim();
            if (line.isEmpty()) continue;
            if (line.equalsIgnoreCase("exit")) return;
            if (line.equalsIgnoreCase("help")) {
                printHelp();
            } else if (line.equalsIgnoreCase("show")) {
                dashboard.print();
            } else {
                sendCommand(line);
            }
        }
    }

    private void sendCommand(String line) {
        // Primul cuvant reprezinta ID-ul device-ului
        String[] parts = line.trim().split("\s+", 2);
        if (parts.length != 2 || !parts[0].matches("[A-Za-z0-9_-]+")) {
            System.out.println("Format invalid. Exemplu: esp32-87222c STATUS");
            return;
        }
        String deviceId = parts[0];
        String command = parts[1].trim();
        String[] tokens = command.split("\s+");
        String type = tokens[0].toUpperCase(Locale.ROOT);

        try {
            switch (type) {
                case "RESET", "STATUS" -> {
                    if (tokens.length != 1) throw new IllegalArgumentException("Comanda fara parametri");
                    command = type;
                }
                case "SET_INTERVAL" -> {
                    if (tokens.length != 2) throw new IllegalArgumentException("Lipseste intervalul");
                    long period = Long.parseLong(tokens[1]);
                    if (period < 1 || period > 3600000) throw new IllegalArgumentException("Interval invalid");
                    command = type + " " + period;
                }
                case "SET_THRESHOLD" -> {
                    if (tokens.length != 2) throw new IllegalArgumentException("Lipseste pragul");
                    double threshold = Double.parseDouble(tokens[1]);
                    if (!Double.isFinite(threshold)) throw new IllegalArgumentException("Prag invalid");
                    command = type + " " + tokens[1];
                }
                default -> throw new IllegalArgumentException("Comanda necunoscuta");
            }
        } catch (IllegalArgumentException ex) {
            System.out.println("Eroare: " + ex.getMessage());
            printHelp();
            return;
        }
        mqtt.publish(Config.commandTopic(deviceId), command);
        System.out.println("[SEND] " + deviceId + " <- " + command);
    }

    private void printHelp() {
        System.out.println("Comenzi: show | <deviceId> SET_INTERVAL <ms> | <deviceId> SET_THRESHOLD <valoare>");
        System.out.println("         <deviceId> RESET | <deviceId> STATUS | help | exit");
    }
}
