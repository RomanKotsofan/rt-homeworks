
package org.example;

import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.rabbitmq.client.*;

import javax.swing.*;
import java.awt.*;
import java.net.URI;
import java.net.http.*;
import java.nio.file.*;
import java.time.*;
import java.util.Properties;
import java.util.concurrent.ConcurrentHashMap;

public class Main {

    static final Properties config = new Properties();
    static final ObjectMapper mapper = new ObjectMapper();
    static final HttpClient http = HttpClient.newHttpClient();

    static final String API =
            "https://control.aut.utcluj.ro/publictransport";

    // Ultimele pozitii ale vehiculelor
    static final ConcurrentHashMap<Integer, JsonNode> vehicles =
            new ConcurrentHashMap<>();

    static final JComboBox<Item> lines = new JComboBox<>();
    static final JComboBox<Item> directions = new JComboBox<>();
    static final JComboBox<Item> stops = new JComboBox<>();

    static final JLabel distanceLabel = new JLabel("---- m");
    static final JLabel statusLabel = new JLabel("Asteptam date...");
    static final JLabel vehicleLabel = new JLabel("Vehicul: -");
    static final JLabel speedLabel = new JLabel("Viteza: -");

    static int requestId = 0;

    static final MqttTracker mqtt = new MqttTracker();
    static final JLabel mqttLabel = new JLabel("MQTT: conectare...");
    static boolean boarded = false;

    // Element afisat in listele de selectie
    record Item(String name, JsonNode data) {
        @Override
        public String toString() {
            return name;
        }
    }

    public static void main(String[] args) throws Exception {

        // Incarcarea configuratiei
        Path path = Path.of(
                System.getProperty("user.home"),
                "ssatr-config.properties"
        );

        try (var input = Files.newInputStream(path)) {
            config.load(input);
        }

        JsonNode allLines = getApi("/api/lines");

        connectRabbitMQ();

        mqtt.start(() -> SwingUtilities.invokeLater(() -> {
            if (stops.getSelectedItem() != null) {
                boarded = true;
                updateTracker();
            }
        }));

        SwingUtilities.invokeLater(() -> createWindow(allLines));
    }

    // ================= REST API =================

    static JsonNode getApi(String endpoint) throws Exception {

        HttpRequest request = HttpRequest.newBuilder()
                .uri(URI.create(API + endpoint))
                .header("X-API-Key", config.getProperty("api.key"))
                .timeout(Duration.ofSeconds(15))
                .GET()
                .build();

        HttpResponse<String> response = http.send(
                request,
                HttpResponse.BodyHandlers.ofString()
        );

        if (response.statusCode() != 200) {
            throw new IllegalStateException(
                    "HTTP: " + response.statusCode()
            );
        }

        return mapper.readTree(response.body());
    }

    // ================= RABBITMQ =================

    static void connectRabbitMQ() throws Exception {

        ConnectionFactory factory = new ConnectionFactory();

        factory.setHost(config.getProperty("rabbit.host"));
        factory.setPort(Integer.parseInt(
                config.getProperty("rabbit.port")
        ));
        factory.setUsername(config.getProperty("rabbit.username"));
        factory.setPassword(config.getProperty("rabbit.password"));

        Connection connection = factory.newConnection();
        Channel channel = connection.createChannel();

        String queue = channel.queueDeclare().getQueue();

        channel.queueBind(queue, "cluj.vehicles", "");

        channel.basicConsume(queue, true, (tag, delivery) -> {

            try {
                JsonNode vehicle = mapper.readTree(
                        delivery.getBody()
                );

                if (vehicle.hasNonNull("id")
                        && validPosition(vehicle)) {

                    vehicles.put(
                            vehicle.get("id").asInt(),
                            vehicle
                    );
                }

            } catch (Exception e) {
                System.err.println(e.getMessage());
            }

        }, tag -> {});

        Runtime.getRuntime().addShutdownHook(new Thread(() -> {
            try {
                connection.close();
            } catch (Exception ignored) {
            }
        }));

        System.out.println("RabbitMQ conectat!");
    }

