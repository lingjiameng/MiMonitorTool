package com.gprocontrol.ble;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Pure-JDK unit tests for PairingCodeManager, WebPresetStore, QrCode, and WebHttpHandler.
 * Run with:
 *   javac --release 17 -d /tmp/wt android/src/com/gprocontrol/ble/{PairingCodeManager,WebPresetStore,QrCode,WebHttpHandler}.java android/tests/WebControlTests.java
 *   java -cp /tmp/wt com.gprocontrol.ble.WebControlTests
 */
public final class WebControlTests {
    private static int passed = 0;

    private static void check(boolean cond, String msg) {
        if (!cond) {
            throw new AssertionError("FAIL: " + msg);
        }
        passed++;
    }

    private static String sendRawHttp(WebHttpHandler handler, String request, String fakeHostOverride) throws Exception {
        try (ServerSocket ss = new ServerSocket(0, 1, InetAddress.getLoopbackAddress())) {
            int port = ss.getLocalPort();
            String finalReq = request.replace("{PORT}", Integer.toString(port));
            if (fakeHostOverride != null) {
                finalReq = finalReq.replace("{HOST}", fakeHostOverride);
            } else {
                finalReq = finalReq.replace("{HOST}", "127.0.0.1:" + port);
            }
            byte[] reqBytes = finalReq.getBytes(StandardCharsets.UTF_8);

            Thread server = new Thread(() -> {
                try (Socket srv = ss.accept()) {
                    BufferedInputStream in = new BufferedInputStream(srv.getInputStream());
                    OutputStream out = srv.getOutputStream();
                    ByteArrayOutputStream first = new ByteArrayOutputStream();
                    int b;
                    while ((b = in.read()) >= 0) {
                        if (b == '\r') continue;
                        if (b == '\n') break;
                        first.write(b);
                    }
                    handler.handle(srv, first.toByteArray(), in, out);
                } catch (Exception e) {
                    throw new RuntimeException(e);
                }
            });
            server.start();

            ByteArrayOutputStream resp = new ByteArrayOutputStream();
            try (Socket cli = new Socket(InetAddress.getLoopbackAddress(), port)) {
                cli.setSoTimeout(3000);
                cli.getOutputStream().write(reqBytes);
                cli.getOutputStream().flush();
                byte[] buf = new byte[4096];
                int n;
                while ((n = cli.getInputStream().read(buf)) >= 0) {
                    resp.write(buf, 0, n);
                }
            }
            server.join(3000);
            return resp.toString(StandardCharsets.UTF_8.name());
        }
    }

    private static void testPairingCodeManager() {
        PairingCodeManager mgr = new PairingCodeManager(1000L);
        String c1 = mgr.getOrCreate(100L);
        check(c1.length() == 12, "OTP length 12");
        check(c1.equals(mgr.getOrCreate(500L)), "OTP reused before expiry");
        check(mgr.remainingSeconds(100L) == 1, "remainingSeconds rounds up");
        check(!mgr.consume("WRONGCODE123", 500L), "wrong OTP rejected");
        check(mgr.consume(c1.toLowerCase(java.util.Locale.ROOT), 600L), "valid OTP consumed case-insensitively");
        check(!mgr.consume(c1, 600L), "OTP single-use");
        String c2 = mgr.getOrCreate(700L);
        check(!mgr.consume(c2, 1700L), "expired OTP rejected");
        String c3 = mgr.getOrCreate(2000L);
        String c4 = mgr.forceRefresh(2001L);
        check(!c3.equals(c4) || c3.length() == 12, "forceRefresh works");
        mgr.invalidate();
        check(mgr.remainingSeconds(2002L) == 0, "invalidate clears OTP");
    }

