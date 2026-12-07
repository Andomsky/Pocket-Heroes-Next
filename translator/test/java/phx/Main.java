package phx;

import org.cocos2dx.lib.Cocos2dxHelper;

// Loads libphx.so the way the Android app does (System.load runs its JNI_OnLoad), then calls a native.
//   java -cp CLASSES phx.Main /path/to/libphx.so APK
public class Main {
    public static void main(String[] args) {
        System.load(args[0]);
        Cocos2dxHelper.nativeSetApkPath(args[1]);
        System.out.println("libphx: ok");
    }
}
