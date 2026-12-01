package org.example;

import org.eclipse.paho.client.mqttv3.*;
import org.eclipse.paho.client.mqttv3.persist.MemoryPersistence;
import java.nio.charset.StandardCharsets;
import java.util.Scanner;

public class MqttTracker {

    static final String BROKER =
            "tcp://control.aut.utcluj.ro:11188";

    static final String COMMANDS =
            "ssatr/roman-kotsofan/tracker/commands";

    static final String EVENTS =
            "ssatr/roman-kotsofan/tracker/events";

    private MqttAsyncClient client;
    private String lastMessage = "";
    private long lastSent = 0;

    // Conectarea la brokerul MQTT
    public void start(Runnable onBoarded) {

        try {
            client = new MqttAsyncClient(
                    BROKER,
                    MqttClient.generateClientId(),
                    new MemoryPersistence()
            );

            client.setCallback(new MqttCallbackExtended() {

                @Override
                public void connectComplete(
                        boolean reconnect, String serverURI) {

                    try {
                        client.subscribe(EVENTS, 1);
                        System.out.println("MQTT conectat!");
                    } catch (MqttException e) {
                        e.printStackTrace();
                    }
                }

                @Override
                public void connectionLost(Throwable cause) {
                    System.out.println("MQTT deconectat");
                }

                @Override
                public void messageArrived(
                        String topic, MqttMessage message) {

                    String text = new String(
                            message.getPayload(),
                            StandardCharsets.UTF_8
                    );

                    System.out.println("MQTT RX: " + text);

                    if (text.trim().equals("BOARDED")) {
                        onBoarded.run();
                    }
                }

                @Override
                public void deliveryComplete(
                        IMqttDeliveryToken token) {
                }
            });

            MqttConnectOptions options =
                    new MqttConnectOptions();

            options.setAutomaticReconnect(true);
            options.setCleanSession(true);
            options.setConnectionTimeout(10);

            client.connect(options);

        } catch (MqttException e) {
            e.printStackTrace();
        }
    }

    public boolean isConnected() {
        return client != null && client.isConnected();
    }

    // Transmiterea distantei catre ESP32
    public void send(String message) {

        if (!isConnected()) {
            return;
        }

        long now = System.currentTimeMillis();

        if (message.equals(lastMessage)
                && now - lastSent < 3000) {
            return;
        }

        try {
            client.publish(
                    COMMANDS,
                    message.getBytes(StandardCharsets.UTF_8),
                    0,
                    false
            );

            lastMessage = message;
            lastSent = now;

            System.out.println("MQTT TX: " + message);

        } catch (MqttException e) {
            System.err.println(e.getMessage());
        }
    }

    // Simulator ESP32 pentru testare
    public static void main(String[] args) throws Exception {

        MqttClient simulator = new MqttClient(
                BROKER,
                MqttClient.generateClientId(),
                new MemoryPersistence()
        );

        simulator.connect();

        simulator.subscribe(COMMANDS, 0,
                (topic, message) -> {
                    System.out.println("RX: " + message);
                });

        System.out.println("Simulator ESP32 conectat!");
        System.out.println("Apasa ENTER pentru BOOT");

        try {
            new Scanner(System.in).nextLine();

            simulator.publish(
                    EVENTS,
                    "BOARDED".getBytes(StandardCharsets.UTF_8),
                    1,
                    false
            );

            System.out.println("TX: BOARDED");

        } finally {
            simulator.disconnect();
            simulator.close();
        }
    }
}