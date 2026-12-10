"""Apply the Pocket Heroes Next edits to an apktool-decoded tree.

Usage: python3 -I tools/patch_smali.py DECODED_DIR

Every edit must find what it is looking for; otherwise the script stops with an error,
so a changed input can never produce a silently half-patched APK.
"""
import re
import sys
from pathlib import Path

PATCH = "Lnext/pocketheroes/Patch;"
GL = "Landroid/opengl/GLSurfaceView;"
STR = "Ljava/lang/String;"

METHOD_RE = re.compile(r"^\.method (?P<flags>[^\n]*?)(?P<name>[\w$<>]+)\((?P<params>[^)]*)\)(?P<ret>\S+)$", re.M)


class PatchError(Exception):
    pass


def methods(text):
    """Yield (start, end, header_match) for every method block."""
    for m in METHOD_RE.finditer(text):
        end = text.index("\n.end method", m.end()) + len("\n.end method")
        yield m.start(), end, m


def default_return(ret):
    if ret == "V":
        return 0, ["return-void"]
    if ret in ("J", "D"):
        return 2, ["const-wide/16 v0, 0x0", "return-wide v0"]
    if ret == STR:
        return 1, ['const-string v0, ""', "return-object v0"]
    if ret.startswith("L") or ret.startswith("["):
        return 1, ["const/4 v0, 0x0", "return-object v0"]
    return 1, ["const/4 v0, 0x0", "return v0"]


def block(header, locals_, lines):
    body = "\n".join("    " + l for l in lines)
    return f"{header}\n    .locals {locals_}\n\n{body}\n.end method"


class Smali:
    def __init__(self, root: Path, cls: str):
        self.path = root / "smali" / (cls + ".smali")
        if not self.path.exists():
            raise PatchError(f"missing class {cls}")
        self.cls = cls
        self.text = self.path.read_text(encoding="utf-8")

    def _select(self, name, desc_prefix=None, static_only=False):
        found = []
        for start, end, m in methods(self.text):
            flags = m.group("flags")
            if " native " in f" {flags}" or " abstract " in f" {flags}":
                continue
            if name is not None and not re.fullmatch(name, m.group("name")):
                continue
            desc = f"({m.group('params')}){m.group('ret')}"
            if desc_prefix is not None and not desc.startswith(desc_prefix):
                continue
            if static_only and "static" not in flags.split():
                continue
            if m.group("name") in ("<init>", "<clinit>"):
                continue
            found.append((start, end, m))
        if not found:
            raise PatchError(f"{self.cls}: no method matches {name}{desc_prefix or ''}")
        return found

    def _rewrite(self, selection, make):
        for start, end, m in sorted(selection, key=lambda s: s[0], reverse=True):
            header = self.text[start:m.end()]
            self.text = self.text[:start] + make(header, m) + self.text[end:]

    def stub(self, name, desc_prefix=None, static_only=False):
        """Replace bodies with 'do nothing and return 0 / false / "" / null'."""
        def make(header, m):
            n, lines = default_return(m.group("ret"))
            return block(header, n, lines)
        self._rewrite(self._select(name, desc_prefix, static_only), make)

    def replace(self, name, desc_prefix, locals_, lines):
        sel = self._select(name, desc_prefix)
        if len(sel) != 1:
            raise PatchError(f"{self.cls}.{name}: expected one method, found {len(sel)}")
        self._rewrite(sel, lambda header, m: block(header, locals_, lines))

    def prepend(self, name, desc_prefix, lines):
        """Insert lines at the start of a method body, keeping the original code."""
        sel = self._select(name, desc_prefix)
        if len(sel) != 1:
            raise PatchError(f"{self.cls}.{name}: expected one method, found {len(sel)}")
        start, end, m = sel[0]
        chunk = self.text[start:end]
        decl = re.search(r"^\s+\.(locals|registers) \d+\s*$", chunk, re.M)
        if not decl:
            raise PatchError(f"{self.cls}.{name}: no .locals line")
        insert = "\n" + "\n".join("    " + l for l in lines)
        chunk = chunk[:decl.end()] + insert + chunk[decl.end():]
        self.text = self.text[:start] + chunk + self.text[end:]

    def insert_after(self, name, desc_prefix, anchor, lines):
        sel = self._select(name, desc_prefix)
        start, end, m = sel[0]
        chunk = self.text[start:end]
        if chunk.count(anchor) != 1:
            raise PatchError(f"{self.cls}.{name}: anchor found {chunk.count(anchor)} times")
        i = chunk.index(anchor) + len(anchor)
        chunk = chunk[:i] + "\n" + "\n".join("    " + l for l in lines) + chunk[i:]
        self.text = self.text[:start] + chunk + self.text[end:]

    def replace_text(self, old, new):
        """Replace a piece of code that must occur exactly once in the class."""
        if self.text.count(old) != 1:
            raise PatchError(f"{self.cls}: expected one {old!r}, found {self.text.count(old)}")
        self.text = self.text.replace(old, new)

    def save(self):
        self.path.write_text(self.text, encoding="utf-8")


