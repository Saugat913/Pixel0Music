package com.pixelzero.pixel0music;

import android.accounts.Account;
import android.accounts.AccountManager;
import android.app.Activity;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.CookieManager;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;

/**
 * Draggable Bottom-Sheet Google / YouTube Music Sign-In Activity (Zero Header Clutter!).
 * - Translucent dimmed scrim backdrop (tap outside or drag handle down to dismiss).
 * - Rounded top sheet with pill drag handle + circular '✕' close button on top right.
 * - Reuses existing on-device CookieManager session immediately when available.
 * - Captures music.youtube.com cookies & user profile avatar/name into pz_cache/.
 */
public class Pixel0GoogleAuthActivity extends Activity {
    private static final String YTM_HOME_URL = "https://music.youtube.com/";
    private static final String AUTH_URL =
            "https://accounts.google.com/ServiceLogin?service=youtube&uilel=3&continue=https%3A%2F%2Fmusic.youtube.com%2F";

    private WebView webView;
    private LinearLayout sheetCard;
    private boolean saved = false;
    private float dragStartY = 0f;
    private float sheetStartTy = 0f;

    private int dp(float v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        CookieManager cm = CookieManager.getInstance();
        cm.setAcceptCookie(true);
        String existing = cm.getCookie(YTM_HOME_URL);
        if (hasAuthCookies(existing)) {
            completeSignIn(existing, "", "");
            return;
        }

        DisplayMetrics dm = getResources().getDisplayMetrics();
        int sheetHeight = Math.round(dm.heightPixels * 0.88f);

        // Translucent scrim backdrop
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.parseColor("#99000000"));
        root.setOnClickListener(v -> finish());

        // Rounded Bottom Sheet container
        sheetCard = new LinearLayout(this);
        sheetCard.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable sheetBg = new GradientDrawable();
        sheetBg.setColor(Color.parseColor("#0F0F12"));
        float r = dp(28);
        sheetBg.setCornerRadii(new float[]{r, r, r, r, 0, 0, 0, 0});
        sheetCard.setBackground(sheetBg);
        sheetCard.setClipToOutline(true);
        sheetCard.setOnClickListener(v -> {}); // Consume taps inside sheet

        // Minimal Drag Handle + Top-Right Circular '✕' Close Button (NO header text!)
        FrameLayout handleRow = new FrameLayout(this);
        handleRow.setPadding(dp(16), dp(12), dp(16), dp(8));

        View pill = new View(this);
        GradientDrawable pillBg = new GradientDrawable();
        pillBg.setColor(Color.parseColor("#48484E"));
        pillBg.setCornerRadius(dp(3));
        pill.setBackground(pillBg);
        FrameLayout.LayoutParams pillLp = new FrameLayout.LayoutParams(dp(42), dp(5));
        pillLp.gravity = Gravity.CENTER_HORIZONTAL | Gravity.TOP;
        pillLp.topMargin = dp(4);
        handleRow.addView(pill, pillLp);

        TextView closeBtn = new TextView(this);
        closeBtn.setText("\u2715");
        closeBtn.setTextColor(Color.WHITE);
        closeBtn.setTextSize(15f);
        closeBtn.setGravity(Gravity.CENTER);
        GradientDrawable closeBg = new GradientDrawable();
        closeBg.setColor(Color.parseColor("#26FFFFFF"));
        closeBg.setShape(GradientDrawable.OVAL);
        closeBtn.setBackground(closeBg);
        closeBtn.setOnClickListener(v -> finish());
        FrameLayout.LayoutParams closeLp = new FrameLayout.LayoutParams(dp(34), dp(34));
        closeLp.gravity = Gravity.END | Gravity.CENTER_VERTICAL;
        handleRow.addView(closeBtn, closeLp);

        // Drag-to-dismiss gesture on the top handle zone
        handleRow.setOnTouchListener((v, ev) -> {
            switch (ev.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    dragStartY = ev.getRawY();
                    sheetStartTy = sheetCard.getTranslationY();
                    return true;
                case MotionEvent.ACTION_MOVE:
                    float dy = Math.max(0f, ev.getRawY() - dragStartY);
                    sheetCard.setTranslationY(sheetStartTy + dy);
                    return true;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    if (sheetCard.getTranslationY() > dp(140)) {
                        finish();
                    } else {
                        sheetCard.animate().translationY(0f).setDuration(220).start();
                    }
                    return true;
            }
            return false;
        });

