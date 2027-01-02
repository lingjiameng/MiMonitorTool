package com.gprocontrol.ble;

import android.Manifest;
import android.app.Activity;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public final class MainActivity extends Activity {
    static final String SET_TOKEN = "com.gprocontrol.ble.ACTION_SET_TOKEN";
    private static final String TOKEN_KEY = "token";
    private static final String LAN_ENABLED_KEY = "lan_enabled";
    private static final String BLE_ENABLED_KEY = "ble_enabled";
    private static final String WEBUI_ENABLED_KEY = "webui_enabled";
    private static final String MIC_ENABLED_KEY = "mic_enabled";
    private static final String TOKEN_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    private static final int RANDOM_TOKEN_LEN = 10;
    private static final int REQUEST_PERMISSIONS = 1001;
    private static final int REQUEST_MIC_PERMISSION = 1002;
    private static final String[] RUNTIME_PERMISSIONS = {
            Manifest.permission.BLUETOOTH_ADVERTISE,
            Manifest.permission.BLUETOOTH_CONNECT,
            Manifest.permission.BLUETOOTH_SCAN,
            Manifest.permission.POST_NOTIFICATIONS,
    };

    private final Handler ui = new Handler(Looper.getMainLooper());
    private TextView headerBadge;
    private TextView tokenValueView;
    private TextView lanAddrValueView;
    private TextView statusView;
    private LinearLayout qrBox;
    private android.widget.ImageView qrImageView;
    private TextView qrCaptionView;
    private String lastQrUrl = "";
    private Button grantButton;
    private Button lanToggleButton;
    private Button bleToggleButton;
    private Button webToggleButton;
    private Button refreshQrButton;
    private Button micToggleButton;
    private boolean promptedPermissions;
    private boolean initialFocusSet;
    private float density = 1f;

    private final Runnable update = new Runnable() {
        @Override
        public void run() {
            refreshUi();
            ui.postDelayed(this, 1_000);
        }
    };

    private int dp(int value) {
        return Math.round(value * density);
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        density = getResources().getDisplayMetrics().density;

        // Ensure a per-device random token is generated on first launch
        token(this);

        boolean landscape = getResources().getConfiguration().orientation == Configuration.ORIENTATION_LANDSCAPE
                || getResources().getDisplayMetrics().widthPixels >= getResources().getDisplayMetrics().heightPixels;

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(32), dp(22), dp(32), dp(22));
        root.setBackgroundColor(Color.parseColor("#11141A"));
        root.setClipChildren(false);
        root.setClipToPadding(false);

        // Header bar
        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams headerLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        headerLp.bottomMargin = dp(18);
        header.setLayoutParams(headerLp);

        LinearLayout titleBox = new LinearLayout(this);
        titleBox.setOrientation(LinearLayout.VERTICAL);
        titleBox.setLayoutParams(new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        TextView title = new TextView(this);
        title.setText("GProControl 伴侣服务");
        title.setTextSize(24);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setTextColor(Color.WHITE);
        titleBox.addView(title);

        TextView subtitle = new TextView(this);
        subtitle.setText(resolveModelHeader());
        subtitle.setTextSize(13);
        subtitle.setTextColor(Color.parseColor("#8B95A5"));
        titleBox.addView(subtitle);
        header.addView(titleBox);

        headerBadge = new TextView(this);
        headerBadge.setTextSize(13);
        headerBadge.setTypeface(Typeface.DEFAULT_BOLD);
        headerBadge.setPadding(dp(12), dp(6), dp(12), dp(6));
        header.addView(headerBadge);
        root.addView(header);

        // Main body: two-column dashboard on landscape, stacked on portrait
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(landscape ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        body.setClipChildren(false);
        body.setClipToPadding(false);
        body.setLayoutParams(new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));

        // Left column: Pairing Token + LAN address + Service status cards
        LinearLayout leftCol = new LinearLayout(this);
        leftCol.setOrientation(LinearLayout.VERTICAL);
        if (landscape) {
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1.05f);
            lp.rightMargin = dp(24);
            leftCol.setLayoutParams(lp);
        } else {
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            lp.bottomMargin = dp(16);
            leftCol.setLayoutParams(lp);
        }

        // Card 1: Pairing credentials + QR code side-by-side in landscape
        LinearLayout credCard = makeCard(dp(12));
        LinearLayout credRow = new LinearLayout(this);
        credRow.setOrientation(landscape ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        credRow.setGravity(Gravity.CENTER_VERTICAL);

        LinearLayout credText = new LinearLayout(this);
        credText.setOrientation(LinearLayout.VERTICAL);
        if (landscape) {
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
            lp.rightMargin = dp(14);
            credText.setLayoutParams(lp);
        } else {
            credText.setLayoutParams(new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        }

        TextView tokenLabel = makeSectionLabel("配对 Token（桌面端 / 手动登录）");
        credText.addView(tokenLabel);

        tokenValueView = new TextView(this);
        tokenValueView.setTextSize(26);
        tokenValueView.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        tokenValueView.setLetterSpacing(0.1f);
        tokenValueView.setTextColor(Color.parseColor("#60A5FA"));
        tokenValueView.setPadding(0, dp(4), 0, dp(10));
        credText.addView(tokenValueView);

        TextView lanLabel = makeSectionLabel("局域网 / 手机网页地址");
        credText.addView(lanLabel);

        lanAddrValueView = new TextView(this);
        lanAddrValueView.setTextSize(15);
        lanAddrValueView.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        lanAddrValueView.setTextColor(Color.parseColor("#E2E8F0"));
        lanAddrValueView.setPadding(0, dp(3), 0, 0);
        credText.addView(lanAddrValueView);
        credRow.addView(credText);

        qrBox = new LinearLayout(this);
        qrBox.setOrientation(LinearLayout.VERTICAL);
        qrBox.setGravity(Gravity.CENTER_HORIZONTAL);
        if (!landscape) {
            LinearLayout.LayoutParams qLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            qLp.topMargin = dp(12);
            qrBox.setLayoutParams(qLp);
        }

        android.widget.FrameLayout qrFrame = new android.widget.FrameLayout(this);
        qrFrame.setPadding(dp(4), dp(4), dp(4), dp(4));
        GradientDrawable qrBg = new GradientDrawable();
        qrBg.setCornerRadius(dp(10));
        qrBg.setColor(Color.WHITE);
        qrFrame.setBackground(qrBg);

        qrImageView = new android.widget.ImageView(this);
        qrImageView.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);
        qrImageView.setContentDescription("手机扫码免输 Token 登录二维码");
        qrFrame.addView(qrImageView, new android.widget.FrameLayout.LayoutParams(dp(136), dp(136)));
        qrBox.addView(qrFrame);

        qrCaptionView = new TextView(this);
        qrCaptionView.setTextSize(11);
        qrCaptionView.setTextColor(Color.parseColor("#94A3B8"));
        qrCaptionView.setGravity(Gravity.CENTER);
        qrCaptionView.setPadding(0, dp(5), 0, 0);
        qrBox.addView(qrCaptionView);
        credRow.addView(qrBox);

        credCard.addView(credRow);
        leftCol.addView(credCard);

        // Card 2: Live service status
        LinearLayout statusCard = makeCard(0);
        TextView statusTitle = makeSectionLabel("运行状态");
        statusTitle.setPadding(0, 0, 0, dp(6));
        statusCard.addView(statusTitle);

        statusView = new TextView(this);
        statusView.setTextSize(13);
        statusView.setLineSpacing(dp(4), 1.0f);
        statusView.setTextColor(Color.parseColor("#CBD5E1"));
        statusCard.addView(statusView);
        leftCol.addView(statusCard);

        body.addView(leftCol);

        // Right column: Remote-friendly action buttons
        LinearLayout rightCol = new LinearLayout(this);
        rightCol.setOrientation(LinearLayout.VERTICAL);
        rightCol.setClipChildren(false);
        rightCol.setClipToPadding(false);
        if (landscape) {
            rightCol.setLayoutParams(new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1.0f));
        } else {
            rightCol.setLayoutParams(new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        }

        TextView actionHeader = makeSectionLabel("遥控器操作（方向键移动，确定键执行）");
        actionHeader.setPadding(dp(2), 0, 0, dp(10));
        rightCol.addView(actionHeader);

        grantButton = makeRemoteButton("授权蓝牙与通知权限", dp(10), true, v -> requestMissingPermissions());
        rightCol.addView(grantButton);

        // 2-column row: LAN desktop toggle | BLE toggle
        LinearLayout toggleRow = makeButtonRow(dp(10));
        lanToggleButton = makeGridButton("局域网控制", true, v -> {
            setLanEnabled(this, !isLanEnabled(this));
            BleControlService.requestCheck(this);
            refreshUi();
        });
        bleToggleButton = makeGridButton("蓝牙控制", false, v -> {
            setBleEnabled(this, !isBleEnabled(this));
            BleControlService.requestCheck(this);
            refreshUi();
        });
        toggleRow.addView(lanToggleButton);
        toggleRow.addView(bleToggleButton);
        rightCol.addView(toggleRow);

        // 2-column row 2: Mobile WebUI toggle | Far-field Mic stream toggle
        LinearLayout webRow = makeButtonRow(dp(10));
        webToggleButton = makeGridButton("手机网页控制", true, v -> {
            boolean next = !isWebUiEnabled(this);
            setWebUiEnabled(this, next);
            if (!next) BleControlService.pairingCodes.invalidate();
            BleControlService.requestCheck(this);
            refreshUi();
        });
        micToggleButton = makeGridButton("麦克风推流", false, v -> {
            boolean next = !isMicEnabled(this);
            setMicEnabled(this, next);
            if (next && !BleControlService.hasRecordAudioPermission(this)) {
                Toast.makeText(this, "请在弹窗中选择「仅在使用该应用时允许」（切勿选「仅这一次」）", Toast.LENGTH_LONG).show();
                requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO}, REQUEST_MIC_PERMISSION);
            }
            BleControlService.requestCheck(this);
            refreshUi();
        });
        webRow.addView(webToggleButton);
        webRow.addView(micToggleButton);
        rightCol.addView(webRow);

        // 2-column row 3: Refresh QR code | Reset token
        LinearLayout tokenRow = makeButtonRow(dp(10));
        refreshQrButton = makeGridButton("刷新扫码二维码", true, v -> {
            BleControlService.pairingCodes.forceRefresh(android.os.SystemClock.elapsedRealtime());
            lastQrUrl = "";
            Toast.makeText(this, "已刷新一次性扫码配对码", Toast.LENGTH_SHORT).show();
            refreshUi();
        });
        Button resetTokenBtn = makeGridButton("重新生成随机 Token", false, v -> {
            String next = resetToken(this);
            lastQrUrl = "";
            Toast.makeText(this, "已生成新 Token，已配对手机需重扫/重登：" + next, Toast.LENGTH_LONG).show();
            refreshUi();
        });
        tokenRow.addView(refreshQrButton);
        tokenRow.addView(resetTokenBtn);
        rightCol.addView(tokenRow);

        // 2-column row 4: System settings
        LinearLayout sysRow = makeButtonRow(dp(10));
        sysRow.addView(makeGridButton("打开无障碍设置", true, v -> openAccessibilitySettings()));
        sysRow.addView(makeGridButton("打开电池优化设置", false, v -> openBatterySettings()));
        rightCol.addView(sysRow);

        // Full-width row 5: Restart/Check service
        rightCol.addView(makeRemoteButton("重新检测并启动服务", 0, false, v -> {
            BleControlService.requestCheck(this);
            Toast.makeText(this, "已触发服务自检", Toast.LENGTH_SHORT).show();
            refreshUi();
        }));

        body.addView(rightCol);
        root.addView(body);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(Color.parseColor("#11141A"));
        scroll.setClipChildren(false);
        scroll.setClipToPadding(false);
        scroll.addView(root);
        setContentView(scroll);
    }

    private String resolveModelHeader() {
        String name = null;
        try {
            name = Settings.Global.getString(getContentResolver(), "device_name");
        } catch (RuntimeException ignored) {}
        if (name == null || name.trim().isEmpty()) name = Build.MODEL;
        if (name == null || name.trim().isEmpty()) name = "小米显示器";
        String ver = "";
        try {
            ver = " · v" + getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception ignored) {}
        return name.trim() + ver;
    }

    private LinearLayout makeCard(int bottomMargin) {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(18), dp(14), dp(18), dp(14));
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(12));
        bg.setColor(Color.parseColor("#1B202B"));
        bg.setStroke(dp(1), Color.parseColor("#2A3242"));
        card.setBackground(bg);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = bottomMargin;
        card.setLayoutParams(lp);
        return card;
    }

    private TextView makeSectionLabel(String text) {
        TextView tv = new TextView(this);
        tv.setText(text);
        tv.setTextSize(12);
        tv.setTextColor(Color.parseColor("#94A3B8"));
        return tv;
    }

    private LinearLayout makeButtonRow(int bottomMargin) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setBaselineAligned(false);
        row.setClipChildren(false);
        row.setClipToPadding(false);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = bottomMargin;
        row.setLayoutParams(lp);
        return row;
    }

    private StateListDrawable makeButtonBackground(boolean warningStyle) {
        GradientDrawable normal = new GradientDrawable();
        normal.setCornerRadius(dp(10));
        normal.setColor(Color.parseColor(warningStyle ? "#452709" : "#222836"));
        normal.setStroke(dp(1), Color.parseColor(warningStyle ? "#92400E" : "#374151"));

        GradientDrawable focused = new GradientDrawable();
        focused.setCornerRadius(dp(10));
        focused.setColor(Color.parseColor(warningStyle ? "#D97706" : "#1D6FE2"));
        focused.setStroke(dp(3), Color.parseColor(warningStyle ? "#FDE68A" : "#93D5FF"));

        GradientDrawable pressed = new GradientDrawable();
        pressed.setCornerRadius(dp(10));
        pressed.setColor(Color.parseColor(warningStyle ? "#B45309" : "#1557B0"));
        pressed.setStroke(dp(3), Color.WHITE);

        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed}, pressed);
        states.addState(new int[]{android.R.attr.state_focused}, focused);
        states.addState(new int[]{android.R.attr.state_selected}, focused);
        states.addState(new int[]{}, normal);
        return states;
    }

    private void styleRemoteButton(Button button, boolean warningStyle) {
        button.setAllCaps(false);
        button.setTextSize(15);
        button.setTextColor(Color.parseColor("#E2E8F0"));
        button.setGravity(Gravity.CENTER);
        button.setPadding(dp(14), dp(12), dp(14), dp(12));
        button.setMinHeight(dp(52));
        button.setBackground(makeButtonBackground(warningStyle));
        button.setStateListAnimator(null);
        button.setFocusable(true);
        button.setFocusableInTouchMode(false);
        button.setOnFocusChangeListener((v, hasFocus) -> {
            Button b = (Button) v;
            b.setTextColor(hasFocus ? Color.WHITE : Color.parseColor("#E2E8F0"));
            b.setTypeface(hasFocus ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
            b.animate()
                    .scaleX(hasFocus ? 1.03f : 1.0f)
                    .scaleY(hasFocus ? 1.03f : 1.0f)
                    .setDuration(100)
                    .start();
            b.setElevation(hasFocus ? dp(8) : 0f);
        });
    }

    private Button makeRemoteButton(String label, int bottomGap, boolean warningStyle, View.OnClickListener listener) {
        Button button = new Button(this);
        button.setText(label);
        styleRemoteButton(button, warningStyle);
        button.setOnClickListener(listener);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        params.bottomMargin = bottomGap;
        button.setLayoutParams(params);
        return button;
    }

    private Button makeGridButton(String label, boolean isLeft, View.OnClickListener listener) {
        Button button = new Button(this);
        button.setText(label);
        styleRemoteButton(button, false);
        button.setOnClickListener(listener);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.MATCH_PARENT, 1f);
        if (isLeft) params.rightMargin = dp(10);
        button.setLayoutParams(params);
        return button;
    }

    @Override
    protected void onStart() {
        super.onStart();
        if (isBleEnabled(this) && !BleControlService.hasBluetoothPermissions(this)) {
            if (!promptedPermissions) {
                promptedPermissions = true;
                requestMissingPermissions();
            }
        }
        BleControlService.requestCheck(this);
        refreshUi();
        if (!initialFocusSet) {
            initialFocusSet = true;
            View first = (grantButton != null && grantButton.getVisibility() == View.VISIBLE)
                    ? grantButton : lanToggleButton;
            if (first != null) first.post(first::requestFocus);
        }
        ui.post(update);
    }

    @Override
    protected void onStop() {
        ui.removeCallbacks(update);
        super.onStop();
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQUEST_MIC_PERMISSION) {
            if (!BleControlService.hasRecordAudioPermission(this)) {
                if (!shouldShowRequestPermissionRationale(Manifest.permission.RECORD_AUDIO)) {
                    Toast.makeText(this, "系统已不再弹窗，请在应用权限中将「麦克风」设为「仅在使用中允许」", Toast.LENGTH_LONG).show();
                    tryStartActivity(new Intent(
                            Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                            Uri.parse("package:" + getPackageName())));
                } else {
                    Toast.makeText(this, "未授予录音权限，请重新点击并选择「仅在使用该应用时允许」", Toast.LENGTH_LONG).show();
                }
            }
            BleControlService.requestCheck(this);
            refreshUi();
            return;
        }
        if (requestCode != REQUEST_PERMISSIONS) return;
        if (BleControlService.hasBluetoothPermissions(this)) {
            BleControlService.requestCheck(this);
        } else {
            Toast.makeText(this, "未授予蓝牙权限，仅局域网控制可用", Toast.LENGTH_LONG).show();
            BleControlService.requestCheck(this);
        }
        refreshUi();
    }

    private void requestMissingPermissions() {
        List<String> missing = new ArrayList<>();
        for (String permission : RUNTIME_PERMISSIONS) {
            if (checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
                missing.add(permission);
            }
        }
        if (missing.isEmpty()) {
            BleControlService.requestCheck(this);
            refreshUi();
            return;
        }
        requestPermissions(missing.toArray(new String[0]), REQUEST_PERMISSIONS);
    }

    private void openAccessibilitySettings() {
        if (!tryStartActivity(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS))) {
            Toast.makeText(this, "当前系统未提供无障碍设置入口，可使用桌面端一键部署启用", Toast.LENGTH_LONG).show();
        }
    }

    private void openBatterySettings() {
        Intent direct = new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
                Uri.parse("package:" + getPackageName()));
        if (tryStartActivity(direct)) return;
        if (!tryStartActivity(new Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS))) {
            Toast.makeText(this, "当前系统未提供电池优化设置入口", Toast.LENGTH_LONG).show();
        }
    }

    private boolean tryStartActivity(Intent intent) {
        try {
            startActivity(intent);
            return true;
        } catch (RuntimeException error) {
            return false;
        }
    }

    private android.graphics.Bitmap renderQrBitmap(String text, int targetPx) {
        boolean[][] matrix = QrCode.encode(text);
        int n = matrix.length;
        int border = 4;
        int total = n + border * 2;
        int scale = Math.max(1, targetPx / total);
        int imgSize = total * scale;
        int[] pixels = new int[imgSize * imgSize];
        java.util.Arrays.fill(pixels, Color.WHITE);
        for (int r = 0; r < n; r++) {
            for (int c = 0; c < n; c++) {
                if (!matrix[r][c]) continue;
                int y0 = (r + border) * scale;
                int x0 = (c + border) * scale;
                for (int dy = 0; dy < scale; dy++) {
                    int rowOff = (y0 + dy) * imgSize + x0;
                    for (int dx = 0; dx < scale; dx++) {
                        pixels[rowOff + dx] = Color.BLACK;
                    }
                }
            }
        }
        return android.graphics.Bitmap.createBitmap(pixels, imgSize, imgSize, android.graphics.Bitmap.Config.ARGB_8888);
    }

    private void refreshUi() {
        boolean btReady = BleControlService.hasBluetoothPermissions(this);
        boolean micReady = BleControlService.hasRecordAudioPermission(this);
        boolean lanOn = isLanEnabled(this);
        boolean webOn = isWebUiEnabled(this);
        boolean micOn = isMicEnabled(this);
        boolean bleOn = isBleEnabled(this);
        boolean accEnabled = isAccessibilityEnabled();
        boolean batteryExempt = isBatteryOptimizationIgnored();

        grantButton.setVisibility((!bleOn || btReady) ? View.GONE : View.VISIBLE);
        lanToggleButton.setText(lanOn ? "局域网控制\n● 已开启" : "局域网控制\n○ 已关闭");
        bleToggleButton.setText(bleOn ? "蓝牙控制\n● 已开启" : "蓝牙控制\n○ 已关闭");
        webToggleButton.setText(webOn ? "手机网页控制\n● 已开启" : "手机网页控制\n○ 已关闭");
        micToggleButton.setText(micOn
                ? (micReady ? "麦克风推流\n● 已开启" : "麦克风推流\n● 缺少录音权限")
                : "麦克风推流\n○ 已关闭");
        refreshQrButton.setEnabled(webOn);
        refreshQrButton.setAlpha(webOn ? 1.0f : 0.45f);

        tokenValueView.setText(token(this));
        String ip = getLocalIpv4();
        boolean hasIp = ip != null && !ip.isEmpty();
        lanAddrValueView.setText(hasIp
                ? ("http://" + ip + ":" + LanControlServer.TCP_PORT)
                : "未获取到局域网 IP");

        if (webOn && hasIp) {
            long now = android.os.SystemClock.elapsedRealtime();
            String code = BleControlService.pairingCodes.getOrCreate(now);
            int remain = BleControlService.pairingCodes.remainingSeconds(now);
            String pairUrl = "http://" + ip + ":" + LanControlServer.TCP_PORT + "/#pair=" + code;
            if (!pairUrl.equals(lastQrUrl)) {
                try {
                    qrImageView.setImageBitmap(renderQrBitmap(pairUrl, dp(136)));
                    lastQrUrl = pairUrl;
                } catch (IllegalArgumentException ignored) {
                    qrBox.setVisibility(View.GONE);
                }
            }
            qrBox.setVisibility(View.VISIBLE);
            qrCaptionView.setText(String.format(java.util.Locale.ROOT,
                    "扫码免输 Token · %d:%02d", remain / 60, remain % 60));
        } else {
            qrBox.setVisibility(View.GONE);
            lastQrUrl = "";
        }

        // Header badge
        boolean anyRunning = lanOn || webOn || micOn || (bleOn && btReady);
        GradientDrawable badgeBg = new GradientDrawable();
        badgeBg.setCornerRadius(dp(99));
        badgeBg.setColor(Color.parseColor(anyRunning ? "#123524" : "#372125"));
        headerBadge.setBackground(badgeBg);
        headerBadge.setTextColor(Color.parseColor(anyRunning ? "#6EE7B7" : "#FCA5A5"));
        if (!anyRunning) {
            headerBadge.setText("○ 服务已全部关闭");
        } else {
            List<String> parts = new ArrayList<>();
            if (lanOn) parts.add("局域网");
            if (webOn) parts.add("网页");
            if (micOn) parts.add("麦克风");
            if (bleOn && btReady) parts.add("蓝牙");
            headerBadge.setText("● " + String.join(" + ", parts) + "运行中");
        }

        StringBuilder sb = new StringBuilder();
        sb.append("桌面局域网：").append(BleControlService.lanStatus).append('\n');
        sb.append("手机网页端：").append(BleControlService.webUiStatus).append('\n');
        sb.append("麦克风推流：").append(BleControlService.micStatus);
        if (micOn && !micReady) sb.append("（缺少录音权限）");
        sb.append('\n');
        sb.append("蓝牙服务：").append(BleControlService.status)
                .append(btReady ? "（已授权）" : "（未授权，仅影响蓝牙）").append('\n');
        boolean canSelfHealAcc = checkSelfPermission(Manifest.permission.WRITE_SECURE_SETTINGS)
                == PackageManager.PERMISSION_GRANTED;
        String accText = !accEnabled ? "未开启（建议开启）"
                : (KeepAliveAccessibilityService.isConnected() ? "已开启"
                : (canSelfHealAcc ? "重连中" : "未连接"));
        sb.append("无障碍保活：").append(accText).append('\n');
        sb.append("电池优化：").append(batteryExempt ? "已忽略省电限制" : "默认（可选）");
        statusView.setText(sb.toString());
    }

    private boolean isAccessibilityEnabled() {
        String enabled = Settings.Secure.getString(getContentResolver(), Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES);
        if (enabled == null || enabled.isEmpty()) return false;
        String pkg = getPackageName();
        String shortName = pkg + "/.KeepAliveAccessibilityService";
        String fullName = pkg + "/" + pkg + ".KeepAliveAccessibilityService";
        for (String item : enabled.split(":")) {
            if (shortName.equals(item) || fullName.equals(item)) return true;
        }
        return false;
    }

    private boolean isBatteryOptimizationIgnored() {
        PowerManager pm = getSystemService(PowerManager.class);
        return pm != null && pm.isIgnoringBatteryOptimizations(getPackageName());
    }

    static String getLocalIpv4() {
        try {
            String fallback = null;
            for (NetworkInterface nif : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!nif.isUp() || nif.isLoopback()) continue;
                for (InetAddress addr : Collections.list(nif.getInetAddresses())) {
                    if (addr instanceof Inet4Address && !addr.isLoopbackAddress() && addr.isSiteLocalAddress()) {
                        String ip = addr.getHostAddress();
                        String name = nif.getName();
                        if (name != null && (name.startsWith("wlan") || name.startsWith("eth"))) {
                            return ip;
                        }
                        if (fallback == null) fallback = ip;
                    }
                }
            }
            return fallback;
        } catch (Exception ignored) {
            return null;
        }
    }

    static String generateRandomToken() {
        SecureRandom rng = new SecureRandom();
        StringBuilder sb = new StringBuilder(RANDOM_TOKEN_LEN);
        for (int i = 0; i < RANDOM_TOKEN_LEN; i++) {
            sb.append(TOKEN_ALPHABET.charAt(rng.nextInt(TOKEN_ALPHABET.length())));
        }
        return sb.toString();
    }

    static synchronized String token(Context context) {
        SharedPreferences prefs = preferences(context);
        String existing = prefs.getString(TOKEN_KEY, null);
        if (existing != null && !existing.isEmpty()) return existing;
        String generated = generateRandomToken();
        prefs.edit().putString(TOKEN_KEY, generated).commit();
        return generated;
    }

    static synchronized String resetToken(Context context) {
        String generated = generateRandomToken();
        preferences(context).edit().putString(TOKEN_KEY, generated).commit();
        BleControlService.pairingCodes.invalidate();
        BleControlService.requestCheck(context);
        return generated;
    }

    static boolean isLanEnabled(Context context) {
        return preferences(context).getBoolean(LAN_ENABLED_KEY, true);
    }

    static void setLanEnabled(Context context, boolean enabled) {
        preferences(context).edit().putBoolean(LAN_ENABLED_KEY, enabled).commit();
    }

    static boolean isBleEnabled(Context context) {
        return preferences(context).getBoolean(BLE_ENABLED_KEY, true);
    }

    static void setBleEnabled(Context context, boolean enabled) {
        preferences(context).edit().putBoolean(BLE_ENABLED_KEY, enabled).commit();
    }

    static boolean isWebUiEnabled(Context context) {
        return preferences(context).getBoolean(WEBUI_ENABLED_KEY, true);
    }

    static void setWebUiEnabled(Context context, boolean enabled) {
        preferences(context).edit().putBoolean(WEBUI_ENABLED_KEY, enabled).commit();
    }

    static boolean isMicEnabled(Context context) {
        return preferences(context).getBoolean(MIC_ENABLED_KEY, false);
    }

    static void setMicEnabled(Context context, boolean enabled) {
        preferences(context).edit().putBoolean(MIC_ENABLED_KEY, enabled).commit();
    }

    private static SharedPreferences preferences(Context context) {
        return context.createDeviceProtectedStorageContext()
                .getSharedPreferences("ble_control", Context.MODE_PRIVATE);
    }

    public static final class TokenReceiver extends BroadcastReceiver {
        @Override
        public void onReceive(Context context, Intent intent) {
            if (!SET_TOKEN.equals(intent.getAction())) return;
            String token = decodeToken(intent.getStringExtra("token_hex"));
            if (token == null || !preferences(context).edit().putString(TOKEN_KEY, token).commit()) {
                setResultCode(Activity.RESULT_CANCELED);
                return;
            }
            if (intent.hasExtra("lan_enabled")) {
                setLanEnabled(context, intent.getBooleanExtra("lan_enabled", true));
            }
            if (intent.hasExtra("ble_enabled")) {
                setBleEnabled(context, intent.getBooleanExtra("ble_enabled", true));
            }
            if (intent.hasExtra("webui_enabled")) {
                setWebUiEnabled(context, intent.getBooleanExtra("webui_enabled", true));
            }
            BleControlService.pairingCodes.invalidate();
            BleControlService.requestCheck(context);
            setResultCode(Activity.RESULT_OK);
        }

        private static String decodeToken(String hex) {
            if (hex == null || hex.length() < 2 || hex.length() > 226 || hex.length() % 2 != 0) return null;
            byte[] bytes = new byte[hex.length() / 2];
            for (int i = 0; i < bytes.length; i++) {
                int high = Character.digit(hex.charAt(i * 2), 16);
                int low = Character.digit(hex.charAt(i * 2 + 1), 16);
                if (high < 0 || low < 0) return null;
                int value = (high << 4) | low;
                if (value < 32 || value == 127) return null;
                bytes[i] = (byte) value;
            }
            return new String(bytes, StandardCharsets.UTF_8);
        }
    }
}