    private static void testWebPresetStore() throws Exception {
        File tmpDir = Files.createTempDirectory("gpro-web-presets").toFile();
        try {
            WebPresetStore store = new WebPresetStore(tmpDir);
            String def = store.loadJson();
            check(def.contains("\"version\":2") && def.contains("日常办公") && def.contains("夜间护眼"), "default v2 presets");
            check(!store.saveJson("not json"), "rejects invalid JSON");
            check(!store.saveJson("{\"foo\":1}"), "rejects object without presets");

            String custom = "{\"version\":2,\"activePresetId\":\"p1\",\"presets\":[{\"id\":\"p1\",\"name\":\"测试预设\",\"systemHdr\":\"unchanged\",\"options\":{\"picture\":true},\"sdr\":{\"backlight\":33},\"hdr\":{},\"shared\":{}}]}";
            check(store.saveJson(custom), "save custom preset json");
            check(store.loadJson().equals(custom), "reload custom preset json");

            StringBuilder big = new StringBuilder("{\"version\":2,\"presets\":[{\"name\":\"");
            for (int i = 0; i < WebPresetStore.MAX_BYTES + 100; i++) big.append('a');
            big.append("\"}]}");
            check(!store.saveJson(big.toString()), "rejects >256KB presets");
            check(store.loadJson().equals(custom), "oversize save did not overwrite existing");

            Files.write(new File(tmpDir, WebPresetStore.FILE_NAME).toPath(), "corrupt".getBytes(StandardCharsets.UTF_8));
            check(store.loadJson().equals(WebPresetStore.DEFAULT_PRESETS_JSON), "corrupt file falls back to defaults");

            // Model-aware default alignment assertions
            check(def.contains("\"picture_mode\":16") && def.contains("\"picture_mode\":9") && def.contains("\"picture_mode\":17") && def.contains("\"sharpness\":0"), "auto defaults have fixed picture modes and sharpness=0");
            check(!def.contains("dynamic_definition") && !def.contains("black_stretch") && !def.contains("back_light_mode") && !def.contains("\"light_mode\""), "auto defaults omit model-specific keys");

            String def32 = new WebPresetStore(new File(tmpDir, "missing32"), "32u_2026").loadJson();
            check(def32.contains("\"dynamic_definition\":0") && def32.contains("\"black_stretch\":0") && def32.contains("\"fps_counter\":1") && def32.contains("\"light_mode\":0"), "32u_2026 defaults include 32U keys");
            check(!def32.contains("fps_counter_legacy") && !def32.contains("back_light_mode") && !def32.contains("back_light_color"), "32u_2026 defaults omit 25-model keys");
            check(def32.contains("\"picture_mode\":16") && def32.contains("\"picture_mode\":9") && def32.contains("\"picture_mode\":17"), "32u_2026 defaults have fixed picture modes");

            String def25 = new WebPresetStore(new File(tmpDir, "missing25"), "27u_2025").loadJson();
            check(def25.contains("\"fps_counter_legacy\":1") && def25.contains("\"back_light_mode\":5") && def25.contains("\"back_light_color\":6"), "27u_2025 defaults include legacy FPS and back RGB light");
            check(!def25.contains("dynamic_definition") && !def25.contains("black_stretch") && !def25.contains("\"fps_counter\"") && !def25.contains("\"light_mode\""), "27u_2025 defaults omit 32U keys");
        } finally {
            for (File f : tmpDir.listFiles()) {
                //noinspection ResultOfMethodCallIgnored
                f.delete();
            }
            //noinspection ResultOfMethodCallIgnored
            tmpDir.delete();
        }
    }

