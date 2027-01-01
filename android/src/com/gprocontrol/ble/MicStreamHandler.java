package com.gprocontrol.ble;

import java.io.IOException;
import java.io.OutputStream;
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
 *   <li>Client connects to TCP 27892 and sends: {@code MIC_STREAM <token>\n}</li>
 *   <li>On rejection, server replies with a single ASCII error line ({@code GPMIC_DISABLED\n},
 *       {@code GPMIC_RATE_LIMITED\n}, {@code GPMIC_UNAUTHORIZED\n}, or {@code GPMIC_UNAVAILABLE\n})
 *       and closes the socket without disturbing any active control/WebUI/mic connection.</li>
 *   <li>On success, server opens the microphone capture and writes a 10-byte header:
 *       {@code "GPMC"} (4B) + sampleRate (4B big-endian int) + channels (1B) + bits (1B),
 *       followed by continuous 20 ms little-endian PCM chunks.</li>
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

    /** 16 chunks of 20 ms 48 kHz mono 16-bit PCM (~30 KB) to prevent multi-second kernel buffer stalls. */
    private static final int SEND_BUFFER_BYTES = DEFAULT_RATE / 50 * 2 * 16;
    private static final long WRITE_TIMEOUT_NS = 5_000_000_000L;
    private static final long WATCHDOG_POLL_MS = 1_000L;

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

    private final TokenProvider tokenProvider;
    private final EnabledProvider enabledProvider;
    private final AuthRateLimiter rateLimiter;
    private final AudioCaptureFactory captureFactory;
    private final StatusListener statusListener;
    private final int port;

    private final Object stateLock = new Object();
    private final Object audioLock = new Object();

    private Socket activeSocket;
    private AudioCapture activeCapture;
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

    /** Strict first-line check for {@code MIC_STREAM} or {@code MIC_STREAM <token>}. */
    static boolean isMicStreamLine(byte[] firstLine) {
        if (firstLine == null || firstLine.length < COMMAND.length()) return false;
        for (int i = 0; i < COMMAND.length(); i++) {
            if (firstLine[i] != (byte) COMMAND.charAt(i)) return false;
        }
        return firstLine.length == COMMAND.length() || firstLine[COMMAND.length()] == ' ';
    }

    void handle(Socket socket, byte[] firstLine, OutputStream out) {
        String remoteIp = socket.getInetAddress() != null
                ? socket.getInetAddress().getHostAddress()
                : "unknown";

        if (!enabledProvider.isEnabled()) {
            writeLineQuietly(out, "GPMIC_DISABLED\n");
            return;
        }
        if (rateLimiter != null && rateLimiter.isBlocked(remoteIp)) {
            writeLineQuietly(out, "GPMIC_RATE_LIMITED\n");
            return;
        }

        String supplied = extractToken(firstLine);
        if (!verifyToken(supplied)) {
            if (rateLimiter != null) rateLimiter.recordResult(remoteIp, false);
            writeLineQuietly(out, "GPMIC_UNAUTHORIZED\n");
            return;
        }
        if (rateLimiter != null) rateLimiter.recordResult(remoteIp, true);

        final long myGen;
        synchronized (stateLock) {
            if (!enabledProvider.isEnabled() || socket.isClosed()) {
                writeLineQuietly(out, "GPMIC_DISABLED\n");
                return;
            }
            // Only replace the previous mic stream after authentication succeeds.
            closeQuietly(activeSocket);
            stopQuietly(activeCapture);
            activeSocket = socket;
            activeCapture = null;
            myGen = ++activeGeneration;
        }

        try {
            streamLoop(socket, out, remoteIp, myGen);
        } finally {
            boolean wasCurrent;
            synchronized (stateLock) {
                wasCurrent = (activeSocket == socket && activeGeneration == myGen);
                if (wasCurrent) {
                    activeSocket = null;
                    activeCapture = null;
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
            activeCapture = null;
        }
        stopQuietly(toStop);
        closeQuietly(toClose);
        notifyIdleStatus();
    }

    boolean isStreaming() {
        synchronized (stateLock) {
            return activeSocket != null && !activeSocket.isClosed() && activeCapture != null;
        }
    }

    private void streamLoop(Socket socket, OutputStream out, String remoteIp, long myGen) {
        synchronized (audioLock) {
            if (!isCurrent(socket, myGen)) return;

            AudioCapture capture = null;
            AtomicBoolean streamingDone = new AtomicBoolean(false);
            Thread watchdog = null;
            try {
                try {
                    socket.setTcpNoDelay(true);
                    socket.setSendBufferSize(SEND_BUFFER_BYTES);
                    socket.setSoTimeout(0);
                } catch (IOException ignored) {
                    // Best-effort socket tuning
                }

                try {
                    capture = captureFactory.open();
                } catch (IOException | RuntimeException openErr) {
                    writeLineQuietly(out, "GPMIC_UNAVAILABLE\n");
                    return;
                }
                if (capture == null) {
                    writeLineQuietly(out, "GPMIC_UNAVAILABLE\n");
                    return;
                }

                synchronized (stateLock) {
                    if (!isCurrent(socket, myGen)) {
                        return;
                    }
                    activeCapture = capture;
                }

                int rate = capture.sampleRate();
                int channels = capture.channels();
                int bits = capture.bitsPerSample();
                if (rate < 8000 || rate > 384000 || channels < 1 || channels > 8
                        || (bits != 16 && bits != 24 && bits != 32)) {
                    writeLineQuietly(out, "GPMIC_UNAVAILABLE\n");
                    return;
                }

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

                notifyStatus("推流中 (" + remoteIp + ")");

                final AtomicLong lastWriteNs = new AtomicLong(System.nanoTime());
                final AudioCapture captureRef = capture;
                watchdog = new Thread(() -> {
                    while (!streamingDone.get()) {
                        try {
                            Thread.sleep(WATCHDOG_POLL_MS);
                        } catch (InterruptedException ignored) {
                            break;
                        }
                        if (streamingDone.get()) break;
                        if (!isCurrent(socket, myGen)
                                || (System.nanoTime() - lastWriteNs.get()) > WRITE_TIMEOUT_NS) {
                            stopQuietly(captureRef);
                            closeQuietly(socket);
                            break;
                        }
                    }
                }, "GProMic-Watchdog");
                watchdog.setDaemon(true);
                watchdog.start();

                int chunkBytes = Math.max(320, rate / 50 * channels * (bits / 8));
                byte[] pcm = new byte[chunkBytes];
                while (isCurrent(socket, myGen)) {
                    int n = capture.read(pcm, 0, pcm.length);
                    if (n <= 0 || !isCurrent(socket, myGen)) break;
                    out.write(pcm, 0, n);
                    lastWriteNs.set(System.nanoTime());
                }
            } catch (IOException | RuntimeException ignored) {
                // Client disconnected, socket closed by watchdog/toggle, or capture stopped.
            } finally {
                streamingDone.set(true);
                if (watchdog != null) {
                    watchdog.interrupt();
                }
                if (capture != null) {
                    synchronized (stateLock) {
                        if (activeCapture == capture) {
                            activeCapture = null;
                        }
                    }
                    stopQuietly(capture);
                    try {
                        capture.close();
                    } catch (RuntimeException ignored) {}
                }
            }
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

    private static String extractToken(byte[] firstLine) {
        String s = new String(firstLine, StandardCharsets.UTF_8);
        if (s.length() <= COMMAND.length() + 1) return "";
        return s.substring(COMMAND.length() + 1).trim();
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

    private static void closeQuietly(Socket socket) {
        if (socket == null) return;
        try {
            socket.close();
        } catch (IOException ignored) {}
    }
}
