// Web: the Android guest's browser. The system WebView behind a plain toolbar (back, forward, reload / stop,
// home, address / search bar, new tab) and tabs - the same shape as the Linux guest's browser (desktop/bbweb.c).
// Words typed into the address bar are searched; known advertising and tracking hosts are not fetched.
// SPDX-License-Identifier: MIT
package com.bootbox.web;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.DownloadManager;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.os.Message;
import android.text.InputType;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.webkit.CookieManager;
import android.webkit.DownloadListener;
import android.webkit.URLUtil;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageButton;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;

import java.io.ByteArrayInputStream;
import java.net.URLEncoder;
import java.util.ArrayList;

public class Web extends Activity {
    static final String SEARCH = "https://lite.duckduckgo.com/lite/?q=";
    static final String HOME = "bootbox://home";
    static final String HOME_HTML =
        "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'><title>New tab</title>"
        + "<style>body{font-family:sans-serif;margin:0;background:#f4f6fa;color:#1b2430}"
        + "form{max-width:560px;margin:18vh auto 0;padding:0 20px;text-align:center}h1{font-weight:500;font-size:30px}"
        + "input{width:100%;box-sizing:border-box;font-size:18px;padding:12px 18px;border:1px solid #c5ccd8;"
        + "border-radius:26px;outline:none;background:#fff}input:focus{border-color:#1a73e8}"
        + "p{color:#6a7482;font-size:14px}</style>"
        + "<form action='https://lite.duckduckgo.com/lite/' method=get><h1>Web</h1>"
        + "<input name=q placeholder='Search or type an address' autocomplete=off>"
        + "<p>Pages are drawn by Android itself, inside the emulated machine.</p></form>";
    // advertising / tracking hosts that are not fetched (and their sub-domains)
    static final String[] BLOCKED = {
        "doubleclick.net", "googlesyndication.com", "googleadservices.com", "google-analytics.com",
        "googletagmanager.com", "googletagservices.com", "adservice.google.com", "googleoptimize.com",
        "amazon-adsystem.com", "adnxs.com", "criteo.com", "criteo.net", "taboola.com", "outbrain.com",
        "scorecardresearch.com", "quantserve.com", "rubiconproject.com", "pubmatic.com", "openx.net",
        "moatads.com", "hotjar.com", "facebook.net", "adsrvr.org", "casalemedia.com", "smartadserver.com" };

    final ArrayList<WebView> tabs = new ArrayList<WebView>();
    int cur = -1;
    FrameLayout holder;
    LinearLayout strip;
    HorizontalScrollView stripScroll;
    EditText address;
    ImageButton back, fwd, reload;
    ProgressBar progress;
    ValueCallback<Uri[]> filePick;
    float dp;

