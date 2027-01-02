package com.bootbox.terminal;

import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.graphics.Color;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.util.Base64;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.webkit.JavascriptInterface;
import android.webkit.WebView;
import android.widget.Button;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** A root shell. The screen is the page the Mac app uses too (assets); the shell is "su --line" (su.c). */
public class Terminal extends Activity {
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService writer = Executors.newSingleThreadExecutor();
    private Screen screen;
    private Button ctrl;
    private boolean control, ended;
    private Process shell;
    private OutputStream in;
    private int columns = 80, rows = 24;
    private final ByteArrayOutputStream waiting = new ByteArrayOutputStream();

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        LinearLayout all = new LinearLayout(this);
        all.setOrientation(LinearLayout.VERTICAL);
        all.setFitsSystemWindows(true);
        screen = new Screen(this);
        all.addView(screen, new LinearLayout.LayoutParams(-1, 0, 1));
        LinearLayout row = new LinearLayout(this);
        row.setBackgroundColor(0xff161b24);
        add(row, "ESC", () -> text("\033"));
        add(row, "TAB", () -> text("\t"));
        ctrl = add(row, "CTRL", () -> control(!control));
        add(row, "↑", () -> key("up", 0)); add(row, "↓", () -> key("down", 0));
        add(row, "←", () -> key("left", 0)); add(row, "→", () -> key("right", 0));
        for (String s : new String[] {"/", "-", "|", "~"}) add(row, s, () -> text(s));
        add(row, "Paste", this::paste);
        HorizontalScrollView bar = new HorizontalScrollView(this);
        bar.setBackgroundColor(0xff161b24);
        bar.addView(row);
        all.addView(bar, new LinearLayout.LayoutParams(-1, -2));
        setContentView(all);
        screen.loadUrl("file:///android_asset/terminal.html?size=14");
    }

    @Override protected void onDestroy() {
        super.onDestroy();
        if (shell != null) shell.destroy();
        writer.shutdown();
        screen.destroy();
    }

    private Button add(LinearLayout row, String name, Runnable run) {
        float d = getResources().getDisplayMetrics().density;
        Button b = new Button(this, null, android.R.attr.borderlessButtonStyle);
        b.setText(name); b.setTextColor(0xffdfe6f0); b.setAllCaps(false); b.setTextSize(14); b.setGravity(Gravity.CENTER);
        b.setMinWidth(0); b.setMinimumWidth((int) (46 * d)); b.setPadding((int) (10 * d), 0, (int) (10 * d), 0);
        b.setFocusable(false);      // the keyboard stays with the terminal
        b.setOnClickListener(v -> run.run());
        row.addView(b, new LinearLayout.LayoutParams(-2, (int) (42 * d)));
        return b;
    }

    private void control(boolean on) { control = on; ctrl.setTextColor(on ? 0xff7fb4ff : 0xffdfe6f0); }
    private void js(String s) { screen.evaluateJavascript(s, null); }
    private void key(String name, int modifier) { js("key('" + name + "'," + modifier + ")"); }
    private void paste() {
        ClipData c = ((ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE)).getPrimaryClip();
        if (c == null || c.getItemCount() == 0) return;
        String s = Base64.encodeToString(c.getItemAt(0).coerceToText(this).toString().getBytes(StandardCharsets.UTF_8), Base64.NO_WRAP);
        js("paste(new TextDecoder().decode(Uint8Array.from(atob('" + s + "'),c=>c.charCodeAt(0))))");
    }

    /** Text from the keyboard; with CTRL pressed before, the control character of its first letter. */
    private void text(String s) {
        if (s.isEmpty()) return;
        if (control) { control(false); char c = s.charAt(0); if (c >= '@' && c <= 0x7f) s = (char) (c & 31) + s.substring(1); }
        send(s);
    }
    private void send(String s) {
        if (ended) { if (s.contains("\r")) { ended = false; begin(); } return; }
        frame(0, s.getBytes(StandardCharsets.UTF_8));
    }
    private void frame(int kind, byte[] d) {
        OutputStream o = in;
        if (o == null) return;
        writer.execute(() -> {
            try {
                for (int i = 0; i < d.length; i += 4096) {
                    int n = Math.min(4096, d.length - i);
                    byte[] f = new byte[n + 3];
                    f[0] = (byte) kind; f[1] = (byte) n; f[2] = (byte) (n >> 8);
                    System.arraycopy(d, i, f, 3, n);
                    o.write(f);
                }
                o.flush();
            } catch (Exception e) { /* the reader sees the end */ }
        });
    }
    private void size() { frame(1, new byte[] {(byte) columns, (byte) (columns >> 8), (byte) rows, (byte) (rows >> 8)}); }

    private void begin() {
        try {
            shell = new ProcessBuilder("/system/bin/su", "--line").redirectErrorStream(true).start();
            in = shell.getOutputStream();
            size();
            InputStream out = shell.getInputStream();
            new Thread(() -> {
                byte[] b = new byte[16384];
                try { for (int n; (n = out.read(b)) > 0;) show(b, n); } catch (Exception e) { /* ended */ }
                main.post(() -> {
                    if (isDestroyed()) return;
                    in = null; ended = true;
                    byte[] t = "\r\n[The shell has ended. Press Enter for a new one.]\r\n".getBytes(StandardCharsets.UTF_8);
                    show(t, t.length);
                });
            }).start();
        } catch (Exception e) {
            byte[] t = (e.getMessage() + "\r\n").getBytes(StandardCharsets.UTF_8);
            show(t, t.length); ended = true;
        }
    }

    /** Output that arrives in many pieces goes to the page in few. */
    private void show(byte[] b, int n) {
        synchronized (waiting) {
            boolean first = waiting.size() == 0;
            waiting.write(b, 0, n);
            if (first) main.postDelayed(() -> {
                String s;
                synchronized (waiting) { s = Base64.encodeToString(waiting.toByteArray(), Base64.NO_WRAP); waiting.reset(); }
                if (!isDestroyed()) js("out('" + s + "')");
            }, 8);
        }
    }

    private class Line {
        @JavascriptInterface public void send(String s) { main.post(() -> Terminal.this.send(s)); }
        @JavascriptInterface public void size(int c, int r) { main.post(() -> { columns = c; rows = r; Terminal.this.size(); }); }
        @JavascriptInterface public void ready() { main.post(() -> { screen.requestFocus(); begin(); }); }
    }

    /** The page only shows; keys are taken here, as the keyboard sends them, without the corrections meant for prose. */
    private class Screen extends WebView {
        private float x, y;
        Screen(Context c) {
            super(c);
            setBackgroundColor(Color.rgb(11, 15, 22));
            getSettings().setJavaScriptEnabled(true);
            getSettings().setTextZoom(100);
            addJavascriptInterface(new Line(), "Native");
            setFocusable(true); setFocusableInTouchMode(true);
        }
        @Override public boolean onCheckIsTextEditor() { return true; }
        @Override public InputConnection onCreateInputConnection(EditorInfo e) {
            e.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
            e.imeOptions = EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_ACTION_NONE;
            return new BaseInputConnection(this, false) {
                private String composing = "";
                @Override public boolean commitText(CharSequence t, int p) { composing = ""; text(t.toString().replace('\n', '\r')); return true; }
                @Override public boolean setComposingText(CharSequence t, int p) { composing = t.toString(); return true; }
                @Override public boolean finishComposingText() { if (!composing.isEmpty()) { String c = composing; composing = ""; text(c); } return true; }
                @Override public boolean deleteSurroundingText(int before, int after) { for (int i = 0; i < before; i++) text("\177"); return true; }
            };
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            if (e.getAction() == MotionEvent.ACTION_DOWN) { x = e.getX(); y = e.getY(); }
            boolean r = super.onTouchEvent(e);
            float d = getResources().getDisplayMetrics().density * 10;
            if (e.getAction() == MotionEvent.ACTION_UP && Math.abs(e.getX() - x) < d && Math.abs(e.getY() - y) < d) {
                requestFocus();
                ((InputMethodManager) getSystemService(INPUT_METHOD_SERVICE)).showSoftInput(this, 0);
            }
            return r;
        }
        @Override public boolean dispatchKeyEvent(KeyEvent e) {
            int k = e.getKeyCode();
            if (k == KeyEvent.KEYCODE_BACK || e.isSystem()) return super.dispatchKeyEvent(e);
            if (e.getAction() == KeyEvent.ACTION_MULTIPLE && e.getCharacters() != null) { text(e.getCharacters()); return true; }
            if (e.getAction() != KeyEvent.ACTION_DOWN) return true;
            int mod = 1 + (e.isShiftPressed() ? 1 : 0) + (e.isAltPressed() ? 2 : 0) + (e.isCtrlPressed() ? 4 : 0);
            if (mod == 1) mod = 0;
            switch (k) {
                case KeyEvent.KEYCODE_ENTER: case KeyEvent.KEYCODE_NUMPAD_ENTER: text("\r"); return true;
                case KeyEvent.KEYCODE_DEL: text("\177"); return true;
                case KeyEvent.KEYCODE_TAB: text(e.isShiftPressed() ? "\033[Z" : "\t"); return true;
                case KeyEvent.KEYCODE_ESCAPE: text("\033"); return true;
                case KeyEvent.KEYCODE_DPAD_UP: key("up", mod); return true;
                case KeyEvent.KEYCODE_DPAD_DOWN: key("down", mod); return true;
                case KeyEvent.KEYCODE_DPAD_LEFT: key("left", mod); return true;
                case KeyEvent.KEYCODE_DPAD_RIGHT: key("right", mod); return true;
                case KeyEvent.KEYCODE_MOVE_HOME: key("home", mod); return true;
                case KeyEvent.KEYCODE_MOVE_END: key("end", mod); return true;
                case KeyEvent.KEYCODE_PAGE_UP: key("pageup", 0); return true;
                case KeyEvent.KEYCODE_PAGE_DOWN: key("pagedown", 0); return true;
                case KeyEvent.KEYCODE_FORWARD_DEL: key("delete", 0); return true;
                default:
            }
            if (e.isCtrlPressed() && e.isShiftPressed() && k == KeyEvent.KEYCODE_V) { paste(); return true; }
            int c = e.getUnicodeChar(e.getMetaState() & ~(KeyEvent.META_CTRL_MASK | KeyEvent.META_ALT_MASK));
            if (c == 0 || (c & 0x80000000) != 0) return true;
            if (e.isCtrlPressed()) { c = Character.toLowerCase(c); if (c >= '@' && c <= 0x7f) c &= 31; else if (c == ' ') c = 0; }
            text((e.isAltPressed() ? "\033" : "") + new String(Character.toChars(c)));
            return true;
        }
    }
}
