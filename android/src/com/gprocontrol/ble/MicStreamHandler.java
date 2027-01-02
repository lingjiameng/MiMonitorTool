package com.gprocontrol.ble;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.Inet4Address;
import java.net.Inet6Address;
import java.net.InetAddress;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Independent LAN microphone PCM streaming handler multiplexed onto TCP port 27892.
 *
 * <p>Protocol (after LanControlServer inspects the first line):
 * <ol>
 *   <li>Client connects to TCP 27892 and sends:
 *       {@code MIC_STREAM <token> [<clientId>] [<hostName>] [FORCE]\n}</li>
 *   <li>On rejection, server replies with a single ASCII error line ({@code GPMIC_DISABLED\n},
 *       {@code GPMIC_RATE_LIMITED\n}, {@code GPMIC_UNAUTHORIZED\n}, {@code GPMIC_BUSY <name>\n},
 *       or {@code GPMIC_UNAVAILABLE\n}) and closes the socket without disturbing any active client.</li>
 *   <li>On success, server writes a 10-byte header:
 *       {@code "GPMC"} (4B) + sampleRate (4B big-endian int) + channels (1B) + bits (1B),
 *       followed by 4-byte framed messages {@code [type:1B][length:3B BE][payload]}:
 *       <ul>
 *         <li>Server -> Client: {@code 0x01}=PCM chunk, {@code 0x00}=heartbeat, {@code 0x02}=preempted</li>
 *         <li>Client -> Server: {@code 0x10}=pause (mute, releases AudioRecord), {@code 0x11}=resume,
 *             {@code 0x00}=heartbeat</li>
 *       </ul>
 *   </li>
 * </ol>
 *
 * <p>Pure-JDK design (no android.* imports) so it stays completely decoupled from hardware
 * control and can be unit-tested end-to-end with a mock {@link AudioCaptureFactory}.
 */
final class MicStreamHandler {
    static final String COMMAND = "MIC_STREAM";
    static final int DEFAULT_RATE = 48000;
    static final int DEFAULT_CHANNELS = 1;
    static final int DEFAULT_BITS = 16;

    static final byte FRAME_HEARTBEAT = 0x00;
    static final byte FRAME_PCM = 0x01;
    static final byte FRAME_PREEMPTED = 0x02;
    static final byte CMD_PAUSE = 0x10;
    static final byte CMD_RESUME = 0x11;

    /** 16 chunks of 20 ms 48 kHz mono 16-bit PCM (~30 KB) to prevent multi-second kernel buffer stalls. */
    private static final int SEND_BUFFER_BYTES = DEFAULT_RATE / 50 * 2 * 16;
    private static final long WRITE_TIMEOUT_NS = 5_000_000_000L;
    private static final long WATCHDOG_POLL_MS = 1_000L;
    private static final long HEARTBEAT_INTERVAL_MS = 2_000L;
    private static final int MAX_CTRL_PAYLOAD = 256;

    interface TokenProvider {
        String token();
    }

    interface EnabledProvider {
        boolean isEnabled();
    }

    interface AuthRateLimiter {
        boolean isBlocked(String remoteIp);
        void recordResult(String remoteIp, boolean success);
    }

    interface StatusListener {
        void onStatusChanged(String status);
    }

    interface AudioCapture extends AutoCloseable {
        int sampleRate();
        int channels();
        int bitsPerSample();
        int read(byte[] buffer, int offset, int length);
        void stopCapture();
        @Override
        void close();
    }

    interface AudioCaptureFactory {
        AudioCapture open() throws IOException;
    }

    private static final class HandshakeRequest {
        final String token;
        final String clientId;
        final String hostName;
        final boolean force;

        HandshakeRequest(String token, String clientId, String hostName, boolean force) {
            this.token = token;
            this.clientId = clientId;
            this.hostName = hostName;
            this.force = force;
        }
    }

    private final TokenProvider tokenProvider;
    private final EnabledProvider enabledProvider;
    private final AuthRateLimiter rateLimiter;
    private final AudioCaptureFactory captureFactory;
    private final StatusListener statusListener;
    private final int port;

    private final Object stateLock = new Object();
    private final Object audioLock = new Object();

    private Socket activeSocket;
    private OutputStream activeOut;
    private Object activeWriteLock;
    private AudioCapture activeCapture;
    private String activeClientId;
    private String activeHostName;
    private long activeGeneration;

