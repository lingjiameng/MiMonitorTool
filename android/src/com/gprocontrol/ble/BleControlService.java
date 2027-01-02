package com.gprocontrol.ble;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattDescriptor;
import android.bluetooth.BluetoothGattServer;
import android.bluetooth.BluetoothGattServerCallback;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.BluetoothStatusCodes;
import android.bluetooth.le.AdvertiseData;
import android.bluetooth.le.AdvertisingSet;
import android.bluetooth.le.AdvertisingSetCallback;
import android.bluetooth.le.AdvertisingSetParameters;
import android.bluetooth.le.BluetoothLeAdvertiser;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.media.AudioAttributes;
import android.media.AudioDeviceInfo;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioRecord;
import android.media.MediaRecorder;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.ParcelUuid;
import android.os.SystemClock;
import android.provider.Settings;
import android.util.Log;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayDeque;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Map;
import java.util.UUID;

public final class BleControlService extends Service {
    private static final String TAG = "GProControlBLE";
    private static final String CHANNEL = "ble_control";
    private static final UUID SERVICE = UUID.fromString("7E3A0001-9B4C-4F12-A8D5-6C1E2B3A4D00");
    private static final UUID COMMAND = UUID.fromString("7E3A0002-9B4C-4F12-A8D5-6C1E2B3A4D00");
    private static final UUID RESPONSE = UUID.fromString("7E3A0003-9B4C-4F12-A8D5-6C1E2B3A4D00");
    private static final UUID CCCD = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");
    private static final int MAX_COMMAND_BYTES = 2048;
    private static final int MAX_PENDING_REPLIES = 64;
    private static final long START_TIMEOUT_MS = 8_000;
    private static final long JAR_RETRY_MS = 60_000;
    private static final long A11Y_STARTUP_GRACE_MS = 5_000;
    private static final long A11Y_REBIND_COOLDOWN_MS = 60_000;
    private static final long A11Y_REBIND_DELAY_MS = 500;
    private static final AdvertiseData SERVICE_DATA = new AdvertiseData.Builder()
            .addServiceUuid(new ParcelUuid(SERVICE)).build();
    private static final byte[] UNAUTHORIZED = reply("AUTH", "unauthorized", null);

    static volatile String status = "未运行";
    static volatile String lanStatus = "未运行";
    static volatile String webUiStatus = "未运行";
    static volatile String micStatus = "已关闭";
    static final PairingCodeManager pairingCodes = new PairingCodeManager();
    private volatile boolean destroyed;
    private boolean foreground;
    private boolean micFgsActive;
    private long serviceCreatedAt;
    private long lastA11yRebindAttemptAt;
    private final Runnable a11yGraceCheck = this::ensureAccessibilityKeepAlive;
    private HandlerThread thread;
    private Handler worker;
    private BluetoothManager bluetooth;
    private MonitorController monitor;
    private WebPresetStore presetStore;
    private volatile LanControlServer lanServer;
    private boolean jarsReady;
    private long jarsAttemptAt;
    private byte[] token;
    private BluetoothGattServer gatt;
    private GattEvents gattEvents;
    private BluetoothGattCharacteristic response;
    private boolean serviceReady;
    private BluetoothLeAdvertiser advertiser;
    private AdvertisingEvents advertisingEvents;
    private AdvertisingSet advertisingSet;

    private final Map<BluetoothDevice, Session> sessions = new HashMap<>();
    private final ArrayDeque<Reply> replies = new ArrayDeque<>();
    private boolean notifying;

    private static final class Session {
        final BluetoothDevice device;
        final ByteArrayOutputStream input = new ByteArrayOutputStream(256);
        int mtu = 23;
        boolean authorized;
        boolean subscribed;
        byte[] lastReply = UNAUTHORIZED;

        Session(BluetoothDevice device) {
            this.device = device;
        }
    }

    private static final class Reply {
        final Session session;
        final byte[] bytes;
        final Runnable timeout;
        int sent;
        int retries;

        Reply(Session session, byte[] bytes, Runnable timeout) {
            this.session = session;
            this.bytes = bytes;
            this.timeout = timeout;
        }
    }

    static boolean hasBluetoothPermissions(Context context) {
        return context.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED
                && context.checkSelfPermission(Manifest.permission.BLUETOOTH_ADVERTISE) == PackageManager.PERMISSION_GRANTED;
    }

    static boolean hasRecordAudioPermission(Context context) {
        return context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED;
    }

