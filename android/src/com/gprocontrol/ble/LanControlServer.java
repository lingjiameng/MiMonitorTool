package com.gprocontrol.ble;

import android.os.Handler;
import android.os.SystemClock;
import android.util.Log;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.nio.charset.StandardCharsets;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicReference;

/**
 * Local-area-network server on TCP port 27892 + UDP discovery port 27893.
 * Multiplexes the desktop raw line protocol and the mobile WebUI HTTP/1.1 protocol
 * onto the single existing TCP port 27892 via strict first-line inspection.
 */
final class LanControlServer {
    private static final String TAG = "GProControlLAN";
    static final int TCP_PORT = 27892;
    static final int UDP_DISCOVERY_PORT = 27893;
    private static final String DISCOVERY_REQUEST = "GPRO_DISCOVER_V1";
    private static final int MAX_LINE_BYTES = 2048;
    private static final int MAX_DESKTOP_CLIENTS = 8;
    private static final int MAX_HTTP_CLIENTS = 16;
    private static final int MAX_MIC_CLIENTS = 2;
    private static final int MAX_TOTAL_SOCKETS = MAX_DESKTOP_CLIENTS + MAX_HTTP_CLIENTS + MAX_MIC_CLIENTS + 4;
    private static final int FIRST_LINE_TIMEOUT_MS = 5_000;
    private static final int CLIENT_SO_TIMEOUT_MS = 60_000;
    private static final int AUTH_MAX_FAILURES = 5;
    private static final long AUTH_COOLDOWN_MS = 15_000;

    interface CommandExecutor {
        byte[] execute(boolean[] authorizedRef, byte[] line);
    }

    private static final class AuthRateState {
        int failures;
        long blockedUntilMs;
    }

    private final Handler worker;
    private final CommandExecutor executor;
    private final String modelName;
    private final String versionName;
    private final Set<Socket> activeClients = ConcurrentHashMap.newKeySet();
    private final AtomicInteger activeHttpClients = new AtomicInteger(0);
    private final AtomicInteger activeTotalSockets = new AtomicInteger(0);
    private final ConcurrentHashMap<String, AuthRateState> authFailures = new ConcurrentHashMap<>();

    private volatile boolean running;
    private volatile boolean lanDesktopEnabled;
    private volatile boolean webUiEnabled;
    private volatile boolean micStreamEnabled;
    private volatile WebHttpHandler httpHandler;
    private volatile MicStreamHandler micHandler;
    private volatile ServerSocket serverSocket;
    private volatile DatagramSocket udpSocket;
    private volatile Thread acceptThread;
    private volatile Thread udpThread;

    volatile String status = "未运行";

    LanControlServer(Handler worker, CommandExecutor executor, String modelName, String versionName) {
        this.worker = worker;
        this.executor = executor;
        this.modelName = (modelName != null && !modelName.isEmpty()) ? modelName : "小米显示器";
        this.versionName = versionName != null ? versionName : "1.0";
    }

    void setHttpHandler(WebHttpHandler handler) {
        this.httpHandler = handler;
    }

    void setMicHandler(MicStreamHandler handler) {
        this.micHandler = handler;
    }

    synchronized void updateModes(boolean lanEnabled, boolean webEnabled, boolean micEnabled) {
        this.lanDesktopEnabled = lanEnabled;
        this.webUiEnabled = webEnabled;
        this.micStreamEnabled = micEnabled;
        if (!lanEnabled) {
            stopUdp();
            disconnectAll();
        } else if (running && (udpThread == null || !udpThread.isAlive())) {
            startUdp();
        }
        if (!micEnabled) {
            disconnectMic();
        }
        refreshStatus();
    }

    void disconnectMic() {
        MicStreamHandler mh = micHandler;
        if (mh != null) {
            mh.disconnectActive();
        }
    }

    private void refreshStatus() {
        ServerSocket ss = serverSocket;
        boolean listening = running && ss != null && !ss.isClosed();
        MicStreamHandler mh = micHandler;
        if (!running) {
            status = "已关闭";
            BleControlService.lanStatus = "已关闭";
            BleControlService.webUiStatus = "已关闭";
            BleControlService.micStatus = "已关闭";
            return;
        }
        if (listening) {
            status = lanDesktopEnabled ? ("监听中 :" + TCP_PORT) : "已关闭";
            BleControlService.lanStatus = status;
            BleControlService.webUiStatus = webUiEnabled ? ("监听中 :" + TCP_PORT) : "已关闭";
            if (!micStreamEnabled) {
                BleControlService.micStatus = "已关闭";
            } else if (mh == null || !mh.isStreaming()) {
                BleControlService.micStatus = "监听中 :" + TCP_PORT;
            }
        } else {
            BleControlService.lanStatus = lanDesktopEnabled ? status : "已关闭";
            BleControlService.webUiStatus = webUiEnabled ? status : "已关闭";
            BleControlService.micStatus = micStreamEnabled ? status : "已关闭";
        }
    }