    MicStreamHandler(
            TokenProvider tokenProvider,
            EnabledProvider enabledProvider,
            AuthRateLimiter rateLimiter,
            AudioCaptureFactory captureFactory,
            StatusListener statusListener,
            int port) {
        this.tokenProvider = tokenProvider;
        this.enabledProvider = enabledProvider;
        this.rateLimiter = rateLimiter;
        this.captureFactory = captureFactory;
        this.statusListener = statusListener;
        this.port = port;
    }

    /** Strict first-line check for {@code MIC_STREAM} or {@code MIC_STREAM <args>}. */
    static boolean isMicStreamLine(byte[] firstLine) {
        if (firstLine == null || firstLine.length < COMMAND.length()) return false;
        for (int i = 0; i < COMMAND.length(); i++) {
            if (firstLine[i] != (byte) COMMAND.charAt(i)) return false;
        }
        return firstLine.length == COMMAND.length() || firstLine[COMMAND.length()] == ' ';
    }

    /** Reject non-private/non-loopback remote addresses to keep mic streaming strictly LAN-only. */
    static boolean isPrivateOrLoopback(InetAddress addr) {
        if (addr == null) return false;
        if (addr.isLoopbackAddress() || addr.isLinkLocalAddress() || addr.isSiteLocalAddress()) {
            return true;
        }
        if (addr instanceof Inet4Address) {
            byte[] b = addr.getAddress();
            int b0 = b[0] & 0xFF;
            int b1 = b[1] & 0xFF;
            if (b0 == 10 || b0 == 127) return true;
            if (b0 == 192 && b1 == 168) return true;
            if (b0 == 172 && b1 >= 16 && b1 <= 31) return true;
            return b0 == 169 && b1 == 254;
        }
        if (addr instanceof Inet6Address) {
            byte[] b = addr.getAddress();
            int b0 = b[0] & 0xFF;
            return (b0 & 0xFE) == 0xFC; // fc00::/7 ULA
        }
        return false;
    }

    void handle(Socket socket, byte[] firstLine, OutputStream out) {
        InetAddress remoteAddr = socket.getInetAddress();
        if (!isPrivateOrLoopback(remoteAddr)) {
            return;
        }
        String remoteIp = remoteAddr != null ? remoteAddr.getHostAddress() : "unknown";

        if (!enabledProvider.isEnabled()) {
            writeLineQuietly(out, "GPMIC_DISABLED\n");
            return;
        }
        if (rateLimiter != null && rateLimiter.isBlocked(remoteIp)) {
            writeLineQuietly(out, "GPMIC_RATE_LIMITED\n");
            return;
        }

        HandshakeRequest req = parseHandshake(firstLine, remoteIp);
        if (!verifyToken(req.token)) {
            if (rateLimiter != null) rateLimiter.recordResult(remoteIp, false);
            writeLineQuietly(out, "GPMIC_UNAUTHORIZED\n");
            return;
        }
        if (rateLimiter != null) rateLimiter.recordResult(remoteIp, true);

        final Object myWriteLock = new Object();
        final long myGen;
        Socket evictedSocket = null;
        OutputStream evictedOut = null;
        Object evictedWriteLock = null;
        AudioCapture evictedCapture = null;
        boolean sendPreempted = false;

        synchronized (stateLock) {
            if (!enabledProvider.isEnabled() || socket.isClosed()) {
                writeLineQuietly(out, "GPMIC_DISABLED\n");
                return;
            }
            if (activeSocket != null && !activeSocket.isClosed()) {
                boolean sameClient = req.clientId.equals(activeClientId);
                if (!sameClient && !req.force) {
                    String owner = (activeHostName != null && !activeHostName.isEmpty())
                            ? activeHostName : "其他设备";
                    writeLineQuietly(out, "GPMIC_BUSY " + owner + "\n");
                    return;
                }
                evictedSocket = activeSocket;
                evictedOut = activeOut;
                evictedWriteLock = activeWriteLock;
                evictedCapture = activeCapture;
                sendPreempted = !sameClient && req.force;
            }
            activeSocket = socket;
            activeOut = out;
            activeWriteLock = myWriteLock;
            activeCapture = null;
            activeClientId = req.clientId;
            activeHostName = req.hostName;
            myGen = ++activeGeneration;
        }

        if (evictedSocket != null) {
            if (sendPreempted && evictedOut != null && evictedWriteLock != null) {
                try {
                    writeFrame(evictedOut, evictedWriteLock, FRAME_PREEMPTED, null, 0, 0);
                } catch (IOException ignored) {}
            }
            stopQuietly(evictedCapture);
            closeQuietly(evictedSocket);
        }

        try {
            streamSession(socket, out, myWriteLock, req.hostName, myGen);
        } finally {
            boolean wasCurrent;
            synchronized (stateLock) {
                wasCurrent = (activeSocket == socket && activeGeneration == myGen);
                if (wasCurrent) {
                    activeSocket = null;
                    activeOut = null;
                    activeWriteLock = null;
                    activeCapture = null;
                    activeClientId = null;
                    activeHostName = null;
                }
            }
            if (wasCurrent) {
                notifyIdleStatus();
            }
            closeQuietly(socket);
        }
    }

