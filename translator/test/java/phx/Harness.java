package phx;

import com.droidhang.ph.GameActivity;
import org.cocos2dx.lib.Cocos2dxHelper;
import org.cocos2dx.lib.Cocos2dxRenderer;

// Drives the game's natives on the Linux test host, in the order the Android app calls them.
public class Harness {
    static native void saveFrame(String path);  // implemented by phx_host
    static native void script(String command);  // implemented by phx_host: test steps, see host_main.cpp

    public static void run(String apkPath, int width, int height) {
        System.out.println("harness: nativeSetApkPath(" + apkPath + ")");
        Cocos2dxHelper.nativeSetApkPath(apkPath);
        System.out.println("harness: nativeInit(" + width + ", " + height + ")");
        Cocos2dxRenderer.nativeInit(width, height, GameActivity.instance, new android.opengl.GLSurfaceView());
        int frames = Integer.getInteger("phx.frames", 120);
        int every = Integer.getInteger("phx.every", 30);
        String out = System.getProperty("phx.out", "frames");
        new java.io.File(out).mkdirs();
        // Taps: -Dphx.taps=FRAME:X:Y,FRAME:X:Y... (pixels of the 1350x612 view); each lasts 6 frames.
        java.util.Map<Integer, float[]> down = new java.util.HashMap<>(), up = new java.util.HashMap<>();
        for (String tap : System.getProperty("phx.taps", "").split(",")) {
            if (tap.isEmpty()) continue;
            String[] f = tap.split(":");
            float[] xy = {Float.parseFloat(f[1]), Float.parseFloat(f[2])};
            down.put(Integer.parseInt(f[0]), xy);
            up.put(Integer.parseInt(f[0]) + 6, xy);
        }
        // Drags: -Dphx.drags=FRAME:X1:Y1:X2:Y2,... the finger goes down at X1,Y1, moves to X2,Y2 over 20 frames
        // and lifts there 2 frames later.
        java.util.Map<Integer, float[]> move = new java.util.HashMap<>();
        for (String drag : System.getProperty("phx.drags", "").split(",")) {
            if (drag.isEmpty()) continue;
            String[] f = drag.split(":");
            int at = Integer.parseInt(f[0]);
            float x1 = Float.parseFloat(f[1]), y1 = Float.parseFloat(f[2]);
            float x2 = Float.parseFloat(f[3]), y2 = Float.parseFloat(f[4]);
            down.put(at, new float[]{x1, y1});
            for (int k = 1; k <= 20; k++) move.put(at + k, new float[]{x1 + (x2 - x1) * k / 20, y1 + (y2 - y1) * k / 20});
            up.put(at + 22, new float[]{x2, y2});
        }
        // A purchase answered as Google Play did: -Dphx.paid=FRAME:ITEM_ID (e.g. 200:com.droidhang.ph.soffer0).
        String[] paid = System.getProperty("phx.paid", "").split(":", 2);
        int paidFrame = paid.length == 2 ? Integer.parseInt(paid[0]) : -1;
        // Goblin coins given as the test builds' promo code does: -Dphx.goblin=FRAME:N.
        String[] goblin = System.getProperty("phx.goblin", "").split(":", 2);
        int goblinFrame = goblin.length == 2 ? Integer.parseInt(goblin[0]) : -1;
        // Test steps run on the engine directly: -Dphx.script=FRAME:CMD:ARG...;FRAME:CMD...
        java.util.Map<Integer, java.util.List<String>> steps = new java.util.HashMap<>();
        for (String step : System.getProperty("phx.script", "").split(";")) {
            if (step.isEmpty()) continue;
            String[] f = step.split(":", 2);
            steps.computeIfAbsent(Integer.parseInt(f[0]), k -> new java.util.ArrayList<>()).add(f[1]);
        }
        long start = System.nanoTime();
        for (int i = 1; i <= frames; i++) {
            if (down.containsKey(i)) {
                System.out.println("harness: tap at " + down.get(i)[0] + "," + down.get(i)[1] + ", frame " + i);
                Cocos2dxRenderer.nativeTouchesBegin(0, down.get(i)[0], down.get(i)[1]);
            }
            if (move.containsKey(i)) {
                Cocos2dxRenderer.nativeTouchesMove(new int[]{0}, new float[]{move.get(i)[0]}, new float[]{move.get(i)[1]});
            }
            if (up.containsKey(i)) Cocos2dxRenderer.nativeTouchesEnd(0, up.get(i)[0], up.get(i)[1]);
            if (i == paidFrame) {
                System.out.println("harness: paid " + paid[1] + ", frame " + i);
                com.droidhang.pay.DHGooglePaymentUtil.nPaidOk(paid[1], "");
            }
            if (i == goblinFrame) {
                System.out.println("harness: " + goblin[1] + " goblin coins, frame " + i);
                next.pocketheroes.Engine.addGoblinCoins(Integer.parseInt(goblin[1]));
            }
            for (String step : steps.getOrDefault(i, java.util.Collections.emptyList())) {
                System.out.println("harness: " + step + ", frame " + i);
                script(step);
            }
            Cocos2dxRenderer.nativeRender();
            // 60 frames a second, as on the phone: the game measures time by the clock, not by frames.
            long ahead = start + i * 16_666_667L - System.nanoTime();
            if (ahead > 0) {
                try { Thread.sleep(ahead / 1_000_000, (int) (ahead % 1_000_000)); } catch (InterruptedException e) { return; }
            }
            if (i % every == 0) {
                saveFrame(out + "/frame" + i + ".ppm");
                System.out.println("harness: frame " + i);
            }
        }
        System.out.println("harness: done");
    }
}
