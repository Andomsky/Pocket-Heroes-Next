package phx;

import com.droidhang.ph.GameActivity;
import org.cocos2dx.lib.Cocos2dxHelper;
import org.cocos2dx.lib.Cocos2dxRenderer;

// Drives the game's natives on the Linux test host, in the order the Android app calls them.
public class Harness {
    static native void saveFrame(String path);  // implemented by phx_host

    public static void run(String apkPath, int width, int height) {
        System.out.println("harness: nativeSetApkPath(" + apkPath + ")");
        Cocos2dxHelper.nativeSetApkPath(apkPath);
        System.out.println("harness: nativeInit(" + width + ", " + height + ")");
        Cocos2dxRenderer.nativeInit(width, height, GameActivity.instance, new android.opengl.GLSurfaceView());
        int frames = Integer.getInteger("phx.frames", 120);
        String out = System.getProperty("phx.out", "frames");
        new java.io.File(out).mkdirs();
        for (int i = 1; i <= frames; i++) {
            Cocos2dxRenderer.nativeRender();
            if (i % 30 == 0) {
                saveFrame(out + "/frame" + i + ".ppm");
                System.out.println("harness: frame " + i);
            }
        }
        System.out.println("harness: done");
    }
}
