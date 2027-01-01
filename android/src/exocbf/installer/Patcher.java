package exocbf.installer;

import com.android.apksig.ApkSigner;
import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.security.PrivateKey;
import java.security.cert.X509Certificate;
import java.util.*;
import java.util.zip.*;

/** Adds ExoCBF to a copy of Exoracer. Plain Java, so the same code runs in the app and in tests on a PC. */
public final class Patcher {
    static final String LIB = "lib/arm64-v8a/libmain.so", LIB_ORIG = "lib/arm64-v8a/libexomain.so";
    static final String CHECK = "com.pairip.application.Application", PLAIN = "android.app.Application";

    public static class NotSupported extends IOException { NotSupported(String m) { super(m); } }

    /** in: all APK files of the installed game. Returns the patched and signed files, in the same order. Works on the original game and on a copy with an older ExoCBF. */
    public static List<File> patch(List<File> in, InputStream modLib, File outDir, PrivateKey key, X509Certificate cert) throws Exception {
        byte[] mod = readAll(modLib); List<File> out = new ArrayList<>(); boolean manifest = false, lib = false, old = false;
        for (File f : in) try (ZipFile z = new ZipFile(f)) { old |= z.getEntry(LIB_ORIG) != null; }
        for (File f : in) {
            File tmp = new File(outDir, f.getName() + ".tmp"), done = new File(outDir, f.getName());
            try (ZipFile z = new ZipFile(f); ZipOutputStream o = new ZipOutputStream(new BufferedOutputStream(new FileOutputStream(tmp), 1 << 16))) {
                o.setLevel(Deflater.BEST_SPEED);
                for (Enumeration<? extends ZipEntry> e = z.entries(); e.hasMoreElements();) {
                    ZipEntry s = e.nextElement(); String n = s.getName();
                    if (n.startsWith("META-INF/") && (n.endsWith(".SF") || n.endsWith(".RSA") || n.endsWith(".EC") || n.endsWith("MANIFEST.MF")) || n.equals("stamp-cert-sha256")) continue;   // the old signature
                    if (n.equals("AndroidManifest.xml") && f == in.get(0)) { byte[] b = readAll(z.getInputStream(s)); put(o, n, old ? b : replaceName(b, CHECK, PLAIN)); manifest = true; continue; }
                    if (n.equals(LIB)) { if (!old) put(o, LIB_ORIG, readAll(z.getInputStream(s))); put(o, LIB, mod); lib = true; continue; }   // the mod is loaded first and then starts the game's own library
                    copy(z, s, o);
                }
            }
            new ApkSigner.Builder(Collections.singletonList(new ApkSigner.SignerConfig.Builder("exocbf", key, Collections.singletonList(cert)).build()))
                .setInputApk(tmp).setOutputApk(done).setMinSdkVersion(26).setV1SigningEnabled(false).setV2SigningEnabled(true).setV3SigningEnabled(true).build().sign();
            tmp.delete(); out.add(done);
        }
        if (!manifest || !lib) throw new NotSupported("This version of Exoracer is not supported. It needs the 64-bit ARM version from Google Play.");
        return out;
    }

    private static ZipEntry entry(String n, int method) { ZipEntry d = new ZipEntry(n); d.setMethod(method); d.setTime(347155200000L); return d; }
    private static void put(ZipOutputStream o, String n, byte[] b) throws IOException { o.putNextEntry(entry(n, ZipEntry.DEFLATED)); o.write(b); o.closeEntry(); }
    private static void copy(ZipFile z, ZipEntry s, ZipOutputStream o) throws IOException {       // in pieces: the game's code is 76 MB, more than some phones give an app
        ZipEntry d = entry(s.getName(), s.getMethod()); if (s.getMethod() == ZipEntry.STORED) { d.setSize(s.getSize()); d.setCompressedSize(s.getSize()); d.setCrc(s.getCrc()); }
        o.putNextEntry(d); try (InputStream i = z.getInputStream(s)) { byte[] b = new byte[1 << 16]; int n; while ((n = i.read(b)) > 0) o.write(b, 0, n); } o.closeEntry();
    }

    /** Replaces one string in a compiled manifest with a shorter one. Nothing else moves. */
    static byte[] replaceName(byte[] xml, String from, String to) throws IOException {
        ByteBuffer b = ByteBuffer.wrap(xml.clone()).order(ByteOrder.LITTLE_ENDIAN);
        if (b.getShort(0) != 3 || b.getShort(8) != 1) throw new NotSupported("unknown manifest format");
        int pool = 8, head = b.getShort(pool + 2), count = b.getInt(pool + 8), flags = b.getInt(pool + 16), start = pool + b.getInt(pool + 20); boolean utf8 = (flags & 256) != 0; int found = 0;
        for (int i = 0; i < count; i++) {
            int at = start + b.getInt(pool + head + 4 * i);
            if (utf8) {
                if (b.get(at) != from.length() || b.get(at + 1) != from.length() || !new String(xml, at + 2, from.length(), StandardCharsets.UTF_8).equals(from)) continue;
                b.put(at, (byte) to.length()); b.put(at + 1, (byte) to.length()); for (int k = 0; k <= from.length(); k++) b.put(at + 2 + k, k < to.length() ? (byte) to.charAt(k) : 0);
            } else {
                if (b.getShort(at) != from.length() || !new String(xml, at + 2, from.length() * 2, StandardCharsets.UTF_16LE).equals(from)) continue;
                b.putShort(at, (short) to.length()); for (int k = 0; k <= from.length(); k++) b.putShort(at + 2 + 2 * k, k < to.length() ? (short) to.charAt(k) : 0);
            }
            found++;
        }
        if (found != 1) throw new NotSupported("This version of Exoracer is not supported yet (start class not found).");
        return b.array();
    }

    static byte[] readAll(InputStream in) throws IOException {
        try (InputStream i = in) { ByteArrayOutputStream o = new ByteArrayOutputStream(Math.max(8192, i.available())); byte[] b = new byte[1 << 16]; int n; while ((n = i.read(b)) > 0) o.write(b, 0, n); return o.toByteArray(); }
    }
}