    void disconnectActive() {
        Socket toClose;
        AudioCapture toStop;
        synchronized (stateLock) {
            activeGeneration++;
            toClose = activeSocket;
            toStop = activeCapture;
            activeSocket = null;
            activeOut = null;
            activeWriteLock = null;
            activeCapture = null;
            activeClientId = null;
            activeHostName = null;
        }
        stopQuietly(toStop);
        closeQuietly(toClose);
        notifyIdleStatus();
    }

    boolean isStreaming() {
        synchronized (stateLock) {
            return activeSocket != null && !activeSocket.isClosed();
        }
    }

    private void streamSession(
            Socket socket, OutputStream out, Object writeLock, String hostLabel, long myGen) {
        try {
            socket.setTcpNoDelay(true);
            socket.setSendBufferSize(SEND_BUFFER_BYTES);
            socket.setSoTimeout(0);
        } catch (IOException ignored) {}

        // Open initial capture first so missing permissions or hardware failures report GPMIC_UNAVAILABLE.
        AudioCapture initialCapture;
        synchronized (audioLock) {
            if (!isCurrent(socket, myGen)) return;
            try {
                initialCapture = captureFactory.open();
            } catch (IOException | RuntimeException openErr) {
                writeLineQuietly(out, "GPMIC_UNAVAILABLE\n");
                return;
            }
            if (initialCapture == null) {
                writeLineQuietly(out, "GPMIC_UNAVAILABLE\n");
                return;
            }
        }

        int rate = initialCapture.sampleRate();
        int channels = initialCapture.channels();
        int bits = initialCapture.bitsPerSample();
        if (rate < 8000 || rate > 384000 || channels < 1 || channels > 8
                || (bits != 16 && bits != 24 && bits != 32)) {
            closeCaptureQuietly(initialCapture);
            writeLineQuietly(out, "GPMIC_UNAVAILABLE\n");
            return;
        }

        try {
            synchronized (writeLock) {
                byte[] header = new byte[10];
                header[0] = 'G';
                header[1] = 'P';
                header[2] = 'M';
                header[3] = 'C';
                header[4] = (byte) ((rate >>> 24) & 0xFF);
                header[5] = (byte) ((rate >>> 16) & 0xFF);
                header[6] = (byte) ((rate >>> 8) & 0xFF);
                header[7] = (byte) (rate & 0xFF);
                header[8] = (byte) (channels & 0xFF);
                header[9] = (byte) (bits & 0xFF);
                out.write(header);
                out.flush();
            }
        } catch (IOException e) {
            closeCaptureQuietly(initialCapture);
            return;
        }

        final AtomicBoolean sessionDone = new AtomicBoolean(false);
        final AtomicBoolean paused = new AtomicBoolean(false);
        final Object pauseLock = new Object();
        final AtomicLong lastWriteNs = new AtomicLong(System.nanoTime());

        // Control frame reader thread: handles PAUSE / RESUME / HEARTBEAT from client.
        Thread ctrlReader = new Thread(() -> {
            try {
                InputStream in = socket.getInputStream();
                byte[] hdr = new byte[4];
                while (!sessionDone.get() && isCurrent(socket, myGen)) {
                    if (!readExact(in, hdr, 4)) break;
                    byte type = hdr[0];
                    int len = ((hdr[1] & 0xFF) << 16) | ((hdr[2] & 0xFF) << 8) | (hdr[3] & 0xFF);
                    if (len < 0 || len > MAX_CTRL_PAYLOAD) break;
                    if (len > 0 && !skipExact(in, len)) break;

                    if (type == CMD_PAUSE) {
                        if (paused.compareAndSet(false, true)) {
                            AudioCapture toStop;
                            synchronized (stateLock) {
                                toStop = (activeSocket == socket && activeGeneration == myGen)
                                        ? activeCapture : null;
                            }
                            stopQuietly(toStop);
                        }
                    } else if (type == CMD_RESUME) {
                        if (paused.compareAndSet(true, false)) {
                            synchronized (pauseLock) {
                                pauseLock.notifyAll();
                            }
                        }
                    }
                }
            } catch (IOException ignored) {
                // Peer disconnected or socket closed.
            } finally {
                sessionDone.set(true);
                synchronized (pauseLock) {
                    pauseLock.notifyAll();
                }
                AudioCapture toStop;
                synchronized (stateLock) {
                    toStop = (activeSocket == socket && activeGeneration == myGen)
                            ? activeCapture : null;
                }
                stopQuietly(toStop);
                closeQuietly(socket);
            }
        }, "GProMic-Ctrl");
        ctrlReader.setDaemon(true);
        ctrlReader.start();

        // Watchdog thread: breaks stalled TCP writes within 5 seconds.
        Thread watchdog = new Thread(() -> {
            while (!sessionDone.get()) {
                try {
                    Thread.sleep(WATCHDOG_POLL_MS);
                } catch (InterruptedException ignored) {
                    break;
                }
                if (sessionDone.get()) break;
                if (!isCurrent(socket, myGen)
                        || (System.nanoTime() - lastWriteNs.get()) > WRITE_TIMEOUT_NS) {
                    AudioCapture toStop;
                    synchronized (stateLock) {
                        toStop = (activeSocket == socket && activeGeneration == myGen)
                                ? activeCapture : null;
                    }
                    stopQuietly(toStop);
                    closeQuietly(socket);
                    break;
                }
            }
        }, "GProMic-Watchdog");
        watchdog.setDaemon(true);
        watchdog.start();

        int chunkBytes = Math.max(320, rate / 50 * channels * (bits / 8));
        byte[] pcm = new byte[chunkBytes];
        AudioCapture pendingCapture = initialCapture;

        try {
            while (!sessionDone.get() && isCurrent(socket, myGen)) {
                if (paused.get()) {
                    if (pendingCapture != null) {
                        closeCaptureQuietly(pendingCapture);
                        pendingCapture = null;
                    }
                    notifyStatus("已静音 (" + hostLabel + ")");
                    writeFrame(out, writeLock, FRAME_HEARTBEAT, null, 0, 0);
                    lastWriteNs.set(System.nanoTime());
                    synchronized (pauseLock) {
                        if (!sessionDone.get() && paused.get() && isCurrent(socket, myGen)) {
                            try {
                                pauseLock.wait(HEARTBEAT_INTERVAL_MS);
                            } catch (InterruptedException ignored) {
                                break;
                            }
                        }
                    }
                    continue;
                }

                // Active streaming phase: hold audioLock while AudioRecord is open.
                synchronized (audioLock) {
                    AudioCapture capture = pendingCapture;
                    pendingCapture = null;
                    try {
                        if (capture == null) {
                            if (sessionDone.get() || paused.get() || !isCurrent(socket, myGen)) continue;
                            capture = captureFactory.open();
                            if (capture == null) break;
                        }
                        synchronized (stateLock) {
                            if (!isCurrent(socket, myGen) || paused.get() || sessionDone.get()) {
                                continue;
                            }
                            activeCapture = capture;
                        }
                        notifyStatus("推流中 (" + hostLabel + ")");
                        while (!sessionDone.get() && !paused.get() && isCurrent(socket, myGen)) {
                            int n = capture.read(pcm, 0, pcm.length);
                            if (n <= 0) {
                                if (!paused.get()) sessionDone.set(true);
                                break;
                            }
                            if (sessionDone.get() || paused.get() || !isCurrent(socket, myGen)) {
                                break;
                            }
                            writeFrame(out, writeLock, FRAME_PCM, pcm, 0, n);
                            lastWriteNs.set(System.nanoTime());
                        }
                    } finally {
                        if (capture != null) {
                            synchronized (stateLock) {
                                if (activeCapture == capture) activeCapture = null;
                            }
                            closeCaptureQuietly(capture);
                        }
                    }
                }
            }
        } catch (IOException | RuntimeException ignored) {
            // Socket closed, write failed, or capture stopped.
        } finally {
            sessionDone.set(true);
            if (pendingCapture != null) {
                closeCaptureQuietly(pendingCapture);
            }
            synchronized (pauseLock) {
                pauseLock.notifyAll();
            }
            watchdog.interrupt();
            ctrlReader.interrupt();
        }
    }