    int px(float v) { return Math.round(v * dp); }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        dp = getResources().getDisplayMetrics().density;
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(0xfff1f3f6);

        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(px(4), px(4), px(4), px(4));
        back = tool(Icon.BACK, "Back");
        fwd = tool(Icon.FORWARD, "Forward");
        reload = tool(Icon.RELOAD, "Reload");
        ImageButton home = tool(Icon.HOME, "Home");
        ImageButton plus = tool(Icon.PLUS, "New tab");
        address = new EditText(this);
        address.setSingleLine(true);
        address.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        address.setHint("Search or type an address");
        address.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI
                | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        address.setImeOptions(EditorInfo.IME_ACTION_GO | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        address.setSelectAllOnFocus(true);
        address.setPadding(px(14), px(7), px(14), px(7));
        GradientDrawable pill = new GradientDrawable();
        pill.setColor(0xffffffff);
        pill.setCornerRadius(px(20));
        pill.setStroke(px(1), 0xffc5ccd8);
        address.setBackground(pill);
        address.setOnEditorActionListener(new TextView.OnEditorActionListener() {
            public boolean onEditorAction(TextView v, int action, KeyEvent e) {
                if (e != null && e.getAction() != KeyEvent.ACTION_DOWN) return true;
                go(v.getText().toString());
                return true;
            }
        });
        bar.addView(back); bar.addView(fwd); bar.addView(reload); bar.addView(home);
        LinearLayout.LayoutParams ap = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
        ap.setMargins(px(6), 0, px(6), 0);
        bar.addView(address, ap);
        bar.addView(plus);
        root.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        stripScroll = new HorizontalScrollView(this);
        stripScroll.setHorizontalScrollBarEnabled(false);
        strip = new LinearLayout(this);
        strip.setPadding(px(4), 0, px(4), px(3));
        stripScroll.addView(strip);
        stripScroll.setVisibility(View.GONE);
        root.addView(stripScroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(100);
        progress.setVisibility(View.INVISIBLE);
        root.addView(progress, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, px(3)));

        holder = new FrameLayout(this);
        root.addView(holder, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        setContentView(root);
        getWindow().setStatusBarColor(0xfff1f3f6);
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR);

        back.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { WebView w = view(); if (w != null && w.canGoBack()) w.goBack(); } });
        fwd.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { WebView w = view(); if (w != null && w.canGoForward()) w.goForward(); } });
        reload.setOnClickListener(new View.OnClickListener() { public void onClick(View v) {
            WebView w = view(); if (w == null) return;
            if (progress.getVisibility() == View.VISIBLE) w.stopLoading(); else if (isHome(w)) loadHome(w); else w.reload();
        } });
        home.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { WebView w = view(); if (w != null) loadHome(w); } });
        plus.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { newTabFocused(); } });

        CookieManager.getInstance().setAcceptCookie(true);
        String first = urlOf(getIntent());
        addTab(first, true);
    }

    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        String u = urlOf(i);
        if (u != null) addTab(u, true);
    }

    static String urlOf(Intent i) {
        if (i == null) return null;
        if (Intent.ACTION_VIEW.equals(i.getAction()) && i.getData() != null) return i.getData().toString();
        if (Intent.ACTION_WEB_SEARCH.equals(i.getAction())) {
            String q = i.getStringExtra("query");
            return q == null ? null : toUrl(q);
        }
        return null;
    }

    ImageButton tool(int kind, String what) {
        ImageButton b = new ImageButton(this);
        b.setImageDrawable(new Icon(kind, dp));
        b.setContentDescription(what);
        TypedValue tv = new TypedValue();
        getTheme().resolveAttribute(android.R.attr.selectableItemBackgroundBorderless, tv, true);
        b.setBackgroundResource(tv.resourceId);
        b.setLayoutParams(new LinearLayout.LayoutParams(px(40), px(40)));
        return b;
    }

    WebView view() { return cur >= 0 && cur < tabs.size() ? tabs.get(cur) : null; }

    static boolean isHome(WebView w) { String u = w.getUrl(); return u == null || u.startsWith(HOME) || u.equals("about:blank"); }

    static void loadHome(WebView w) { w.loadDataWithBaseURL(HOME, HOME_HTML, "text/html", "utf-8", HOME); }

    // an address as typed -> a URL: a scheme or something that looks like a host is opened, anything else searched
    static String toUrl(String typed) {
        String t = typed.trim();
        if (t.length() == 0) return null;
        if (t.matches("^[a-zA-Z][a-zA-Z0-9+.-]*://.*") || t.startsWith("about:") || t.startsWith("data:")) return t;
        boolean spaces = t.indexOf(' ') >= 0;
        if (!spaces && (t.matches("^[^/]+\\.[a-zA-Z]{2,}(:\\d+)?(/.*)?$") || t.matches("^(localhost|\\d+\\.\\d+\\.\\d+\\.\\d+)(:\\d+)?(/.*)?$")))
            return (t.matches("^(localhost|\\d+\\.\\d+\\.\\d+\\.\\d+).*") ? "http://" : "https://") + t;
        try { return SEARCH + URLEncoder.encode(t, "UTF-8"); } catch (Exception e) { return SEARCH; }
    }

    void go(String typed) {
        WebView w = view();
        String u = toUrl(typed);
        if (w == null || u == null) return;
        hideKeyboard();
        w.requestFocus();
        w.loadUrl(u);
    }

    void hideKeyboard() {
        InputMethodManager im = (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
        if (im != null) im.hideSoftInputFromWindow(address.getWindowToken(), 0);
    }

    void newTabFocused() {
        addTab(null, true);
        address.requestFocus();
        InputMethodManager im = (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
        if (im != null) im.showSoftInput(address, 0);
    }

    WebView addTab(String url, boolean show) {
        final WebView w = new WebView(this);
        WebSettings s = w.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setDatabaseEnabled(true);
        s.setSupportMultipleWindows(true);
        s.setJavaScriptCanOpenWindowsAutomatically(false);
        s.setBuiltInZoomControls(true);
        s.setDisplayZoomControls(false);
        s.setUseWideViewPort(true);
        s.setLoadWithOverviewMode(true);
        s.setMediaPlaybackRequiresUserGesture(true);
        s.setMixedContentMode(WebSettings.MIXED_CONTENT_COMPATIBILITY_MODE);
        CookieManager.getInstance().setAcceptThirdPartyCookies(w, false);
        w.setWebViewClient(new Client());
        w.setWebChromeClient(new Chrome(w));
        w.setDownloadListener(new DownloadListener() {
            public void onDownloadStart(String url, String agent, String disposition, String mime, long length) {
                download(url, agent, disposition, mime);
            }
        });
        w.setOnLongClickListener(new View.OnLongClickListener() {
            public boolean onLongClick(View v) { return linkMenu(w); }
        });
        tabs.add(w);
        if (url == null) loadHome(w); else w.loadUrl(url);
        if (show) select(tabs.size() - 1); else drawStrip();
        return w;
    }

    void select(int i) {
        if (i < 0 || i >= tabs.size()) return;
        cur = i;
        holder.removeAllViews();
        holder.addView(tabs.get(i), new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        for (int k = 0; k < tabs.size(); k++) { if (k == i) tabs.get(k).onResume(); else tabs.get(k).onPause(); }
        drawStrip();
        refresh(tabs.get(i));
    }

    void closeTab(int i) {
        if (i < 0 || i >= tabs.size()) return;
        WebView w = tabs.remove(i);
        holder.removeView(w);
        w.stopLoading();
        w.destroy();
        if (tabs.isEmpty()) { cur = -1; finish(); return; }
        select(Math.min(i < cur ? cur - 1 : cur, tabs.size() - 1));
    }

    void drawStrip() {
        strip.removeAllViews();
        stripScroll.setVisibility(tabs.size() > 1 ? View.VISIBLE : View.GONE);
        if (tabs.size() < 2) return;
        for (int k = 0; k < tabs.size(); k++) {
            final int index = k;
            LinearLayout chip = new LinearLayout(this);
            chip.setGravity(Gravity.CENTER_VERTICAL);
            chip.setPadding(px(12), 0, px(2), 0);
            GradientDrawable g = new GradientDrawable();
            g.setCornerRadius(px(8));
            g.setColor(k == cur ? 0xffffffff : 0xffe2e6ec);
            if (k == cur) g.setStroke(px(1), 0xffc5ccd8);
            chip.setBackground(g);
            TextView t = new TextView(this);
            String title = tabs.get(k).getTitle();
            t.setText(TextUtils.isEmpty(title) || isHome(tabs.get(k)) ? "New tab" : title);
            t.setSingleLine(true);
            t.setEllipsize(TextUtils.TruncateAt.END);
            t.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
            t.setTextColor(0xff1b2430);
            if (k == cur) t.setTypeface(Typeface.DEFAULT_BOLD);
            chip.addView(t, new LinearLayout.LayoutParams(px(120), ViewGroup.LayoutParams.WRAP_CONTENT));
            ImageButton x = tool(Icon.CLOSE, "Close tab");
            x.setLayoutParams(new LinearLayout.LayoutParams(px(30), px(30)));
            x.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { closeTab(index); } });
            chip.addView(x);
            chip.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { select(index); } });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, px(32));
            lp.setMargins(px(2), 0, px(2), 0);
            strip.addView(chip, lp);
        }
    }

    // toolbar state for the tab on screen
    void refresh(WebView w) {
        if (w != view()) return;
        back.setEnabled(w.canGoBack()); back.setAlpha(w.canGoBack() ? 1f : 0.35f);
        fwd.setEnabled(w.canGoForward()); fwd.setAlpha(w.canGoForward() ? 1f : 0.35f);
        if (!address.hasFocus()) address.setText(isHome(w) ? "" : w.getUrl());
        int p = w.getProgress();
        boolean loading = p > 0 && p < 100;
        progress.setProgress(p);
        progress.setVisibility(loading ? View.VISIBLE : View.INVISIBLE);
        reload.setImageDrawable(new Icon(loading ? Icon.CLOSE : Icon.RELOAD, dp));
    }

    void download(String url, String agent, String disposition, String mime) {
        try {
            String name = URLUtil.guessFileName(url, disposition, mime);
            DownloadManager.Request r = new DownloadManager.Request(Uri.parse(url));
            r.setMimeType(mime);
            r.addRequestHeader("User-Agent", agent);
            String cookies = CookieManager.getInstance().getCookie(url);
            if (cookies != null) r.addRequestHeader("Cookie", cookies);
            r.setTitle(name);
            r.setNotificationVisibility(DownloadManager.Request.VISIBILITY_VISIBLE_NOTIFY_COMPLETED);
            r.setDestinationInExternalPublicDir(Environment.DIRECTORY_DOWNLOADS, name);
            ((DownloadManager) getSystemService(Context.DOWNLOAD_SERVICE)).enqueue(r);
            Toast.makeText(this, "Downloading " + name + " to Downloads", Toast.LENGTH_LONG).show();
        } catch (Exception e) {
            Toast.makeText(this, "Download failed: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
    }

    boolean linkMenu(WebView w) {
        WebView.HitTestResult h = w.getHitTestResult();
        if (h == null) return false;
        int t = h.getType();
        if (t != WebView.HitTestResult.SRC_ANCHOR_TYPE && t != WebView.HitTestResult.SRC_IMAGE_ANCHOR_TYPE
                && t != WebView.HitTestResult.IMAGE_TYPE) return false;
        final String link = h.getExtra();
        if (link == null) return false;
        new AlertDialog.Builder(this).setTitle(link)
            .setItems(new String[] { "Open in new tab", "Copy address" }, new DialogInterface.OnClickListener() {
                public void onClick(DialogInterface d, int which) {
                    if (which == 0) addTab(link, false);
                    else ((ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE)).setPrimaryClip(ClipData.newPlainText("address", link));
                }
            }).show();
        return true;
    }

    @Override
    public void onBackPressed() {
        WebView w = view();
        if (address.hasFocus() && w != null) { address.clearFocus(); w.requestFocus(); refresh(w); return; }
        if (w != null && w.canGoBack()) { w.goBack(); return; }
        if (tabs.size() > 1) { closeTab(cur); return; }
        super.onBackPressed();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (e.getAction() == KeyEvent.ACTION_DOWN) {
            WebView w = view();
            int k = e.getKeyCode();
            if (e.isCtrlPressed()) {
                if (k == KeyEvent.KEYCODE_L) { address.requestFocus(); address.selectAll(); return true; }
                if (k == KeyEvent.KEYCODE_T) { newTabFocused(); return true; }
                if (k == KeyEvent.KEYCODE_W) { closeTab(cur); return true; }
                if (k == KeyEvent.KEYCODE_R && w != null) { w.reload(); return true; }
            }
            if (e.isAltPressed() && w != null) {
                if (k == KeyEvent.KEYCODE_DPAD_LEFT && w.canGoBack()) { w.goBack(); return true; }
                if (k == KeyEvent.KEYCODE_DPAD_RIGHT && w.canGoForward()) { w.goForward(); return true; }
            }
            if (k == KeyEvent.KEYCODE_ESCAPE && address.hasFocus() && w != null) { address.clearFocus(); w.requestFocus(); refresh(w); return true; }
        }
        return super.dispatchKeyEvent(e);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request == 1 && filePick != null) {
            filePick.onReceiveValue(WebChromeClient.FileChooserParams.parseResult(result, data));
            filePick = null;
        }
    }

    @Override protected void onPause() { super.onPause(); WebView w = view(); if (w != null) w.onPause(); }
    @Override protected void onResume() { super.onResume(); WebView w = view(); if (w != null) w.onResume(); }

    @Override
    protected void onDestroy() {
        for (WebView w : tabs) { holder.removeView(w); w.destroy(); }
        tabs.clear();
        super.onDestroy();
    }

    static boolean blocked(String host) {
        if (host == null) return false;
        for (String b : BLOCKED) if (host.equals(b) || host.endsWith("." + b)) return true;
        return false;
    }

    class Client extends WebViewClient {
        @Override public void onPageStarted(WebView w, String url, Bitmap icon) { refresh(w); }
        @Override public void onPageFinished(WebView w, String url) { refresh(w); drawStrip(); }
        @Override public void doUpdateVisitedHistory(WebView w, String url, boolean reload) { refresh(w); }
        @Override public boolean shouldOverrideUrlLoading(WebView w, WebResourceRequest r) {
            String scheme = r.getUrl().getScheme();
            if (scheme == null || scheme.equals("http") || scheme.equals("https") || scheme.equals("about")
                    || scheme.equals("data") || scheme.equals("blob") || scheme.equals("bootbox")) return false;
            try { startActivity(new Intent(Intent.ACTION_VIEW, r.getUrl())); } catch (Exception e) { /* nothing handles it */ }
            return true;
        }
        @Override public WebResourceResponse shouldInterceptRequest(WebView w, WebResourceRequest r) {
            if (!r.isForMainFrame() && blocked(r.getUrl().getHost()))
                return new WebResourceResponse("text/plain", "utf-8", new ByteArrayInputStream(new byte[0]));
            return null;
        }
    }

    class Chrome extends WebChromeClient {
        final WebView mine;
        Chrome(WebView w) { mine = w; }
        @Override public void onProgressChanged(WebView w, int p) { refresh(w); }
        @Override public void onReceivedTitle(WebView w, String title) { drawStrip(); }
        @Override public boolean onCreateWindow(WebView w, boolean dialog, boolean gesture, Message result) {
            if (!gesture) return false;
            WebView fresh = addTab("about:blank", true);
            ((WebView.WebViewTransport) result.obj).setWebView(fresh);
            result.sendToTarget();
            return true;
        }
        @Override public void onCloseWindow(WebView w) { closeTab(tabs.indexOf(w)); }
        @Override public boolean onShowFileChooser(WebView w, ValueCallback<Uri[]> cb, FileChooserParams params) {
            if (filePick != null) filePick.onReceiveValue(null);
            filePick = cb;
            try { startActivityForResult(params.createIntent(), 1); } catch (Exception e) { filePick = null; return false; }
            return true;
        }
    }

    // toolbar glyphs, drawn so they do not depend on a symbol font
    static class Icon extends Drawable {
        static final int BACK = 0, FORWARD = 1, RELOAD = 2, HOME = 3, PLUS = 4, CLOSE = 5;
        final int kind;
        final float dp;
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        Icon(int kind, float dp) {
            this.kind = kind; this.dp = dp;
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(2 * dp);
            p.setStrokeCap(Paint.Cap.ROUND);
            p.setStrokeJoin(Paint.Join.ROUND);
            p.setColor(0xff3c4654);
        }
        @Override public void draw(Canvas c) {
            float cx = getBounds().exactCenterX(), cy = getBounds().exactCenterY(), r = (kind == CLOSE ? 5 : 7) * dp;
            Path a = new Path();
            if (kind == BACK || kind == FORWARD) {
                float d = kind == BACK ? -1 : 1;
                a.moveTo(cx - d * r, cy); a.lineTo(cx + d * r, cy);
                a.moveTo(cx + d * r * 0.2f, cy - r * 0.8f); a.lineTo(cx + d * r, cy); a.lineTo(cx + d * r * 0.2f, cy + r * 0.8f);
            } else if (kind == RELOAD) {
                a.addArc(new RectF(cx - r, cy - r, cx + r, cy + r), -30, 300);
                a.moveTo(cx + r * 0.95f, cy - r * 1.05f); a.lineTo(cx + r * 0.87f, cy - r * 0.5f); a.lineTo(cx + r * 0.3f, cy - r * 0.62f);
            } else if (kind == HOME) {
                a.moveTo(cx - r, cy); a.lineTo(cx, cy - r); a.lineTo(cx + r, cy);
                a.moveTo(cx - r * 0.7f, cy - r * 0.2f); a.lineTo(cx - r * 0.7f, cy + r); a.lineTo(cx + r * 0.7f, cy + r); a.lineTo(cx + r * 0.7f, cy - r * 0.2f);
            } else if (kind == PLUS) {
                a.moveTo(cx - r, cy); a.lineTo(cx + r, cy); a.moveTo(cx, cy - r); a.lineTo(cx, cy + r);
            } else {
                a.moveTo(cx - r, cy - r); a.lineTo(cx + r, cy + r); a.moveTo(cx + r, cy - r); a.lineTo(cx - r, cy + r);
            }
            c.drawPath(a, p);
        }
        @Override public void setAlpha(int alpha) { p.setAlpha(alpha); }
        @Override public void setColorFilter(ColorFilter f) { p.setColorFilter(f); }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
        @Override public int getIntrinsicWidth() { return Math.round(24 * dp); }
        @Override public int getIntrinsicHeight() { return Math.round(24 * dp); }
    }
}
