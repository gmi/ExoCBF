package exocbf.installer;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.*;
import android.content.pm.*;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.*;
import android.provider.Settings;
import android.security.keystore.*;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.math.BigInteger;
import java.security.*;
import java.security.cert.X509Certificate;
import java.util.*;
import javax.security.auth.x500.X500Principal;

/** One screen: reads the Exoracer that is installed from Google Play, makes a copy with ExoCBF in it and replaces the game with that copy. */
public class Main extends Activity {
    static final String GAME = "com.nyanstudio.exoracer", DONE = "exocbf.installer.DONE", PLAY = "https://play.google.com/store/apps/details?id=" + GAME;
    TextView text; Button button, skip; ProgressBar bar; volatile boolean busy; String note = ""; volatile Update update; boolean looked; int refused; String why = "";   // refused: how often Android refused the copy because of another Exoracer

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b); int p = dp(24); LinearLayout l = new LinearLayout(this); l.setOrientation(LinearLayout.VERTICAL); l.setGravity(Gravity.CENTER_VERTICAL); l.setPadding(p, p, p, p);
        l.setOnApplyWindowInsetsListener((v, i) -> { v.setPadding(p + i.getSystemWindowInsetLeft(), p + i.getSystemWindowInsetTop(), p + i.getSystemWindowInsetRight(), p + i.getSystemWindowInsetBottom()); return i; });
        TextView t = new TextView(this); t.setText("ExoCBF"); t.setTextSize(34); t.setTextColor(Color.WHITE); t.setTypeface(null, android.graphics.Typeface.BOLD); l.addView(t);
        text = new TextView(this); text.setTextSize(17); text.setTextColor(0xFFD9D2F0); text.setLineSpacing(0, 1.25f); text.setPadding(0, dp(16), 0, dp(24)); l.addView(text);
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal); bar.setIndeterminate(true); bar.setVisibility(View.GONE); l.addView(bar, new LinearLayout.LayoutParams(-1, -2));
        button = new Button(this); button.setTextSize(17); button.setAllCaps(false); button.setTextColor(0xFF140A2E); GradientDrawable g = new GradientDrawable(); g.setColor(0xFF45D6F5); g.setCornerRadius(dp(12)); button.setBackground(g); l.addView(button, new LinearLayout.LayoutParams(-1, dp(56)));
        skip = new Button(this); skip.setText("Later"); skip.setTextSize(17); skip.setAllCaps(false); skip.setTextColor(0xFFD9D2F0); skip.setBackground(null); skip.setVisibility(View.GONE); l.addView(skip, new LinearLayout.LayoutParams(-1, dp(56)));
        ScrollView s = new ScrollView(this); s.setFillViewport(true); s.addView(l); setContentView(s); onNewIntent(getIntent());
    }
    int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }
    @Override protected void onResume() {
        super.onResume(); refresh(); if (looked) return; looked = true;
        new Thread(() -> { try { update = Update.look(); } catch (Exception e) { android.util.Log.i("ExoCBF", "update check: " + e); } if (update != null) runOnUiThread(this::refresh); }).start();
    }

    // ---- what to show --------------------------------------------------------------------------------------------------
    File work() { return new File(getFilesDir(), "game"); }
    List<File> ready() { List<File> r = new ArrayList<>(); File[] f = work().listFiles((d, n) -> n.endsWith(".apk")); if (f != null && new File(work(), "ok").exists()) { Arrays.sort(f); r.addAll(Arrays.asList(f)); } return r; }
    PackageInfo game() { try { return getPackageManager().getPackageInfo(GAME, 0); } catch (PackageManager.NameNotFoundException e) { return null; } }
    /** Android can keep an entry of an app that looks uninstalled: one that was archived, or one that was removed while its data was kept. Its signature still counts, so the copy is refused. */
    boolean leftover() { try { return game() == null && getPackageManager().getPackageInfo(GAME, PackageManager.MATCH_UNINSTALLED_PACKAGES) != null; } catch (PackageManager.NameNotFoundException e) { return false; } }
    boolean modded(PackageInfo i) { return i != null && new File(i.applicationInfo.nativeLibraryDir, "libexomain.so").exists(); }
    void show(String t, String b, Runnable r) { text.setText(note.isEmpty() ? t : note + "\n\n" + t); button.setText(b); button.setEnabled(r != null); button.setVisibility(r == null ? View.GONE : View.VISIBLE); skip.setVisibility(View.GONE); button.setOnClickListener(v -> { note = ""; r.run(); }); bar.setVisibility(busy ? View.VISIBLE : View.GONE); }
    void refresh() {
        if (busy) return; PackageInfo i = game(); List<File> copy = ready(); Update u = update;
        if (u != null) { show("ExoCBF " + u.version + " is available. You have " + BuildId.V + "." + (u.notes.isEmpty() ? "" : "\n\n" + u.notes) + "\n\nThis app closes when the update is done. Open it again to put the new version in the game.", "Update", this::updateSelf); skip.setText("Later"); skip.setOnClickListener(v -> { update = null; refresh(); }); skip.setVisibility(View.VISIBLE); return; }
        if (i != null) refused = 0;
        if (i != null && !copy.isEmpty() && getSharedPreferences("s", 0).getInt("made", 0) != BuildId.N) { clear(); copy = ready(); }
        if (modded(i)) { boolean old = getSharedPreferences("s", 0).getInt("installed", BuildId.N) != BuildId.N; clear();
            if (old) show("Exoracer has an older ExoCBF in it. Update it with the button. Your login and settings stay.", "Update", this::make);
            else show("ExoCBF is installed. Start Exoracer as usual.\n\nTo turn click between frames off, use the switch in the game under Settings > Advanced settings.\n\nTo go back to the normal game, uninstall Exoracer and install it again from Google Play. After a game update you need to do that too, and then run this app again.", "Open Exoracer", () -> startActivity(getPackageManager().getLaunchIntentForPackage(GAME)));
        } else if (i == null && !copy.isEmpty() && refused > 1) { show("Android refused the copy again. Another Exoracer is still on this phone.\n\n1. Look in Secure Folder, Dual apps or App cloner, a private space, a work profile and other users of the phone. Uninstall Exoracer there.\n\n2. If there is none, install the normal Exoracer from Google Play, open it once, then come back here and uninstall it with the button in this app.\n\nAndroid says: " + why, "Try again", () -> { refused = 0; install(); }); skip.setText("Open Google Play"); skip.setVisibility(View.VISIBLE); skip.setOnClickListener(v -> play());
        } else if (i == null && !copy.isEmpty() && (refused == 1 || leftover())) show("Step 2 of 3\n\nExoracer looks uninstalled, but Android still keeps a part of it: the app was archived, or its data was kept. The copy can not be installed until that is gone.\n\nThe button removes it. A guest account that is not linked to an email address is lost.", "Remove the rest of Exoracer", () -> { if (refused == 1) refused = -1; uninstall(); });
        else if (i == null && !copy.isEmpty()) show("Step 3 of 3\n\nInstall the copy of Exoracer with ExoCBF. Android asks you to allow this app to install others.\n\nGoogle Play Protect may say it has not seen this app before. That is true: the copy was made on your phone. You can let it scan the copy, or choose More details > Install without scanning.", "Install Exoracer with ExoCBF", this::install);
        else if (i == null) show("Exoracer is not installed. Install it from Google Play, then come back here.", "Open Google Play", this::play);
        else if (!copy.isEmpty() && getSharedPreferences("s", 0).getLong("from", 0) == i.getLongVersionCode()) show("Step 2 of 3\n\nThe copy is ready. Android does not let it replace the Google Play version directly, so the normal game has to be uninstalled first.\n\nBefore you go on, link your account to an email address in the game's settings. The copy has a different signature, so the login with Google Play may not work in it. A guest account that is not linked is lost.", "Uninstall the normal game", this::uninstall);
        else show("Step 1 of 3\n\nThis adds click between frames to your Exoracer " + i.versionName + ". The app makes a copy of the game on your phone and puts the mod in it. Nothing changes until step 2.", "Make the copy", this::make);
    }
    void clear() { File[] f = work().listFiles(); if (f != null) for (File x : f) x.delete(); }
    void fail(Throwable e) { busy = false; android.util.Log.e("ExoCBF", "failed", e); note = e instanceof Patcher.NotSupported ? e.getMessage() : "That did not work: " + (e instanceof IOException && e.getMessage() != null ? e.getMessage() : e); runOnUiThread(this::refresh); }

    // ---- the three steps -------------------------------------------------------------------------------------------------
    void make() {
        PackageInfo i = game(); if (i == null) { refresh(); return; } busy = true; boolean update = modded(i); show("Making a copy of the game. This takes about a minute.", "", null);
        new Thread(() -> { try {
            clear(); work().mkdirs(); ApplicationInfo a = i.applicationInfo; List<File> in = new ArrayList<>(); in.add(new File(a.sourceDir)); if (a.splitSourceDirs != null) for (String s : a.splitSourceDirs) in.add(new File(s)); KeyStore.PrivateKeyEntry k = key();
            Patcher.patch(in, getAssets().open("libexocbf.so"), work(), k.getPrivateKey(), (X509Certificate) k.getCertificate()); new File(work(), "ok").createNewFile();
            getSharedPreferences("s", 0).edit().putLong("from", i.getLongVersionCode()).putInt("made", BuildId.N).commit(); busy = false; runOnUiThread(() -> { if (update) install(); else refresh(); });
        } catch (Throwable e) { clear(); fail(e); } }).start();
    }
    /** The copy has to be signed. Every phone makes its own key, which never leaves it. */
    KeyStore.PrivateKeyEntry key() throws Exception {
        KeyStore s = KeyStore.getInstance("AndroidKeyStore"); s.load(null);
        if (!s.containsAlias("sign")) { Calendar end = Calendar.getInstance(); end.add(Calendar.YEAR, 30); KeyPairGenerator g = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_RSA, "AndroidKeyStore");
            g.initialize(new KeyGenParameterSpec.Builder("sign", KeyProperties.PURPOSE_SIGN).setKeySize(2048).setDigests(KeyProperties.DIGEST_SHA256, KeyProperties.DIGEST_SHA512).setSignaturePaddings(KeyProperties.SIGNATURE_PADDING_RSA_PKCS1).setCertificateSubject(new X500Principal("CN=ExoCBF on this phone")).setCertificateSerialNumber(BigInteger.ONE).setCertificateNotAfter(end.getTime()).build()); g.generateKeyPair(); }
        return (KeyStore.PrivateKeyEntry) s.getEntry("sign", null);
    }
    void updateSelf() {
        if (!mayInstall()) return; Update u = update; busy = true; show("Downloading ExoCBF " + u.version + ".", "", null);
        new Thread(() -> { File f = new File(getCacheDir(), "update.apk"); try { u.download(f); runOnUiThread(() -> show("Installing. Confirm the question from Android.", "", null)); commit(getPackageName(), Collections.singletonList(f)); }
            catch (Throwable e) { fail(e); } finally { f.delete(); } }).start();
    }
    boolean mayInstall() {
        if (getPackageManager().canRequestPackageInstalls()) return true; note = "Allow installs for ExoCBF on this page, then come back."; startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName()))); return false;
    }
    void play() { startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(PLAY))); }
    void uninstall() { startActivity(new Intent(Intent.ACTION_DELETE, Uri.parse("package:" + GAME))); }
    void install() {
        if (!mayInstall()) return;
        List<File> f = ready(); if (f.isEmpty()) { refresh(); return; } busy = true; show("Installing. Confirm the question from Android.", "", null);
        new Thread(() -> { try { commit(GAME, f); } catch (Throwable e) { fail(e); } }).start();
    }
    void commit(String pkg, List<File> f) throws IOException {
            PackageInstaller pi = getPackageManager().getPackageInstaller(); PackageInstaller.SessionParams sp = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL); sp.setAppPackageName(pkg); int id = pi.createSession(sp);
            try (PackageInstaller.Session s = pi.openSession(id)) {
                for (File x : f) try (InputStream in = new FileInputStream(x); OutputStream o = s.openWrite(x.getName(), 0, x.length())) { byte[] b = new byte[1 << 16]; int n; while ((n = in.read(b)) > 0) o.write(b, 0, n); s.fsync(o); }
                Intent back = new Intent(this, Main.class).setAction(DONE).putExtra("pkg", pkg); s.commit(PendingIntent.getActivity(this, 1, back, PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0)).getIntentSender());
            }
    }
    @Override protected void onNewIntent(Intent i) {
        super.onNewIntent(i); if (i == null || !DONE.equals(i.getAction())) return; int st = i.getIntExtra(PackageInstaller.EXTRA_STATUS, -99);
        if (st == PackageInstaller.STATUS_PENDING_USER_ACTION) { busy = false; Intent ask = i.getParcelableExtra(Intent.EXTRA_INTENT); if (ask != null) startActivity(ask); return; }
        busy = false; if (!GAME.equals(i.getStringExtra("pkg"))) { if (st != PackageInstaller.STATUS_SUCCESS && st != PackageInstaller.STATUS_FAILURE_ABORTED) note = "Android did not install the update: " + i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE); refresh(); return; }
        if (st == PackageInstaller.STATUS_SUCCESS) getSharedPreferences("s", 0).edit().putInt("installed", getSharedPreferences("s", 0).getInt("made", BuildId.N)).commit();   // the copy can be older than this app
        else if (st == PackageInstaller.STATUS_FAILURE_CONFLICT) { refused = refused == 0 ? 1 : 2; why = i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE); } else if (st == PackageInstaller.STATUS_FAILURE_STORAGE) note = "There is not enough free space on the phone."; else if (st != PackageInstaller.STATUS_FAILURE_ABORTED) note = "Android did not install it: " + i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
        refresh();
    }
}