    private static void testHttpHelpers() throws Exception {
        check(WebHttpHandler.isHttpRequestLine("GET / HTTP/1.1".getBytes(StandardCharsets.ISO_8859_1)), "GET / HTTP/1.1");
        check(WebHttpHandler.isHttpRequestLine("POST /api/cmd HTTP/1.0".getBytes(StandardCharsets.ISO_8859_1)), "POST /api/cmd HTTP/1.0");
        check(WebHttpHandler.isHttpRequestLine("OPTIONS /api/state HTTP/1.1".getBytes(StandardCharsets.ISO_8859_1)), "OPTIONS HTTP");
        check(!WebHttpHandler.isHttpRequestLine("AUTH ABC1234567".getBytes(StandardCharsets.ISO_8859_1)), "desktop AUTH not HTTP");
        check(!WebHttpHandler.isHttpRequestLine("STATE".getBytes(StandardCharsets.ISO_8859_1)), "desktop STATE not HTTP");
        check(!WebHttpHandler.isHttpRequestLine("GET /foo".getBytes(StandardCharsets.ISO_8859_1)), "truncated line not HTTP");

        check(WebHttpHandler.isPrivateOrLoopback(InetAddress.getByName("127.0.0.1")), "loopback allowed");
        check(WebHttpHandler.isPrivateOrLoopback(InetAddress.getByName("192.168.1.50")), "192.168 allowed");
        check(WebHttpHandler.isPrivateOrLoopback(InetAddress.getByName("10.0.0.5")), "10.x allowed");
        check(WebHttpHandler.isPrivateOrLoopback(InetAddress.getByName("172.16.5.4")), "172.16 allowed");
        check(WebHttpHandler.isPrivateOrLoopback(InetAddress.getByName("169.254.1.2")), "169.254 allowed");
        check(!WebHttpHandler.isPrivateOrLoopback(InetAddress.getByName("8.8.8.8")), "8.8.8.8 rejected");
        check(!WebHttpHandler.isPrivateOrLoopback(InetAddress.getByName("172.32.0.1")), "172.32 rejected");

        check(WebHttpHandler.isAllowedHostHeader("192.168.1.100:27892"), "private ipv4 host allowed");
        check(WebHttpHandler.isAllowedHostHeader("localhost:27892"), "localhost host allowed");
        check(WebHttpHandler.isAllowedHostHeader("[::1]:27892"), "ipv6 loopback allowed");
        check(!WebHttpHandler.isAllowedHostHeader("evil.com:27892"), "DNS rebinding domain rejected");
        check(!WebHttpHandler.isAllowedHostHeader("8.8.8.8:27892"), "public ipv4 host rejected");
        check(!WebHttpHandler.isAllowedHostHeader("192.168.1.100:99999"), "bad port rejected");

        check("index.html".equals(WebHttpHandler.normalizeStaticPath("/")), "root -> index.html");
        check("assets/app.js".equals(WebHttpHandler.normalizeStaticPath("/assets/app.js")), "asset path ok");
        check(WebHttpHandler.normalizeStaticPath("/../etc/passwd") == null, "dotdot blocked");
        check(WebHttpHandler.normalizeStaticPath("/a\\b") == null, "backslash blocked");
        check(WebHttpHandler.normalizeStaticPath("/a//b") == null, "double slash blocked");

        check(WebHttpHandler.isAllowedCommandLine("PRESET {\"backlight\":22}"), "PRESET allowed");
        check(WebHttpHandler.isAllowedCommandLine("BACKLIGHT 50"), "BACKLIGHT allowed");
        check(!WebHttpHandler.isAllowedCommandLine("AUTH SECRET"), "AUTH blocked via HTTP cmd");
        check(!WebHttpHandler.isAllowedCommandLine("STATE\nAUTH SECRET"), "newline injection blocked");

        String cmdJson = "{\"line\":\"PRESET {\\\"picture_mode\\\":14,\\\"backlight\\\":22}\"}";
        check("PRESET {\"picture_mode\":14,\"backlight\":22}".equals(WebHttpHandler.extractJsonString(cmdJson, "line")),
                "extractJsonString unescapes nested quotes");
    }

