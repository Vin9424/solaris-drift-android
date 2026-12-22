package com.novaengine.app;

import android.annotation.SuppressLint;
import android.app.AlertDialog;
import android.app.NativeActivity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import android.view.Display;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.File;

public class NovaActivity extends NativeActivity {
    static {
        System.loadLibrary("nova_engine");
    }

    private static final int CTRL_LEFT = 0;
    private static final int CTRL_RIGHT = 1;
    private static final int CTRL_GAS = 2;
    private static final int CTRL_BRAKE = 3;
    private static final int CTRL_BOOST = 4;
    private static final int CTRL_DRIFT = 5;

    private final Handler uiHandler = new Handler(Looper.getMainLooper());
    private PowerManager powerManager;
    private PowerManager.OnThermalStatusChangedListener thermalListener;

    private Button playBtn;
    private View driveControlsLeft;
    private View driveControlsRight;
    private Button camBtn;
    private Button wxBtn;
    private Button sfxBtn;
    private Button qualityBtn;

    private native void nativeOnTrimMemory(int trimLevel);
    private native void nativeOnThermalStatus(int status);
    private native void nativeSetDeviceMetrics(float refreshRateHz, float densityDpi, int sdkLevel);
    private native void nativeSetStoragePaths(String internalPath, String externalPath);

    private native void nativeStartGame();
    private native void nativeRestartGame();
    private native void nativeSetDriveControl(int controlId, boolean pressed);
    private native void nativeCycleQualityPreset();
    private native void nativeCycleCameraMode();
    private native void nativeCycleWeather();
    private native void nativeToggleMute();
    private native void nativeToggleDebugHud();