    static void requestCheck(Context context) {
        boolean lanOn = MainActivity.isLanEnabled(context);
        boolean webOn = MainActivity.isWebUiEnabled(context);
        boolean micOn = MainActivity.isMicEnabled(context);
        boolean bleOn = MainActivity.isBleEnabled(context);
        if (!lanOn && !webOn && !micOn && (!bleOn || !hasBluetoothPermissions(context))) {
            status = bleOn ? "缺少蓝牙权限" : "已关闭";
            lanStatus = "已关闭";
            webUiStatus = "已关闭";
            micStatus = "已关闭";
            pairingCodes.invalidate();
            try {
                context.stopService(new Intent(context, BleControlService.class));
            } catch (RuntimeException ignored) {}
            return;
        }
        try {
            context.startForegroundService(new Intent(context, BleControlService.class));
        } catch (IllegalStateException | SecurityException error) {
            Log.w(TAG, "Unable to start foreground control service", error);
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        serviceCreatedAt = SystemClock.elapsedRealtime();
        bluetooth = getSystemService(BluetoothManager.class);
        monitor = new MonitorController(this);
        presetStore = new WebPresetStore(createDeviceProtectedStorageContext().getFilesDir(), monitor.resolvedModelId());
        thread = new HandlerThread("GProControl BLE");
        thread.start();
        worker = new Handler(thread.getLooper());

        IntentFilter wake = new IntentFilter(Intent.ACTION_SCREEN_ON);
        wake.addAction(Intent.ACTION_USER_PRESENT);
        wake.addAction(Intent.ACTION_DREAMING_STOPPED);
        wake.addAction("android.intent.action.DOCK_IDLE_EXIT");
        wake.addAction(BluetoothAdapter.ACTION_STATE_CHANGED);
        registerReceiver(wakeReceiver, wake, Context.RECEIVER_EXPORTED);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        boolean lanOn = MainActivity.isLanEnabled(this);
        boolean webOn = MainActivity.isWebUiEnabled(this);
        boolean micOn = MainActivity.isMicEnabled(this);
        boolean bleOn = MainActivity.isBleEnabled(this);
        boolean btPerm = hasBluetoothPermissions(this);
        boolean micPerm = hasRecordAudioPermission(this);
        if (!lanOn && !webOn && !micOn && (!bleOn || !btPerm)) {
            status = bleOn ? "缺少蓝牙权限" : "已关闭";
            lanStatus = "已关闭";
            webUiStatus = "已关闭";
            micStatus = "已关闭";
            pairingCodes.invalidate();
            stopSelf();
            return START_NOT_STICKY;
        }
        boolean wantMicFgs = micOn && micPerm;
        if (!foreground || wantMicFgs != micFgsActive) {
            NotificationManager notifications = getSystemService(NotificationManager.class);
            notifications.createNotificationChannel(new NotificationChannel(
                    CHANNEL, "GProControl", NotificationManager.IMPORTANCE_LOW));
            Notification notification = new Notification.Builder(this, CHANNEL)
                    .setSmallIcon(android.R.drawable.stat_sys_data_bluetooth)
                    .setContentTitle("GProControl 伴侣服务")
                    .setContentText(deviceModelName() + " 局域网 / 蓝牙控制服务")
                    .setOngoing(true)
                    .build();
            int baseFgsType = btPerm
                    ? ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
                    : ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC;
            int requestedFgsType = wantMicFgs
                    ? (baseFgsType | ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE)
                    : baseFgsType;
            try {
                startForeground(1, notification, requestedFgsType);
                micFgsActive = wantMicFgs;
            } catch (SecurityException | IllegalStateException error) {
                micFgsActive = false;
                if (!foreground) {
                    try {
                        startForeground(1, notification, baseFgsType);
                    } catch (SecurityException | IllegalStateException baseError) {
                        if (baseFgsType != ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC) {
                            try {
                                startForeground(1, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
                            } catch (SecurityException | IllegalStateException fallbackError) {
                                status = "前台服务无法启动";
                                lanStatus = "前台服务无法启动";
                                stopSelf();
                                return START_NOT_STICKY;
                            }
                        } else {
                            status = "前台服务无法启动";
                            lanStatus = "前台服务无法启动";
                            stopSelf();
                            return START_NOT_STICKY;
                        }
                    }
                }
            }
            if (!foreground) {
                foreground = true;
                BootReceiver.scheduleCheck(this);
            }
        }
        worker.post(() -> checkHealth(true));
        return START_STICKY;
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onDestroy() {
        destroyed = true;
        unregisterReceiver(wakeReceiver);
        worker.post(() -> {
            LanControlServer serverToStop = lanServer;
            lanServer = null;
            if (serverToStop != null) {
                serverToStop.stop();
            }
            closeGatt();
            worker.removeCallbacksAndMessages(null);
            if (foreground) {
                status = "未运行";
                lanStatus = "未运行";
                webUiStatus = "未运行";
                micStatus = "未运行";
            }
            thread.quitSafely();
        });
        super.onDestroy();
    }

    private final class WakeReceiver extends BroadcastReceiver {
        @Override
        public void onReceive(Context context, Intent intent) {
            if (foreground) worker.post(() -> checkHealth(true));
        }
    }

    private final WakeReceiver wakeReceiver = new WakeReceiver();

    private void prepareMonitor() {
        long now = SystemClock.elapsedRealtime();
        if (!jarsReady && (jarsAttemptAt == 0 || now - jarsAttemptAt >= JAR_RETRY_MS)) {
            jarsAttemptAt = now;
            try {
                jarsReady = monitor.predeployJars();
            } catch (RuntimeException error) {
                jarsReady = false;
                Log.w(TAG, "Failed to predeploy runtime JARs", error);
            }
        }
        monitor.ensureStandbyProtection();
    }

    private String deviceModelName() {
        try {
            String name = android.provider.Settings.Global.getString(getContentResolver(), "device_name");
            if (name != null && !name.trim().isEmpty()) return name.trim().replace('|', ' ');
        } catch (RuntimeException ignored) {}
        String model = android.os.Build.MODEL;
        if (model != null && !model.trim().isEmpty()) return model.trim().replace('|', ' ');
        return "小米显示器";
    }

    private String appVersionName() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception ignored) {
            return "1.0";
        }
    }

    private byte[] readWebAsset(String relativePath) {
        if (relativePath == null || relativePath.isEmpty()) return null;
        try (java.io.InputStream in = getAssets().open("web/" + relativePath)) {
            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[4096];
            int n;
            while ((n = in.read(buf)) >= 0) {
                out.write(buf, 0, n);
            }
            return out.toByteArray();
        } catch (java.io.IOException ignored) {
            return null;
        }
    }

    private MicStreamHandler.AudioCapture openAndroidMicCapture() throws IOException {
        if (!hasRecordAudioPermission(this)) {
            throw new IOException("missing RECORD_AUDIO permission");
        }
        final int rate = MicStreamHandler.DEFAULT_RATE;
        final int channelConfig = AudioFormat.CHANNEL_IN_MONO;
        final int encoding = AudioFormat.ENCODING_PCM_16BIT;

        // OS4 compatibility path: ONLY trigger when running on HyperOS 4+ AND "MiTV Far Mic" input exists.
        // All other devices (including 2026 32U without MiTV Far Mic) go straight to the original Built-In Mic path.
        if (MonitorController.readOsMajorVersion() >= 4) {
            AudioDeviceInfo farMic = findMiTvFarMicDevice();
            if (farMic != null) {
                MicStreamHandler.AudioCapture farCap = tryOpenOs4FarMicCapture(farMic, rate);
                if (farCap != null) {
                    return farCap;
                }
            }
        }

        int minBuf = AudioRecord.getMinBufferSize(rate, channelConfig, encoding);
        if (minBuf <= 0) {
            throw new IOException("AudioRecord.getMinBufferSize failed: " + minBuf);
        }
        int bufSize = Math.max(minBuf, rate / 5 * 2);
        AudioDeviceInfo builtInMic = findBuiltInMicDevice();
        // 严禁回退到 VOICE_RECOGNITION：在 Redmi G Pro 32U 上会被系统路由到蓝牙遥控器 RC In 导致无声。
        int[] sources = {
                MediaRecorder.AudioSource.MIC,
                MediaRecorder.AudioSource.VOICE_COMMUNICATION,
                MediaRecorder.AudioSource.UNPROCESSED
        };
        AudioRecord rec = null;
        for (int src : sources) {
            AudioRecord candidate = null;
            try {
                candidate = new AudioRecord(src, rate, channelConfig, encoding, bufSize);
                if (candidate.getState() == AudioRecord.STATE_INITIALIZED) {
                    if (builtInMic != null) {
                        candidate.setPreferredDevice(builtInMic);
                    }
                    candidate.startRecording();
                    if (candidate.getRecordingState() == AudioRecord.RECORDSTATE_RECORDING) {
                        AudioDeviceInfo routed = candidate.getRoutedDevice();
                        Log.i(TAG, "Mic capture started: source=" + src
                                + " preferred=" + (builtInMic != null ? builtInMic.getProductName() : "none")
                                + " routed=" + (routed != null ? (routed.getProductName() + " type=" + routed.getType()) : "unknown"));
                        rec = candidate;
                        break;
                    }
                }
            } catch (IllegalArgumentException | IllegalStateException | SecurityException e) {
                Log.w(TAG, "AudioRecord source " + src + " failed: " + e.getMessage());
            }
            if (candidate != null) {
                try { candidate.stop(); } catch (RuntimeException ignored) {}
                try { candidate.release(); } catch (RuntimeException ignored) {}
            }
        }
        if (rec == null) {
            throw new IOException("Unable to start AudioRecord");
        }
        final AudioRecord active = rec;
        return new MicStreamHandler.AudioCapture() {
            @Override
            public int sampleRate() {
                return rate;
            }

            @Override
            public int channels() {
                return MicStreamHandler.DEFAULT_CHANNELS;
            }

            @Override
            public int bitsPerSample() {
                return MicStreamHandler.DEFAULT_BITS;
            }

            @Override
            public int read(byte[] buffer, int offset, int length) {
                return active.read(buffer, offset, length);
            }

            @Override
            public void stopCapture() {
                try {
                    active.stop();
                } catch (RuntimeException ignored) {}
            }

            @Override
            public void close() {
                try {
                    active.stop();
                } catch (RuntimeException ignored) {}
                try {
                    active.release();
                } catch (RuntimeException ignored) {}
            }
        };
    }

    private AudioDeviceInfo findMiTvFarMicDevice() {
        AudioManager am = getSystemService(AudioManager.class);
        if (am == null) return null;
        for (AudioDeviceInfo dev : am.getDevices(AudioManager.GET_DEVICES_INPUTS)) {
            CharSequence name = dev.getProductName();
            if (name != null && "MiTV Far Mic".equalsIgnoreCase(name.toString().trim())) {
                return dev;
            }
        }
        return null;
    }

    private MicStreamHandler.AudioCapture tryOpenOs4FarMicCapture(AudioDeviceInfo farMic, int rate) {
        final int chCount = 4;
        final int bufSize = Math.max(rate / 5 * chCount * 2, 16384);
        AudioFormat fmt = new AudioFormat.Builder()
                .setSampleRate(rate)
                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .setChannelIndexMask(0x0f)
                .build();

        // Try standard sources first, then Xiaomi OS4 private FAR_VOICE_RECOGNITION (2001) via reflection.
        int[] presetCandidates = {
                MediaRecorder.AudioSource.MIC,
                MediaRecorder.AudioSource.UNPROCESSED,
                2001
        };

        AudioRecord active = null;
        for (int preset : presetCandidates) {
            AudioRecord candidate = null;
            try {
                AudioRecord.Builder builder = new AudioRecord.Builder()
                        .setAudioFormat(fmt)
                        .setBufferSizeInBytes(bufSize);
                if (preset == 2001) {
                    AudioAttributes.Builder attrBuilder = new AudioAttributes.Builder();
                    AudioAttributes.Builder.class
                            .getMethod("setInternalCapturePreset", int.class)
                            .invoke(attrBuilder, 2001);
                    AudioRecord.Builder.class
                            .getMethod("setAudioAttributes", AudioAttributes.class)
                            .invoke(builder, attrBuilder.build());
                } else {
                    builder.setAudioSource(preset);
                }
                candidate = builder.build();
                if (candidate.getState() == AudioRecord.STATE_INITIALIZED) {
                    candidate.setPreferredDevice(farMic);
                    candidate.startRecording();
                    if (candidate.getRecordingState() == AudioRecord.RECORDSTATE_RECORDING) {
                        AudioDeviceInfo routed = candidate.getRoutedDevice();
                        Log.i(TAG, "OS4 MiTV Far Mic candidate: preset=" + preset
                                + " targetId=" + farMic.getId()
                                + " routed=" + (routed != null ? (routed.getProductName() + " id=" + routed.getId() + " type=" + routed.getType()) : "unknown"));
                        if (routed != null && routed.getId() == farMic.getId()) {
                            active = candidate;
                            break;
                        }
                    }
                }
            } catch (Throwable err) {
                Log.w(TAG, "OS4 MiTV Far Mic preset " + preset + " failed: " + err.getMessage());
            }
            if (candidate != null) {
                try { candidate.stop(); } catch (RuntimeException ignored) {}
                try { candidate.release(); } catch (RuntimeException ignored) {}
            }
        }
        if (active == null) {
            return null;
        }
        final AudioRecord rec = active;
        return new MicStreamHandler.AudioCapture() {
            private byte[] scratch = new byte[0];

            @Override
            public int sampleRate() {
                return rate;
            }

            @Override
            public int channels() {
                return MicStreamHandler.DEFAULT_CHANNELS;
            }

            @Override
            public int bitsPerSample() {
                return MicStreamHandler.DEFAULT_BITS;
            }

            @Override
            public int read(byte[] buffer, int offset, int length) {
                int frames = length / 2;
                if (frames <= 0) return 0;
                int rawBytes = frames * chCount * 2;
                if (scratch.length < rawBytes) {
                    scratch = new byte[rawBytes];
                }
                int n = rec.read(scratch, 0, rawBytes);
                if (n <= 0) return n;
                int gotFrames = n / (chCount * 2);
                // Extract channel 0 (16-bit LE) from 4-channel interleaved PCM.
                for (int i = 0; i < gotFrames; i++) {
                    int srcOff = i * chCount * 2;
                    int dstOff = offset + i * 2;
                    buffer[dstOff] = scratch[srcOff];
                    buffer[dstOff + 1] = scratch[srcOff + 1];
                }
                return gotFrames * 2;
            }

            @Override
            public void stopCapture() {
                try { rec.stop(); } catch (RuntimeException ignored) {}
            }

            @Override
            public void close() {
                try { rec.stop(); } catch (RuntimeException ignored) {}
                try { rec.release(); } catch (RuntimeException ignored) {}
            }
        };
    }

    private AudioDeviceInfo findBuiltInMicDevice() {
        AudioManager am = getSystemService(AudioManager.class);
        if (am == null) return null;
        AudioDeviceInfo fallback = null;
        for (AudioDeviceInfo dev : am.getDevices(AudioManager.GET_DEVICES_INPUTS)) {
            if (dev.getType() == AudioDeviceInfo.TYPE_BUILTIN_MIC) {
                if ("bottom".equalsIgnoreCase(dev.getAddress())) {
                    return dev;
                }
                if (fallback == null) {
                    fallback = dev;
                }
            }
        }
        return fallback;
    }

    private static String stripKeepAliveEntries(String enabled, String shortName, String fullName) {
        if (enabled == null || enabled.isEmpty() || "null".equals(enabled)) return "";
        StringBuilder out = new StringBuilder();
        for (String raw : enabled.split(":")) {
            String item = raw.trim();
            if (item.isEmpty() || shortName.equals(item) || fullName.equals(item)) continue;
            if (out.length() > 0) out.append(':');
            out.append(item);
        }
        return out.toString();
    }

    private void ensureAccessibilityKeepAlive() {
        if (destroyed || KeepAliveAccessibilityService.isConnected()) return;
        if (checkSelfPermission(Manifest.permission.WRITE_SECURE_SETTINGS)
                != PackageManager.PERMISSION_GRANTED) {
            return;
        }
        try {
            String pkg = getPackageName();
            String shortName = pkg + "/.KeepAliveAccessibilityService";
            String fullName = pkg + "/" + pkg + ".KeepAliveAccessibilityService";
            String enabled = Settings.Secure.getString(
                    getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES);
            if (enabled == null || "null".equals(enabled)) enabled = "";
            String withoutSelf = stripKeepAliveEntries(enabled, shortName, fullName);
            boolean present = false;
            for (String raw : enabled.split(":")) {
                String item = raw.trim();
                if (shortName.equals(item) || fullName.equals(item)) {
                    present = true;
                    break;
                }
            }

            if (!present) {
                String updated = withoutSelf.isEmpty() ? fullName : (withoutSelf + ":" + fullName);
                Settings.Secure.putString(
                        getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES, updated);
                Settings.Secure.putInt(
                        getContentResolver(), Settings.Secure.ACCESSIBILITY_ENABLED, 1);
                Log.i(TAG, "Restored KeepAliveAccessibilityService in enabled_accessibility_services");
                return;
            }

            // Present in settings but not bound (e.g. stuck in Crashed services after upgrade/kill).
            long now = SystemClock.elapsedRealtime();
            long elapsed = now - serviceCreatedAt;
            if (elapsed < A11Y_STARTUP_GRACE_MS) {
                worker.removeCallbacks(a11yGraceCheck);
                worker.postDelayed(a11yGraceCheck, (A11Y_STARTUP_GRACE_MS - elapsed) + 100L);
                return;
            }
            if (lastA11yRebindAttemptAt > 0 && (now - lastA11yRebindAttemptAt) < A11Y_REBIND_COOLDOWN_MS) return;
            lastA11yRebindAttemptAt = now;

            Log.i(TAG, "Toggling KeepAliveAccessibilityService to clear crashed/unbound state");
            try {
                Settings.Secure.putString(
                        getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES, withoutSelf);
                SystemClock.sleep(A11Y_REBIND_DELAY_MS);
            } finally {
                String current = Settings.Secure.getString(
                        getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES);
                String clean = stripKeepAliveEntries(current, shortName, fullName);
                String restored = clean.isEmpty() ? fullName : (clean + ":" + fullName);
                Settings.Secure.putString(
                        getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES, restored);
                Settings.Secure.putInt(
                        getContentResolver(), Settings.Secure.ACCESSIBILITY_ENABLED, 1);
            }
            Log.i(TAG, "Re-enabled KeepAliveAccessibilityService after toggle");
        } catch (RuntimeException err) {
            Log.w(TAG, "Unable to self-heal accessibility keep-alive", err);
        }
    }

    private void checkHealth(boolean probeAdvertising) {
        if (destroyed) return;
        ensureAccessibilityKeepAlive();
        prepareMonitor();
        if (destroyed) return;
        byte[] updated = MainActivity.token(this).getBytes(StandardCharsets.UTF_8);
        if (!Arrays.equals(token, updated)) {
            token = updated;
            pairingCodes.invalidate();
            if (!sessions.isEmpty()) closeGatt();
            if (lanServer != null) {
                lanServer.disconnectAll();
                lanServer.disconnectMic();
            }
        }

        // 1. Manage multiplexed LAN TCP / Mobile WebUI HTTP / Mic stream server on port 27892
        boolean lanEnabled = MainActivity.isLanEnabled(this);
        boolean webEnabled = MainActivity.isWebUiEnabled(this);
        boolean micEnabled = MainActivity.isMicEnabled(this);
        if (!webEnabled) {
            pairingCodes.invalidate();
        }
        if (lanEnabled || webEnabled || micEnabled) {
            LanControlServer srv = lanServer;
            if (srv == null || !srv.isHealthy()) {
                if (srv != null) {
                    srv.stop();
                }
                final LanControlServer newSrv = new LanControlServer(
                        worker, this::executeLine, deviceModelName(), appVersionName());
                newSrv.setHttpHandler(new WebHttpHandler(
                        this::readWebAsset,
                        () -> MainActivity.token(BleControlService.this),
                        code -> pairingCodes.consume(code, SystemClock.elapsedRealtime()),
                        newSrv::dispatchAuthenticated,
                        new WebHttpHandler.AuthRateLimiter() {
                            @Override
                            public boolean isBlocked(String remoteIp) {
                                return newSrv.isAuthBlocked(remoteIp);
                            }

                            @Override
                            public void recordResult(String remoteIp, boolean success) {
                                newSrv.recordAuthResult(remoteIp, success);
                            }
                        },
                        new WebHttpHandler.DeviceMetaProvider() {
                            @Override
                            public boolean webUiEnabled() {
                                return MainActivity.isWebUiEnabled(BleControlService.this);
                            }

                            @Override
                            public String modelName() {
                                return deviceModelName();
                            }

                            @Override
                            public String versionName() {
                                return appVersionName();
                            }
                        },
                        new WebHttpHandler.PresetStorage() {
                            @Override
                            public String loadJson() {
                                return presetStore != null
                                        ? presetStore.loadJson()
                                        : WebPresetStore.defaultPresetsJson(monitor != null ? monitor.resolvedModelId() : "");
                            }

                            @Override
                            public boolean saveJson(String json) {
                                return presetStore != null && presetStore.saveJson(json);
                            }
                        }));
                newSrv.setMicHandler(new MicStreamHandler(
                        () -> MainActivity.token(BleControlService.this),
                        () -> MainActivity.isMicEnabled(BleControlService.this),
                        new MicStreamHandler.AuthRateLimiter() {
                            @Override
                            public boolean isBlocked(String remoteIp) {
                                return newSrv.isAuthBlocked(remoteIp);
                            }

                            @Override
                            public void recordResult(String remoteIp, boolean success) {
                                newSrv.recordAuthResult(remoteIp, success);
                            }
                        },
                        this::openAndroidMicCapture,
                        st -> micStatus = st,
                        LanControlServer.TCP_PORT));
                newSrv.updateModes(lanEnabled, webEnabled, micEnabled);
                newSrv.start();
                lanServer = newSrv;
            } else {
                srv.updateModes(lanEnabled, webEnabled, micEnabled);
            }
        } else {
            if (lanServer != null) {
                lanServer.stop();
                lanServer = null;
            }
            lanStatus = "已关闭";
            webUiStatus = "已关闭";
            micStatus = "已关闭";
        }

        // 2. Manage BLE GATT + Advertising independently
        boolean bleEnabled = MainActivity.isBleEnabled(this);
        if (!bleEnabled) {
            closeGatt();
            status = "已关闭";
            return;
        }
        if (!hasBluetoothPermissions(this)) {
            closeGatt();
            status = "缺少蓝牙权限";
            return;
        }
        try {
            BluetoothAdapter adapter = bluetooth.getAdapter();
            if (adapter == null || !adapter.isEnabled()) {
                closeGatt();
                status = adapter == null ? "蓝牙不可用" : "蓝牙已关闭";
                return;
            }
            if (serviceReady && gatt.getService(SERVICE) == null) closeGatt();
            if (gatt == null) {
                openGatt();
            } else if (serviceReady && advertisingEvents == null) {
                startAdvertising(adapter);
            } else if (probeAdvertising && advertisingSet != null) {
                advertisingEvents.probe();
            }
        } catch (IllegalStateException | SecurityException error) {
            closeGatt();
            status = "蓝牙不可用";
            Log.w(TAG, "BLE health check failed", error);
        }
    }

    private void openGatt() {
        status = "正在启动 GATT";
        GattEvents events = new GattEvents();
        gattEvents = events;
        gatt = bluetooth.openGattServer(this, events);
        if (gatt == null) {
            handleGattFailure();
            return;
        }
        BluetoothGattService service = new BluetoothGattService(SERVICE, BluetoothGattService.SERVICE_TYPE_PRIMARY);
        service.addCharacteristic(new BluetoothGattCharacteristic(COMMAND,
                BluetoothGattCharacteristic.PROPERTY_WRITE | BluetoothGattCharacteristic.PROPERTY_WRITE_NO_RESPONSE,
                BluetoothGattCharacteristic.PERMISSION_WRITE));
        response = new BluetoothGattCharacteristic(RESPONSE,
                BluetoothGattCharacteristic.PROPERTY_READ | BluetoothGattCharacteristic.PROPERTY_NOTIFY,
                BluetoothGattCharacteristic.PERMISSION_READ);
        response.addDescriptor(new BluetoothGattDescriptor(CCCD,
                BluetoothGattDescriptor.PERMISSION_READ | BluetoothGattDescriptor.PERMISSION_WRITE));
        service.addCharacteristic(response);
        if (!gatt.addService(service)) {
            handleGattFailure();
            return;
        }
        worker.postDelayed(() -> {
            if (gattEvents == events && !serviceReady) handleGattFailure();
        }, START_TIMEOUT_MS);
    }

    private void handleGattFailure() {
        closeGatt();
        status = "GATT 启动失败";
    }

    private void startAdvertising(BluetoothAdapter adapter) {
        advertiser = adapter.getBluetoothLeAdvertiser();
        if (advertiser == null) {
            status = "BLE 广播不可用";
            return;
        }
        status = "正在启动广播";
        AdvertisingEvents events = new AdvertisingEvents();
        advertisingEvents = events;
        AdvertisingSetParameters parameters = new AdvertisingSetParameters.Builder()
                .setLegacyMode(true)
                .setConnectable(true)
                .setScannable(true)
                .setInterval(AdvertisingSetParameters.INTERVAL_MEDIUM)
                .build();
        advertiser.startAdvertisingSet(parameters, SERVICE_DATA, null, null, null, 0, 0, events, worker);
        worker.postDelayed(() -> {
            if (advertisingEvents == events && advertisingSet == null) advertisingLost("BLE 广播启动超时");
        }, START_TIMEOUT_MS);
    }

    private void advertisingLost(String message) {
        stopAdvertising();
        status = message;
    }

    private void stopAdvertising() {
        AdvertisingEvents previous = advertisingEvents;
        advertisingEvents = null;
        advertisingSet = null;
        BluetoothLeAdvertiser previousAdvertiser = advertiser;
        advertiser = null;
        if (previous != null) {
            try {
                previousAdvertiser.stopAdvertisingSet(previous);
            } catch (IllegalStateException | SecurityException ignored) {}
        }
    }

    private void closeGatt() {
        stopAdvertising();
        BluetoothGattServer previous = gatt;
        gatt = null;
        gattEvents = null;
        response = null;
        serviceReady = false;
        BluetoothDevice[] connectedDevices = sessions.keySet().toArray(new BluetoothDevice[0]);
        sessions.clear();
        replies.clear();
        notifying = false;
        if (previous != null) {
            for (BluetoothDevice dev : connectedDevices) {
                try {
                    previous.cancelConnection(dev);
                } catch (IllegalStateException | SecurityException ignored) {}
            }
            try {
                previous.clearServices();
            } catch (IllegalStateException | SecurityException ignored) {}
            try {
                previous.close();
            } catch (IllegalStateException | SecurityException ignored) {}
        }
    }

    private final class AdvertisingEvents extends AdvertisingSetCallback {
        private boolean awaitingDataResult;
        private long lastProbe;

        void probe() {
            long now = SystemClock.elapsedRealtime();
            if (awaitingDataResult || (lastProbe != 0 && now - lastProbe < 5_000)) return;
            lastProbe = now;
            awaitingDataResult = true;
            advertisingSet.setAdvertisingData(SERVICE_DATA);
            worker.postDelayed(() -> {
                if (advertisingEvents == this && awaitingDataResult && lastProbe == now) recoverAdvertising();
            }, START_TIMEOUT_MS);
        }

        private void recoverAdvertising() {
            advertisingLost("BLE 广播检查失败");
            checkHealth(false);
        }

        @Override
        public void onAdvertisingSetStarted(AdvertisingSet set, int txPower, int result) {
            if (advertisingEvents != this || destroyed) return;
            if (result == ADVERTISE_SUCCESS && set != null) {
                advertisingSet = set;
                status = "蓝牙广播运行中";
            } else {
                advertisingLost("BLE 广播启动失败 (" + result + ")");
            }
        }

        @Override
        public void onAdvertisingDataSet(AdvertisingSet set, int result) {
            if (advertisingEvents != this || !awaitingDataResult || destroyed) return;
            awaitingDataResult = false;
            if (result != ADVERTISE_SUCCESS) recoverAdvertising();
        }

        @Override
        public void onAdvertisingEnabled(AdvertisingSet set, boolean enable, int result) {
            if (advertisingEvents == this && (!enable || result != ADVERTISE_SUCCESS)) {
                advertisingLost("BLE 广播已停止");
            }
        }

        @Override
        public void onAdvertisingSetStopped(AdvertisingSet set) {
            if (advertisingEvents == this) advertisingLost("BLE 广播已停止");
        }
    }

    private final class GattEvents extends BluetoothGattServerCallback {
        private void dispatch(Runnable action) {
            worker.post(() -> {
                if (gattEvents != this || destroyed) return;
                try {
                    action.run();
                } catch (IllegalStateException | SecurityException error) {
                    handleGattFailure();
                    Log.w(TAG, "GATT unavailable", error);
                }
            });
        }

        @Override
        public void onServiceAdded(int result, BluetoothGattService service) {
            dispatch(() -> {
                if (!SERVICE.equals(service.getUuid()) || result != BluetoothGatt.GATT_SUCCESS) {
                    handleGattFailure();
                    return;
                }
                response = service.getCharacteristic(RESPONSE);
                serviceReady = response != null;
                checkHealth(false);
            });
        }

        @Override
        public void onConnectionStateChange(BluetoothDevice device, int result, int state) {
            dispatch(() -> {
                if (result == BluetoothGatt.GATT_SUCCESS && state == BluetoothProfile.STATE_CONNECTED) {
                    sessions.putIfAbsent(device, new Session(device));
                    if (advertisingEvents == null) checkHealth(false);
                } else if (state == BluetoothProfile.STATE_DISCONNECTED || result != BluetoothGatt.GATT_SUCCESS) {
                    removeSession(device);
                    if (advertisingEvents == null) checkHealth(false);
                }
            });
        }

        @Override
        public void onMtuChanged(BluetoothDevice device, int mtu) {
            dispatch(() -> {
                Session session = sessions.get(device);
                if (session != null) session.mtu = Math.max(23, mtu);
            });
        }

        @Override
        public void onCharacteristicReadRequest(BluetoothDevice device, int id, int offset,
                                                BluetoothGattCharacteristic characteristic) {
            dispatch(() -> {
                Session session = sessions.get(device);
                if (!RESPONSE.equals(characteristic.getUuid()) || session == null) {
                    gatt.sendResponse(device, id, BluetoothGatt.GATT_READ_NOT_PERMITTED, offset, null);
                    return;
                }
                respondToRead(session, id, offset, session.authorized ? session.lastReply : UNAUTHORIZED);
            });
        }

        @Override
        public void onCharacteristicWriteRequest(BluetoothDevice device, int id,
                BluetoothGattCharacteristic characteristic, boolean prepared, boolean needsResponse,
                int offset, byte[] value) {
            byte[] bytes = value != null ? value.clone() : new byte[0];
            dispatch(() -> {
                Session session = sessions.get(device);
                if (!COMMAND.equals(characteristic.getUuid()) || session == null) {
                    sendWriteResult(device, id, needsResponse, BluetoothGatt.GATT_WRITE_NOT_PERMITTED);
                } else {
                    acceptCommand(session, bytes, id, prepared, needsResponse, offset);
                }
            });
        }

        @Override
        public void onDescriptorReadRequest(BluetoothDevice device, int id, int offset, BluetoothGattDescriptor descriptor) {
            dispatch(() -> {
                Session session = sessions.get(device);
                if (!isResponseCCCD(descriptor) || session == null) {
                    gatt.sendResponse(device, id, BluetoothGatt.GATT_READ_NOT_PERMITTED, offset, null);
                    return;
                }
                respondToRead(session, id, offset, session.subscribed
                        ? BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
                        : BluetoothGattDescriptor.DISABLE_NOTIFICATION_VALUE);
            });
        }

        @Override
        public void onDescriptorWriteRequest(BluetoothDevice device, int id, BluetoothGattDescriptor descriptor,
                boolean prepared, boolean needsResponse, int offset, byte[] value) {
            byte[] bytes = value != null ? value.clone() : new byte[0];
            dispatch(() -> {
                Session session = sessions.get(device);
                int result = BluetoothGatt.GATT_REQUEST_NOT_SUPPORTED;
                if (session != null && isResponseCCCD(descriptor) && !prepared && offset == 0) {
                    if (Arrays.equals(bytes, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)) {
                        session.subscribed = true;
                        result = BluetoothGatt.GATT_SUCCESS;
                    } else if (Arrays.equals(bytes, BluetoothGattDescriptor.DISABLE_NOTIFICATION_VALUE)) {
                        session.subscribed = false;
                        result = BluetoothGatt.GATT_SUCCESS;
                    }
                }
                sendWriteResult(device, id, needsResponse, result);
            });
        }

        @Override
        public void onExecuteWrite(BluetoothDevice device, int id, boolean execute) {
            dispatch(() -> sendWriteResult(device, id, true, BluetoothGatt.GATT_REQUEST_NOT_SUPPORTED));
        }

        @Override
        public void onNotificationSent(BluetoothDevice device, int result) {
            dispatch(() -> {
                Reply current = replies.peek();
                if (!notifying || current == null || !current.session.device.equals(device)) return;
                worker.removeCallbacks(current.timeout);
                notifying = false;
                if (result != BluetoothGatt.GATT_SUCCESS) {
                    disconnect(current.session);
                } else {
                    if (current.sent == current.bytes.length) replies.remove();
                    sendNextNotification();
                }
            });
        }
    }

    private static boolean isResponseCCCD(BluetoothGattDescriptor descriptor) {
        return CCCD.equals(descriptor.getUuid()) && RESPONSE.equals(descriptor.getCharacteristic().getUuid());
    }

    private void respondToRead(Session session, int id, int offset, byte[] value) {
        if (offset < 0 || offset > value.length) {
            gatt.sendResponse(session.device, id, BluetoothGatt.GATT_INVALID_OFFSET, offset, null);
            return;
        }
        byte[] chunk = Arrays.copyOfRange(value, offset, Math.min(value.length, offset + session.mtu - 1));
        gatt.sendResponse(session.device, id, BluetoothGatt.GATT_SUCCESS, offset, chunk);
    }

    private void sendWriteResult(BluetoothDevice device, int id, boolean needsResponse, int result) {
        if (needsResponse) gatt.sendResponse(device, id, result, 0, null);
    }

    private void acceptCommand(Session session, byte[] bytes, int id, boolean prepared, boolean needsResponse, int offset) {
        if (prepared || offset != 0) {
            sendWriteResult(session.device, id, needsResponse, BluetoothGatt.GATT_REQUEST_NOT_SUPPORTED);
            return;
        }
        boolean complete = bytes.length > 0 && bytes[bytes.length - 1] == '\n';
        int count = bytes.length - (complete ? 1 : 0);
        if (session.input.size() + count >= MAX_COMMAND_BYTES || (count == 0 && !complete)) {
            session.input.reset();
            sendWriteResult(session.device, id, needsResponse, BluetoothGatt.GATT_INVALID_ATTRIBUTE_LENGTH);
            return;
        }
        for (int i = 0; i < count; i++) {
            int value = bytes[i] & 0xff;
            if (value < 32 || value == 127) {
                session.input.reset();
                sendWriteResult(session.device, id, needsResponse, BluetoothGatt.GATT_REQUEST_NOT_SUPPORTED);
                return;
            }
        }
        session.input.write(bytes, 0, count);
        sendWriteResult(session.device, id, needsResponse, BluetoothGatt.GATT_SUCCESS);
        if (complete) {
            byte[] line = session.input.toByteArray();
            session.input.reset();
            enqueueReply(session, execute(session, line));
        }
    }

    private byte[] execute(Session session, byte[] line) {
        boolean[] authRef = new boolean[]{session.authorized};
        byte[] out = executeLine(authRef, line);
        session.authorized = authRef[0];
        return out;
    }

    private byte[] executeLine(boolean[] authorizedRef, byte[] line) {
        int split = 0;
        while (split < line.length && line[split] != ' ') split++;
        String command = new String(line, 0, split, StandardCharsets.UTF_8);
        boolean hasArgument = split < line.length;
        byte[] argument = hasArgument ? Arrays.copyOfRange(line, split + 1, line.length) : new byte[0];
        String argStr = hasArgument ? new String(argument, StandardCharsets.UTF_8).trim() : "";

        if ("AUTH".equals(command)) {
            authorizedRef[0] = token != null && MessageDigest.isEqual(token, argument);
            return reply(command, authorizedRef[0] ? null : "unauthorized", null);
        }
        if (!authorizedRef[0]) return reply(command, "unauthorized", null);

        JSONObject state = new JSONObject();
        String error;
        try {
            switch (command) {
                case "PING":
                    error = hasArgument ? "invalid_argument" : null;
                    break;
                case "STATE":
                    error = hasArgument ? "invalid_argument" : null;
                    if (error == null) monitor.addState(state);
                    break;
                case "FULLSTATE":
                    error = hasArgument ? "invalid_argument" : null;
                    if (error == null) monitor.addFullState(state);
                    break;
                case "SOURCE": {
                    int source = parseIntStrict(argStr);
                    error = MonitorController.isSource(source) ? monitor.switchSource(source) : "invalid_argument";
                    monitor.addSource(state);
                    break;
                }
                case "VOLUME": {
                    int volume = parseIntStrict(argStr);
                    error = volume >= 0 && volume <= 100 ? monitor.setVolume(volume) : "invalid_argument";
                    monitor.addAudio(state);
                    break;
                }
                case "MUTE": {
                    if (!hasArgument) {
                        error = monitor.toggleMute();
                    } else if ("0".equals(argStr) || "1".equals(argStr)) {
                        error = monitor.setMuted("1".equals(argStr));
                    } else {
                        error = "invalid_argument";
                    }
                    monitor.addAudio(state);
                    break;
                }
                case "BACKLIGHT": {
                    int level = parseIntStrict(argStr);
                    if (level >= 1 && level <= 100) {
                        error = monitor.setBacklight(level);
                        if (error == null) state.put("backlight", level);
                    } else {
                        error = "invalid_argument";
                    }
                    break;
                }
                case "SET": {
                    String[] parts = argStr.split(" ");
                    if (parts.length != 2) {
                        error = "invalid_argument";
                    } else {
                        int val = parseIntStrict(parts[1]);
                        error = (val == Integer.MIN_VALUE) ? "invalid_argument" : monitor.setParam(parts[0], val);
                        if (error == null) {
                            state.put("key", parts[0]);
                            state.put("val", val);
                        }
                    }
                    break;
                }
                case "COLORGAINS": {
                    String[] parts = argStr.split(" ");
                    if (parts.length != 3) {
                        error = "invalid_argument";
                    } else {
                        error = monitor.setColorGains(
                                parseIntStrict(parts[0]),
                                parseIntStrict(parts[1]),
                                parseIntStrict(parts[2]));
                    }
                    break;
                }
                case "LIGHT": {
                    String[] parts = argStr.split(" ");
                    if (parts.length != 4) {
                        error = "invalid_argument";
                    } else {
                        error = monitor.setScreenLight(
                                parseIntStrict(parts[0]),
                                parseIntStrict(parts[1]),
                                parseIntStrict(parts[2]),
                                parseIntStrict(parts[3]));
                    }
                    break;
                }
                case "ATMOS": {
                    String[] parts = argStr.split(" ");
                    if (parts.length != 2) {
                        error = "invalid_argument";
                    } else {
                        error = monitor.setBackLight(
                                parseIntStrict(parts[0]),
                                parseIntStrict(parts[1]));
                    }
                    break;
                }
                case "KEY":
                    error = monitor.sendKey(argStr);
                    break;
                case "RESETPIC":
                    error = hasArgument ? "invalid_argument" : monitor.resetPictureMode();
                    break;
                case "PRESET":
                    if (!hasArgument) {
                        error = "invalid_argument";
                    } else {
                        JSONObject payload = new JSONObject(argStr);
                        error = monitor.applyPreset(payload, state);
                    }
                    break;
                default:
                    error = "unknown_command";
            }
        } catch (JSONException | RuntimeException failure) {
            Log.w(TAG, "BLE command failed: " + command, failure);
            error = "unavailable";
        }
        return reply(command, error, state);
    }

    private static int parseIntStrict(String s) {
        if (s == null || s.isEmpty() || s.length() > 6) return Integer.MIN_VALUE;
        int start = s.charAt(0) == '-' ? 1 : 0;
        if (start == s.length()) return Integer.MIN_VALUE;
        for (int i = start; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c < '0' || c > '9') return Integer.MIN_VALUE;
        }
        try {
            return Integer.parseInt(s);
        } catch (NumberFormatException e) {
            return Integer.MIN_VALUE;
        }
    }