        sheetCard.addView(handleRow, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(52)));

        String accountHint = "";
        try {
            AccountManager am = AccountManager.get(this);
            Account[] accounts = am.getAccountsByType("com.google");
            if (accounts != null && accounts.length > 0 && accounts[0].name != null) {
                accountHint = "&Email=" + Uri.encode(accounts[0].name);
            }
        } catch (Throwable ignored) {}

        webView = new WebView(this);
        webView.setBackgroundColor(Color.parseColor("#0F0F12"));
        WebSettings ws = webView.getSettings();
        ws.setJavaScriptEnabled(true);
        ws.setDomStorageEnabled(true);
        ws.setUserAgentString(
                "Mozilla/5.0 (Linux; Android 14; Pixel 8) AppleWebKit/537.36 " +
                "(KHTML, like Gecko) Chrome/134.0.0.0 Mobile Safari/537.36");
        cm.setAcceptThirdPartyCookies(webView, true);

        webView.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageFinished(WebView view, String url) {
                super.onPageFinished(view, url);
                if (saved || url == null) return;
                if (url.startsWith("https://music.youtube.com")) {
                    String cookies = CookieManager.getInstance().getCookie(YTM_HOME_URL);
                    if (hasAuthCookies(cookies)) {
                        // Grab the user's real Google profile photo & name from YouTube Music DOM if available
                        view.evaluateJavascript(
                                "(function(){var img=document.querySelector('ytmusic-settings-button img, img#img.yt-img-shadow'); " +
                                "return img && img.src ? img.src : '';})()",
                                avatarJson -> {
                                    String avatarUrl = "";
                                    if (avatarJson != null && avatarJson.length() > 2) {
                                        avatarUrl = avatarJson.replace("\"", "").replace("\\/", "/");
                                        if (!avatarUrl.startsWith("http")) avatarUrl = "";
                                    }
                                    completeSignIn(cookies, "YouTube Music", avatarUrl);
                                });
                    }
                }
            }
        });

        sheetCard.addView(webView, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1.0f));

        FrameLayout.LayoutParams sheetLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, sheetHeight);
        sheetLp.gravity = Gravity.BOTTOM;
        root.addView(sheetCard, sheetLp);

        // Smooth rise-up entrance animation
        sheetCard.setTranslationY(sheetHeight);
        sheetCard.animate().translationY(0f).setDuration(280).start();

        setContentView(root);
        webView.loadUrl(AUTH_URL + accountHint);
    }

    private boolean hasAuthCookies(String cookies) {
        return cookies != null && (cookies.contains("SAPISID=") || cookies.contains("__Secure-3PAPISID="));
    }

    private void completeSignIn(String cookieHeader, String displayName, String avatarUrl) {
        if (saved) return;
        saved = true;
        try {
            File dir = new File(getFilesDir(), "pz_cache");
            if (!dir.exists()) dir.mkdirs();
            try (FileOutputStream fos = new FileOutputStream(new File(dir, "session_cookie.txt"), false)) {
                fos.write(cookieHeader.getBytes(StandardCharsets.UTF_8));
            }
            if (avatarUrl != null && !avatarUrl.isEmpty()) {
                String profJson = "{\"name\":\"" + displayName.replace("\"", "") +
                                  "\",\"avatar_url\":\"" + avatarUrl.replace("\"", "") + "\"}";
                try (FileOutputStream fos = new FileOutputStream(new File(dir, "user_profile.json"), false)) {
                    fos.write(profJson.getBytes(StandardCharsets.UTF_8));
                }
            }
            try (FileOutputStream fos = new FileOutputStream(new File(dir, "auth_completed.flag"), false)) {
                fos.write("1".getBytes(StandardCharsets.UTF_8));
            }
            CookieManager.getInstance().flush();
        } catch (Throwable ignored) {}
        Toast.makeText(this, "Signed in to Pixel0Music!", Toast.LENGTH_SHORT).show();
        finish();
    }

    @Override
    protected void onDestroy() {
        if (webView != null) {
            webView.destroy();
            webView = null;
        }
        super.onDestroy();
    }
}