def call(method, args="", ret="V", regs=""):
    return f"invoke-static {{{regs}}}, {PATCH}->{method}({args}){ret}"


def patch_smali(root: Path):
    edits = 0

    # Startup hook: journal (test builds) and the one-time "Files" request.
    s = Smali(root, "com/droidhang/ph/GameActivity")
    s.insert_after("onCreate", "(Landroid/os/Bundle;)V",
                   "invoke-super {p0, p1}, Lorg/cocos2dx/lib/Cocos2dxActivity;->onCreate(Landroid/os/Bundle;)V",
                   [call("onCreate", "Landroid/app/Activity;", regs="p0")])
    s.stub("isGoogleSignin", "()Z")
    s.stub("signInGoogle", "()V")
    # The 32-bit engine cannot be loaded by a 64-bit process: load the translator, which runs it.
    s.replace_text('const-string v0, "game"\n\n    invoke-static {v0}, Ljava/lang/System;->loadLibrary(',
                   'const-string v0, "phx"\n\n    invoke-static {v0}, Ljava/lang/System;->loadLibrary(')
    s.save(); edits += 4

    # Google Play Games: never connect on start.
    s = Smali(root, "com/google/example/games/basegameutils/BaseGameActivity")
    for lifecycle in ("onStart", "onStop"):
        s.replace(lifecycle, "()V", 0, [
            f"invoke-super {{p0}}, Landroid/support/v4/app/FragmentActivity;->{lifecycle}()V",
            "return-void"])
    s.save(); edits += 2

    # Engine bridge: video rewards, offer walls, language, Google services.
    s = Smali(root, "com/hz/game/be/util/BEUtil")
    s.replace("isVideoAdAvailable", "()I", 1, [call("isVideoAvailable", ret="Z"), "move-result v0", "return v0"])
    s.replace("playVideoAd", "()V", 0, [call("playVideo"), "return-void"])
    s.replace("openOfferWall", "()V", 0, [call("offerWall"), "return-void"])
    s.prepend("changeLanguage", "(I)V", [call("onLanguage", "I", regs="p0")])
    s.prepend("selectLanguage", "(I)V", [call("onLanguage", "I", regs="p0")])
    for name in ("signInGoogle", "isGoogleSignIn", "showAchievement", "showLeaderboard", "loadPlayerCenteredScores",
                 "submitScoreImmediateToLeaderboard", "unlockAchievement", "incrementAchievement"):
        s.stub(name)
    s.save(); edits += 13

    # Real-money purchases: the refusal window (final build) or the free checkout (test builds) instead of Google Play.
    s = Smali(root, "com/droidhang/pay/DHGooglePaymentUtil")
    s.replace("purchase", f"({STR}{STR})V", 0, [call("purchase", STR + STR, regs="p0, p1"), "return-void"])
    s.save(); edits += 1
    s = Smali(root, "com/droidhang/pay/DHGooglePaymentManager")
    s.replace("purchase", f"({STR}{STR})V", 0, [call("purchase", STR + STR, regs="p1, p2"), "return-void"])
    s.stub("init")
    s.stub("destroy", "()V")
    s.stub("handleActivityResult")
    s.save(); edits += 4

    # Facebook: every call fails at once through its own failure callback.
    s = Smali(root, "com/hz/game/be/sns/DHFacebook")
    fb = [("openSession", "(I)I", 0, None), ("getMyInfo", "()V", 1, None), ("getFriendsInfo", "()V", 2, None),
          ("sendRequest", f"({STR}{STR}{STR}{STR})V", 3, None),
          ("share", f"({STR}{STR}{STR}{STR}{STR})V", 4, None), ("receiveRequests", "()V", 5, None),
          ("receiveRequest", f"({STR})V", 6, "p0"), ("deleteRequest", f"({STR})V", 7, "p0"),
          ("deleteRequests", "(Ljava/util/List;)V", 8, None)]
    for name, desc, code, arg in fb:
        lines = [f"sget-object v0, Lcom/hz/game/be/sns/DHFacebook;->_glSurfaceView:{GL}",
                 f"const/16 v1, {hex(code)}"]
        lines.append(f"move-object v2, {arg}" if arg else "const/4 v2, 0x0")
        lines.append(call("facebookFail", f"{GL}I{STR}", regs="v0, v1, v2"))
        lines += ["const/4 v0, 0x0", "return v0"] if desc.endswith("I") else ["return-void"]
        s.replace(name, desc, 3, lines)
    s.stub("closeSessionAndClearToken")
    s.stub("printKeyHash")
    s.save(); edits += len(fb) + 2

    # Ads, offer walls, cross-promotion, featured games: off.
    for cls, names in [
        ("com/hz/game/be/util/AdMgr", ["init", "enable", "showFullAd"]),
        ("com/droidhang/game/DHGames", ["init"]),
        ("com/droidhang/game/ad/VideoAdManager", ["init", "onResume", "onPause", "playAd", "isAdReady"]),
        ("com/droidhang/crosspromotion/CrossPromotionUtil", ["init", "dismiss", "displayDialog", "displayFullScreen", "isDisplaying"]),
        ("com/droidhang/featured/FeaturedGameUtil", ["init"]),
        ("com/tapjoy/TapjoyConnect", ["requestTapjoyConnect", "getTapjoyConnectInstance"]),
        ("com/sponsorpay/SponsorPay", ["start"]),
    ]:
        s = Smali(root, cls)
        for name in names:
            s.stub(name, static_only=True)
        s.save(); edits += len(names)

    # Trackers and self-update: off.
    for cls, keep in [("com/umeng/analytics/MobclickAgent", {"getAgent"}),
                      ("com/umeng/analytics/game/UMGameAgent", set()),
                      ("com/umeng/update/UmengUpdateAgent", set())]:
        s = Smali(root, cls)
        s.stub(r"(?!(%s)$)[\w$]+" % "|".join(keep) if keep else r"[\w$]+", static_only=True)
        s.save(); edits += 1

    # Edit boxes: Patch sees the title and the confirmed text first; test builds take "GetToken N" in the
    # store's promo code box (the promo server is gone), everything else goes to the game unchanged.
    # Patch also returns the box's length limit: the game gives the promo box 7 letters, too few for the code.
    s = Smali(root, "com/droidhang/uicontrol/DHEditBox")
    for show in ("showEditBox", "showEditBox2"):
        s.prepend(show, f"({GL}Landroid/app/Activity;{STR}I",
                  [call("editBoxShown", STR + "I", "I", regs="p2, p3"), "move-result p3"])
    s.replace(r"access\$0", f"({STR})V", 1, [
        call("editBoxText", STR, "Z", regs="p0"), "move-result v0", "if-nez v0, :handled",
        f"invoke-static {{p0}}, Lcom/droidhang/uicontrol/DHEditBox;->onEditBoxClose({STR})V",
        ":handled", "return-void"])
    s.save(); edits += 3

    s = Smali(root, "com/wwcd/util/AndroidUtil")
    s.replace("getIMEI", "(Landroid/content/Context;)" + STR, 1,
              [call("deviceId", "Landroid/content/Context;", STR, regs="p0"), "move-result-object v0", "return-object v0"])
    s.stub("getIMSI")
    s.stub(r"popNewVersionDlg\w*")
    s.stub("downloadApp")
    s.save(); edits += 4
    return edits