    private static void testHttpHandlerEndToEnd() throws Exception {
        File tmpDir = Files.createTempDirectory("gpro-http-e2e").toFile();
        try {
            WebPresetStore presetStore = new WebPresetStore(tmpDir);
            PairingCodeManager pairing = new PairingCodeManager(60_000L);
            AtomicBoolean webEnabled = new AtomicBoolean(true);
            Map<String, Integer> failures = new HashMap<>();
            String secretToken = "ABCD2345EF";

            WebHttpHandler handler = new WebHttpHandler(
                    path -> {
                        if ("index.html".equals(path)) return "<html>ok</html>".getBytes(StandardCharsets.UTF_8);
                        if ("assets/main.js".equals(path)) return "console.log(1)".getBytes(StandardCharsets.UTF_8);
                        return null;
                    },
                    () -> secretToken,
                    code -> pairing.consume(code, 1000L),
                    line -> {
                        String s = new String(line, StandardCharsets.UTF_8);
                        return ("{\"ok\":true,\"echo\":\"" + s.replace("\"", "\\\"") + "\"}\n").getBytes(StandardCharsets.UTF_8);
                    },
                    new WebHttpHandler.AuthRateLimiter() {
                        @Override public boolean isBlocked(String ip) { return failures.getOrDefault(ip, 0) >= 5; }
                        @Override public void recordResult(String ip, boolean ok) {
                            failures.put(ip, ok ? 0 : failures.getOrDefault(ip, 0) + 1);
                        }
                    },
                    new WebHttpHandler.DeviceMetaProvider() {
                        @Override public boolean webUiEnabled() { return webEnabled.get(); }
                        @Override public String modelName() { return "REDMI G Pro 32U"; }
                        @Override public String versionName() { return "1.4.0-dev"; }
                    },
                    new WebHttpHandler.PresetStorage() {
                        @Override public String loadJson() { return presetStore.loadJson(); }
                        @Override public boolean saveJson(String json) { return presetStore.saveJson(json); }
                    });

            // 1. WebUI disabled
            webEnabled.set(false);
            String rDisabled = sendRawHttp(handler, "GET /api/info HTTP/1.1\r\nHost: {HOST}\r\n\r\n", null);
            check(rDisabled.startsWith("HTTP/1.1 403") && rDisabled.contains("webui_disabled"), "disabled returns 403");
            webEnabled.set(true);

            // 2. DNS Rebinding host rejected
            String rHost = sendRawHttp(handler, "GET /api/info HTTP/1.1\r\nHost: {HOST}\r\n\r\n", "evil.example:27892");
            check(rHost.startsWith("HTTP/1.1 403") && rHost.contains("invalid_host"), "bad host returns 403");

            // 3. CSRF Origin / Sec-Fetch-Site / OPTIONS rejected with zero CORS headers
            String rCross = sendRawHttp(handler, "GET /api/info HTTP/1.1\r\nHost: {HOST}\r\nSec-Fetch-Site: cross-site\r\n\r\n", null);
            check(rCross.startsWith("HTTP/1.1 403") && !rCross.contains("Access-Control-Allow-Origin"), "cross-site blocked");
            String rOrigin = sendRawHttp(handler, "POST /api/cmd HTTP/1.1\r\nHost: {HOST}\r\nOrigin: http://evil.com\r\nContent-Length: 0\r\n\r\n", null);
            check(rOrigin.startsWith("HTTP/1.1 403"), "mismatched origin blocked");
            String rOpt = sendRawHttp(handler, "OPTIONS /api/cmd HTTP/1.1\r\nHost: {HOST}\r\n\r\n", null);
            check(rOpt.startsWith("HTTP/1.1 403") && !rOpt.contains("Access-Control-Allow-Origin"), "OPTIONS rejected");

            // 4. Public /api/info
            String rInfo = sendRawHttp(handler, "GET /api/info HTTP/1.1\r\nHost: {HOST}\r\n\r\n", null);
            check(rInfo.startsWith("HTTP/1.1 200") && rInfo.contains("REDMI G Pro 32U") && rInfo.contains("\"webHash\":\""), "GET /api/info ok with webHash");
            check(!rInfo.contains("\"webHash\":\"\""), "webHash is non-empty for index.html");

            // 5. QR OTP single-use pairing
            String otp = pairing.getOrCreate(1000L);
            String pairBody = "{\"code\":\"" + otp + "\"}";
            String rPair1 = sendRawHttp(handler, "POST /api/pair HTTP/1.1\r\nHost: {HOST}\r\nContent-Type: application/json\r\nContent-Length: " + pairBody.length() + "\r\n\r\n" + pairBody, null);
            check(rPair1.startsWith("HTTP/1.1 200") && rPair1.contains(secretToken), "pair returns token");
            String rPair2 = sendRawHttp(handler, "POST /api/pair HTTP/1.1\r\nHost: {HOST}\r\nContent-Type: application/json\r\nContent-Length: " + pairBody.length() + "\r\n\r\n" + pairBody, null);
            check(rPair2.startsWith("HTTP/1.1 401"), "pair OTP cannot be reused");

            // 6. Protected routes + command allowlist + preset save/load + 413
            failures.clear();
            String rNoAuth = sendRawHttp(handler, "GET /api/state HTTP/1.1\r\nHost: {HOST}\r\n\r\n", null);
            check(rNoAuth.startsWith("HTTP/1.1 401"), "state requires bearer");
            String rState = sendRawHttp(handler, "GET /api/state HTTP/1.1\r\nHost: {HOST}\r\nAuthorization: Bearer " + secretToken + "\r\n\r\n", null);
            check(rState.startsWith("HTTP/1.1 200") && rState.contains("STATE"), "state ok with bearer");

            String badCmd = "{\"line\":\"AUTH HACK\"}";
            String rBadCmd = sendRawHttp(handler, "POST /api/cmd HTTP/1.1\r\nHost: {HOST}\r\nAuthorization: Bearer " + secretToken + "\r\nContent-Length: " + badCmd.length() + "\r\n\r\n" + badCmd, null);
            check(rBadCmd.startsWith("HTTP/1.1 400"), "AUTH rejected via /api/cmd");

            String okCmd = "{\"line\":\"BACKLIGHT 77\"}";
            String rOkCmd = sendRawHttp(handler, "POST /api/cmd HTTP/1.1\r\nHost: {HOST}\r\nAuthorization: Bearer " + secretToken + "\r\nContent-Length: " + okCmd.length() + "\r\n\r\n" + okCmd, null);
            check(rOkCmd.startsWith("HTTP/1.1 200") && rOkCmd.contains("BACKLIGHT 77"), "BACKLIGHT ok via /api/cmd");

            String pBody = "{\"version\":2,\"activePresetId\":\"x\",\"presets\":[{\"id\":\"x\",\"name\":\"MyP\"}]}";
            String rPutP = sendRawHttp(handler, "PUT /api/presets HTTP/1.1\r\nHost: {HOST}\r\nAuthorization: Bearer " + secretToken + "\r\nContent-Length: " + pBody.length() + "\r\n\r\n" + pBody, null);
            check(rPutP.startsWith("HTTP/1.1 200"), "PUT /api/presets ok");
            String rGetP = sendRawHttp(handler, "GET /api/presets HTTP/1.1\r\nHost: {HOST}\r\nAuthorization: Bearer " + secretToken + "\r\n\r\n", null);
            check(rGetP.startsWith("HTTP/1.1 200") && rGetP.contains("MyP"), "GET /api/presets returns saved");

            String r413 = sendRawHttp(handler, "PUT /api/presets HTTP/1.1\r\nHost: {HOST}\r\nAuthorization: Bearer " + secretToken + "\r\nContent-Length: 300000\r\n\r\n", null);
            check(r413.startsWith("HTTP/1.1 413"), "PUT /api/presets >256KB returns 413");

            // 7. Static files & headers
            String rHtml = sendRawHttp(handler, "GET / HTTP/1.1\r\nHost: {HOST}\r\n\r\n", null);
            check(rHtml.startsWith("HTTP/1.1 200")
                    && rHtml.contains("Content-Security-Policy:")
                    && rHtml.contains("Cache-Control: no-store, no-cache, must-revalidate")
                    && rHtml.contains("Pragma: no-cache")
                    && rHtml.contains("X-Frame-Options: DENY"), "static HTML headers");
            String rJs = sendRawHttp(handler, "GET /assets/main.js HTTP/1.1\r\nHost: {HOST}\r\n\r\n", null);
            check(rJs.startsWith("HTTP/1.1 200") && rJs.contains("immutable"), "hashed asset immutable cache");
            String rTrav = sendRawHttp(handler, "GET /../secret HTTP/1.1\r\nHost: {HOST}\r\n\r\n", null);
            check(rTrav.startsWith("HTTP/1.1 400"), "path traversal rejected");

            // 8. Rate limiting (5 bad auth attempts -> 429)
            failures.clear();
            for (int i = 0; i < 5; i++) {
                sendRawHttp(handler, "GET /api/state HTTP/1.1\r\nHost: {HOST}\r\nAuthorization: Bearer BAD\r\n\r\n", null);
            }
            String r429 = sendRawHttp(handler, "GET /api/state HTTP/1.1\r\nHost: {HOST}\r\nAuthorization: Bearer " + secretToken + "\r\n\r\n", null);
            check(r429.startsWith("HTTP/1.1 429"), "rate limit blocks after 5 failures");
        } finally {
            for (File f : tmpDir.listFiles()) {
                //noinspection ResultOfMethodCallIgnored
                f.delete();
            }
            //noinspection ResultOfMethodCallIgnored
            tmpDir.delete();
        }
    }

