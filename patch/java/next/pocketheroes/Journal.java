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
    // ApplicationExitInfo reasons worth a report: the game ended without the player asking. EXIT_SELF is
    // included because the engine ends the process with exit() when it gives up.
    private static final int[] REPORTED_EXITS = {
        1,  // EXIT_SELF
        2,  // SIGNALED
        4,  // CRASH
        5,  // CRASH_NATIVE
        6,  // ANR
        7,  // INITIALIZATION_FAILURE
        9,  // EXCESSIVE_RESOURCE_USAGE
        12, // DEPENDENCY_DIED
    };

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
        File translator = new File(a.getFilesDir(), "translator-last.txt");  // written by libphx.so
        if (translator.exists()) {
            if (report.length() > 0) report.append("\n\n");
            report.append("--- translator ---\n").append(read(translator));
            translator.delete();
        }
        String exit = previousAbnormalExit(a);
        if (exit != null) {
            if (report.length() > 0) report.append("\n\n");
            report.append(exit);
        }
        if (report.length() == 0) {
            return;
        }
        report.append("\n\n--- translator log ---\n")
              .append(run("logcat", "-d", "-v", "threadtime", "-t", "400", "-s", "PocketHeroesNext"));
        String important = header(a) + report;
        String all = "\n\n--- logcat ---\n" + logcat();
        int room = Math.max(0, MAX_CHARS - important.length());
        final String text = important + (all.length() <= room ? all : "\n\n--- logcat (end) ---\n...\n"
                + all.substring(all.length() - room));
        boolean ru = "ru".equals(java.util.Locale.getDefault().getLanguage());
        boolean copied = false;
        try {  // the game may close again before the player answers; the clipboard keeps the report
            android.content.ClipboardManager clip =
                    (android.content.ClipboardManager) a.getSystemService(Context.CLIPBOARD_SERVICE);
            clip.setPrimaryClip(android.content.ClipData.newPlainText("Pocket Heroes Next journal", text));
            copied = true;
        } catch (Exception e) {
            Log.w(Patch.TAG, "clipboard unavailable", e);
        }
        String note = !copied ? "" : ru ? "\n\nЖурнал уже скопирован в буфер обмена." : "\n\nThe log is already on the clipboard.";
        new AlertDialog.Builder(a)
                .setTitle("Pocket Heroes Next")
                .setMessage((ru ? "В прошлый раз игра закрылась с ошибкой. Отправить журнал?"
                                : "The game crashed last time. Share the log?") + note)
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
            boolean reported = false;
            for (int r : REPORTED_EXITS) reported |= r == reason;
            int status = (Integer) info.getClass().getMethod("getStatus").invoke(info);
            if (reason == 2 && status == 9) {
                reported = false;  // SIGKILL: the system or the player closed the game, not a crash
            }
            if (!reported) {
                return null;
            }
            return "--- previous exit ---\n" + info;
        } catch (Exception e) {
            Log.w(Patch.TAG, "exit reasons unavailable", e);
            return null;
        }
    }

    private static String header(Context c) {
        return "Pocket Heroes Next test build " + Flags.BUILD_ID + "\n"
                + "device: " + Build.MANUFACTURER + " " + Build.MODEL + "\n"
                + "android: " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")\n\n";
    }

    private static String logcat() {
        return run("logcat", "-d", "-v", "threadtime", "-t", "3000");
    }

    private static String run(String... command) {
        try {
            Process p = Runtime.getRuntime().exec(command);
            return read(new InputStreamReader(p.getInputStream(), "UTF-8"));
        } catch (Exception e) {
            return command[0] + " unavailable: " + e;
        }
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