def patch_manifest(root: Path):
    path = root / "AndroidManifest.xml"
    text = path.read_text(encoding="utf-8")
    removals = [
        r'\s*<uses-permission android:name="android\.permission\.READ_PHONE_STATE"\s*/>',
        r'\s*<uses-permission android:name="com\.android\.vending\.BILLING"\s*/>',
        r'\s*<receiver [^>]*android:name="com\.droidhang\.referrer\.DroidhangReceiver"[^>]*?(/>|>.*?</receiver>)',
        r'\s*<receiver [^>]*android:name="com\.inmobi\.commons\.analytics\.androidsdk\.IMAdTrackerReceiver"[^>]*?(/>|>.*?</receiver>)',
        r'\s*<service [^>]*android:name="com\.inmobi\.commons\.internal\.ActivityRecognitionManager"[^>]*?(/>|>.*?</service>)',
    ]
    for pattern in removals:
        text, n = re.subn(pattern, "", text, count=1, flags=re.S)
        if n != 1:
            raise PatchError(f"manifest: nothing matched {pattern}")
    path.write_text(text, encoding="utf-8")
    return len(removals)


def patch_sdk(root: Path, min_sdk: int):
    path = root / "apktool.yml"
    text, n = re.subn(r"^(  minSdkVersion: ).*$", rf"\g<1>{min_sdk}", path.read_text(encoding="utf-8"), flags=re.M)
    if n != 1:
        raise PatchError("apktool.yml: minSdkVersion not found")
    path.write_text(text, encoding="utf-8")


def main(argv):
    root = Path(argv[1])
    try:
        n = patch_smali(root)
        m = patch_manifest(root)
        # Our code ships as classes2.dex, which needs native multidex (Android 5.0+).
        patch_sdk(root, 21)
    except PatchError as e:
        print(f"patch_smali: {e}", file=sys.stderr)
        return 1
    print(f"patch_smali: {n} code edits, {m} manifest edits")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
