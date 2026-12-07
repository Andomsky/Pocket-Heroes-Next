package next.pocketheroes;

import android.app.Activity;
import android.app.Dialog;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.Window;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Draws the refusal window: no title, the message, one OK button centred at the bottom.
 * Placeholder look; the game-styled look replaces the drawables here.
 */
final class RefusalWindow {
    private RefusalWindow() {}

    static void show(Activity a, String message, String okLabel) {
        final Dialog d = new Dialog(a);
        d.requestWindowFeature(Window.FEATURE_NO_TITLE);
        d.setCancelable(true);

        LinearLayout box = new LinearLayout(a);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER_HORIZONTAL);
        int pad = dp(a, 20);
        box.setPadding(pad, pad, pad, dp(a, 14));
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(Color.rgb(58, 40, 28));
        bg.setStroke(dp(a, 3), Color.rgb(222, 178, 92));
        bg.setCornerRadius(dp(a, 12));
        box.setBackgroundDrawable(bg);

        TextView text = new TextView(a);
        text.setText(message);
        text.setTextColor(Color.WHITE);
        text.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
        text.setGravity(Gravity.CENTER);
        box.addView(text, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        Button ok = new Button(a);
        ok.setText(okLabel);
        ok.setTextColor(Color.WHITE);
        GradientDrawable btn = new GradientDrawable();
        btn.setColor(Color.rgb(76, 140, 52));
        btn.setStroke(dp(a, 2), Color.rgb(222, 178, 92));
        btn.setCornerRadius(dp(a, 10));
        ok.setBackgroundDrawable(btn);
        LinearLayout.LayoutParams okLp = new LinearLayout.LayoutParams(dp(a, 120), dp(a, 44));
        okLp.topMargin = dp(a, 16);
        okLp.gravity = Gravity.CENTER_HORIZONTAL;
        box.addView(ok, okLp);
        ok.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                d.dismiss();
            }
        });

        d.setContentView(box);
        Window w = d.getWindow();
        if (w != null) {
            w.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            w.setLayout(Math.min(dp(a, 360), a.getResources().getDisplayMetrics().widthPixels * 9 / 10),
                    android.view.ViewGroup.LayoutParams.WRAP_CONTENT);
        }
        d.show();
    }

    static int dp(Activity a, int v) {
        return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, a.getResources().getDisplayMetrics());
    }
}
