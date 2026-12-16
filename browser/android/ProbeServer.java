package org.oculusgorevival.webxr;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.Closeable;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;
import java.util.UUID;

// A single page load. Only GET for these four assets, on an ephemeral loopback
// origin. Never pass a request path through to a file API or follow redirects.
final class ProbeServer implements Closeable {
    private static final String[] FILES = {"index.html", "app.js", "controls.js", "renderer.js"};
    private final String prefix = "/" + UUID.randomUUID() + "/";
    private final ServerSocket listener;
    private final String host;

    interface Assets { InputStream open(String name) throws IOException; }

    ProbeServer() throws IOException {
        listener = new ServerSocket(0, 4, InetAddress.getByName("127.0.0.1"));
        host = "127.0.0.1:" + listener.getLocalPort();
    }

    String url() { return "http://" + host + prefix + "index.html"; }
    @Override public void close() throws IOException { listener.close(); }

    boolean serve(Assets assets, int timeoutMs) throws IOException {
        long deadline = System.nanoTime() + timeoutMs * 1000000L;
        Set<String> remaining = new HashSet<>(Arrays.asList(FILES));
        while (!remaining.isEmpty()) {
            int wait = (int) ((deadline - System.nanoTime()) / 1000000L);
            if (wait <= 0) return false;
            listener.setSoTimeout(wait);
            try (Socket client = listener.accept()) {
                // Browsers sometimes open speculative connections with no request.
                client.setSoTimeout(Math.min(wait, 1000));
                try {
                    String name = request(client.getInputStream(), deadline);
                    respond(client.getOutputStream(), assets, name);
                    if (name != null) remaining.remove(name);
                } catch (IOException interrupted) {
                    // A dropped connection may be retried until the deadline.
                }
            } catch (SocketTimeoutException timeout) {
                return false;
            }
        }
        return true;
    }

    private String request(InputStream raw, long deadline) throws IOException {
        InputStream in = new BufferedInputStream(raw);
        StringBuilder headers = new StringBuilder();
        while (headers.length() < 8192 && System.nanoTime() < deadline) {
            int c = in.read();
            if (c < 0) return null;
            headers.append((char) c);
            int n = headers.length();
            if (c != '\n' || n < 4 || !headers.substring(n - 4).equals("\r\n\r\n")) continue;
            String[] lines = headers.toString().split("\r\n");
            boolean local = false;
            for (String line : lines) {
                if (line.regionMatches(true, 0, "Host:", 0, 5)) {
                    if (local || !line.substring(5).trim().equals(host)) return null;
                    local = true;
                }
            }
            if (local) for (String name : FILES) {
                if (lines[0].equals("GET " + prefix + name + " HTTP/1.1")) return name;
            }
            return null;
        }
        return null;
    }

    private void respond(OutputStream out, Assets assets, String name) throws IOException {
        if (name == null) {
            out.write("HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"
                    .getBytes(StandardCharsets.US_ASCII));
            return;
        }
        ByteArrayOutputStream body = new ByteArrayOutputStream();
        try (InputStream asset = assets.open(name)) {
            byte[] block = new byte[4096];
            int n;
            while ((n = asset.read(block)) != -1) body.write(block, 0, n);
        }
        String type = name.endsWith(".js") ? "text/javascript" : "text/html";
        String headers = "HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store\r\n"
                + "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\n"
                + "Content-Type: " + type + "; charset=utf-8\r\nContent-Length: " + body.size()
                + "\r\n\r\n";
        out.write(headers.getBytes(StandardCharsets.US_ASCII));
        body.writeTo(out);
    }
}