    private boolean isCurrent(Socket socket, long myGen) {
        synchronized (stateLock) {
            return activeSocket == socket
                    && activeGeneration == myGen
                    && !socket.isClosed()
                    && enabledProvider.isEnabled();
        }
    }

    private static HandshakeRequest parseHandshake(byte[] firstLine, String remoteIp) {
        String s = new String(firstLine, StandardCharsets.UTF_8).trim();
        String rest = s.length() > COMMAND.length() ? s.substring(COMMAND.length()).trim() : "";
        if (rest.isEmpty()) {
            return new HandshakeRequest("", remoteIp, remoteIp, false);
        }
        String[] parts = rest.split("\\s+");
        String token = parts[0];
        boolean force = false;
        int end = parts.length;
        if (end >= 2 && "FORCE".equalsIgnoreCase(parts[end - 1])) {
            force = true;
            end--;
        }
        String clientId = (end >= 2 && !parts[1].isEmpty()) ? sanitizeField(parts[1], 64) : remoteIp;
        String hostName = (end >= 3 && !parts[2].isEmpty()) ? sanitizeField(parts[2], 64) : remoteIp;
        return new HandshakeRequest(token, clientId, hostName, force);
    }

    private static String sanitizeField(String raw, int maxLen) {
        String clean = raw.replaceAll("[\\r\\n\\t]", "").trim();
        return clean.length() > maxLen ? clean.substring(0, maxLen) : clean;
    }