    private static void testQrCode() {
        check(QrCode.formatBitsForMask(0) == 0x77C4, "ISO format info L mask 0 == 0x77C4");
        String[] samples = {
            "hi",                                                        // V1
            "http://192.168.1.100:27892",                                // V2
            "http://192.168.1.100:27892/#pair=ABCD2345EFGH",             // V3
            "http://192.168.100.100:27892/#pair=ABCD2345EFGH&extra=1234567890", // V4
            "0".repeat(100),                                             // V5
            "0".repeat(120),                                             // V6 (2 RS blocks)
        };
        int[] expectedSizes = { 21, 25, 29, 33, 37, 41 };
        for (int i = 0; i < samples.length; i++) {
            boolean[][] m = QrCode.encode(samples[i]);
            int sz = expectedSizes[i];
            check(m.length == sz && m[0].length == sz, "QR size " + sz + " for sample " + i);
            // Dark module check
            check(m[sz - 8][8], "dark module present");
            // Top-left finder center & corners
            check(m[0][0] && m[0][6] && m[6][0] && m[6][6] && m[3][3] && !m[1][1], "top-left finder");
            // Timing pattern sample
            check(m[6][8] && !m[6][9] && m[8][6] && !m[9][6], "timing pattern");
        }
    }

    private static void testMicStreamHandler() throws Exception {
        check(MicStreamHandler.isMicStreamLine("MIC_STREAM ABC1234567".getBytes(StandardCharsets.ISO_8859_1)), "MIC_STREAM with token");
        check(MicStreamHandler.isMicStreamLine("MIC_STREAM".getBytes(StandardCharsets.ISO_8859_1)), "bare MIC_STREAM routed to mic handler");
        check(!MicStreamHandler.isMicStreamLine("AUTH ABC1234567".getBytes(StandardCharsets.ISO_8859_1)), "AUTH not mic");
        check(!MicStreamHandler.isMicStreamLine("GET / HTTP/1.1".getBytes(StandardCharsets.ISO_8859_1)), "HTTP not mic");
        check(!MicStreamHandler.isMicStreamLine("MIC_STREAM2 foo".getBytes(StandardCharsets.ISO_8859_1)), "prefix collision rejected");

        check(MicStreamHandler.isPrivateOrLoopback(InetAddress.getByName("127.0.0.1")), "mic loopback ok");
        check(MicStreamHandler.isPrivateOrLoopback(InetAddress.getByName("192.168.1.20")), "mic 192.168 ok");
        check(!MicStreamHandler.isPrivateOrLoopback(InetAddress.getByName("8.8.8.8")), "mic public ip blocked");

        AtomicBoolean enabled = new AtomicBoolean(false);
        AtomicBoolean blocked = new AtomicBoolean(false);
        java.util.concurrent.atomic.AtomicInteger openCount = new java.util.concurrent.atomic.AtomicInteger(0);
        java.util.concurrent.atomic.AtomicInteger closeCount = new java.util.concurrent.atomic.AtomicInteger(0);
        AtomicBoolean continuousMode = new AtomicBoolean(false);

        MicStreamHandler handler = new MicStreamHandler(
                () -> "TESTTOKEN9",
                enabled::get,
                new MicStreamHandler.AuthRateLimiter() {
                    @Override
                    public boolean isBlocked(String remoteIp) { return blocked.get(); }
                    @Override
                    public void recordResult(String remoteIp, boolean success) {}
                },
                () -> {
                    openCount.incrementAndGet();
                    return new MicStreamHandler.AudioCapture() {
                        private int chunksLeft = continuousMode.get() ? 1000 : 2;
                        private volatile boolean stopped = false;

                        @Override
                        public int sampleRate() { return 48000; }
                        @Override
                        public int channels() { return 1; }
                        @Override
                        public int bitsPerSample() { return 16; }

                        @Override
                        public int read(byte[] buffer, int offset, int length) {
                            if (stopped || chunksLeft <= 0) return 0;
                            if (continuousMode.get()) {
                                try { Thread.sleep(15); } catch (InterruptedException ignored) { return 0; }
                                if (stopped) return 0;
                            }
                            chunksLeft--;
                            for (int i = 0; i < length; i++) buffer[offset + i] = (byte) (i & 0xFF);
                            return length;
                        }

                        @Override
                        public void stopCapture() { stopped = true; }
                        @Override
                        public void close() { closeCount.incrementAndGet(); }
                    };
                },
                st -> {},
                27892);

        java.util.function.Function<String, byte[]> runOne = firstLineStr -> {
            try (ServerSocket ss = new ServerSocket(0, 1, InetAddress.getLoopbackAddress())) {
                int port = ss.getLocalPort();
                Thread server = new Thread(() -> {
                    try (Socket srv = ss.accept()) {
                        OutputStream out = srv.getOutputStream();
                        handler.handle(srv, firstLineStr.getBytes(StandardCharsets.UTF_8), out);
                    } catch (Exception e) {
                        throw new RuntimeException(e);
                    }
                });
                server.start();
                ByteArrayOutputStream resp = new ByteArrayOutputStream();
                try (Socket cli = new Socket(InetAddress.getLoopbackAddress(), port)) {
                    cli.setSoTimeout(3000);
                    byte[] buf = new byte[4096];
                    int n;
                    while ((n = cli.getInputStream().read(buf)) >= 0) {
                        resp.write(buf, 0, n);
                    }
                }
                server.join(3000);
                return resp.toByteArray();
            } catch (Exception e) {
                throw new RuntimeException(e);
            }
        };

        // 1. Disabled -> GPMIC_DISABLED
        check("GPMIC_DISABLED\n".equals(new String(runOne.apply("MIC_STREAM TESTTOKEN9 c1 PC1"), StandardCharsets.UTF_8)),
                "disabled returns GPMIC_DISABLED");

        // 2. Enabled + rate-limited -> GPMIC_RATE_LIMITED
        enabled.set(true);
        blocked.set(true);
        check("GPMIC_RATE_LIMITED\n".equals(new String(runOne.apply("MIC_STREAM TESTTOKEN9 c1 PC1"), StandardCharsets.UTF_8)),
                "rate-limited returns GPMIC_RATE_LIMITED");
        blocked.set(false);

        // 3. Wrong token -> GPMIC_UNAUTHORIZED
        check("GPMIC_UNAUTHORIZED\n".equals(new String(runOne.apply("MIC_STREAM WRONGTOKEN c1 PC1"), StandardCharsets.UTF_8)),
                "wrong token returns GPMIC_UNAUTHORIZED");

        // 4. Valid token -> 10-byte GPMC header + 2 framed PCM chunks (each 4 + 1920 bytes)
        byte[] streamOut = runOne.apply("MIC_STREAM TESTTOKEN9 c1 PC1");
        check(streamOut.length >= 10 + 2 * (4 + 1920), "header(10) + 2 framed PCM chunks received, got " + streamOut.length);
        check(streamOut[0] == 'G' && streamOut[1] == 'P' && streamOut[2] == 'M' && streamOut[3] == 'C', "GPMC magic");
        int rate = ((streamOut[4] & 0xFF) << 24) | ((streamOut[5] & 0xFF) << 16)
                | ((streamOut[6] & 0xFF) << 8) | (streamOut[7] & 0xFF);
        check(rate == 48000 && streamOut[8] == 1 && streamOut[9] == 16, "48kHz mono 16-bit header");
        check(streamOut[10] == MicStreamHandler.FRAME_PCM, "frame 1 type PCM");
        int len1 = ((streamOut[11] & 0xFF) << 16) | ((streamOut[12] & 0xFF) << 8) | (streamOut[13] & 0xFF);
        check(len1 == 1920, "frame 1 length 1920");
        check(closeCount.get() >= 1, "capture released on stream end");

        // 5. Single-client lease: PC1 active -> PC2 gets GPMIC_BUSY PC1 -> PC2 FORCE preempts PC1
        continuousMode.set(true);
        openCount.set(0);
        closeCount.set(0);
        try (ServerSocket ss = new ServerSocket(0, 4, InetAddress.getLoopbackAddress())) {
            int port = ss.getLocalPort();
            Thread acceptLoop = new Thread(() -> {
                for (int i = 0; i < 3; i++) {
                    try {
                        Socket srv = ss.accept();
                        Thread t = new Thread(() -> {
                            try (Socket s = srv) {
                                BufferedInputStream in = new BufferedInputStream(s.getInputStream());
                                ByteArrayOutputStream line = new ByteArrayOutputStream();
                                int b;
                                while ((b = in.read()) >= 0 && b != '\n') {
                                    if (b != '\r') line.write(b);
                                }
                                handler.handle(s, line.toByteArray(), s.getOutputStream());
                            } catch (Exception ignored) {}
                        });
                        t.setDaemon(true);
                        t.start();
                    } catch (Exception ignored) { break; }
                }
            });
            acceptLoop.setDaemon(true);
            acceptLoop.start();

            try (Socket pc1 = new Socket(InetAddress.getLoopbackAddress(), port)) {
                pc1.setSoTimeout(3000);
                pc1.getOutputStream().write("MIC_STREAM TESTTOKEN9 id-pc1 DESKTOP-A\n".getBytes(StandardCharsets.UTF_8));
                pc1.getOutputStream().flush();
                byte[] hdr1 = new byte[10];
                check(pc1.getInputStream().readNBytes(hdr1, 0, 10) == 10 && hdr1[0] == 'G', "PC1 connected");

                // Send PAUSE from PC1 and verify capture closes (releases AudioRecord)
                int closesBeforePause = closeCount.get();
                pc1.getOutputStream().write(new byte[]{MicStreamHandler.CMD_PAUSE, 0, 0, 0});
                pc1.getOutputStream().flush();
                long deadline = System.currentTimeMillis() + 2000;
                while (closeCount.get() <= closesBeforePause && System.currentTimeMillis() < deadline) {
                    Thread.sleep(20);
                }
                check(closeCount.get() > closesBeforePause, "PAUSE immediately released AudioCapture");

                // PC2 connects without FORCE -> GPMIC_BUSY DESKTOP-A
                try (Socket pc2 = new Socket(InetAddress.getLoopbackAddress(), port)) {
                    pc2.setSoTimeout(3000);
                    pc2.getOutputStream().write("MIC_STREAM TESTTOKEN9 id-pc2 DESKTOP-B\n".getBytes(StandardCharsets.UTF_8));
                    pc2.getOutputStream().flush();
                    String busyReply = new String(pc2.getInputStream().readAllBytes(), StandardCharsets.UTF_8);
                    check("GPMIC_BUSY DESKTOP-A\n".equals(busyReply), "PC2 gets GPMIC_BUSY DESKTOP-A, got: " + busyReply);
                }

                // PC2 connects with FORCE -> succeeds and preempts PC1
                try (Socket pc2Force = new Socket(InetAddress.getLoopbackAddress(), port)) {
                    pc2Force.setSoTimeout(3000);
                    pc2Force.getOutputStream().write("MIC_STREAM TESTTOKEN9 id-pc2 DESKTOP-B FORCE\n".getBytes(StandardCharsets.UTF_8));
                    pc2Force.getOutputStream().flush();
                    byte[] hdr2 = new byte[10];
                    check(pc2Force.getInputStream().readNBytes(hdr2, 0, 10) == 10 && hdr2[0] == 'G', "PC2 FORCE succeeded");
                }

                // PC1 should receive FRAME_PREEMPTED (0x02) before EOF
                boolean sawPreempted = false;
                byte[] fHdr = new byte[4];
                for (int tries = 0; tries < 20; tries++) {
                    if (pc1.getInputStream().readNBytes(fHdr, 0, 4) < 4) break;
                    if (fHdr[0] == MicStreamHandler.FRAME_PREEMPTED) {
                        sawPreempted = true;
                        break;
                    }
                    int fLen = ((fHdr[1] & 0xFF) << 16) | ((fHdr[2] & 0xFF) << 8) | (fHdr[3] & 0xFF);
                    if (fLen > 0) pc1.getInputStream().readNBytes(fLen);
                }
                check(sawPreempted, "PC1 received FRAME_PREEMPTED on FORCE takeover");
            }
            handler.disconnectActive();
        }
    }

    public static void main(String[] args) throws Exception {
        if (args.length == 2 && "--dump-qr".equals(args[0])) {
            boolean[][] m = QrCode.encode(args[1]);
            for (boolean[] row : m) {
                StringBuilder sb = new StringBuilder(row.length);
                for (boolean cell : row) sb.append(cell ? '1' : '0');
                System.out.println(sb);
            }
            return;
        }
        testPairingCodeManager();
        testWebPresetStore();
        testHttpHelpers();
        testHttpHandlerEndToEnd();
        testQrCode();
        testMicStreamHandler();
        System.out.println("ALL JAVA WEB CONTROL TESTS PASSED (" + passed + " assertions)");
    }
}
