package next.pocketheroes;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Build;
import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStreamReader;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.lang.reflect.Method;
import java.util.List;

/**
 * Test builds only: keeps a log of what the game did and, after a crash, offers to share it.
 * The final build never calls this class.
 */
final class Journal {
    private static final int MAX_CHARS = 200_000;
    private static final int REASON_CRASH = 4;
    private static final int REASON_CRASH_NATIVE = 5;
    private static final int REASON_ANR = 6;

    private Journal() {}

    static void start(final Activity a) {
        final Thread.UncaughtExceptionHandler previous = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {
            @Override
            public void uncaughtException(Thread t, Throwable e) {
                try {
                    StringWriter sw = new StringWriter();
                    e.printStackTrace(new PrintWriter(sw));
                    write(crashFile(a), "Java crash in thread " + t.getName() + "\n" + sw + "\n\n" + logcat());
                } catch (Throwable ignored) {
                    // never make a crash worse
                }
                if (previous != null) {
                    previous.uncaughtException(t, e);
                }
            }
        });
        offerPreviousCrash(a);
    }

    private static File crashFile(Context c) {
        return new File(c.getFilesDir(), "journal-crash.txt");
    }

    private static void offerPreviousCrash(final Activity a) {
        StringBuilder report = new StringBuilder();
        File crash = crashFile(a);
        if (crash.exists()) {
            report.append(read(crash));
            crash.delete();
        }
        String exit = previousAbnormalExit(a);
        if (exit != null) {
            if (report.length() > 0) report.append("\n\n");
            report.append(exit);
        }
        if (report.length() == 0) {
            return;
        }
        report.append("\n\n--- logcat now ---\n").append(logcat());
        final String text = header(a) + tail(report.toString());
        boolean ru = "ru".equals(java.util.Locale.getDefault().getLanguage());
        new AlertDialog.Builder(a)
                .setTitle("Pocket Heroes Next")
                .setMessage(ru ? "В прошлый раз игра закрылась с ошибкой. Отправить журнал?"
                               : "The game crashed last time. Share the log?")
                .setPositiveButton(ru ? "Поделиться" : "Share", new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog, int which) {
                        Intent send = new Intent(Intent.ACTION_SEND);
                        send.setType("text/plain");
                        send.putExtra(Intent.EXTRA_SUBJECT, "Pocket Heroes Next journal");
                        send.putExtra(Intent.EXTRA_TEXT, text);
                        a.startActivity(Intent.createChooser(send, "Pocket Heroes Next"));
                    }
                })
                .setNegativeButton(ru ? "Не надо" : "No", null)
                .show();
    }

    /** Android 11+: why did the previous process end? Only crashes and freezes are reported, each once. */
    private static String previousAbnormalExit(Context c) {
        if (Build.VERSION.SDK_INT < 30) {
            return null;
        }
        try {
            ActivityManager am = (ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE);
            Method m = ActivityManager.class.getMethod("getHistoricalProcessExitReasons", String.class, int.class, int.class);
            List<?> exits = (List<?>) m.invoke(am, c.getPackageName(), 0, 1);
            if (exits == null || exits.isEmpty()) {
                return null;
            }
            Object info = exits.get(0);
            int reason = (Integer) info.getClass().getMethod("getReason").invoke(info);
            long time = (Long) info.getClass().getMethod("getTimestamp").invoke(info);
            SharedPreferences p = Patch.prefs(c);
            if (time <= p.getLong("journal_seen_exit", 0)) {
                return null;
            }
            p.edit().putLong("journal_seen_exit", time).apply();
            if (reason != REASON_CRASH && reason != REASON_CRASH_NATIVE && reason != REASON_ANR) {
                return null;
            }
            return "--- previous exit ---\n" + info;
        } catch (Exception e) {
            Log.w(Patch.TAG, "exit reasons unavailable", e);
            return null;
        }
    }

    private static String header(Context c) {
        return "Pocket Heroes Next test build\n"
                + "device: " + Build.MANUFACTURER + " " + Build.MODEL + "\n"
                + "android: " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")\n\n";
    }

    private static String logcat() {
        try {
            Process p = Runtime.getRuntime().exec(new String[] {"logcat", "-d", "-v", "threadtime", "-t", "3000"});
            return read(new InputStreamReader(p.getInputStream(), "UTF-8"));
        } catch (Exception e) {
            return "logcat unavailable: " + e;
        }
    }

    private static String tail(String s) {
        return s.length() <= MAX_CHARS ? s : "...\n" + s.substring(s.length() - MAX_CHARS);
    }

    private static String read(File f) {
        try {
            return read(new InputStreamReader(new FileInputStream(f), "UTF-8"));
        } catch (Exception e) {
            return "";
        }
    }

    private static String read(InputStreamReader in) throws java.io.IOException {
        StringBuilder sb = new StringBuilder();
        BufferedReader r = new BufferedReader(in);
        try {
            String line;
            while ((line = r.readLine()) != null) {
                sb.append(line).append('\n');
                if (sb.length() > 4 * MAX_CHARS) {
                    sb.delete(0, sb.length() - MAX_CHARS);
                }
            }
        } finally {
            r.close();
        }
        return sb.toString();
    }

    private static void write(File f, String text) throws java.io.IOException {
        FileOutputStream out = new FileOutputStream(f);
        try {
            out.write(text.getBytes("UTF-8"));
        } finally {
            out.close();
        }
    }
}