    // ================= INTERFATA =================

    static void createWindow(JsonNode allLines) {

        JFrame frame = new JFrame("CTP Personal Tracker");

        frame.setSize(650, 520);
        frame.setDefaultCloseOperation(JFrame.EXIT_ON_CLOSE);
        frame.setLocationRelativeTo(null);

        JPanel panel = new JPanel(new GridLayout(0, 1, 8, 8));

        panel.setBorder(BorderFactory.createEmptyBorder(
                20, 25, 20, 25
        ));

        panel.add(new JLabel("Linia de transport:"));
        panel.add(lines);

        panel.add(new JLabel("Sensul de deplasare:"));
        panel.add(directions);

        panel.add(new JLabel("Statia:"));
        panel.add(stops);

        distanceLabel.setFont(
                new Font("SansSerif", Font.BOLD, 32)
        );

        distanceLabel.setHorizontalAlignment(SwingConstants.CENTER);

        panel.add(distanceLabel);
        panel.add(statusLabel);
        panel.add(vehicleLabel);
        panel.add(speedLabel);

        panel.add(mqttLabel);

        JButton restart = new JButton("Repornește urmărirea");

        restart.addActionListener(e -> {
            boarded = false;
            updateTracker();
        });

        panel.add(restart);

        stops.addActionListener(e -> boarded = false);

        frame.add(panel);

        for (JsonNode line : allLines.path("lines")) {

            lines.addItem(new Item(
                    line.path("line").asText()
                            + " - "
                            + line.path("name").asText(),
                    line
            ));
        }

        lines.addActionListener(e -> loadRoute());
        directions.addActionListener(e -> fillStops());

        // Actualizarea interfetei la fiecare secunda
        new javax.swing.Timer(
                1000, e -> updateTracker()
        ).start();

        frame.setVisible(true);

        loadRoute();
    }

    // ============== INCARCAREA TRASEULUI ==============

    static void loadRoute() {

        int currentRequest = ++requestId;

        Item selected = (Item) lines.getSelectedItem();

        directions.removeAllItems();
        stops.removeAllItems();

        if (selected == null) {
            return;
        }

        int routeId = selected.data().path("route_id").asInt();

        statusLabel.setText("Se incarca traseul...");

        // Cererea HTTP nu blocheaza interfata
        Thread.startVirtualThread(() -> {

            try {
                JsonNode route = getApi(
                        "/api/line?route_id=" + routeId
                );

                SwingUtilities.invokeLater(() -> {

                    if (currentRequest != requestId) {
                        return;
                    }

                    for (JsonNode direction : route.path("directions")) {

                        directions.addItem(new Item(
                                direction.path("headsign").asText(),
                                direction
                        ));
                    }

                    fillStops();
                });

            } catch (Exception e) {

                SwingUtilities.invokeLater(() -> {
                    if (currentRequest == requestId) {
                        JOptionPane.showMessageDialog(
                                lines,
                                e.getMessage()
                        );
                    }
                });
            }
        });
    }

    // ============== INCARCAREA STATIILOR ==============

    static void fillStops() {

        stops.removeAllItems();

        Item direction = (Item) directions.getSelectedItem();

        if (direction == null) {
            return;
        }

        for (JsonNode stop : direction.data().path("stops")) {

            if (validPosition(stop)) {
                stops.addItem(new Item(
                        stop.path("name").asText(),
                        stop
                ));
            }
        }
    }

    // ============== LOGICA TRACKERULUI ==============

