package exocbf.installer;

import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.*;

/** Looks for a newer version of this app. Android itself checks who made the new file: it only installs over this app if it is signed with the same key. */
final class Update {
    String version, file, sha256, notes = ""; long size;

    static boolean newer(String a, String b) {
        if (!a.matches("\\d{1,4}\\.\\d{1,4}\\.\\d{1,4}")) return false; String[] x = a.split("\\."), y = b.split("\\.");
        for (int i = 0; i < 3; i++) { int d = Integer.parseInt(x[i]) - Integer.parseInt(y[i]); if (d != 0) return d > 0; } return false;
    }
    /** null: nothing newer. */
    static Update look() throws IOException {
        if (BuildId.RELEASES.isEmpty()) return null; ByteArrayOutputStream o = new ByteArrayOutputStream(); get(BuildId.RELEASES + "/latest/download/update.txt", o, 20000); Update u = new Update(); boolean known = false;
        for (String l : o.toString("UTF-8").split("\n")) { String[] w = l.trim().split(" ");
            if (l.startsWith("exocbf-update ")) known = w[1].equals("1"); else if (l.startsWith("version ")) u.version = w[1]; else if (l.startsWith("notes ")) u.notes = l.substring(6).trim();
            else if (l.startsWith("android ") && w.length == 4) { u.file = w[1]; u.sha256 = w[2]; u.size = Long.parseLong(w[3]); } }
        return known && u.version != null && u.file != null && u.file.matches("[A-Za-z0-9.-]+") && u.size > 0 && u.size < 64 << 20 && newer(u.version, BuildId.V) ? u : null;
    }
    void download(File to) throws Exception {
        try (OutputStream o = new FileOutputStream(to)) { get(BuildId.RELEASES + "/download/v" + version + "/" + file, o, size); }
        MessageDigest d = MessageDigest.getInstance("SHA-256"); try (InputStream i = new FileInputStream(to)) { byte[] b = new byte[1 << 16]; int n; while ((n = i.read(b)) > 0) d.update(b, 0, n); }
        StringBuilder h = new StringBuilder(); for (byte b : d.digest()) h.append(String.format("%02x", b)); if (to.length() != size || !h.toString().equals(sha256)) { to.delete(); throw new IOException("The downloaded file is damaged."); }
    }
    private static void get(String url, OutputStream o, long max) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection(); c.setConnectTimeout(10000); c.setReadTimeout(30000); c.setRequestProperty("User-Agent", "ExoCBF/1");
        try { if (c.getResponseCode() != 200) throw new IOException("The server answered with error " + c.getResponseCode() + "."); try (InputStream i = c.getInputStream()) { byte[] b = new byte[1 << 15]; int n; long all = 0; while ((n = i.read(b)) > 0) { all += n; if (all > max) throw new IOException("The file is bigger than expected."); o.write(b, 0, n); } } } finally { c.disconnect(); }
    }
}