    synchronized void start() {
        if (running) return;
        running = true;
        status = "正在启动";
        refreshStatus();

        acceptThread = new Thread(this::runTcpAcceptLoop, "GProLAN-Accept");
        acceptThread.setDaemon(true);
        acceptThread.start();

        if (lanDesktopEnabled) {
            startUdp();
        }
    }

    private synchronized void startUdp() {
        if (!running || !lanDesktopEnabled) return;
        Thread ut = udpThread;
        if (ut != null && ut.isAlive()) return;
        udpThread = new Thread(this::runUdpDiscoveryLoop, "GProLAN-Discovery");
        udpThread.setDaemon(true);
        udpThread.start();
    }

    private synchronized void stopUdp() {
        closeQuietly(udpSocket);
        udpSocket = null;
        udpThread = null;
    }

    synchronized void stop() {
        if (!running) {
            refreshStatus();
            return;
        }
        running = false;
        closeQuietly(serverSocket);
        serverSocket = null;
        stopUdp();
        disconnectAll();
        disconnectMic();
        refreshStatus();
    }

    void disconnectAll() {
        for (Socket s : activeClients) {
            closeQuietly(s);
        }
        activeClients.clear();
    }

    boolean isHealthy() {
        Thread at = acceptThread;
        if (!running || at == null || !at.isAlive()) return false;
        if (lanDesktopEnabled) {
            Thread ut = udpThread;
            if (ut == null || !ut.isAlive()) return false;
        }
        return true;
    }

    boolean isAuthBlocked(String remoteIp) {
        AuthRateState rate = authFailures.get(remoteIp);
        if (rate == null) return false;
        long now = SystemClock.elapsedRealtime();
        synchronized (rate) {
            return rate.blockedUntilMs > now;
        }
    }

    void recordAuthResult(String remoteIp, boolean success) {
        AuthRateState rate = authFailures.computeIfAbsent(remoteIp, k -> new AuthRateState());
        synchronized (rate) {
            if (success) {
                rate.failures = 0;
                rate.blockedUntilMs = 0;
            } else {
                rate.failures++;
                if (rate.failures >= AUTH_MAX_FAILURES) {
                    rate.blockedUntilMs = SystemClock.elapsedRealtime() + AUTH_COOLDOWN_MS;
                    rate.failures = 0;
                }
            }
        }
    }