    private boolean verifyToken(String supplied) {
        if (supplied == null || supplied.isEmpty()) return false;
        String expected = tokenProvider != null ? tokenProvider.token() : null;
        if (expected == null || expected.isEmpty()) return false;
        return MessageDigest.isEqual(
                supplied.getBytes(StandardCharsets.UTF_8),
                expected.getBytes(StandardCharsets.UTF_8));
    }

    private void notifyStatus(String status) {
        if (statusListener != null) {
            statusListener.onStatusChanged(status);
        }
    }

    private void notifyIdleStatus() {
        notifyStatus(enabledProvider.isEnabled() ? ("监听中 :" + port) : "已关闭");
    }

    private static void writeFrame(
            OutputStream out, Object writeLock, byte type, byte[] payload, int offset, int len)
            throws IOException {
        synchronized (writeLock) {
            byte[] hdr = new byte[4];
            hdr[0] = type;
            hdr[1] = (byte) ((len >>> 16) & 0xFF);
            hdr[2] = (byte) ((len >>> 8) & 0xFF);
            hdr[3] = (byte) (len & 0xFF);
            out.write(hdr);
            if (payload != null && len > 0) {
                out.write(payload, offset, len);
            }
            out.flush();
        }
    }

    private static boolean readExact(InputStream in, byte[] dst, int len) throws IOException {
        int got = 0;
        while (got < len) {
            int n = in.read(dst, got, len - got);
            if (n < 0) return false;
            got += n;
        }
        return true;
    }

    private static boolean skipExact(InputStream in, int len) throws IOException {
        byte[] discard = new byte[Math.min(len, 256)];
        int rem = len;
        while (rem > 0) {
            int n = in.read(discard, 0, Math.min(rem, discard.length));
            if (n < 0) return false;
            rem -= n;
        }
        return true;
    }

    private static void writeLineQuietly(OutputStream out, String text) {
        try {
            out.write(text.getBytes(StandardCharsets.UTF_8));
            out.flush();
        } catch (IOException ignored) {}
    }

    private static void stopQuietly(AudioCapture capture) {
        if (capture == null) return;
        try {
            capture.stopCapture();
        } catch (RuntimeException ignored) {}
    }

    private static void closeCaptureQuietly(AudioCapture capture) {
        if (capture == null) return;
        stopQuietly(capture);
        try {
            capture.close();
        } catch (RuntimeException ignored) {}
    }

    private static void closeQuietly(Socket socket) {
        if (socket == null) return;
        try {
            socket.close();
        } catch (IOException ignored) {}
    }
}