    private native String nativeGetQualityLabel();
    private native String nativeGetCameraLabel();
    private native String nativeGetWeatherLabel();
    private native boolean nativeIsMuted();
    private native int nativeGetGamePhase();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        if (!hasVulkanSupport()) {
            new AlertDialog.Builder(this)
                .setTitle("Vulkan Not Supported")
                .setMessage("SOLARIS DRIFT (NOVA Engine) requires a device with Vulkan 1.0+ GPU support.")
                .setCancelable(false)
                .setPositiveButton("Exit", (d, w) -> finish())
                .show();
            return;
        }

        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        enableImmersiveFullscreen();
        reportDeviceInfo();
        registerThermalListener();
        attachGameOverlay();
    }

    private boolean hasVulkanSupport() {
        PackageManager pm = getPackageManager();
        return pm.hasSystemFeature(PackageManager.FEATURE_VULKAN_HARDWARE_LEVEL, 0);
    }

    @SuppressWarnings("deprecation")
    private void enableImmersiveFullscreen() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode =
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        }

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
                controller.setSystemBarsBehavior(
                    WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            View decor = getWindow().getDecorView();
            decor.setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_FULLSCREEN);
        }
    }

    @SuppressWarnings("deprecation")
    private void reportDeviceInfo() {
        Display display = Build.VERSION.SDK_INT >= Build.VERSION_CODES.R
            ? getDisplay()
            : getWindowManager().getDefaultDisplay();
        float refreshRate = display != null ? display.getRefreshRate() : 60.0f;

        DisplayMetrics metrics = getResources().getDisplayMetrics();
        nativeSetDeviceMetrics(refreshRate, metrics.densityDpi, Build.VERSION.SDK_INT);

        File internalDir = getFilesDir();
        File externalDir = getExternalFilesDir(null);
        nativeSetStoragePaths(
            internalDir != null ? internalDir.getAbsolutePath() : "",
            externalDir != null ? externalDir.getAbsolutePath() : "");
    }

    private void registerThermalListener() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            powerManager = (PowerManager) getSystemService(Context.POWER_SERVICE);
            if (powerManager != null) {
                nativeOnThermalStatus(powerManager.getCurrentThermalStatus());
                thermalListener = status -> nativeOnThermalStatus(status);
                powerManager.addThermalStatusListener(thermalListener);
            }
        }
    }

    private int dp(int value) {
        return Math.round(TypedValue.applyDimension(
            TypedValue.COMPLEX_UNIT_DIP, value, getResources().getDisplayMetrics()));
    }

    private GradientDrawable makeBg(int fillColor, int strokeColor, int radiusDp, int strokeDp) {
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(fillColor);
        bg.setCornerRadius(dp(radiusDp));
        bg.setStroke(dp(strokeDp), strokeColor);
        return bg;
    }

    private Button makePillButton(String label, View.OnClickListener listener) {
        Button btn = new Button(this);
        btn.setText(label);
        btn.setTextColor(Color.rgb(232, 245, 255));
        btn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10);
        btn.setTypeface(Typeface.DEFAULT_BOLD);
        btn.setAllCaps(true);
        btn.setMinWidth(0);
        btn.setMinimumWidth(0);
        btn.setMinHeight(0);
        btn.setMinimumHeight(0);
        btn.setPadding(dp(8), dp(5), dp(8), dp(5));
        btn.setBackground(makeBg(Color.argb(175, 8, 16, 28), Color.argb(170, 42, 198, 248), 6, 1));

        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = dp(5);
        btn.setLayoutParams(lp);
        btn.setOnClickListener(listener);
        return btn;
    }

    @SuppressLint("ClickableViewAccessibility")
    private TextView makeDrivePad(String label, int widthDp, int heightDp, int accentRgb, int controlId) {
        TextView pad = new TextView(this);
        pad.setText(label);
        pad.setTextColor(Color.rgb(240, 248, 255));
        pad.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        pad.setTypeface(Typeface.DEFAULT_BOLD);
        pad.setGravity(Gravity.CENTER);

        final int idleFill = Color.argb(145, 10, 20, 34);
        final int activeFill = Color.argb(225, Color.red(accentRgb), Color.green(accentRgb), Color.blue(accentRgb));
        final int stroke = Color.argb(215, Color.red(accentRgb), Color.green(accentRgb), Color.blue(accentRgb));
        pad.setBackground(makeBg(idleFill, stroke, 12, 2));

        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(dp(widthDp), dp(heightDp));
        lp.setMargins(dp(5), dp(5), dp(5), dp(5));
        pad.setLayoutParams(lp);

        pad.setOnTouchListener((v, event) -> {
            int act = event.getActionMasked();
            if (act == MotionEvent.ACTION_DOWN || act == MotionEvent.ACTION_POINTER_DOWN) {
                nativeSetDriveControl(controlId, true);
                pad.setBackground(makeBg(activeFill, Color.WHITE, 12, 2));
                return true;
            } else if (act == MotionEvent.ACTION_UP || act == MotionEvent.ACTION_POINTER_UP ||
                       act == MotionEvent.ACTION_CANCEL) {
                nativeSetDriveControl(controlId, false);
                pad.setBackground(makeBg(idleFill, stroke, 12, 2));
                return true;
            }
            return true;
        });
        return pad;
    }

    private void refreshOverlayState() {
        int phase = nativeGetGamePhase();
        boolean onTitle = (phase == 0);
        if (playBtn != null) playBtn.setVisibility(onTitle ? View.VISIBLE : View.GONE);
        if (driveControlsLeft != null) driveControlsLeft.setVisibility(onTitle ? View.GONE : View.VISIBLE);
        if (driveControlsRight != null) driveControlsRight.setVisibility(onTitle ? View.GONE : View.VISIBLE);

        if (camBtn != null) camBtn.setText(nativeGetCameraLabel());
        if (wxBtn != null) wxBtn.setText(nativeGetWeatherLabel());
        if (sfxBtn != null) sfxBtn.setText(nativeIsMuted() ? "MUTE" : "SFX");
        if (qualityBtn != null) qualityBtn.setText("Q:" + nativeGetQualityLabel());
    }

    private void attachGameOverlay() {
        FrameLayout root = new FrameLayout(this);

        // 1. Top-Right Utility Pills (every button triggers a real native engine action)
        LinearLayout topBar = new LinearLayout(this);
        topBar.setOrientation(LinearLayout.HORIZONTAL);
        topBar.setGravity(Gravity.CENTER_VERTICAL);

        camBtn = makePillButton("CHASE", v -> {
            nativeCycleCameraMode();
            uiHandler.postDelayed(this::refreshOverlayState, 60);
        });
        wxBtn = makePillButton("SUN", v -> {
            nativeCycleWeather();
            uiHandler.postDelayed(this::refreshOverlayState, 60);
        });
        sfxBtn = makePillButton("SFX", v -> {
            nativeToggleMute();
            uiHandler.postDelayed(this::refreshOverlayState, 60);
        });
        qualityBtn = makePillButton("Q:AUTO", v -> {
            nativeCycleQualityPreset();
            uiHandler.postDelayed(this::refreshOverlayState, 60);
        });
        Button rstBtn = makePillButton("RST", v -> {
            nativeRestartGame();
            uiHandler.postDelayed(this::refreshOverlayState, 80);
        });
        Button dbgBtn = makePillButton("DBG", v -> nativeToggleDebugHud());

        topBar.addView(camBtn);
        topBar.addView(wxBtn);
        topBar.addView(sfxBtn);
        topBar.addView(qualityBtn);
        topBar.addView(rstBtn);
        topBar.addView(dbgBtn);

        FrameLayout.LayoutParams topLp = new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.END);
        topLp.topMargin = dp(8);
        topLp.rightMargin = dp(10);
        root.addView(topBar, topLp);

        // 2. Centered PLAY Button on Title Screen
        playBtn = new Button(this);
        playBtn.setText("PLAY  SOLARIS  DRIFT");
        playBtn.setTextColor(Color.rgb(6, 16, 26));
        playBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        playBtn.setTypeface(Typeface.DEFAULT_BOLD);
        playBtn.setPadding(dp(28), dp(12), dp(28), dp(12));
        playBtn.setBackground(makeBg(Color.rgb(42, 212, 255), Color.WHITE, 14, 2));
        playBtn.setOnClickListener(v -> {
            nativeStartGame();
            uiHandler.postDelayed(this::refreshOverlayState, 70);
        });
        FrameLayout.LayoutParams playLp = new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
            Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        playLp.bottomMargin = dp(46);
        root.addView(playBtn, playLp);

        // 3. Bottom-Left Steering Touch Pads (LEFT / RIGHT)
        LinearLayout leftGroup = new LinearLayout(this);
        leftGroup.setOrientation(LinearLayout.HORIZONTAL);
        leftGroup.addView(makeDrivePad("◄", 78, 68, Color.rgb(42, 198, 248), CTRL_LEFT));
        leftGroup.addView(makeDrivePad("►", 78, 68, Color.rgb(42, 198, 248), CTRL_RIGHT));
        FrameLayout.LayoutParams leftLp = new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
            Gravity.BOTTOM | Gravity.START);
        leftLp.leftMargin = dp(16);
        leftLp.bottomMargin = dp(18);
        leftGroup.setVisibility(View.GONE);
        driveControlsLeft = leftGroup;
        root.addView(leftGroup, leftLp);

        // 4. Bottom-Right Driving Action Pads (BOOST / DRIFT / BRK / GAS)
        LinearLayout rightGroup = new LinearLayout(this);
        rightGroup.setOrientation(LinearLayout.VERTICAL);
        rightGroup.setGravity(Gravity.END);

        LinearLayout upperRow = new LinearLayout(this);
        upperRow.setOrientation(LinearLayout.HORIZONTAL);
        upperRow.addView(makeDrivePad("DRIFT", 72, 48, Color.rgb(245, 180, 40), CTRL_DRIFT));
        upperRow.addView(makeDrivePad("BOOST", 84, 48, Color.rgb(38, 224, 255), CTRL_BOOST));

        LinearLayout lowerRow = new LinearLayout(this);
        lowerRow.setOrientation(LinearLayout.HORIZONTAL);
        lowerRow.addView(makeDrivePad("BRK", 72, 68, Color.rgb(245, 76, 68), CTRL_BRAKE));
        lowerRow.addView(makeDrivePad("GAS", 88, 68, Color.rgb(52, 222, 128), CTRL_GAS));

        rightGroup.addView(upperRow);
        rightGroup.addView(lowerRow);
        FrameLayout.LayoutParams rightLp = new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
            Gravity.BOTTOM | Gravity.END);
        rightLp.rightMargin = dp(16);
        rightLp.bottomMargin = dp(14);
        rightGroup.setVisibility(View.GONE);
        driveControlsRight = rightGroup;
        root.addView(rightGroup, rightLp);

        addContentView(root, new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        uiHandler.postDelayed(this::refreshOverlayState, 400);
        uiHandler.postDelayed(this::refreshOverlayState, 1200);
        uiHandler.postDelayed(this::refreshOverlayState, 2400);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) enableImmersiveFullscreen();
    }

    @Override
    public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        nativeOnTrimMemory(level);
    }

    @Override
    protected void onDestroy() {
        uiHandler.removeCallbacksAndMessages(null);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q &&
            powerManager != null && thermalListener != null) {
            powerManager.removeThermalStatusListener(thermalListener);
        }
        super.onDestroy();
    }
}