    byte[] dispatchAuthenticated(byte[] line) {
        AtomicReference<byte[]> result = new AtomicReference<>();
        CountDownLatch latch = new CountDownLatch(1);
        boolean posted = worker.post(() -> {
            try {
                result.set(executor.execute(new boolean[]{true}, line));
            } catch (RuntimeException e) {
                Log.w(TAG, "WebUI command execution error", e);
                result.set("{\"ok\":false,\"cmd\":\"INTERNAL\",\"err\":\"unavailable\"}\n"
                        .getBytes(StandardCharsets.UTF_8));
            } finally {
                latch.countDown();
            }
        });
        if (!posted) return null;
        try {
            if (!latch.await(12, TimeUnit.SECONDS)) {
                return null;
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            return null;
        }
        return result.get();
    }

    private void runTcpAcceptLoop() {
        ServerSocket ss = null;
        try {
            ss = new ServerSocket();
            ss.setReuseAddress(true);
            ss.bind(new InetSocketAddress(TCP_PORT));
            serverSocket = ss;
            refreshStatus();
            Log.i(TAG, "Multiplexed TCP/HTTP server listening on port " + TCP_PORT);

            while (running) {
                Socket client = ss.accept();
                if (!running) {
                    closeQuietly(client);
                    break;
                }
                if (activeTotalSockets.incrementAndGet() > MAX_TOTAL_SOCKETS) {
                    activeTotalSockets.decrementAndGet();
                    Log.w(TAG, "Socket limit reached, rejecting " + client.getRemoteSocketAddress());
                    closeQuietly(client);
                    continue;
                }
                Thread t = new Thread(() -> handleClient(client), "GProLAN-Client");
                t.setDaemon(true);
                t.start();
            }
        } catch (IOException e) {
            if (running) {
                status = "启动失败: " + e.getMessage();
                refreshStatus();
                Log.w(TAG, "TCP accept loop ended", e);
            }
        } finally {
            closeQuietly(ss);
            if (serverSocket == ss) serverSocket = null;
            if (!running) refreshStatus();
        }
    }

    private void handleClient(Socket socket) {
        boolean registeredDesktop = false;
        try {
            socket.setTcpNoDelay(true);
            socket.setKeepAlive(true);
            socket.setSoTimeout(FIRST_LINE_TIMEOUT_MS);
            BufferedInputStream in = new BufferedInputStream(socket.getInputStream());
            OutputStream out = socket.getOutputStream();

            byte[] firstLine = readFirstLine(in);
            if (firstLine == null) {
                return;
            }

            // Route HTTP/1.x requests to WebHttpHandler — NEVER fall through to raw TCP protocol.
            if (WebHttpHandler.isHttpRequestLine(firstLine)) {
                WebHttpHandler handler = httpHandler;
                if (handler == null || activeHttpClients.incrementAndGet() > MAX_HTTP_CLIENTS) {
                    if (handler != null) activeHttpClients.decrementAndGet();
                    writeHttpBusy(out);
                    return;
                }
                try {
                    handler.handle(socket, firstLine, in, out);
                } finally {
                    activeHttpClients.decrementAndGet();
                }
                return;
            }

            // Route MIC_STREAM connections to independent MicStreamHandler — NEVER enter desktop control.
            if (MicStreamHandler.isMicStreamLine(firstLine)) {
                MicStreamHandler mh = micHandler;
                if (mh == null) {
                    out.write("GPMIC_DISABLED\n".getBytes(StandardCharsets.UTF_8));
                    out.flush();
                    return;
                }
                mh.handle(socket, firstLine, out);
                return;
            }

            // Desktop raw line protocol path
            if (!lanDesktopEnabled || activeClients.size() >= MAX_DESKTOP_CLIENTS) {
                return;
            }
            activeClients.add(socket);
            registeredDesktop = true;
            socket.setSoTimeout(CLIENT_SO_TIMEOUT_MS);

            String remoteIp = socket.getInetAddress() != null ? socket.getInetAddress().getHostAddress() : "unknown";
            boolean[] authorized = new boolean[]{false};

            if (!processDesktopLine(remoteIp, authorized, firstLine, out)) {
                return;
            }

            ByteArrayOutputStream lineBuf = new ByteArrayOutputStream(256);
            int idleTimeouts = 0;
            while (running && lanDesktopEnabled && !socket.isClosed()) {
                int b;
                try {
                    b = in.read();
                } catch (SocketTimeoutException timeout) {
                    if (++idleTimeouts >= 3) {
                        Log.i(TAG, "Closing idle LAN client " + remoteIp);
                        break;
                    }
                    continue;
                }
                if (b < 0) break;
                idleTimeouts = 0;
                if (b == '\r') continue;
                if (b == '\n') {
                    if (lineBuf.size() == 0) continue;
                    byte[] line = lineBuf.toByteArray();
                    lineBuf.reset();
                    if (!processDesktopLine(remoteIp, authorized, line, out)) {
                        break;
                    }
                    continue;
                }
                if (b < 32 || b == 127 || lineBuf.size() >= MAX_LINE_BYTES) {
                    lineBuf.reset();
                    byte[] err = "{\"ok\":false,\"cmd\":\"RAW\",\"err\":\"invalid_argument\"}\n"
                            .getBytes(StandardCharsets.UTF_8);
                    out.write(err);
                    out.flush();
                    break;
                }
                lineBuf.write(b);
            }
        } catch (IOException ignored) {
        } finally {
            if (registeredDesktop) activeClients.remove(socket);
            activeTotalSockets.decrementAndGet();
            closeQuietly(socket);
        }
    }

    private byte[] readFirstLine(BufferedInputStream in) throws IOException {
        ByteArrayOutputStream buf = new ByteArrayOutputStream(128);
        int skippedEmpty = 0;
        while (running) {
            int b = in.read();
            if (b < 0) return null;
            if (b == '\r') continue;
            if (b == '\n') {
                if (buf.size() == 0) {
                    if (++skippedEmpty > 4) return null;
                    continue;
                }
                return buf.toByteArray();
            }
            if (b < 32 || b == 127 || buf.size() >= MAX_LINE_BYTES) {
                return null;
            }
            buf.write(b);
        }
        return null;
    }

    private boolean processDesktopLine(String remoteIp, boolean[] authorized, byte[] line, OutputStream out)
            throws IOException {
        boolean[] timedOut = new boolean[]{false};
        byte[] replyBytes = dispatchLine(remoteIp, authorized, line, timedOut);
        if (replyBytes != null) {
            out.write(replyBytes);
            out.flush();
        }
        return !timedOut[0];
    }

    private static void writeHttpBusy(OutputStream out) {
        try {
            byte[] body = "{\"ok\":false,\"err\":\"server_busy\"}".getBytes(StandardCharsets.UTF_8);
            String hdr = "HTTP/1.1 503 Service Unavailable\r\n"
                    + "Content-Type: application/json; charset=utf-8\r\n"
                    + "Content-Length: " + body.length + "\r\n"
                    + "Connection: close\r\n\r\n";
            out.write(hdr.getBytes(StandardCharsets.ISO_8859_1));
            out.write(body);
            out.flush();
        } catch (IOException ignored) {}
    }

    private byte[] dispatchLine(String remoteIp, boolean[] authorized, byte[] line, boolean[] timedOut) {
        boolean isAuth = line.length >= 4
                && line[0] == 'A' && line[1] == 'U' && line[2] == 'T' && line[3] == 'H'
                && (line.length == 4 || line[4] == ' ');

        if (isAuth && isAuthBlocked(remoteIp)) {
            return "{\"ok\":false,\"cmd\":\"AUTH\",\"err\":\"rate_limited\"}\n"
                    .getBytes(StandardCharsets.UTF_8);
        }

        AtomicReference<byte[]> result = new AtomicReference<>();
        CountDownLatch latch = new CountDownLatch(1);
        boolean posted = worker.post(() -> {
            try {
                result.set(executor.execute(authorized, line));
            } catch (RuntimeException e) {
                Log.w(TAG, "LAN command execution error", e);
                result.set("{\"ok\":false,\"cmd\":\"INTERNAL\",\"err\":\"unavailable\"}\n"
                        .getBytes(StandardCharsets.UTF_8));
            } finally {
                latch.countDown();
            }
        });
        if (!posted) {
            return "{\"ok\":false,\"cmd\":\"INTERNAL\",\"err\":\"unavailable\"}\n"
                    .getBytes(StandardCharsets.UTF_8);
        }
        try {
            if (!latch.await(12, TimeUnit.SECONDS)) {
                timedOut[0] = true;
                return "{\"ok\":false,\"cmd\":\"TIMEOUT\",\"err\":\"timeout\"}\n"
                        .getBytes(StandardCharsets.UTF_8);
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            return null;
        }

        if (isAuth) {
            recordAuthResult(remoteIp, authorized[0]);
        }
        return result.get();
    }

    private void runUdpDiscoveryLoop() {
        DatagramSocket ds = null;
        try {
            ds = new DatagramSocket(null);
            ds.setReuseAddress(true);
            ds.setBroadcast(true);
            ds.bind(new InetSocketAddress(UDP_DISCOVERY_PORT));
            udpSocket = ds;
            Log.i(TAG, "UDP discovery listening on port " + UDP_DISCOVERY_PORT);

            byte[] buf = new byte[256];
            byte[] responsePayload = ("GPRO_MONITOR_V1|" + TCP_PORT + "|" + modelName + "|" + versionName)
                    .getBytes(StandardCharsets.UTF_8);

            while (running && lanDesktopEnabled && udpSocket == ds) {
                DatagramPacket pkt = new DatagramPacket(buf, buf.length);
                ds.receive(pkt);
                String msg = new String(pkt.getData(), pkt.getOffset(), pkt.getLength(), StandardCharsets.UTF_8).trim();
                if (DISCOVERY_REQUEST.equals(msg)) {
                    DatagramPacket reply = new DatagramPacket(
                            responsePayload, responsePayload.length, pkt.getAddress(), pkt.getPort());
                    try {
                        ds.send(reply);
                    } catch (IOException sendErr) {
                        Log.w(TAG, "UDP discovery reply failed", sendErr);
                    }
                }
            }
        } catch (IOException e) {
            if (running && lanDesktopEnabled && udpSocket == ds) {
                Log.w(TAG, "UDP discovery loop ended", e);
            }
        } finally {
            closeQuietly(ds);
            if (udpSocket == ds) udpSocket = null;
        }
    }

    private static void closeQuietly(ServerSocket s) {
        if (s != null) {
            try { s.close(); } catch (IOException ignored) {}
        }
    }

    private static void closeQuietly(Socket s) {
        if (s != null) {
            try { s.close(); } catch (IOException ignored) {}
        }
    }

    private static void closeQuietly(DatagramSocket s) {
        if (s != null) {
            try { s.close(); } catch (Exception ignored) {}
        }
    }
}