    private static byte[] reply(String command, String error, JSONObject state) {
        JSONObject result = state == null ? new JSONObject() : state;
        try {
            result.put("ok", error == null);
            result.put("cmd", command);
            if (error != null) result.put("err", error);
        } catch (JSONException impossible) {
            throw new IllegalStateException(impossible);
        }
        return (result.toString() + "\n").getBytes(StandardCharsets.UTF_8);
    }

    private void enqueueReply(Session session, byte[] bytes) {
        session.lastReply = bytes;
        if (!session.subscribed) return;
        if (replies.size() >= MAX_PENDING_REPLIES) {
            disconnect(session);
            return;
        }
        replies.add(new Reply(session, bytes, () -> disconnect(session)));
        sendNextNotification();
    }

    private void sendNextNotification() {
        if (notifying || gatt == null) return;
        Reply current;
        while ((current = replies.peek()) != null) {
            Session session = current.session;
            if (sessions.get(session.device) != session || !session.subscribed) {
                replies.remove();
                continue;
            }
            int end = Math.min(current.bytes.length, current.sent + session.mtu - 3);
            byte[] packet = Arrays.copyOfRange(current.bytes, current.sent, end);
            int result = gatt.notifyCharacteristicChanged(session.device, response, false, packet);
            if (result == BluetoothStatusCodes.SUCCESS) {
                current.sent = end;
                current.retries = 0;
                notifying = true;
                worker.postDelayed(current.timeout, 3_000);
            } else if (++current.retries <= 3) {
                worker.postDelayed(this::sendNextNotification, 75);
            } else {
                disconnect(session);
            }
            return;
        }
    }

    private void removeSession(BluetoothDevice device) {
        Session removed = sessions.remove(device);
        Reply current = replies.peek();
        if (current != null && current.session == removed) {
            worker.removeCallbacks(current.timeout);
            notifying = false;
        }
        replies.removeIf(reply -> reply.session == removed);
        sendNextNotification();
    }

    private void disconnect(Session session) {
        if (sessions.get(session.device) != session) return;
        gatt.cancelConnection(session.device);
        removeSession(session.device);
    }
}
