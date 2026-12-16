package org.oculusgorevival.webxr;

import java.io.ByteArrayOutputStream;
import java.io.FileInputStream;
import java.io.InputStream;
import java.net.Socket;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;

public final class ProbeServerTest {
    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    private static String fetch(URL base, String method, String path, String host) throws Exception {
        try (Socket socket = new Socket(base.getHost(), base.getPort())) {
            socket.setSoTimeout(2000);
            String headers = method + " " + path + " HTTP/1.1\r\nHost: " + host + "\r\n\r\n";
            socket.getOutputStream().write(headers.getBytes(StandardCharsets.US_ASCII));
            ByteArrayOutputStream bytes = new ByteArrayOutputStream();
            InputStream in = socket.getInputStream();
            int n;
            byte[] block = new byte[1024];
            while ((n = in.read(block)) != -1) bytes.write(block, 0, n);
            return bytes.toString("UTF-8");
        }
    }

    public static void main(String[] args) throws Exception {
        ProbeServer.Assets assets = name -> new FileInputStream("probe/" + name);
        try (ProbeServer server = new ProbeServer()) {
            URL base = new URL(server.url());
            check(base.getHost().equals("127.0.0.1"));
            check(base.getPort() > 0);
            String host = base.getAuthority();
            String path = new URL(base, ".").getPath();
            FutureTask<Boolean> loaded = new FutureTask<>(() -> server.serve(assets, 5000));
            new Thread(loaded).start();
            for (String bad : new String[]{"/index.html", path + "../index.html",
                    path + "%2e%2e/app.js", path + "assets", path + "app.js?anything"}) {
                check(fetch(base, "GET", bad, host).startsWith("HTTP/1.1 404"));
            }
            check(fetch(base, "POST", base.getPath(), host).startsWith("HTTP/1.1 404"));
            check(fetch(base, "GET", base.getPath(), "elsewhere").startsWith("HTTP/1.1 404"));
            for (String name : new String[]{"index.html", "app.js", "app.js", "controls.js", "renderer.js"}) {
                check(!loaded.isDone());
                String[] result = fetch(base, "GET", path + name, host).split("\r\n\r\n", 2);
                byte[] expected = Files.readAllBytes(Paths.get("probe", name));
                check(result[0].startsWith("HTTP/1.1 200"));
                check(result[0].contains("Content-Length: " + expected.length));
                check(result[0].contains(name.endsWith(".js") ? "text/javascript" : "text/html"));
                check(result[1].equals(new String(expected, StandardCharsets.UTF_8)));
            }
            check(loaded.get(2, TimeUnit.SECONDS));
        }
        try (ProbeServer server = new ProbeServer()) {
            check(!server.serve(assets, 50));
        }
        System.out.println("Loopback transfer, rejected paths, retries and shutdown passed.");
    }
}
