package phx;

import org.cocos2dx.lib.Cocos2dxHelper;

// Drives the game's natives on the Linux test host, in the order the Android app calls them.
public class Harness {
    public static void run(String apkPath) {
        System.out.println("harness: nativeSetApkPath(" + apkPath + ")");
        Cocos2dxHelper.nativeSetApkPath(apkPath);
        System.out.println("harness: done");
    }
}
