package com.bootbox.terminal;

import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/** Downloads a file for the app command (app.sh), which runs it with app_process: Android has no such program of its own. */
public class Fetch {
    public static void main(String[] a) {
        try {
            URL u = new URL(a[0]);
            HttpURLConnection c = null;
            for (int i = 0; ; i++) {        // also from http to https, which the connection does not follow itself
                c = (HttpURLConnection) u.openConnection();
                c.setConnectTimeout(20000); c.setReadTimeout(30000); c.setInstanceFollowRedirects(false);
                c.setRequestProperty("User-Agent", "Mozilla/5.0 (Linux; Android 12)");
                int r = c.getResponseCode();
                if (r == 200) break;
                String to = r >= 300 && r < 400 ? c.getHeaderField("Location") : null;
                if (to == null || i == 10) throw new Exception("the server answered " + r);
                u = new URL(u, to);
            }
            long all = c.getContentLengthLong(), done = 0, shown = 0;
            try (InputStream in = c.getInputStream(); OutputStream out = new FileOutputStream(a[1])) {
                byte[] b = new byte[1 << 16];
                for (int n; (n = in.read(b)) > 0;) {
                    out.write(b, 0, n); done += n;
                    long t = System.currentTimeMillis();
                    if (t - shown > 200) { shown = t; show(done, all); }
                }
            }
            if (all > 0 && done != all) throw new Exception("the connection ended early");
            show(done, all); System.out.println();
            System.exit(0);
        } catch (Throwable e) { System.out.println("\nThe download failed: " + (e.getMessage() == null ? e : e.getMessage())); System.exit(1); }
    }
    private static void show(long done, long all) {
        System.out.printf("\r%.1f MB%s ", done / 1e6, all > 0 ? String.format(" of %.1f MB, %d %%", all / 1e6, done * 100 / all) : "");
        System.out.flush();
    }
}