    static void updateTracker() {

        mqttLabel.setText(mqtt.isConnected()
                ? "MQTT: conectat"
                : "MQTT: deconectat");

        if (boarded) {
            distanceLabel.setText("Confirmat");
            distanceLabel.setForeground(new Color(22, 163, 74));
            statusLabel.setText("Urcarea in autobuz a fost confirmata!");
            vehicleLabel.setText("Vehicul: -");
            speedLabel.setText("Viteza: -");
            mqtt.send("NO_DATA");
            return;
        }

        Item line = (Item) lines.getSelectedItem();
        Item direction = (Item) directions.getSelectedItem();
        Item stop = (Item) stops.getSelectedItem();

        if (line == null || direction == null || stop == null) {
            mqtt.send("NO_DATA");
            distanceLabel.setText("---- m");
            vehicleLabel.setText("Vehicul: -");
            speedLabel.setText("Viteza: -");
            return;
        }

        int routeId = line.data().path("route_id").asInt();

        String tripId =
                direction.data().path("trip_id").asText();

        double stopLat = stop.data().path("lat").asDouble();
        double stopLon = stop.data().path("lon").asDouble();

        double minDistance = Double.POSITIVE_INFINITY;

        JsonNode nearest = null;

        for (JsonNode vehicle : vehicles.values()) {

            if (vehicle.path("route_id").asInt(-1) != routeId) {
                continue;
            }

            if (!tripId.equals(vehicle.path("trip_id").asText())) {
                continue;
            }

            // Ignoram pozitiile vechi
            if (!isFresh(vehicle)) {
                continue;
            }

            double distance = haversine(
                    vehicle.path("lat").asDouble(),
                    vehicle.path("lon").asDouble(),
                    stopLat,
                    stopLon
            );

            if (distance < minDistance) {
                minDistance = distance;
                nearest = vehicle;
            }
        }

        if (nearest == null) {
            mqtt.send("NO_DATA");

            distanceLabel.setText("---- m");
            statusLabel.setText("Nu exista vehicule cu date recente");
            vehicleLabel.setText("Vehicul: -");
            speedLabel.setText("Viteza: -");

            return;
        }

        distanceLabel.setText(
                Math.round(minDistance) + " m"
        );

        vehicleLabel.setText(
                "Vehicul: " + nearest.path("label").asText("-")
        );

        speedLabel.setText(
                "Viteza: "
                        + nearest.path("speed").asText("-")
                        + " km/h"
        );

        mqtt.send("DISTANCE;" + Math.round(minDistance));

        if (minDistance <= 100) {

            distanceLabel.setForeground(new Color(22, 163, 74));
            statusLabel.setText("Autobuzul este la statie sau foarte aproape!");

        } else if (minDistance <= 300) {

            distanceLabel.setForeground(new Color(22, 163, 74));
            statusLabel.setText("Autobuzul este aproape!");

        } else if (minDistance <= 1000) {

            distanceLabel.setForeground(new Color(234, 140, 0));
            statusLabel.setText("Pregateste-te de plecare!");

        } else {

            distanceLabel.setForeground(new Color(100, 130, 180));
            statusLabel.setText("Autobuzul este departe");
        }
    }

    static boolean validPosition(JsonNode node) {

        if (!node.path("lat").isNumber()
                || !node.path("lon").isNumber()) {
            return false;
        }

        double lat = node.path("lat").asDouble();
        double lon = node.path("lon").asDouble();

        return Double.isFinite(lat)
                && Double.isFinite(lon)
                && Math.abs(lat) <= 90
                && Math.abs(lon) <= 180
                && !(lat == 0 && lon == 0);
    }

    static boolean isFresh(JsonNode vehicle) {

        try {
            Instant timestamp = Instant.parse(
                    vehicle.path("timestamp").asText()
            );

            long age = Duration.between(
                    timestamp,
                    Instant.now()
            ).getSeconds();

            return age >= -10 && age <= 120;

        } catch (Exception e) {
            return false;
        }
    }

    // ================= DISTANTA GPS =================

    static double haversine(
            double lat1, double lon1,
            double lat2, double lon2) {

        double R = 6371000;

        double dLat = Math.toRadians(lat2 - lat1);
        double dLon = Math.toRadians(lon2 - lon1);

        double a =
                Math.pow(Math.sin(dLat / 2), 2)
                        + Math.cos(Math.toRadians(lat1))
                        * Math.cos(Math.toRadians(lat2))
                        * Math.pow(Math.sin(dLon / 2), 2);

        a = Math.max(0, Math.min(1, a));

        return R * 2 * Math.atan2(
                Math.sqrt(a),
                Math.sqrt(1 - a)
        );
    }
}
