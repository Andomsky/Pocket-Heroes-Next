package com.droidhang.ph;

public class GameActivity extends android.app.Activity {
    public static GameActivity instance = new GameActivity();

    public static android.content.Context getContext() { return instance; }
}
