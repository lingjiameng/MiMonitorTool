package com.gprocontrol.ble;

import android.accessibilityservice.AccessibilityService;
import android.content.Intent;
import android.view.accessibility.AccessibilityEvent;

public final class KeepAliveAccessibilityService extends AccessibilityService {
    private static volatile boolean connected;

    static boolean isConnected() {
        return connected;
    }

    @Override
    protected void onServiceConnected() {
        connected = true;
        BleControlService.requestCheck(this);
        BootReceiver.scheduleCheck(this);
    }

    @Override
    public boolean onUnbind(Intent intent) {
        connected = false;
        return super.onUnbind(intent);
    }

    @Override
    public void onDestroy() {
        connected = false;
        super.onDestroy();
    }

    @Override
    public void onAccessibilityEvent(AccessibilityEvent event) {}

    @Override
    public void onInterrupt() {}
}
