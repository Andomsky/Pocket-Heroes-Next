package next.pocketheroes;

import android.app.Activity;
import android.app.AlertDialog;
import android.util.Log;

/** The refusal window ("Окно отказа"): text in the game's language and a single OK button. */
final class Refusal {
    static final int PURCHASE = 0;
    static final int OFFERS = 1;

    // Indexed by game language: 0 en, 1 zh (traditional), 2 ru, 3 sk, 4 de. Every character must exist in the
    // game's bitmap fonts (RefusalWindow); the Chinese wording reuses the game's own words for that reason.
    private static final String[] PURCHASE_TEXT = {
        "Sorry, real-money purchases are no longer available.",
        "對不起，充值已無法使用。",
        "К сожалению, покупка за реальные деньги больше недоступна.",
        "Ľutujeme, nákupy za skutočné peniaze už nie sú dostupné.",
        "Leider sind Käufe mit echtem Geld nicht mehr verfügbar.",
    };
    private static final String[] OFFERS_TEXT = {
        "Sorry, reward offers are no longer available.",
        "對不起，獎勵任務已無法使用。",
        "К сожалению, задания за награду больше недоступны.",
        "Ľutujeme, úlohy za odmenu už nie sú dostupné.",
        "Leider sind Aufgaben gegen Belohnung nicht mehr verfügbar.",
    };
    private static final String[] OK_TEXT = {"OK", "確認", "ОК", "OK", "OK"};

    private Refusal() {}

    static String text(int kind, int language) {
        return (kind == OFFERS ? OFFERS_TEXT : PURCHASE_TEXT)[language];
    }

    static String ok(int language) {
        return OK_TEXT[language];
    }

    static void show(final Activity a, final int kind) {
        if (a == null) {
            Log.w(Patch.TAG, "refusal window without an activity");
            return;
        }
        a.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                int lang = Patch.language();
                try {
                    RefusalWindow.show(a, lang, text(kind, lang), ok(lang));
                } catch (Throwable t) {
                    // The styled window must never take the game down: fall back to a plain dialog.
                    Log.w(Patch.TAG, "styled refusal window failed", t);
                    new AlertDialog.Builder(a)
                            .setMessage(text(kind, lang))
                            .setPositiveButton(ok(lang), null)
                            .show();
                }
            }
        });
    }
}
